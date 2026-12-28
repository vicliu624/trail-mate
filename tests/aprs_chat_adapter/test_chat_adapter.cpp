#include "chat_presentation_adapters/chat_conversation_mapper.h"
#include "platform/ui/aprs_runtime.h"
#include "ui_aprs_runtime/chat_adapter.h"
#include "ui_aprs_runtime/contact_adapter.h"
#include "ui_aprs_runtime/position_query.h"
#include "ui_presentation/chat/chat_workspace_model.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstring>
#include <string>
#include <type_traits>

namespace
{
using namespace communication;
using namespace ui::aprs_runtime;
using radio_link::Admission;
using radio_link::Error;
using radio_link::RequestId;
using radio_link::SubmitResult;
using ui::chat::ConversationId;
using ui::chat::MessageDeliveryState;

static_assert(sizeof(ConversationId) == 32);
static_assert(std::is_trivially_copyable_v<ConversationId>);

AprsStationId station(const char* name, std::uint8_t ssid)
{
    AprsStationId station;
    const auto size = std::strlen(name);
    assert(size <= station.callsign.bytes.size());
    station.callsign.size = static_cast<std::uint16_t>(size);
    std::copy_n(name, size, station.callsign.bytes.begin());
    station.ssid = ssid;
    return station;
}

ConversationKey thread(std::uint8_t local, std::uint8_t peer)
{
    return {{Protocol::Aprs, station("N0TEST", local)}, {Protocol::Aprs, station("N0CALL", peer)}};
}

ConversationKey bulletin()
{
    auto key = thread(7, 1);
    AprsGroupAddress group;
    group.addressee.size = 9;
    std::copy_n("BLN0TESTX", 9, group.addressee.bytes.begin());
    key.peer = {Protocol::Aprs, group};
    return key;
}

struct Service final : aprs::IAprsService
{
    aprs::Settings config{};
    aprs::MessageRequest submitted{};
    ConversationKey read{};
    RequestId read_request{};
    aprs::LocalMessageId through{};
    bool read_ready = false;
    bool read_failed = false;
    bool mix_history = false;
    bool recent_incoming = false;
    unsigned public_event_polls = 0;
    aprs::MessageStateChanged completed{};
    bool busy = false;
    radio_link::RequestId pending_contact{};
    ContactView contact_write{};
    bool contact_revision_changed = false;
    bool ignored = false, mixed = false, group_report = false;
    std::vector<PositionView> positions;
    unsigned attempts = 0;

