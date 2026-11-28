#include "platform/esp/arduino_common/chat/infra/store/esp_nvs_lxmf_tickets.h"
#include "chat/time_utils.h"
#include "freertos/FreeRTOS.h"
#include <cmath>
#include <cstring>
#include <limits>
#include <new>
#include <nvs.h>

namespace chat::infra
{
namespace
{
constexpr char kNamespace[] = "lxmf_tickets";
using Admission = LxmfTicketAdmission;
using Status = LxmfTicketResultStatus;
using Operation = LxmfTicketOperation;
bool validUtc(double now)
{
    return std::isfinite(now) && now >= kMinValidEpochSeconds && now <= UINT32_MAX;
}
uint32_t crc32(const uint8_t* data, size_t count)
{
    uint32_t crc = UINT32_MAX;
    for (size_t i = 0; i < count; ++i)
    {
        crc ^= data[i];
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (0xedb88320U & (0U - (crc & 1U)));
    }
    return ~crc;
}
void slotKey(unsigned slot, char (&key)[4])
{
    key[0] = 't';
    key[1] = static_cast<char>('0' + slot / 10);
    key[2] = static_cast<char>('0' + slot % 10);
    key[3] = 0;
}
struct Critical
{
    portMUX_TYPE& mux;
    explicit Critical(portMUX_TYPE& value) : mux(value) { portENTER_CRITICAL(&mux); }
    ~Critical() { portEXIT_CRITICAL(&mux); }
};
} // namespace

struct EspNvsLxmfTickets::Impl
{
    enum class Phase : uint8_t
    {
        Idle,
        InitClose,
        Open,
        Scan,
        Write,
        Commit,
        Close,
        Publish
    };
    struct Request
    {
        LxmfDeliveryTicket ticket;
        LxmfTicketRequestBinding binding;
        Operation operation = Operation::Recall;
        bool cancelled = false;
    };
    Options options;
    mutable portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
    Request requests[kRequestDepth]{};
    LxmfTicketResult results[kResultDepth]{};
    Request active;
    LxmfTicketResult result;
    LxmfDeliveryTicket decoded;
    uint8_t record[kRecordBytes]{};
    uint64_t generation = 0;
    nvs_handle_t handle = 0;
    unsigned request_head = 0, request_count = 0, result_head = 0, result_count = 0;
    unsigned scan = 0;
    int matching_slot = -1, reusable_slot = -1;
    State state = State::Initializing;
    Phase phase = Phase::Idle;
    bool stopping = false;
    bool entered = false;
    bool exhausted = false;

