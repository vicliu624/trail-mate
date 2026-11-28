#pragma once
#include "chat/infra/lxmf/lxmf_delivery_postage_owner.h"
#include "chat/infra/lxmf/lxmf_ticket_coordinator.h"
#include "chat/linux_postage_sha256.h"
#include "chat/linux_reticulum_links.h"
#include <algorithm>
#include <climits>
#include <type_traits>
#if defined(TRAIL_MATE_HAS_OPENSSL)
#include <openssl/rand.h>
#endif

namespace trailmate::linux_app
{
// One worker-owned signed buffer: it waits for recall here, then moves into the
// bounded owner. The command, signature, first four fields and hash never change.
class LinuxDeliveryPostage
{
  public:
    using Owner = chat::lxmf::postage::DeliveryPostageOwner;
    using Tickets = chat::lxmf::DeliveryTicketCoordinator;
    using Buffer = chat::lxmf::runtime::ResourcePayloadBuffer;
    using QueueResult = LinuxReticulumLinks::QueueResult;
    enum class Result
    {
        Busy,
        Pending,
        Ready,
        Failed
    };
    explicit LinuxDeliveryPostage(Tickets& tickets) : tickets_(tickets) {}
    ~LinuxDeliveryPostage() { reset(); }
    bool active() const { return message_ != 0; }
    chat::MessageId messageId() const { return message_; }
    Result prepare(const LinuxReticulumLinks& links, const uint8_t destination[16], const std::string& text,
                   double timestamp, chat::MessageId message, uint64_t generation,
                   const chat::ReticulumDeliveryStampCost& cost, uint32_t deadline, uint32_t now, uint32_t utc)
    {
        (void)utc;
        if (active()) return message_ == message ? Result::Pending : Result::Busy;
        reset();
        if (!message || !generation || int32_t(now - deadline) >= 0) return Result::Failed;
#if defined(__cpp_exceptions) || defined(__EXCEPTIONS)
        try
#endif
        {
            if (!links.buildTextEnvelope(destination, text, timestamp, waiting_, binding_.message_hash.data()) || waiting_.size() < 97)
                return failed();
        }
#if defined(__cpp_exceptions) || defined(__EXCEPTIONS)
        catch (...)
        {
            return failed();
        }
#endif
        std::copy_n(destination, 16, binding_.destination.begin());
        std::copy_n(waiting_.data() + 16, 16, binding_.source.begin());
        binding_.message = message;
        binding_.generation = generation;
        binding_.cost = cost;
        binding_.deadline_ms = deadline;
        const chat::LxmfTicketKey key{binding_.source, binding_.destination};
        if (tickets_.beginRecall(key) != Tickets::Begin::Started) return failed();
        message_ = message;
        return Result::Pending;
    }
    Result poll(const uint8_t destination[16], const uint8_t source[16], uint64_t generation,
                const chat::ReticulumDeliveryStampCost& cost, uint32_t now, uint32_t utc)
    {
        if (!active()) return Result::Failed;
        const auto current = makeCurrent(destination, source, generation, cost);
        if (!(current.binding == binding_) || int32_t(now - binding_.deadline_ms) >= 0) return failed();
        if (!owner_.active())
        {
            if (tickets_.state() == Tickets::State::Admitting || tickets_.state() == Tickets::State::Waiting) return Result::Pending;
            Owner::TicketSnapshot selected;
            const Owner::TicketSnapshot* snapshot = nullptr;
            if (tickets_.state() == Tickets::State::Ticket)
            {
                Tickets::Selection selection;
                if (!tickets_.copyTicket(selection, utc, utc != 0)) return failed();
                selected = {selection.ticket, selection.request};
                snapshot = &selected;
            }
            else if (tickets_.state() != Tickets::State::NoTicket) return failed();
            const size_t tail = snapshot ? 18 : cost.state == chat::ReticulumDeliveryStampCostState::AdvertisedCostQ8 && cost.fresh(utc) ? 34
                                                                                                                                         : 0;
            const size_t limit = owner_.envelopeLimit();
            if (waiting_.size() > limit || tail > limit - waiting_.size()) return failed();
#if defined(__cpp_exceptions) || defined(__EXCEPTIONS)
            try
#endif
            {
                waiting_.reserve(waiting_.size() + tail);
            }
#if defined(__cpp_exceptions) || defined(__EXCEPTIONS)
            catch (...)
            {
                return failed();
            }
#endif
            if (owner_.adopt(std::move(waiting_), binding_, time(now, utc), entropy, nullptr, snapshot) != Owner::Result::Pending)
                return failed();
        }
        const auto result = owner_.poll(current, time(now, utc));
        if (result == Owner::Result::Ready) return Result::Ready;
        if (result == Owner::Result::Pending) return Result::Pending;
        if (result == Owner::Result::Busy) return Result::Busy;
        return failed();
    }
    // The callback consumes no borrowed object after return. Preparing/Busy
    // retain the identical buffer; Queued/Pending report actual carrier ownership.
    template <typename Attempt>
    QueueResult tryHandoff(const uint8_t destination[16], const uint8_t source[16], uint64_t generation,
                           const chat::ReticulumDeliveryStampCost& cost, uint32_t now, uint32_t utc, Attempt&& attempt)
    {
        using Callable = typename std::remove_reference<Attempt>::type;
        struct Context
        {
            Callable* call;
            QueueResult result = QueueResult::Invalid;
        } context{&attempt};
        const auto disposition = owner_.tryHandoff(
            makeCurrent(destination, source, generation, cost), time(now, utc),
            [](void* pointer, Buffer& buffer, const uint8_t hash[32])
            {
                auto& context = *static_cast<Context*>(pointer);
                context.result = (*context.call)(buffer, hash);
                if (context.result == QueueResult::Queued || context.result == QueueResult::Pending)
                    return Owner::Handoff::Transferred;
                if (context.result == QueueResult::Preparing || context.result == QueueResult::Busy)
                    return Owner::Handoff::Retained;
                return Owner::Handoff::Failed;
            },
            &context);
        if (disposition == Owner::Handoff::Retained) return context.result;
        const bool transferred = disposition == Owner::Handoff::Transferred;
        reset();
        return transferred ? context.result : QueueResult::Invalid;
    }
    void reset()
    {
        owner_.reset();
        Buffer().swap(waiting_);
        binding_ = {};
        message_ = 0;
        tickets_.cancel();
    }

  private:
    Result failed()
    {
        reset();
        return Result::Failed;
    }
    Owner::Current makeCurrent(const uint8_t destination[16], const uint8_t source[16], uint64_t generation,
                               const chat::ReticulumDeliveryStampCost& cost) const
    {
        Owner::Current current{binding_, tickets_.request()};
        std::copy_n(destination, 16, current.binding.destination.begin());
        std::copy_n(source, 16, current.binding.source.begin());
        current.binding.generation = generation;
        current.binding.cost = cost;
        return current;
    }
    static Owner::Time time(uint32_t now, uint32_t utc) { return {now, double(utc), utc != 0}; }
    static bool entropy(void*, uint8_t* output, size_t size)
    {
#if defined(TRAIL_MATE_HAS_OPENSSL)
        return size <= INT_MAX && RAND_bytes(output, int(size)) == 1;
#else
        (void)output;
        (void)size;
        return false;
#endif
    }
    Owner owner_{Owner::Profile::Linux};
    Tickets& tickets_;
    Buffer waiting_;
    Owner::Binding binding_;
    chat::MessageId message_ = 0;
};
} // namespace trailmate::linux_app
