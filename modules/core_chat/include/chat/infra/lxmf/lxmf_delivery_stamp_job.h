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
#include "chat/domain/reticulum_delivery_postage.h"
#include "chat/infra/lxmf/lxmf_stamp_target.h"
#include "chat/infra/lxmf/lxmf_stamp_work.h"
#include <array>
#include <cstring>

namespace chat::lxmf::postage
{
// One owner schedules this job. Binding bytes and policy are copied at begin;
// transport encryption and any ratchet selection happen after completion.
template <class Sha256>
class DeliveryStampJob
{
  public:
    struct Binding
    {
        std::array<uint8_t, 32> message_hash{};
        std::array<uint8_t, 16> destination{}, source{};
        uint64_t generation = 0;
        uint32_t message = 0, deadline_ms = 0;
        ReticulumDeliveryStampCost cost{};
        bool operator==(const Binding& other) const
        {
            return message_hash == other.message_hash && destination == other.destination && source == other.source &&
                   generation == other.generation && message == other.message && deadline_ms == other.deadline_ms && cost == other.cost;
        }
    };
    enum class State : uint8_t
    {
        Idle,
        Expanding,
        Searching,
        Complete,
        Cancelled,
        Expired,
        Failed
    };
    using Entropy = bool (*)(void*, uint8_t*, size_t);
    static constexpr uint16_t kMaxCandidatesPerPoll = 256;
    bool begin(const Binding& binding, uint32_t now_ms, uint32_t utc_s, Entropy entropy, void* context)
    {
        reset();
        binding_ = binding;
        if (!binding.message || !binding.generation || !binding.cost.valid()) return fail();
        if (int32_t(now_ms - binding.deadline_ms) >= 0)
        {
            state_ = State::Expired;
            return false;
        }
        // Expired/unknown observations do not invent a cost. Explicit zero
        // remains an advertised cost and therefore produces a real stamp.
        if (binding.cost.state == ReticulumDeliveryStampCostState::AdvertisedCostQ8 &&
            (!utc_s || !binding.cost.seen_s || utc_s < binding.cost.seen_s)) return fail();
        if (!binding.cost.fresh(utc_s) || binding.cost.state != ReticulumDeliveryStampCostState::AdvertisedCostQ8)
        {
            state_ = State::Complete;
            return true;
        }
        if (!entropy || !entropy(context, nonce_.data(), nonce_.size()) ||
            !targetFromQ8(binding.cost.q8, target_.data()) || !work_.begin(binding.message_hash.data(), 3000)) return fail();
        stamp_size_ = 32;
        state_ = State::Expanding;
        return true;
    }
    State poll(const Binding& current, uint32_t now_ms, uint32_t utc_s,
               uint16_t expansion_budget = 4, uint16_t candidate_budget = kMaxCandidatesPerPoll)
    {
        if (state_ != State::Expanding && state_ != State::Searching && state_ != State::Complete) return state_;
        if (!(current == binding_))
        {
            cancel();
            return state_;
        }
        if (int32_t(now_ms - binding_.deadline_ms) >= 0 ||
            (stamp_size_ && !binding_.cost.fresh(utc_s)))
        {
            state_ = State::Expired;
            return state_;
        }
        if (state_ == State::Expanding)
        {
            const auto state = work_.poll(expansion_budget);
            if (state == StampWorkblock<Sha256>::State::Failed)
            {
                fail();
                return state_;
            }
            if (state != StampWorkblock<Sha256>::State::Ready) return state_;
            state_ = State::Searching;
        }
        if (candidate_budget > kMaxCandidatesPerPoll) candidate_budget = kMaxCandidatesPerPoll;
        while (state_ == State::Searching && candidate_budget--)
        {
            if (!work_.hashNonce(nonce_.data(), digest_.data()))
            {
                fail();
                break;
            }
            ++candidates_;
            if (meetsTarget(digest_.data(), target_.data()))
            {
                state_ = State::Complete;
                break;
            }
            bool advanced = false;
            for (size_t i = nonce_.size(); i > 0; --i)
                if (++nonce_[i - 1])
                {
                    advanced = true;
                    break;
                }
            if (!advanced) fail();
        }
        return state_;
    }
    bool copyStamp(uint8_t output[32], size_t& size) const
    {
        if (state_ != State::Complete || (stamp_size_ && !output)) return false;
        size = stamp_size_;
        if (size) std::memcpy(output, nonce_.data(), size);
        return true;
    }
    void cancel()
    {
        work_.reset();
        nonce_.fill(0);
        state_ = State::Cancelled;
    }
    void reset()
    {
        work_.reset();
        binding_ = {};
        nonce_.fill(0);
        target_.fill(0);
        digest_.fill(0);
        candidates_ = 0;
        stamp_size_ = 0;
        state_ = State::Idle;
    }
    State state() const { return state_; }
    uint16_t expanded() const { return work_.expanded(); }
    uint64_t candidates() const { return candidates_; }
    const Binding& binding() const { return binding_; }

  private:
    bool fail()
    {
        state_ = State::Failed;
        return false;
    }
    StampWorkblock<Sha256> work_;
    Binding binding_{};
    std::array<uint8_t, 32> nonce_{}, target_{}, digest_{};
    uint64_t candidates_ = 0;
    uint8_t stamp_size_ = 0;
    State state_ = State::Idle;
};
} // namespace chat::lxmf::postage