    Impl(uint64_t value, Options config) : options(config), generation(value)
    {
        exhausted = value == UINT64_MAX;
        if (!value || exhausted || !options.utc_seconds) state = State::Failed;
    }
    double now() const noexcept { return options.utc_seconds ? options.utc_seconds(options.clock_context) : 0; }
    void wake() const noexcept
    {
        if (options.notify) options.notify(options.notify_context);
    }
    void sanitize(LxmfTicketResult& output, double utc) const
    {
        if (stopping || exhausted || output.binding.generation != generation)
        {
            output.status = Status::Stale;
            output.ticket = {};
        }
        else if (output.status != Status::Stale && output.status != Status::StorageError)
        {
            if (!validUtc(utc))
            {
                output.status = Status::ClockUnavailable;
                output.ticket = {};
            }
            else if (output.status == Status::Found && !output.ticket.live(utc))
            {
                output.status = Status::Expired;
                output.ticket = {};
            }
        }
    }
    Admission admit(const LxmfDeliveryTicket* ticket, const LxmfTicketKey& key, LxmfTicketRequestBinding binding)
    {
        if (!key.valid() || !binding.valid()) return Admission::Invalid;
        const double utc = now();
        {
            Critical lock(mux);
            if (stopping || state == State::Stopped) return Admission::Stopped;
            if (state != State::Ready) return Admission::Unavailable;
            if (binding.generation != generation) return Admission::Stale;
            if (!validUtc(utc)) return Admission::Unavailable;
            if (ticket && !ticket->live(utc)) return Admission::Invalid;
            if (request_count == kRequestDepth) return Admission::Full;
            auto& request = requests[(request_head + request_count) % kRequestDepth];
            request = {};
            if (ticket) request.ticket = *ticket;
            else request.ticket.key = key;
            request.binding = binding;
            request.operation = ticket ? Operation::Remember : Operation::Recall;
            ++request_count;
        }
        wake();
        return Admission::Queued;
    }
    void complete(Status status, int error = 0)
    {
        Critical lock(mux);
        result.status = status;
        result.storage_error = error;
        if (status != Status::Found) result.ticket = {};
        phase = handle ? Phase::Close : Phase::Publish;
    }
    void next(Phase value)
    {
        Critical lock(mux);
        phase = value;
    }
    bool decode()
    {
        static_assert(sizeof(double) == 8 && std::numeric_limits<double>::is_iec559);
        if (std::memcmp(record, "LXT1", 4)) return false;
        uint32_t stored = 0;
        for (unsigned i = 60; i < 64; ++i) stored = (stored << 8) | record[i];
        if (stored != crc32(record, 60)) return false;
        std::memcpy(decoded.key.local_source.data(), record + 4, 16);
        std::memcpy(decoded.key.remote_destination.data(), record + 20, 16);
        std::memcpy(decoded.bytes.data(), record + 36, 16);
        uint64_t bits = 0;
        for (unsigned i = 52; i < 60; ++i) bits = (bits << 8) | record[i];
        std::memcpy(&decoded.expires_s, &bits, 8);
        return decoded.key.valid() && std::isfinite(decoded.expires_s) && decoded.expires_s > 0;
    }
    void encode()
    {
        std::memcpy(record, "LXT1", 4);
        std::memcpy(record + 4, active.ticket.key.local_source.data(), 16);
        std::memcpy(record + 20, active.ticket.key.remote_destination.data(), 16);
        std::memcpy(record + 36, active.ticket.bytes.data(), 16);
        uint64_t bits = 0;
        std::memcpy(&bits, &active.ticket.expires_s, 8);
        for (unsigned i = 0; i < 8; ++i) record[52 + i] = uint8_t(bits >> (8 * (7 - i)));
        const auto crc = crc32(record, 60);
        for (unsigned i = 0; i < 4; ++i) record[60 + i] = uint8_t(crc >> (8 * (3 - i)));
    }
    bool pending() const
    {
        Critical lock(mux);
        if (stopping || state == State::Stopped) return false;
        if (state == State::Failed) return phase != Phase::Idle;
        return state == State::Initializing || phase != Phase::Idle ||
               (request_count && result_count < kResultDepth);
    }
    bool step()
    {
        Phase current;
        State current_state;
        {
            Critical lock(mux);
            if (stopping || state == State::Stopped ||
                (state == State::Failed && phase == Phase::Idle)) return false;
            entered = true;
            current = phase;
            current_state = state;
        }
        if (current_state == State::Initializing || current == Phase::InitClose)
        {
            if (current == Phase::InitClose)
            {
                nvs_close(handle);
                handle = 0;
                Critical lock(mux);
                phase = Phase::Idle;
                state = exhausted ? State::Failed : State::Ready;
            }
            else
            {
                const auto code = nvs_open(kNamespace, NVS_READONLY, &handle);
                Critical lock(mux);
                if (code == ESP_OK) phase = Phase::InitClose;
                else
                {
                    handle = 0;
                    state = code == ESP_ERR_NVS_NOT_FOUND && !exhausted ? State::Ready : State::Failed;
                }
            }
            return true;
        }
        if (current == Phase::Idle)
        {
            Critical lock(mux);
            // Reserve a result slot before starting; no other producer exists.
            // Result backpressure cannot trap a completed commit or busy-spin.
            if (!request_count || result_count == kResultDepth) return false;
            active = requests[request_head];
            requests[request_head] = {};
            request_head = (request_head + 1) % kRequestDepth;
            --request_count;
            result = {};
            result.key = active.ticket.key;
            result.binding = active.binding;
            result.operation = active.operation;
            scan = 0;
            matching_slot = reusable_slot = -1;
            phase = Phase::Open;
            return true;
        }
        if (current == Phase::Close)
        {
            nvs_close(handle);
            handle = 0;
            next(Phase::Publish);
            return true;
        }
        const double utc = now();
        if (current == Phase::Publish)
        {
            Critical lock(mux);
            sanitize(result, utc);
            if (result_count == kResultDepth) return false;
            results[(result_head + result_count) % kResultDepth] = result;
            ++result_count;
            active = {};
            result = {};
            decoded = {};
            std::memset(record, 0, sizeof(record));
            phase = Phase::Idle;
            return true;
        }
        {
            Critical lock(mux);
            if (active.cancelled || active.binding.generation != generation)
            {
                result.status = Status::Stale;
                result.storage_error = active.cancelled ? kStopped : 0;
                result.ticket = {};
                phase = handle ? Phase::Close : Phase::Publish;
                return true;
            }
        }
        if (!validUtc(utc))
        {
            complete(Status::ClockUnavailable);
            return true;
        }
        if (active.operation == Operation::Remember && !active.ticket.live(utc))
        {
            complete(Status::Expired);
            return true;
        }
        if (current == Phase::Open)
        {
            const auto code = nvs_open(kNamespace, active.operation == Operation::Remember ? NVS_READWRITE : NVS_READONLY, &handle);
            if (code == ESP_OK) next(Phase::Scan);
            else
            {
                handle = 0;
                complete(code == ESP_ERR_NVS_NOT_FOUND && active.operation == Operation::Recall ? Status::Missing : Status::StorageError,
                         code == ESP_ERR_NVS_NOT_FOUND && active.operation == Operation::Recall ? 0 : code);
            }
            return true;
        }
        if (current == Phase::Scan)
        {
            if (scan == kSlots)
            {
                if (active.operation == Operation::Recall)
                    complete(matching_slot < 0 ? Status::Missing : result.ticket.live(utc) ? Status::Found
                                                                                           : Status::Expired);
                else if (matching_slot < 0 && reusable_slot < 0) complete(Status::StorageError, kCapacity);
                else next(Phase::Write);
                return true;
            }
            char key[4];
            slotKey(scan, key);
            size_t length = sizeof(record);
            const auto code = nvs_get_blob(handle, key, record, &length);
            if (code == ESP_ERR_NVS_NOT_FOUND)
            {
                if (reusable_slot < 0) reusable_slot = int(scan);
            }
            else if (code != ESP_OK) complete(Status::StorageError, code);
            else if (length != sizeof(record) || !decode()) complete(Status::StorageError, kCorrupt);
            else
            {
                if (decoded.key == active.ticket.key)
                {
                    if (matching_slot >= 0) complete(Status::StorageError, kDuplicate);
                    else
                    {
                        matching_slot = int(scan);
                        result.ticket = decoded;
                    }
                }
                if (!decoded.live(utc) && reusable_slot < 0) reusable_slot = int(scan);
            }
            ++scan;
            return true;
        }
        if (current == Phase::Write)
        {
            char key[4];
            slotKey(unsigned(matching_slot >= 0 ? matching_slot : reusable_slot), key);
            encode();
            const auto code = nvs_set_blob(handle, key, record, sizeof(record));
            if (code == ESP_OK) next(Phase::Commit);
            else complete(Status::StorageError, code);
            return true;
        }
        if (current == Phase::Commit)
        {
            const auto code = nvs_commit(handle);
            if (code == ESP_OK)
            {
                // Generation may change inside the real commit call. Preserve
                // the actual write fact; publication hides stale ticket bytes.
                result.write_committed = true;
                complete(Status::Committed);
            }
            else complete(Status::StorageError, code);
            return true;
        }
        return false;
    }
};

EspNvsLxmfTickets::EspNvsLxmfTickets(uint64_t generation, Options options)
{
    static_assert(sizeof(Impl) <= kArenaBytes, "Complete ticket provider state exceeds its fixed arena");
    static_assert(alignof(Impl) <= alignof(EspNvsLxmfTickets));
    new (arena_) Impl(generation, options);
}
EspNvsLxmfTickets::~EspNvsLxmfTickets()
{
    impl().~Impl();
    volatile unsigned char* bytes = arena_;
    for (size_t i = 0; i < sizeof(arena_); ++i) bytes[i] = 0;
}
EspNvsLxmfTickets::Impl& EspNvsLxmfTickets::impl() { return *std::launder(reinterpret_cast<Impl*>(arena_)); }
const EspNvsLxmfTickets::Impl& EspNvsLxmfTickets::impl() const { return *std::launder(reinterpret_cast<const Impl*>(arena_)); }
LxmfTicketAdmission EspNvsLxmfTickets::remember(const LxmfDeliveryTicket& ticket, LxmfTicketRequestBinding binding)
{
    return impl().admit(&ticket, ticket.key, binding);
}
LxmfTicketAdmission EspNvsLxmfTickets::recall(const LxmfTicketKey& key, LxmfTicketRequestBinding binding)
{
    return impl().admit(nullptr, key, binding);
}
bool EspNvsLxmfTickets::takeResult(LxmfTicketResult& output)
{
    auto& self = impl();
    const double utc = self.now();
    {
        Critical lock(self.mux);
        if (self.result_count)
        {
            output = self.results[self.result_head];
            self.results[self.result_head] = {};
            self.result_head = (self.result_head + 1) % kResultDepth;
            --self.result_count;
        }
        else if ((self.state == State::Stopped || self.state == State::Failed) && self.request_count)
        {
            const auto& request = self.requests[self.request_head];
            output = {};
            output.key = request.ticket.key;
            output.binding = request.binding;
            output.operation = request.operation;
            output.status = Status::Stale;
            output.storage_error = kStopped;
            self.requests[self.request_head] = {};
            self.request_head = (self.request_head + 1) % kRequestDepth;
            --self.request_count;
        }
        else return false;
        self.sanitize(output, utc);
    }
    self.wake();
    return true;
}
bool EspNvsLxmfTickets::advanceGeneration(uint64_t generation)
{
    if (!generation) return false;
    auto& self = impl();
    {
        Critical lock(self.mux);
        if (self.exhausted || generation < self.generation) return false;
        self.generation = generation;
        if (generation == UINT64_MAX)
        {
            self.exhausted = true;
            self.state = State::Failed;
        }
    }
    self.wake();
    return generation != UINT64_MAX;
}
uint64_t EspNvsLxmfTickets::generation() const
{
    const auto& self = impl();
    Critical lock(self.mux);
    return self.generation;
}
EspNvsLxmfTickets::State EspNvsLxmfTickets::state() const
{
    const auto& self = impl();
    Critical lock(self.mux);
    return self.state;
}
bool EspNvsLxmfTickets::accepting() const
{
    const auto& self = impl();
    Critical lock(self.mux);
    return self.state == State::Ready && !self.stopping && !self.exhausted;
}
bool EspNvsLxmfTickets::pending() const { return impl().pending(); }
bool EspNvsLxmfTickets::serviceOne() { return impl().step(); }
void EspNvsLxmfTickets::requestStop()
{
    auto& self = impl();
    Critical lock(self.mux);
    self.stopping = true;
    // If no owner step ever entered there cannot be an open handle or active
    // I/O. This also acknowledges shutdown when task admission never succeeded.
    if (!self.entered) self.state = State::Stopped;
}
void EspNvsLxmfTickets::stop()
{
    auto& self = impl();
    requestStop();
    // Only the storage owner calls this, after the current I/O step returned.
    if (self.handle)
    {
        nvs_close(self.handle);
        self.handle = 0;
    }
    Critical lock(self.mux);
    // Completed results are still lifecycle-bound until consumed. Resume must
    // not revive a ticket selected before Stop, even if the caller's generation
    // stayed equal. Preserve the actual commit fact in each invalidated result.
    for (unsigned i = 0; i < self.result_count; ++i)
    {
        auto& result = self.results[(self.result_head + i) % kResultDepth];
        result.status = Status::Stale;
        result.storage_error = kStopped;
        result.ticket = {};
    }
    if (self.result.binding.valid() && self.phase != Impl::Phase::Idle)
    {
        self.result.status = Status::Stale;
        self.result.storage_error = kStopped;
        self.result.ticket = {};
        // A result slot was reserved before this active request started.
        self.results[(self.result_head + self.result_count) % kResultDepth] = self.result;
        ++self.result_count;
    }
    for (auto& request : self.requests) request.cancelled = true;
    self.active = {};
    self.result = {};
    self.decoded = {};
    std::memset(self.record, 0, sizeof(self.record));
    self.phase = Impl::Phase::Idle;
    self.state = State::Stopped;
}
void EspNvsLxmfTickets::resume()
{
    auto& self = impl();
    {
        Critical lock(self.mux);
        if (self.exhausted || !self.generation || !self.options.utc_seconds) return;
        if (!self.stopping && self.state != State::Stopped && self.state != State::Failed) return;
        self.stopping = false;
        self.state = State::Initializing;
    }
    self.wake();
}
size_t EspNvsLxmfTickets::fixedStateBytes() noexcept { return sizeof(Impl); }
} // namespace chat::infra
