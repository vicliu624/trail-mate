#pragma once
#include "chat/ports/i_lxmf_ticket_provider.h"
#include <algorithm>
#include <cstdint>
#include <limits>

namespace chat::lxmf
{
// One protocol-thread caller owns this selection state; only the provider owns
// its storage thread/rings. This class does not authenticate observations.
class DeliveryTicketCoordinator
{
  public:
    enum class State : uint8_t
    {
        Idle,
        Admitting,
        Waiting,
        NoTicket,
        Ticket,
        Failed
    };
    enum class Begin : uint8_t
    {
        Started,
        Busy,
        Invalid,
        Unavailable
    };
    struct Selection
    {
        LxmfDeliveryTicket ticket;
        LxmfTicketRequestBinding request;
    };
    struct Statistics
    {
        uint64_t remember_admitted = 0, remember_dropped = 0;
        uint64_t writes_committed = 0, storage_errors = 0, stale_results = 0;
        uint64_t ignored_recalls = 0, recall_full = 0;
    };
    static constexpr uint8_t kMaxResultsPerTurn = 4;
    explicit DeliveryTicketCoordinator(ILxmfTicketProvider& provider) : provider_(provider) {}
    DeliveryTicketCoordinator(const DeliveryTicketCoordinator&) = delete;
    DeliveryTicketCoordinator& operator=(const DeliveryTicketCoordinator&) = delete;

    // Provider epochs are explicit and may differ from the message/config epoch.
    // Identity replacement must advance this epoch even if no lookup is active.
    bool bind(const std::array<uint8_t, 16>& local_source, uint64_t provider_epoch)
    {
        const bool nonzero = std::any_of(local_source.begin(), local_source.end(), [](uint8_t byte)
                                         { return byte != 0; });
        if (!nonzero || !provider_epoch || provider_epoch < epoch_ ||
            (provider_epoch == epoch_ && epoch_ && local_source != local_source_)) return false;
        if (bound_ && local_source == local_source_ && provider_epoch == epoch_) return true;
        cancel();
        bound_ = false;
        if (!provider_.advanceGeneration(provider_epoch)) return false;
        local_source_ = local_source;
        epoch_ = provider_epoch;
        bound_ = true;
        return true;
    }

    LxmfTicketAdmission observeAuthenticated(const LxmfDeliveryTicket& ticket)
    {
        // Callers must prove the signature and source before this boundary.
        if (!bound_) return drop(LxmfTicketAdmission::Unavailable);
        if (!ticket.key.valid() || ticket.key.local_source != local_source_) return drop(LxmfTicketAdmission::Invalid);
        const auto binding = issue();
        if (!binding.valid()) return drop(LxmfTicketAdmission::Unavailable);
        const auto admitted = provider_.remember(ticket, binding);
        if (admitted == LxmfTicketAdmission::Queued) ++statistics_.remember_admitted;
        else ++statistics_.remember_dropped;
        return admitted;
    }

    Begin beginRecall(const LxmfTicketKey& key)
    {
        if (state_ != State::Idle) return Begin::Busy;
        if (!bound_) return Begin::Unavailable;
        if (!key.valid() || key.local_source != local_source_) return Begin::Invalid;
        const auto binding = issue();
        if (!binding.valid()) return Begin::Unavailable;
        key_ = key;
        request_ = binding;
        state_ = State::Admitting;
        lookup_status_ = LxmfTicketResultStatus::StorageError;
        storage_error_ = 0;
        return Begin::Started;
    }