    void snapshot(aprs::Snapshot& out) const override
    {
        out = {};
        out.enabled = config.enabled;
        out.tx_permitted = config.radio_tx_permitted;
    }
    Error settings(aprs::Settings& out, std::uint64_t& revision) const override
    {
        out = config;
        revision = 1;
        return Error::None;
    }
    Error conversations(aprs::PageRequest p, aprs::ConversationView* out, std::size_t cap, aprs::PageResult& page) const override
    {
        page = {};
        page.total = 17;
        if (p.offset >= page.total || !cap || !p.limit) return Error::None;
        out->key = p.offset == 16 ? bulletin() : thread(0, static_cast<std::uint8_t>(p.offset));
        out->unread = 2;
        out->latest.state = aprs::MessageState::Incoming;
        out->latest.source.has_epoch = p.offset != 0;
        out->latest.source.epoch_seconds = 1700000000;
        out->latest.text = {{{'r', 'x'}}, 2};
        page.written = 1;
        page.has_more = p.offset + 1 < page.total;
        return Error::None;
    }
    Error messages(const ConversationKey& key, aprs::PageRequest p, aprs::MessageView* out, std::size_t cap, aprs::PageResult& page) const override
    {
        page = {};
        if (group_report && chatId(key) == chatId(bulletin()))
        {
            page.total = 1;
            if (p.offset || !cap || !p.limit) return Error::None;
            *out = {};
            out->conversation = key;
            out->local_id = 43;
            out->sender = thread(0, 15).peer;
            page.written = 1;
            return Error::None;
        }
        if (chatId(key) != chatId(thread(0, 15))) return Error::None;
        page.total = 12;
        if (mix_history && p.offset > 3) ++page.revision;
        if (p.offset >= page.total || !cap || !p.limit) return Error::None;
        *out = {};
        out->conversation = key;
        out->local_id = (UINT64_C(1) << 34) + p.offset;
        out->outgoing = p.offset != 0 && !(recent_incoming && p.offset == 9);
        out->sender = out->outgoing ? key.local : key.peer;
        out->source.has_epoch = p.offset != 0;
        out->source.epoch_seconds = 1700000000;
        out->text = {{{'T', 'X'}}, 2};
        constexpr aprs::MessageState states[] = {
            aprs::MessageState::Incoming, aprs::MessageState::Queued, aprs::MessageState::Sending,
            aprs::MessageState::SubmittedToRadio, aprs::MessageState::WaitingAprsAck, aprs::MessageState::AprsAcked,
            aprs::MessageState::Rejected, aprs::MessageState::Failed, aprs::MessageState::Paused,
            aprs::MessageState::Canceled, aprs::MessageState::OutcomeUnknown, aprs::MessageState::Unknown};
        out->state = out->outgoing ? states[p.offset] : aprs::MessageState::Incoming;
        page.written = 1;
        page.has_more = p.offset + 1 < page.total;
        return Error::None;
    }
    SubmitResult requestMessage(const aprs::MessageRequest& request) override
    {
        ++attempts;
        if (busy) return {Admission::Rejected, Error::Busy};
        submitted = request;
        return {Admission::Accepted, Error::None};
    }
    bool takeMessageResult(RequestId request, aprs::MessageStateChanged& out) override
    {
        if (!request || completed.request != request) return false;
        out = completed;
        completed = {};
        return true;
    }
    bool takeReadResult(RequestId request, Error& out) override
    {
        if (!read_ready || !request || request != read_request) return false;
        read_ready = false;
        out = read_failed ? Error::Busy : Error::None;
        return true;
    }
    SubmitResult requestMarkRead(RequestId request, const ConversationKey& key, aprs::LocalMessageId cutoff) override
    {
        assert(request);
        read_request = request;
        through = cutoff;
        read = key;
        return {Admission::Accepted, Error::None};
    }
    Error contacts(aprs::PageRequest p, ContactView* out, std::size_t count, aprs::PageResult& page) const override
    {
        page = {};
        page.total = 1;
        if (contact_revision_changed && count) ++page.revision;
        if (!p.offset && count && p.limit)
        {
            *out = {};
            out->address = thread(0, 15).peer;
            out->ignored = ignored;
            page.written = 1;
        }
        return Error::None;
    }
    Error stations(aprs::PageRequest p, PositionView* out, std::size_t count, aprs::PageResult& page) const override
    {
        assert(count <= 8);
        page = {};
        page.revision = mixed && p.offset ? 1 : 0;
        page.total = static_cast<std::uint32_t>(positions.size());
        if (p.offset >= positions.size()) return Error::None;
        page.written = std::min({std::size_t(p.limit), count, positions.size() - p.offset});
        page.has_more = p.offset + page.written < positions.size();
        std::copy_n(positions.begin() + p.offset, page.written, out);
        return Error::None;
    }
    SubmitResult requestContactUpdate(RequestId request, const ContactView& value) override
    {
        if (busy) return {Admission::Rejected, Error::Busy};
        pending_contact = request;
        contact_write = value;
        return {Admission::Accepted, Error::None};
    }
    SubmitResult cancelMessage(RequestId, aprs::LocalMessageId) override { return {}; }
    SubmitResult requestBeacon(RequestId) override { return {}; }
    SubmitResult requestSettingsReplace(RequestId, std::uint64_t, const aprs::Settings&) override { return {}; }
    Error validateSettings(const aprs::Settings&, aprs::SettingsIssue&) const override { return Error::Unsupported; }
    bool pollEvent(aprs::Event&) override
    {
        ++public_event_polls;
        return false;
    }
};

Service* bound = nullptr;
} // namespace

namespace platform::ui::aprs
{
::aprs::IAprsService* service() { return bound; }
} // namespace platform::ui::aprs

