/*
 * Reticulum License - RNS/LXMF-derived portions.
 * Derived from https://github.com/markqvist/Reticulum
 * Copyright (c) 2016-2026 Mark Qvist (Reticulum-derived portions).
 * Derived from https://github.com/markqvist/LXMF
 * Copyright (c) 2020-2026 Mark Qvist (LXMF-derived portions).
 * Full license: LICENSES/Reticulum-Derivatives.txt.
 * Original notices: LICENSES/Reticulum-RNS.txt and LICENSES/Reticulum-LXMF.txt.
 * Other contributions retain their applicable terms; see LICENSE.
 * Component scope: docs/licensing/reticulum-sources.csv.
 */

#pragma once

#include "chat/domain/lxmf_delivery_ticket.h"
#include "chat/infra/lxmf/lxmf_delivery_stamp_job.h"
#include "chat/infra/lxmf/lxmf_postage_sha256.h"
#include "chat/infra/lxmf/lxmf_resource_runtime.h"
#include "chat/infra/lxmf/lxmf_resource_storage.h"
#include <Crypto.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <new>

namespace chat::lxmf::postage
{
// A single caller serializes this owner. Only supported producers of signed,
// canonical array4 envelopes may adopt here: Binding::message_hash must be the
// independently computed official-canonical dest16 || source16 || array4 hash.
// This is not a general arbitrary presigned MessagePack normalization API.
class DeliveryPostageOwner
{
  public:
    using Job = DeliveryStampJob<SoftwareSha256>;
    using Binding = Job::Binding;
    using Buffer = runtime::ResourcePayloadBuffer;
    enum class Profile : uint8_t
    {
        Esp,
        Linux
    };
    enum class Result : uint8_t
    {
        Busy,
        Pending,
        Ready,
        Failed
    };
    enum class Handoff : uint8_t
    {
        Retained,
        Transferred,
        Failed
    };
    struct Time
    {
        uint32_t now_ms = 0;
        double utc_s = 0;
        bool utc_trusted = false;
    };
    struct TicketSnapshot
    {
        LxmfDeliveryTicket ticket;
        LxmfTicketRequestBinding request;
    };
    struct Current
    {
        Binding binding;
        LxmfTicketRequestBinding ticket_request;
    };
    using Attempt = Handoff (*)(void*, Buffer&, const uint8_t expected_hash[32]);
    static constexpr size_t kMaxEnvelopeBytes = runtime::kEspResourceDataLimit;
    static constexpr size_t kMaxHashBytesPerPoll = 1024;
    static constexpr size_t kLinuxMaxEnvelopeBytes = runtime::kMaxAdvertisedResourceBytes;
    static constexpr size_t kLinuxMaxHashBytesPerPoll = 8192;

    // A profile selects finite message/work limits, not a resource reservation.
    // Caller retains global admission/capacity accounting and original deadline.
    explicit DeliveryPostageOwner(Profile profile = Profile::Esp) : profile_(profile) {}
    ~DeliveryPostageOwner() { reset(); }
    DeliveryPostageOwner(const DeliveryPostageOwner&) = delete;
    DeliveryPostageOwner& operator=(const DeliveryPostageOwner&) = delete;

    // Reserve the final stamp tail in the caller's one buffer before adoption.
    // No callback/context is retained; entropy is consumed synchronously here.
    Result adopt(Buffer&& input, const Binding& binding, Time time,
                 Job::Entropy entropy, void* immediate_entropy_context,
                 const TicketSnapshot* ticket = nullptr)
    {
        if (active() || borrowing_) return Result::Busy;
        clear();
        const size_t limit = envelopeLimit();
        if (!limit || !binding.message || !binding.generation || expired(binding, time) ||
            input.size() < 97 || input.size() > limit ||
            input.capacity() > limit || input[96] != 0x94 ||
            !nonzero(binding.source) || !nonzero(binding.destination) ||
            std::memcmp(input.data(), binding.destination.data(), 16) ||
            std::memcmp(input.data() + 16, binding.source.data(), 16)) return Result::Failed;
        binding_ = binding;
        ticket_mode_ = ticket != nullptr;
        size_t tail = 0;
        if (ticket_mode_)
        {
            ticket_ = *ticket;
            // Ticket precedence includes None, above-cap cost and unavailable
            // entropy. Never invoke the PoW job or its cost validation here.
            if (!ticketCurrent(ticket_.request, time)) return fail();
            tail = 18;
        }
        else
        {
            if (!job_.begin(binding_, time.now_ms, utc(time), entropy, immediate_entropy_context)) return fail();
            tail = job_.state() == Job::State::Complete ? 0 : 34;
        }
        if (tail > limit - input.size() || input.capacity() < input.size() + tail ||
            !SoftwareSha256::init(hash_) || !SoftwareSha256::update(hash_, input.data(), 32)) return fail();
        signed_size_ = input.size();
        hash_offset_ = 96;
        envelope_.swap(input);
        result_ = Result::Pending;
        return result_;
    }