    State tick(double utc_s, bool utc_trusted, uint8_t result_budget = kMaxResultsPerTurn)
    {
        result_budget = std::min(result_budget, kMaxResultsPerTurn);
        auto& result = result_scratch_;
        for (uint8_t processed = 0; processed < result_budget && provider_.takeResult(result); ++processed)
        {
            if (result.write_committed) ++statistics_.writes_committed;
            if (result.status == LxmfTicketResultStatus::StorageError) ++statistics_.storage_errors;
            if (result.status == LxmfTicketResultStatus::Stale) ++statistics_.stale_results;
            if (result.operation != LxmfTicketOperation::Recall) continue;
            if (state_ != State::Waiting || !(result.key == key_) ||
                result.binding.generation != request_.generation || result.binding.token != request_.token)
            {
                ++statistics_.ignored_recalls;
                continue;
            }
            lookup_status_ = result.status;
            storage_error_ = result.storage_error;
            if (!clockValid(utc_s, utc_trusted))
            {
                fail(LxmfTicketResultStatus::ClockUnavailable);
                continue;
            }
            if (result.status == LxmfTicketResultStatus::Missing || result.status == LxmfTicketResultStatus::Expired)
                state_ = State::NoTicket;
            else if (result.status == LxmfTicketResultStatus::Found && result.ticket.key == key_)
            {
                if (result.ticket.live(utc_s))
                {
                    ticket_ = result.ticket;
                    state_ = State::Ticket;
                }
                else
                {
                    lookup_status_ = LxmfTicketResultStatus::Expired;
                    state_ = State::NoTicket;
                }
            }
            else fail(result.status == LxmfTicketResultStatus::Found || result.status == LxmfTicketResultStatus::Committed
                          ? LxmfTicketResultStatus::StorageError
                          : result.status);
        }
        if (state_ == State::Admitting || state_ == State::Waiting || state_ == State::Ticket)
        {
            if (!clockValid(utc_s, utc_trusted)) fail(LxmfTicketResultStatus::ClockUnavailable);
            else if (state_ == State::Ticket && !ticket_.live(utc_s)) fail(LxmfTicketResultStatus::Expired);
        }
        if (state_ == State::Admitting)
        {
            const auto admission = provider_.recall(key_, request_);
            if (admission == LxmfTicketAdmission::Queued) state_ = State::Waiting;
            else if (admission == LxmfTicketAdmission::Full) ++statistics_.recall_full;
            else
            {
                admission_error_ = admission;
                fail(admission == LxmfTicketAdmission::Stale ? LxmfTicketResultStatus::Stale : LxmfTicketResultStatus::StorageError);
            }
        }
        return state_;
    }

    // A copied selection is valid only with this current request and live time.
    // Once selected, expiry fails this preparation; it never switches to PoW.
    bool copyTicket(Selection& output, double utc_s, bool utc_trusted)
    {
        output = {};
        if (state_ != State::Ticket) return false;
        if (!clockValid(utc_s, utc_trusted)) return fail(LxmfTicketResultStatus::ClockUnavailable);
        if (!ticket_.live(utc_s)) return fail(LxmfTicketResultStatus::Expired);
        output = {ticket_, request_};
        return true;
    }
    void cancel()
    {
        ticket_ = {};
        key_ = {};
        request_ = {};
        result_scratch_ = {};
        state_ = State::Idle;
        lookup_status_ = LxmfTicketResultStatus::StorageError;
        storage_error_ = 0;
        admission_error_ = LxmfTicketAdmission::Queued;
    }
    State state() const { return state_; }
    LxmfTicketRequestBinding request() const { return request_; }
    const LxmfTicketKey& key() const { return key_; }
    LxmfTicketResultStatus lookupStatus() const { return lookup_status_; }
    LxmfTicketAdmission admissionError() const { return admission_error_; }
    int storageError() const { return storage_error_; }
    const Statistics& statistics() const { return statistics_; }

  private:
    static bool clockValid(double utc_s, bool trusted) { return trusted && std::isfinite(utc_s) && utc_s > 0; }
    LxmfTicketRequestBinding issue()
    {
        if (!next_token_) return {};
        const auto token = next_token_;
        next_token_ = token == std::numeric_limits<uint64_t>::max() ? 0 : token + 1;
        return {epoch_, token};
    }
    LxmfTicketAdmission drop(LxmfTicketAdmission result)
    {
        ++statistics_.remember_dropped;
        return result;
    }
    bool fail(LxmfTicketResultStatus status)
    {
        ticket_ = {};
        lookup_status_ = status;
        state_ = State::Failed;
        return false;
    }
    ILxmfTicketProvider& provider_;
    std::array<uint8_t, 16> local_source_{};
    LxmfTicketKey key_;
    LxmfDeliveryTicket ticket_;
    LxmfTicketResult result_scratch_;
    LxmfTicketRequestBinding request_;
    Statistics statistics_;
    uint64_t epoch_ = 0, next_token_ = 1;
    int storage_error_ = 0;
    State state_ = State::Idle;
    LxmfTicketResultStatus lookup_status_ = LxmfTicketResultStatus::StorageError;
    LxmfTicketAdmission admission_error_ = LxmfTicketAdmission::Queued;
    bool bound_ = false;
};
} // namespace chat::lxmf