int main()
{
    auto& adapter = chatAdapter();
    ui::chat::ChatWorkspaceModel model(adapter, adapter);
    ui::chat::ChatWorkspaceSnapshot snapshot;
    assert(!model.buildSnapshot(snapshot));
    std::array<ui::chat::ConversationRow, 3> recent{};
    std::size_t total = 99;
    assert(!adapter.recentConversations(recent.data(), 2, total) && !total);
    const auto old = chatId(thread(0, 15));
    const auto active = chatId(thread(7, 15));
    const auto group = chatId(bulletin());
    assert(old.isValid() && old != active && old != chatId(thread(0, 14)) && old != group);
    assert(chatId(conversationKey(old)) == old && chatId(conversationKey(group)) == group);
    assert(!chatId(thread(16, 0)).isValid() && !chatId(thread(0, 16)).isValid());
    assert(!old.primary && !old.secondary && !old.hasReticulumDestinationHash());
    chat::ConversationId mesh;
    assert(!chat_presentation_adapters::toCoreConversationId(old, mesh));
    assert(!chat_presentation_adapters::toCoreConversationId(group, mesh));
    assert(conversationKey(chat_presentation_adapters::toUiConversationId(mesh)).peer.protocol == Protocol::Unknown);

    Service service;
    bound = &service;
    service.config.enabled = true;
    service.config.local_station = station("N0TEST", 7);
    assert(!adapter.recentConversations(nullptr, 0, total) && total == 17);
    recent[2].unread_count = 77;
    recent[0].last_timestamp = 42;
    assert(adapter.recentConversations(recent.data(), 2, total) == 2 && total == 17);
    assert(recent[0].id == chatId(thread(0, 1)) && recent[0].last_timestamp == 1700000000);
    assert(recent[1].id == chatId(thread(0, 0)) && recent[1].last_timestamp == 0);
    assert(recent[2].unread_count == 77);
    assert(model.selectConversation(old).ok && model.buildSnapshot(snapshot));
    assert(snapshot.conversation_count == 16 && snapshot.conversations[15].selected);
    assert(recent[0].id == snapshot.conversations[1].id);
    assert(!std::strcmp(recent[0].title.c_str(), snapshot.conversations[1].title.c_str()));
    assert(!std::strcmp(recent[0].subtitle.c_str(), snapshot.conversations[1].subtitle.c_str()));
    assert(snapshot.conversations[15].unread_count == 2);
    assert(!std::strcmp(snapshot.conversations[15].title.c_str(), "[APRS] N0CALL-15 (N0TEST)"));
    assert(!std::strcmp(snapshot.conversations[15].subtitle.c_str(), "rx"));
    assert(!std::strcmp(snapshot.workspace_title.c_str(), snapshot.conversations[15].title.c_str()));
    assert(snapshot.message_count == 10 && snapshot.message_total_count == 12);
    assert(snapshot.has_older_messages && !snapshot.has_newer_messages);
    assert(snapshot.messages[0].ref.local_id == (UINT64_C(1) << 34) + 2);
    assert(snapshot.messages[0].conversation == old && !snapshot.messages[0].sender_node_id);
    assert(!std::strcmp(snapshot.messages[0].sender_label.c_str(), "N0TEST"));
    assert(!std::strcmp(snapshot.messages[0].time_label.c_str(), "1700000000"));
    assert(snapshot.messages[0].ingress_transport == ui::chat::MessageIngressTransport::AprsRf);
    assert(snapshot.messages[1].delivery == MessageDeliveryState::RadioAccepted);
    assert(snapshot.messages[2].delivery == MessageDeliveryState::WaitingAprsAck);
    assert(snapshot.messages[3].delivery == MessageDeliveryState::AprsAcked);
    assert(snapshot.messages[4].failure == ui::chat::MessageFailureKind::Rejected);
    assert(snapshot.messages[6].delivery == MessageDeliveryState::Paused);
    assert(snapshot.messages[7].delivery == MessageDeliveryState::Canceled);
    assert(snapshot.messages[8].delivery == MessageDeliveryState::OutcomeUnknown);
    model.setMessageOffset(10);
    assert(model.buildSnapshot(snapshot) && snapshot.message_count == 2);
    assert(!snapshot.has_older_messages && snapshot.has_newer_messages);
    assert(snapshot.messages[0].time_label.empty() && !std::strcmp(snapshot.messages[0].sender_label.c_str(), "N0CALL-15"));
    assert(!model.markVisibleRead(snapshot).ok && !service.read_request);
    model.setMessageOffset(0);
    assert(model.buildSnapshot(snapshot) && model.markVisibleRead(snapshot).ok && !service.read_request);
    service.recent_incoming = true;
    assert(model.buildSnapshot(snapshot) && model.markVisibleRead(snapshot).ok);
    assert(chatId(service.read) == old && service.through == (UINT64_C(1) << 34) + 9);
    assert(snapshot.composer_enabled && !snapshot.can_send);
    assert(model.sendMessage("hello").failure == ui::UiActionFailure::TxDisabled);
    service.config.radio_tx_permitted = true;
    service.config.messages.request_ack = false;
    assert(model.buildSnapshot(snapshot) && snapshot.can_send);
    assert(!model.sendMessage("invalid{").ok && !model.sendMessage(std::string(68, 'a').c_str()).ok && !service.attempts);
    assert(model.sendMessage("hello").ok && !service.submitted.request_ack);
    const auto sent = service.submitted.request;
    assert(sent);
    assert(chatStationName(service.submitted.expected_sender) == chatStationName(service.config.local_station));
    assert(chatStationName(service.submitted.recipient) == "N0CALL-15");
    assert(activeIdentity(old) == active && model.selectedConversation() == old);
    service.busy = true;
    assert(model.sendMessage("busy").failure == ui::UiActionFailure::Busy && service.submitted.request == sent);
    model.setConversationOffset(16);
    assert(model.selectConversation(group).ok && model.buildSnapshot(snapshot));
    assert(snapshot.conversation_count == 1 && snapshot.conversations[0].id == group);
    assert(!std::strcmp(snapshot.workspace_title.c_str(), "[APRS] BLN0TESTX"));
    assert(!snapshot.composer_enabled && !snapshot.can_send && !model.sendMessage("no").ok);
    service.group_report = true;
    assert(model.buildSnapshot(snapshot) && snapshot.message_count == 1);
    assert(service.attempts == 2 && model.markVisibleRead(snapshot).ok && chatId(service.read) == group && service.through == 43);
    service.group_report = false;
    service.busy = false;
    {
        const auto actions = [](const ConversationId&)
        {
            ui::chat::ConversationActions available;
            available.compose = true;
            available.send_failure = ui::UiActionFailure::None;
            return available;
        };
        ui::chat::ConversationProvider route{ui::chat::ChatProtocolKind::Aprs, &adapter, &adapter, &adapter, actions};
        ui::chat::ChatWorkspaceModel workspace(ui::chat::ConversationBindings{&route, 1});
        assert(workspace.selectConversation(old).ok);
        service.mix_history = true;
        assert(!workspace.buildSnapshot(snapshot) && !snapshot.header.valid);
        service.mix_history = false;
        workspace.setMessageOffset(10);
        assert(workspace.buildSnapshot(snapshot) && !workspace.markVisibleRead(snapshot).ok);
        assert(service.through == 43);
        workspace.setMessageOffset(0);
        assert(workspace.buildSnapshot(snapshot) && workspace.markVisibleRead(snapshot).ok);
        assert(chatId(service.read) == old && service.through == (UINT64_C(1) << 34) + 9);
        bool saved = false;
        assert(!workspace.pollReadResult(saved));
        service.read_ready = service.read_failed = true;
        assert(workspace.pollReadResult(saved) && !saved && !workspace.pollReadResult(saved));
        assert(workspace.markVisibleRead(snapshot).ok);
        assert(workspace.selectConversation(group).ok);
        service.read_ready = true;
        assert(!workspace.pollReadResult(saved));
        assert(!workspace.markVisibleRead(snapshot).ok);
        assert(workspace.selectConversation(old).ok && workspace.sendMessage("queued").ok);
        const auto pending = workspace.pendingSubmission();
        assert(pending && service.submitted.request == pending);
        uint64_t revision = 0;
        ui::chat::SubmissionResult result;
        service.completed = {pending + 1, 87, aprs::MessageState::Queued, Error::None};
        assert(adapter.poll(pending, result, revision) && !result.request && !service.public_event_polls);
        assert(workspace.pendingSubmission() == pending && workspace.selectedConversation() == old);
        service.completed = {pending, 88, aprs::MessageState::Queued, Error::None};
        assert(adapter.poll(pending, result, revision) && result.committed && !service.public_event_polls);
        service.config.local_station.ssid = 8;
        assert(workspace.finishSubmission(route.protocol, result) && workspace.selectedConversation() == active);
        service.config.local_station.ssid = 7;
        assert(!workspace.finishSubmission(route.protocol, result));
    }

    PositionView point;
    point.station = thread(0, 15).peer;
    point.valid = true;
    point.latitude = 25;
    point.longitude = 102;
    point.source.has_epoch = true;
    point.source.epoch_seconds = 1625000000;
    PositionView camp = point;
    camp.entity_kind = AprsEntityKind::Object;
    camp.entity_name = {{{'C', 'A', 'M', 'P'}}, 4};
    camp.latitude = 27;
    PositionView item = camp;
    item.entity_kind = AprsEntityKind::Item;
    item.latitude = 28;
    PositionView other = point;
    other.station = thread(0, 0).peer;
    service.positions.assign(8, other);
    service.positions.insert(service.positions.begin(), {camp, item});
    service.positions.push_back(point);
    assert(model.selectConversation(old).ok && model.buildSnapshot(snapshot));
    assert(snapshot.location_participant_count == 1);
    const auto& p = snapshot.location_participants[0];
    assert(p.valid && p.symbol_only && !p.node_id && p.aprs_station.ssid == 15);
    assert(p.lat == point.latitude && p.lon == point.longitude && p.timestamp == point.source.epoch_seconds);
    assert(!std::memcmp(p.aprs_station.callsign, "N0CALL", 6));
    PositionQuery query;
    PositionView detail;
    assert(query.resolve(service, point.station, detail, &camp) == ui::position::Decision::Available && detail.latitude == 27);
    assert(query.resolve(service, point.station, detail, &item) == ui::position::Decision::Available && detail.latitude == 28);
    service.positions[0].valid = false;
    assert(query.resolve(service, point.station, detail, &camp) != ui::position::Decision::Available && !detail.valid);
    ContactAdapter contacts;
    ContactView displayed;
    ContactEdit edit;
    using Field = ContactEdit::Field;
    assert(contacts.readContact(service, point.station, displayed));
    assert(adapter.bindRecipient(old, stationKey(point.station)));
    assert(!adapter.bindRecipient(old, stationKey(other.station)));
    service.contact_revision_changed = true;
    assert(!canMessageStation(service, point.station));
    assert(!adapter.bindRecipient(old, stationKey(point.station)));
    assert(!edit.begin(service, displayed, Field::Favorite, 100) && !edit.pending());
    service.contact_revision_changed = false;
    service.busy = true;
    assert(!edit.begin(service, displayed, Field::Favorite, 101) && !edit.pending() && !displayed.favorite);
    service.busy = false;
    assert(edit.begin(service, displayed, Field::Favorite, 102) && edit.pending());
    assert(!displayed.favorite && service.contact_write.favorite && service.pending_contact == 102);
    assert(!edit.begin(service, displayed, Field::Ignored, 103));
    assert(!edit.finish({103, point.station, Error::None}) && edit.pending());
    assert(!edit.finish({102, thread(0, 14).peer, Error::None}) && edit.pending());
    assert(edit.finish({102, point.station, Error::StorageUnavailable}) && !edit.pending());
    assert(!displayed.favorite && !edit.finish({102, point.station, Error::None}));
    service.ignored = true;
    assert(!edit.begin(service, displayed, Field::Ignored, 104));
    assert(!canMessageStation(service, point.station));
    assert(canMessageStation(service, other.station) && !canMessageStation(service, other.station, true));
    assert(contacts.readContact(service, point.station, displayed) && displayed.ignored);
    assert(edit.begin(service, displayed, Field::Ignored, 105));
    assert(!service.contact_write.ignored && edit.finish({105, point.station, Error::None}));
    service.ignored = false;
    std::vector<ContactView> rows;
    contacts.refresh(
        &service, false, "", [](const ContactView&)
        { return true; },
        rows);
    assert(rows.size() == 1 && contacts.position(&service, rows.front().address)->latitude == point.latitude);
    service.mixed = true;
    assert(model.buildSnapshot(snapshot) && !snapshot.location_participant_count);
    service.mixed = false;
    service.ignored = true;
    assert(model.buildSnapshot(snapshot) && !snapshot.location_participant_count && snapshot.message_count);
    assert(!snapshot.composer_enabled && !snapshot.can_send);
    const auto previous_attempts = service.attempts;
    assert(!model.sendMessage("ignored").ok && previous_attempts == service.attempts);
    assert(query.resolve(service, point.station, detail) != ui::position::Decision::Available && !detail.valid);
    service.ignored = false;
    service.config.presentation.aprs_map_layer = false;
    assert(model.buildSnapshot(snapshot) && snapshot.location_participant_count == 1);
    assert(model.selectConversation(group).ok && model.buildSnapshot(snapshot) && !snapshot.location_participant_count);
    service.group_report = true;
    assert(model.buildSnapshot(snapshot) && snapshot.location_participant_count == 1 && !snapshot.can_send);
    service.positions.back().stale = true;
    assert(model.buildSnapshot(snapshot) && !snapshot.location_participant_count);
}