    Result poll(const Current& current, Time time, uint16_t expansion_budget = 4,
                uint16_t candidate_budget = Job::kMaxCandidatesPerPoll,
                size_t canonical_hash_budget = std::numeric_limits<size_t>::max())
    {
        if (borrowing_) return Result::Busy;
        if (!check(current, time)) return Result::Failed;
        if (!canonical_checked_)
        {
            const size_t count = std::min({canonical_hash_budget, hashBytesPerPoll(), signed_size_ - hash_offset_});
            if (!SoftwareSha256::update(hash_, envelope_.data() + hash_offset_, count)) return fail();
            hash_offset_ += count;
            if (hash_offset_ != signed_size_) return Result::Pending;
            if (!SoftwareSha256::finish(hash_, digest_.data()) || digest_ != binding_.message_hash) return fail();
            canonical_checked_ = true;
        }
        if (attached_) return result_;
        size_t size = 0;
        if (ticket_mode_)
        {
            if (!SoftwareSha256::init(hash_) ||
                !SoftwareSha256::update(hash_, ticket_.ticket.bytes.data(), 16) ||
                !SoftwareSha256::update(hash_, binding_.message_hash.data(), 32) ||
                !SoftwareSha256::finish(hash_, digest_.data())) return fail();
            std::copy_n(digest_.begin(), 16, stamp_.begin());
            size = 16;
        }
        else
        {
            const auto state = job_.poll(current.binding, time.now_ms, utc(time), expansion_budget, candidate_budget);
            if (state == Job::State::Expanding || state == Job::State::Searching) return Result::Pending;
            if (state != Job::State::Complete || !job_.copyStamp(stamp_.data(), size) || (size && size != 32)) return fail();
        }
        if (envelope_.size() != signed_size_ || envelope_[96] != 0x94 ||
            (size && (size + 2 > envelopeLimit() - signed_size_ ||
                      envelope_.capacity() < signed_size_ + size + 2))) return fail();
        if (size)
        {
            envelope_.resize(signed_size_ + size + 2);
            envelope_[96] = 0x95;
            envelope_[signed_size_] = 0xc4;
            envelope_[signed_size_ + 1] = static_cast<uint8_t>(size);
            std::memcpy(envelope_.data() + signed_size_ + 2, stamp_.data(), size);
        }
        attached_ = true;
        result_ = Result::Ready;
        return result_;
    }

    // This const borrow ends before any later owner operation. Transport
    // admission still must use tryHandoff and its fresh binding/time checks.
    const Buffer* readyEnvelope(const Current& current, Time time)
    {
        if (borrowing_ || !check(current, time) || result_ != Result::Ready) return nullptr;
        return &envelope_;
    }

    // Callback must be synchronous, non-yielding and retain no borrowed views.
    // Retained preserves all bytes, pointer and capacity. Transferred includes
    // actual queue movement, synchronous send/copy, or an already-owned duplicate.
    // The real callback must also check its own current transport generation.
    Handoff tryHandoff(const Current& current, Time time, Attempt attempt, void* immediate_context)
    {
        if (borrowing_ || !attempt || !readyEnvelope(current, time)) return Handoff::Failed;
        const auto* data = envelope_.data();
        const size_t size = envelope_.size(), capacity = envelope_.capacity();
        borrowing_ = true;
        BorrowGuard guard{*this};
        const auto disposition = attempt(immediate_context, envelope_, binding_.message_hash.data());
        borrowing_ = false;
        guard.returned = true;
        // Cancellation cannot roll back a queue/copy that actually accepted.
        if (disposition == Handoff::Transferred)
        {
            clear();
            return Handoff::Transferred;
        }
        if (cancel_deferred_ || disposition != Handoff::Retained ||
            data != envelope_.data() || size != envelope_.size() || capacity != envelope_.capacity())
        {
            clear();
            return Handoff::Failed;
        }
        return Handoff::Retained;
    }

