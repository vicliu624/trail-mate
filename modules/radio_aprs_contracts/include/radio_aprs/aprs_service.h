#pragma once

#include "radio_aprs/aprs_settings.h"
#include "radio_aprs/radio_adapter.h"

namespace aprs
{

using LocalMessageId = std::uint64_t;

enum class MessageState : std::uint8_t
{
    Unknown,
    Incoming,
    Queued,
    Sending,
    SubmittedToRadio,
    WaitingAprsAck,
    AprsAcked,
    Rejected,
    Failed,
    Paused,
    Canceled,
    OutcomeUnknown,
};

struct MessageView
{
    LocalMessageId local_id = 0;
    communication::ConversationKey conversation;
    communication::Address sender;
    communication::Provenance source;
    communication::Text<67> text;
    communication::Text<5> aprs_message_id;
    MessageState state = MessageState::Unknown;
    bool outgoing = false;
    bool unread = false;
};

struct MessageRequest
{
    radio_link::RequestId request = 0;
    StationId recipient;
    communication::Text<67> text;
    Route route = Route::Radio;
    bool request_ack = true;
    // Optional for headless callers. Interactive drafts bind the actual
    // local sender at admission so a delayed job cannot silently change SSID.
    StationId expected_sender{};
};

struct PageRequest
{
    std::uint32_t offset = 0;
    std::uint16_t limit = 16;
};
struct ConversationView
{
    communication::ConversationKey key;
    communication::Text<32> title;
    MessageView latest;
    std::uint16_t unread = 0;
};

struct PageResult
{
    std::size_t written = 0;
    std::uint32_t total = 0;
    std::uint64_t revision = 0;
    bool has_more = false;
};

enum class BeaconState : std::uint8_t
{
    Disabled,
    TxDisabled,
    RadioUnavailable,
    Manual,
    WaitingPosition,
    WaitingMotion,
    Scheduled,
    Pending,
    InFlight,
    Suspended,
};

// Monotonic, process-local beacon evidence. Radio acceptance alone does not
// establish transmission over the air. No location enters the status model.
struct BeaconStatus
{
    BeaconState state = BeaconState::Disabled;
    bool has_last_tx = false;
    radio_link::TxEvidence last_tx = radio_link::TxEvidence::OutcomeUnknown;
    std::uint32_t remaining_ms = 0; // Scheduled or Pending only. Zero means due.
    std::uint32_t last_tx_age_ms = 0;
    std::uint32_t accepted_count = 0;
};

struct Snapshot
{
    bool enabled = false;
    bool radio_ready = false;
    bool tx_permitted = false;
    bool internet_supported = false;
    bool gateway_supported = false;
    std::uint16_t unread_messages = 0;
    std::uint64_t settings_revision = 0;
    std::uint32_t received_packets = 0;
    std::uint32_t possibly_truncated_packets = 0;
    radio_link::Error error = radio_link::Error::None;
    BeaconStatus beacon{};
};

struct MessageStateChanged
{
    radio_link::RequestId request = 0;
    LocalMessageId local_id = 0;
    MessageState state = MessageState::Unknown;
    radio_link::Error error = radio_link::Error::None;
};

struct SettingsCommitted
{
    radio_link::RequestId request = 0;
    std::uint64_t revision = 0;
    radio_link::Error error = radio_link::Error::None;
};

struct ReadModelChanged
{
    std::uint64_t revision = 0;
};
struct ContactCommitted
{
    radio_link::RequestId request = 0;
    communication::Address address;
    radio_link::Error error = radio_link::Error::None;
};

struct ReportReceived
{
    StationId station;
    communication::Provenance source;
    communication::Text<9> destination;
    // Mic-E, position, weather, object, item, status, other.
    std::uint8_t category = 6;
};
struct Event
{
    std::variant<MessageStateChanged, SettingsCommitted, ReadModelChanged, ContactCommitted, ReportReceived> value;
};
inline const char* reportCategoryName(std::uint8_t category)
{
    constexpr const char* names[] = {"Mic-E report", "Position report", "Weather report", "Object report", "Item report", "Status report", "Other report"};
    return category < 7 ? names[category] : "Unknown report";
}

class IAprsReadModel
{
  public:
    virtual ~IAprsReadModel() = default;
    virtual void snapshot(Snapshot& caller_owned) const = 0;
    // Page outputs are copied and owned by the caller, not views into a store.
    virtual radio_link::Error messages(const communication::ConversationKey& conversation, PageRequest page, MessageView* out, std::size_t capacity, PageResult& result) const = 0;
    virtual radio_link::Error conversations(PageRequest page, ConversationView* out, std::size_t capacity, PageResult& result) const = 0;
    virtual radio_link::Error contacts(PageRequest page, communication::ContactView* out, std::size_t capacity, PageResult& result) const = 0;
    // A successful miss has an empty address. Read failures must not grant
    // permission to contact a potentially ignored station.
    virtual radio_link::Error findContact(const communication::AprsStationId& station, communication::ContactView& out) const
    {
        using radio_link::Error;
        out = {};
        if (!station.callsign.size || station.callsign.size > station.callsign.bytes.size() ||
            station.ssid > 15) return Error::InvalidInput;
        PageResult snapshot;
        auto result = contacts({0, 0}, nullptr, 0, snapshot);
        if (result != Error::None) return result;
        for (std::uint32_t i = 0; i < snapshot.total; ++i)
        {
            communication::ContactView row;
            PageResult page;
            result = contacts({i, 1}, &row, 1, page);
            if (result != Error::None) return result;
            if (page.written != 1 || page.revision != snapshot.revision || page.total != snapshot.total)
                return Error::RevisionConflict;
            const auto* id = std::get_if<communication::AprsStationId>(&row.address.value);
            if (row.address.protocol != communication::Protocol::Aprs || !id ||
                id->ssid != station.ssid || id->callsign.size != station.callsign.size) continue;
            std::size_t j = 0;
            while (j < station.callsign.size && id->callsign.bytes[j] == station.callsign.bytes[j]) ++j;
            if (j != station.callsign.size) continue;
            out = row;
            break;
        }
        return Error::None;
    }
    virtual radio_link::Error stations(PageRequest page, communication::PositionView* out, std::size_t capacity, PageResult& result) const = 0;
    // Never converts remote station observations into a local GNSS fix.
    virtual radio_link::Error settings(Settings& caller_owned, std::uint64_t& revision) const = 0;
};

class IAprsService : public IAprsReadModel
{
  public:
    ~IAprsService() override = default;
    // No selected MeshProtocol parameter: APRS is a parallel application service.
    virtual radio_link::SubmitResult requestMessage(const MessageRequest& request) = 0;
    virtual radio_link::SubmitResult requestContactUpdate(radio_link::RequestId request, const communication::ContactView& contact) = 0;
    // Interactive readers supply the largest local ID actually shown. The
    // default retains the explicit mark-all operation for background clients.
    virtual radio_link::SubmitResult requestMarkRead(radio_link::RequestId, const communication::ConversationKey&, LocalMessageId through = UINT64_MAX) = 0;
    // Single-consumer command completions. A successful queue admission is
    // not a storage result. Subsequent RF receipts use pollEvent / the model.
    virtual bool takeMessageResult(radio_link::RequestId, MessageStateChanged&) { return false; }
    virtual bool takeReadResult(radio_link::RequestId, radio_link::Error&) { return false; }
    virtual radio_link::SubmitResult cancelMessage(radio_link::RequestId request, LocalMessageId local_id) = 0;
    virtual radio_link::SubmitResult requestBeacon(radio_link::RequestId request) = 0;
    virtual radio_link::Error validateSettings(const Settings& candidate, SettingsIssue& issue) const = 0;
    // Copies candidate on admission. SettingsCommitted reports durable outcome.
    virtual radio_link::SubmitResult requestSettingsReplace(radio_link::RequestId request, std::uint64_t expected_revision, const Settings& candidate) = 0;
    virtual bool pollEvent(Event& caller_owned) = 0;
};

template <class Value>
class ISettingsStore
{
  public:
    virtual ~ISettingsStore() = default;
    // Publish output/revision only on None. No partial live-config replacement.
    virtual radio_link::Error load(Value& caller_owned, std::uint64_t& revision) const = 0;
    // None proves an atomic durable commit, not just in-memory acceptance.
    virtual radio_link::Error compareExchange(std::uint64_t expected_revision, const Value& candidate, std::uint64_t& committed_revision) = 0;
};

using IAprsSettingsStore = ISettingsStore<Settings>;
using IRadioSettingsStore = ISettingsStore<radio_link::RadioLinkSettings>;

} // namespace aprs
