#include "ui_aprs_runtime/chat_adapter.h"
#include "platform/ui/aprs_runtime.h"
#include "ui_aprs_runtime/contact_adapter.h"
#include "ui_aprs_runtime/position_query.h"
#include "weave/core.hpp"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string_view>

namespace ui::aprs_runtime
{
namespace
{
using chat_presentation_adapters::aprs::encodeStation;
using communication::AprsGroupAddress;
using communication::AprsStationId;
using communication::ConversationKey;
using communication::Protocol;
using radio_link::Error;
using ::ui::chat::ChatProtocolKind;
using ::ui::chat::ConversationId;
using ::ui::chat::ConversationKind;
using ::ui::chat::MessageDeliveryState;

radio_link::RequestId nextRequest()
{
    // Separate the chat command sequence from APRS settings and discovery.
    static radio_link::RequestId sequence = UINT64_C(1) << 63;
    return ++sequence;
}

void stationLabel(char (&out)[10], const AprsStationId& station)
{
    const auto size = std::min<std::size_t>(station.callsign.size, station.callsign.bytes.size());
    std::copy_n(station.callsign.bytes.data(), size, out);
    out[size] = 0;
    if (size && station.ssid && station.ssid <= 15)
        std::snprintf(out + size, sizeof(out) - size, "-%u", static_cast<unsigned>(station.ssid));
}

template <std::size_t N>
void title(FixedText<N>& out, const ConversationKey& key, const AprsStationId& current)
{
    char peer[10]{}, local[10]{}, active[10]{};
    if (auto* station = std::get_if<AprsStationId>(&key.peer.value))
        stationLabel(peer, *station);
    else if (auto* group = std::get_if<AprsGroupAddress>(&key.peer.value))
        std::copy_n(group->addressee.bytes.data(), std::min<std::size_t>(group->addressee.size, 9), peer);
    if (auto* station = std::get_if<AprsStationId>(&key.local.value)) stationLabel(local, *station);
    stationLabel(active, current);
    if (*local && std::strcmp(local, active))
        std::snprintf(out.data, N, "[APRS] %s (%s)", peer, local);
    else
        std::snprintf(out.data, N, "[APRS] %s", peer);
}

template <std::size_t N>
void copyBody(FixedText<N>& out, const communication::Text<67>& text)
{
    const auto n = std::min<std::size_t>(text.size, std::min<std::size_t>(N - 1, text.bytes.size()));
    std::copy_n(text.bytes.data(), n, out.data);
    out.data[n] = 0;
}

MessageDeliveryState delivery(::aprs::MessageState state)
{
    using S = ::aprs::MessageState;
    switch (state)
    {
    case S::Incoming:
        return MessageDeliveryState::Received;
    case S::Queued:
        return MessageDeliveryState::Queued;
    case S::Sending:
        return MessageDeliveryState::Sending;
    case S::SubmittedToRadio:
        return MessageDeliveryState::RadioAccepted;
    case S::WaitingAprsAck:
        return MessageDeliveryState::WaitingAprsAck;
    case S::AprsAcked:
        return MessageDeliveryState::AprsAcked;
    case S::Rejected:
    case S::Failed:
        return MessageDeliveryState::Failed;
    case S::Paused:
        return MessageDeliveryState::Paused;
    case S::Canceled:
        return MessageDeliveryState::Canceled;
    case S::OutcomeUnknown:
        return MessageDeliveryState::OutcomeUnknown;
    default:
        return MessageDeliveryState::Unknown;
    }
}

bool conversationPage(const ::aprs::IAprsReadModel& service, const AprsStationId& local, const ConversationId& selected,
                      std::uint32_t first, ::ui::chat::ConversationRow* out, std::size_t capacity,
                      std::size_t& written, std::size_t& total)
{
    written = total = 0;
    ::aprs::PageResult page;
    if (!capacity)
    {
        if (service.conversations({first, 0}, nullptr, 0, page) != Error::None) return false;
        total = page.total;
        return true;
    }
    if (!out) return false;
    ::aprs::ConversationView conversation;
    while (written < capacity)
    {
        const auto offset = static_cast<std::uint32_t>(first + written);
        if (service.conversations({offset, 1}, &conversation, 1, page) != Error::None) return false;
        total = page.total;
        if (!page.written) break;
        auto& row = out[written];
        ::ui::chat::resetConversationRow(row);
        row.id = chatId(conversation.key);
        if (!row.id.isValid()) return false;
        row.kind = row.id.kind;
        row.protocol = row.id.protocol;
        row.selected = selected == row.id;
        row.unread_count = conversation.unread;
        row.last_delivery = delivery(conversation.latest.state);
        const auto& source = conversation.latest.source;
        if (source.has_epoch) row.last_timestamp = static_cast<std::uint32_t>(std::min<std::uint64_t>(source.epoch_seconds, UINT32_MAX));
        title(row.title, conversation.key, local);
        copyBody(row.subtitle, conversation.latest.text);
        ++written;
        if (!page.has_more) break;
    }
    return true;
}

void projectMessage(const ::aprs::MessageView& source, ::ui::chat::MessageRow& out)
{
    out.conversation = chatId(source.conversation);
    out.ref.local_id = source.local_id;
    out.ref.protocol = static_cast<std::uint8_t>(ChatProtocolKind::Aprs);
    out.ref.origin = source.outgoing ? ::ui::chat::MessageOrigin::LocalStored : ::ui::chat::MessageOrigin::RemoteStored;
    out.outgoing = source.outgoing;
    out.delivery = delivery(source.state);
    if (source.state == ::aprs::MessageState::Rejected) out.failure = ::ui::chat::MessageFailureKind::Rejected;
    out.ingress_transport = ::ui::chat::MessageIngressTransport::AprsRf;
    out.source_unverified = false;
    out.sender_explicit = true;
    copyBody(out.text, source.text);
    if (source.source.has_epoch && source.source.epoch_seconds)
        std::snprintf(out.time_label.data, sizeof(out.time_label.data), "%llu", static_cast<unsigned long long>(source.source.epoch_seconds));
    if (const auto* sender = std::get_if<AprsStationId>(&source.sender.value))
    {
        char name[10]{};
        stationLabel(name, *sender);
        copyText(out.sender_label, name);
    }
}

// Resolve stations from the conversation identity, never the coordinates of
// an object they published. Group recipients are not reporting stations.
void projectParticipants(const ::aprs::IAprsReadModel& model, const ConversationKey& key,
                         const ::aprs::PageResult& history, ::ui::chat::ChatWorkspaceSnapshot& out)
{
    const bool direct = std::holds_alternative<AprsStationId>(key.peer.value);
    std::vector<AprsStationId> reporters;
    if (!direct)
    {
        if (!history.total || history.total > 256) return;
        auto messages = std::make_unique<::aprs::MessageView[]>(8);
        for (std::uint32_t offset = 0; offset < history.total;)
        {
            ::aprs::PageResult page;
            if (model.messages(key, {offset, 8}, messages.get(), 8, page) != Error::None ||
                !page.written || page.written > 8 || page.revision != history.revision || page.total != history.total) return;
            for (std::size_t i = 0; i < page.written; ++i)
            {
                const auto& item = messages[i];
                if (item.outgoing || item.sender.protocol != Protocol::Aprs) continue;
                if (const auto* id = std::get_if<AprsStationId>(&item.sender.value)) reporters.push_back(*id);
            }
            offset += static_cast<std::uint32_t>(page.written);
        }
    }
    auto reader = std::make_unique<PositionQuery>();
    const auto append = [&](const communication::PositionView& observation)
    {
        if (direct)
        {
            if (!::aprs::runtime::sameAddress(key.peer, observation.station)) return true;
        }
        else if (std::none_of(reporters.begin(), reporters.end(), [&](const AprsStationId& id)
                              { return ::aprs::runtime::sameAddress({Protocol::Aprs, id}, observation.station); }))
            return true;
        if (out.location_participant_count == out.kMaxLocationParticipants)
        {
            out.location_participants_truncated = true;
            return false;
        }
        auto& participant = out.location_participants[out.location_participant_count];
        if (!encodeStation(std::get<AprsStationId>(observation.station.value), participant.aprs_station)) return true;
        participant.lat = observation.latitude;
        participant.lon = observation.longitude;
        participant.timestamp = observation.source.has_epoch && observation.source.epoch_seconds <= UINT32_MAX
                                    ? static_cast<std::uint32_t>(observation.source.epoch_seconds)
                                    : 0;
        participant.valid = true;
        participant.symbol_only = true;
        ++out.location_participant_count;
        return !direct;
    };
    if (reader->visit(model, position::Purpose::Participant, append, nullptr, &history.revision) != position::Decision::Available)
    {
        for (std::size_t i = 0; i < out.location_participant_count; ++i)
            ::ui::chat::resetConversationLocationParticipant(out.location_participants[i]);
        out.location_participant_count = 0;
        out.location_participants_truncated = false;
    }
}

UiActionResult admitted(const radio_link::SubmitResult& result)
{
    if (result.admission != radio_link::Admission::Rejected) return UiActionResult::success();
    switch (result.error)
    {
    case Error::InvalidInput:
        return UiActionResult::fail(UiActionFailure::InvalidInput);
    case Error::Busy:
    case Error::NoCapacity:
        return UiActionResult::fail(UiActionFailure::Busy);
    case Error::StorageUnavailable:
        return UiActionResult::fail(UiActionFailure::StorageError);
    case Error::BackendUnavailable:
        return UiActionResult::fail(UiActionFailure::NotReady);
    case Error::Disconnected:
        return UiActionResult::fail(UiActionFailure::RadioOffline);
    default:
        return UiActionResult::fail(UiActionFailure::Rejected);
    }
}
} // namespace

std::string chatStationName(const AprsStationId& station)
{
    char name[10]{};
    stationLabel(name, station);
    return name;
}

ConversationId activeIdentity(ConversationId id)
{
    auto key = conversationKey(id);
    auto* service = ::platform::ui::aprs::service();
    ::aprs::Settings settings;
    std::uint64_t revision = 0;
    if (key.peer.protocol != Protocol::Aprs || !service || service->settings(settings, revision) != Error::None) return {};
    key.local = {Protocol::Aprs, settings.local_station};
    return chatId(key);
}

std::size_t ChatAdapter::recentConversations(::ui::chat::ConversationRow* out, std::size_t capacity, std::size_t& total) const
{
    total = 0;
    auto* service = ::platform::ui::aprs::service();
    ::aprs::Settings settings;
    std::uint64_t revision = 0;
    if (!service || service->settings(settings, revision) != Error::None) return 0;
    std::size_t written = 0;
    if (!conversationPage(*service, settings.local_station, {}, 0, out, capacity, written, total))
    {
        total = 0;
        return 0;
    }
    // The dashboard merges just the requested rows by wall time. Preserve
    // receive order for ties and avoid temporary sort buffers on every refresh.
    for (std::size_t i = 1; i < written; ++i)
        for (std::size_t j = i; j && out[j - 1].last_timestamp < out[j].last_timestamp; --j)
            std::swap(out[j - 1], out[j]);
    return written;
}

bool ChatAdapter::buildChatWorkspaceSnapshot(const ::ui::chat::ChatWorkspaceRequest& request,
                                             ::ui::chat::ChatWorkspaceSnapshot& out) const
{
    ::ui::chat::resetChatWorkspaceSnapshot(out);
    auto* service = ::platform::ui::aprs::service();
    ::aprs::Settings settings;
    std::uint64_t revision = 0;
    if (!service || service->settings(settings, revision) != Error::None) return false;
    out.header.version = 1;
    std::size_t total = 0;
    if (!conversationPage(*service, settings.local_station, request.selected, request.conversation_offset,
                          out.conversations, std::size(out.conversations), out.conversation_count, total)) return false;
    if (request.selected.protocol == ChatProtocolKind::Aprs)
    {
        const auto key = conversationKey(request.selected);
        if (key.peer.protocol != Protocol::Aprs) return false;
        out.selected_conversation = request.selected;
        title(out.workspace_title, key, settings.local_station);
        ::aprs::Snapshot status;
        service->snapshot(status);
        out.composer_enabled = request.selected.kind == ConversationKind::DirectPeer && canMessageStation(*service, key.peer);
        out.can_send = out.composer_enabled && status.enabled && status.tx_permitted &&
                       settings.enabled && settings.radio_tx_permitted && settings.local_station.callsign.size;
        // The service indexes from the oldest retained record. The shared
        // workspace requests a window measured from the latest message.
        ::aprs::PageResult page;
        if (service->messages(key, {0, 0}, nullptr, 0, page) != Error::None) return false;
        const auto history = page;
        const auto end = page.total - std::min<std::uint32_t>(page.total, request.message_offset);
        const auto first = end - std::min<std::uint32_t>(end, out.kMaxMessages);
        out.message_total_count = static_cast<std::uint16_t>(std::min<std::uint32_t>(page.total, UINT16_MAX));
        out.message_offset = request.message_offset;
        out.has_newer_messages = end < page.total;
        out.has_older_messages = first > 0;
        ::aprs::MessageView message;
        for (auto i = first; i < end; ++i)
        {
            if (service->messages(key, {i, 1}, &message, 1, page) != Error::None || !page.written ||
                page.revision != history.revision || page.total != history.total ||
                chatId(message.conversation) != request.selected) return false;
            projectMessage(message, out.messages[out.message_count++]);
        }
        if (settings.enabled) projectParticipants(*service, key, history, out);
    }
    out.header.valid = true;
    return true;
}

bool ChatAdapter::bindRecipient(const ConversationId& id, const communication::business::PeerKey& key)
{
    const auto address = conversationKey(id).peer;
    const auto* service = ::platform::ui::aprs::service();
    return service && stationKey(address) == key && canMessageStation(*service, address, true);
}

UiActionResult ChatAdapter::selectConversation(ConversationId id)
{
    if (conversationKey(id).peer.protocol != Protocol::Aprs) return UiActionResult::fail(UiActionFailure::InvalidInput);
    return ::platform::ui::aprs::service() ? UiActionResult::success() : UiActionResult::fail(UiActionFailure::NotReady);
}

UiActionResult ChatAdapter::markReadThrough(ConversationId id, const ::ui::chat::MessageRef& last, uint64_t& ticket)
{
    ticket = 0;
    const auto key = conversationKey(id);
    if (!last.local_id || last.protocol != static_cast<uint8_t>(ChatProtocolKind::Aprs) ||
        key.peer.protocol != Protocol::Aprs) return UiActionResult::fail(UiActionFailure::InvalidInput);
    auto* service = ::platform::ui::aprs::service();
    if (!service) return UiActionResult::fail(UiActionFailure::NotReady);
    const auto request = nextRequest();
    const auto result = admitted(service->requestMarkRead(request, key, last.local_id));
    if (result.ok) ticket = request;
    return result;
}

bool ChatAdapter::takeReadResult(uint64_t request, bool& committed)
{
    auto* service = ::platform::ui::aprs::service();
    Error error{};
    if (!service || !request || !service->takeReadResult(request, error)) return false;
    committed = error == Error::None;
    return true;
}

bool ChatAdapter::poll(uint64_t pending, ::ui::chat::SubmissionResult& result, uint64_t& revision)
{
    auto* service = ::platform::ui::aprs::service();
    if (!service) return false;
    // Settings, node details and chat must not drain one another's events.
    ::aprs::MessageStateChanged change{};
    if (pending && service->takeMessageResult(pending, change) && change.request == pending)
        result = {pending, change.local_id != 0};
    ::aprs::PageResult page{};
    if (service->conversations({0, 0}, nullptr, 0, page) != Error::None) return false;
    revision = page.revision;
    return true;
}

UiActionResult ChatAdapter::sendMessage(const ::ui::chat::SendMessageView& message)
{
    ::ui::chat::Submission accepted;
    return submit(message, accepted);
}

UiActionResult ChatAdapter::submit(const ::ui::chat::SendMessageView& message, ::ui::chat::Submission& accepted)
{
    accepted = {};
    const auto key = conversationKey(message.conversation);
    const auto* peer = std::get_if<AprsStationId>(&key.peer.value);
    if (!peer) return UiActionResult::fail(UiActionFailure::Unsupported);
    if (!message.text || !weave::valid_message({message.text, message.text_len})) return UiActionResult::fail(UiActionFailure::InvalidInput);
    auto* service = ::platform::ui::aprs::service();
    ::aprs::Settings settings;
    std::uint64_t revision = 0;
    if (!service || service->settings(settings, revision) != Error::None) return UiActionResult::fail(UiActionFailure::NotReady);
    if (!canMessageStation(*service, key.peer)) return UiActionResult::fail(UiActionFailure::Rejected);
    ::aprs::Snapshot status;
    service->snapshot(status);
    if (!status.enabled || !status.tx_permitted || !settings.enabled || !settings.radio_tx_permitted)
        return UiActionResult::fail(UiActionFailure::TxDisabled);
    if (!settings.local_station.callsign.size) return UiActionResult::fail(UiActionFailure::LocalIdentityMissing);
    ::aprs::MessageRequest request;
    request.request = nextRequest();
    request.recipient = *peer;
    request.expected_sender = settings.local_station;
    request.request_ack = settings.messages.request_ack;
    request.text.size = static_cast<std::uint16_t>(message.text_len);
    std::copy_n(message.text, message.text_len, request.text.bytes.data());
    const auto result = admitted(service->requestMessage(request));
    if (result.ok)
    {
        accepted = {request.request, chatId({{Protocol::Aprs, settings.local_station}, key.peer})};
    }
    return result;
}

ChatAdapter& chatAdapter()
{
    static ChatAdapter adapter;
    return adapter;
}
} // namespace ui::aprs_runtime