    void cancel() { reset(); }
    void reset()
    {
        if (borrowing_) cancel_deferred_ = true;
        else clear();
    }
    bool active() const { return result_ == Result::Pending || result_ == Result::Ready; }
    Result result() const { return result_; }
    const uint8_t* messageHash() const { return binding_.message_hash.data(); }
    size_t retainedBytes() const { return envelope_.size(); }
    size_t retainedCapacity() const { return envelope_.capacity(); }
    size_t canonicalHashedBytes() const { return active() ? 32 + hash_offset_ - 96 : 0; }
    uint16_t expanded() const { return job_.expanded(); }
    uint64_t candidates() const { return job_.candidates(); }
    size_t envelopeLimit() const
    {
        return profile_ == Profile::Esp ? kMaxEnvelopeBytes : profile_ == Profile::Linux ? kLinuxMaxEnvelopeBytes
                                                                                         : 0;
    }
    size_t hashBytesPerPoll() const
    {
        return profile_ == Profile::Esp ? kMaxHashBytesPerPoll : profile_ == Profile::Linux ? kLinuxMaxHashBytesPerPoll
                                                                                            : 0;
    }

  private:
    struct BorrowGuard
    {
        DeliveryPostageOwner& owner;
        bool returned = false;
        ~BorrowGuard()
        {
            owner.borrowing_ = false;
            if (!returned) owner.clear();
        }
    };
    static bool nonzero(const std::array<uint8_t, 16>& value)
    {
        uint8_t combined = 0;
        for (auto byte : value) combined |= byte;
        return combined != 0;
    }
    static bool expired(const Binding& binding, Time time)
    {
        return int32_t(time.now_ms - binding.deadline_ms) >= 0;
    }
    static uint32_t utc(Time time)
    {
        return time.utc_trusted && std::isfinite(time.utc_s) && time.utc_s > 0 &&
                       time.utc_s <= std::numeric_limits<uint32_t>::max()
                   ? static_cast<uint32_t>(time.utc_s)
                   : 0;
    }
    bool ticketCurrent(LxmfTicketRequestBinding request, Time time) const
    {
        return request.valid() && request.generation == ticket_.request.generation && request.token == ticket_.request.token &&
               ticket_.ticket.key.local_source == binding_.source &&
               ticket_.ticket.key.remote_destination == binding_.destination &&
               time.utc_trusted && ticket_.ticket.live(time.utc_s);
    }
    bool check(const Current& current, Time time)
    {
        if (!active()) return false;
        if (!(current.binding == binding_) || expired(binding_, time) ||
            (ticket_mode_ && !ticketCurrent(current.ticket_request, time)))
        {
            fail();
            return false;
        }
        if (!ticket_mode_)
        {
            const auto state = job_.poll(current.binding, time.now_ms, utc(time), 0, 0);
            if (state != Job::State::Expanding && state != Job::State::Searching && state != Job::State::Complete)
            {
                fail();
                return false;
            }
        }
        return true;
    }
    Result fail()
    {
        clear();
        return Result::Failed;
    }
    void clear()
    {
        // Job::reset alone retains context words. Existing SHA destructors
        // securely clean them; placement reconstruction does not allocate.
        job_.~Job();
        ::new (static_cast<void*>(&job_)) Job;
        hash_.hash.clear();
        hash_.bytes = SoftwareSha256::kInactive;
        if (!envelope_.empty()) ::clean(envelope_.data(), envelope_.size());
        Buffer().swap(envelope_);
        ::clean(ticket_.ticket.bytes.data(), ticket_.ticket.bytes.size());
        ::clean(stamp_.data(), stamp_.size());
        ::clean(digest_.data(), digest_.size());
        binding_ = {};
        ticket_ = {};
        signed_size_ = hash_offset_ = 0;
        ticket_mode_ = canonical_checked_ = attached_ = cancel_deferred_ = false;
        result_ = Result::Failed;
    }
    Job job_;
    SoftwareSha256::Context hash_;
    Binding binding_;
    TicketSnapshot ticket_;
    Buffer envelope_;
    std::array<uint8_t, 32> stamp_{}, digest_{};
    size_t signed_size_ = 0, hash_offset_ = 0;
    Result result_ = Result::Failed;
    bool ticket_mode_ = false, canonical_checked_ = false, attached_ = false;
    bool borrowing_ = false, cancel_deferred_ = false;
    const Profile profile_;
};
} // namespace chat::lxmf::postage
