#include "aprs_runtime/service.h"
#include "weave/protocol.hpp"
#include <algorithm>
#include <cassert>
#include <cstring>
#include <functional>
#include <iostream>
#include <string>
#include <vector>
#if defined(_MSC_VER)
#include <crtdbg.h>
#include <stdlib.h>
#endif

using namespace radio_link;
using namespace aprs;
template <std::size_t N>
void text(communication::Text<N>& out, const char* s)
{
    out.size = static_cast<std::uint16_t>(std::strlen(s));
    assert(out.size <= N);
    std::copy_n(s, out.size, out.bytes.data());
}
struct Clock final : IRadioClock
{
    std::uint32_t now = 1000;
    std::uint32_t monotonicMs() const override { return now; }
    AcceptedTime acceptedUtc() const override { return {true, 1796000000}; }
};
struct SettingsStore final : IAprsSettingsStore
{
    Settings value;
    std::uint64_t revision = 0;
    Error load(Settings& out, std::uint64_t& r) const override
    {
        out = value;
        r = revision;
        return Error::None;
    }
    Error compareExchange(std::uint64_t expected, const Settings& in, std::uint64_t& r) override
    {
        if (expected != revision) return Error::RevisionConflict;
        value = in;
        r = ++revision;
        return Error::None;
    }
};
struct Journal final : runtime::IJournal
{
    bool fail = false;
    Error saveContact(const communication::ContactView&) override { return fail ? Error::StorageUnavailable : Error::None; }
    LocalMessageId fail_replace_id = 0;
    Error size_error = Error::None;
    mutable std::size_t read_capacity = 0;
    std::vector<MessageView> records;
    Error append(MessageView& message, bool allocate_aprs_id = false) override
    {
        auto candidate = message;
        const auto prepared = prepareAppend(candidate, records.size() + 1, allocate_aprs_id);
        if (prepared != Error::None) return prepared;
        if (fail) return Error::StorageUnavailable;
        message = candidate;
        records.push_back(message);
        return Error::None;
    }
    Error replace(const MessageView& message) override
    {
        if (fail || (fail_replace_id && message.local_id == fail_replace_id)) return Error::StorageUnavailable;
        records[message.local_id - 1] = message;
        return Error::None;
    }
    Error recent(MessageView* out, std::size_t cap, std::size_t& n) const override
    {
        read_capacity = cap;
        n = std::min(cap, records.size());
        if (n) std::copy_n(records.data() + records.size() - n, n, out);
        return Error::None;
    }
    Error sizes(std::size_t& messages, std::size_t& contacts) const override
    {
        messages = records.size();
        contacts = 0;
        return size_error;
    }
};
struct Radio final : IRadioPacketPort
{
    radio_link::Snapshot state;
    std::vector<radio_link::Event> events;
    std::vector<std::uint8_t> rx, tx;
    TxRequest request;
    int sends = 0, releases = 0;
    int submit_calls = 0;
    SubmitResult admission{Admission::Accepted, Error::None};
    std::function<void()> before_submit;
    Radio()
    {
        state.session = 1;
        state.phase = Phase::Receiving;
        state.capabilities.ax25_tx = true;
        state.capabilities.max_tx_ax25_bytes = 126;
    }
    void snapshot(radio_link::Snapshot& out) const override { out = state; }
    SubmitResult requestConnect(const PeerBinding&, SessionToken) override { return {Admission::Accepted, Error::None}; }
    void requestDisconnect(SessionToken, StopReason) override {}
    SubmitResult submitAx25(const TxRequest& r, ByteView bytes) override
    {
        ++submit_calls;
        if (before_submit) before_submit();
        if (admission.admission == Admission::Rejected) return admission;
        request = r;
        tx.assign(bytes.data, bytes.data + bytes.size);
        ++sends;
        return admission;
    }
    CancelResult cancelTx(SessionToken, RequestId) override { return CancelResult::AlreadySubmitted; }
    bool pollEvent(radio_link::Event& out) override
    {
        if (events.empty()) return false;
        out = events.front();
        events.erase(events.begin());
        return true;
    }
    bool borrowRxFrame(FrameHandle, ByteView& out) const override
    {
        out = {rx.data(), rx.size()};
        return true;
    }
    void releaseRxFrame(FrameHandle) override { ++releases; }
    void receive(std::string_view information, Completeness complete = Completeness::Complete, const char* sender = "N0CALL-7")
    {
        weave::protocol::Ax25 p;
        assert(weave::protocol::parse_address(sender, p.source));
        assert(weave::protocol::parse_address("APRS", p.destination));
        p.information = {reinterpret_cast<const std::uint8_t*>(information.data()), information.size()};
        std::array<std::uint8_t, 332> frame{};
        std::size_t n = 0;
        assert(weave::protocol::encode_ax25(p, frame, n) == weave::protocol::Error::None);
        rx.assign(frame.data(), frame.data() + n - 2);
        RxMetadata meta;
        meta.completeness = complete;
        meta.fcs = FcsEvidence::ReportedCheckedByRadio;
        meta.source.protocol = communication::Protocol::Aprs;
        meta.source.domain = communication::IngressDomain::Radio;
        meta.source.bearer = communication::Bearer::BleGatt;
        meta.source.observed_at_ms = 1000;
        events.push_back({1, RxFrame{{0, 1}, meta}});
    }
};
void lateAcknowledgementTests()
{
    for (const bool reject : {false, true})
    {
        Clock clock;
        Radio radio;
        SettingsStore store;
        Journal journal;
        store.value.enabled = store.value.radio_tx_permitted = true;
        text(store.value.local_station.callsign, "N0TEST");
        store.value.local_station.ssid = 1;
        MessageRequest request;
        request.request = 701;
        request.request_ack = true;
        text(request.recipient.callsign, "N0CALL");
        request.recipient.ssid = 7;
        text(request.text, "LATE RECEIPT TEST");
        std::string id;
        TxRequest transport;
        {
            runtime::Service sender(radio, clock, store, journal);
            assert(sender.initialize() == Error::None);
            request.expected_sender = store.value.local_station;
            ++request.expected_sender.ssid;
            assert(sender.requestMessage(request).admission == Admission::Rejected && journal.records.empty());
            request.expected_sender = store.value.local_station;
            assert(sender.requestMessage(request).admission == Admission::Accepted);
            aprs::Event event;
            bool committed = false;
            while (sender.pollEvent(event))
                if (const auto* result = std::get_if<MessageStateChanged>(&event.value))
                    committed |= result->request == request.request && result->local_id == journal.records.back().local_id &&
                                 result->state == MessageState::Queued;
            assert(committed && !radio.request.request);
            sender.tick();
            transport = radio.request;
            const auto& identifier = journal.records.back().aprs_message_id;
            id.assign(identifier.bytes.data(), identifier.size);
            assert(!id.empty() && id != "ZZZZZ");
            radio.events.push_back({1, TxProgress{transport.request, 1, TxEvidence::OutcomeUnknown, Error::Disconnected}});
            sender.tick();
            assert(journal.records.back().state == MessageState::OutcomeUnknown);
            radio.events.push_back({1, TxProgress{transport.request, 1, TxEvidence::AcceptedByRadio, Error::None}});
            sender.tick();
            assert(journal.records.back().state == MessageState::OutcomeUnknown);
        }
        // Restart removes every active job; persisted delivery evidence remains.
        runtime::Service recovered(radio, clock, store, journal);
        assert(recovered.initialize() == Error::None);
        const std::string prefix = reject ? "rej" : "ack";
        const std::string receipt = ":N0TEST-1 :" + prefix + id;
        radio.receive(receipt, Completeness::Complete, "N0CALL-8");
        recovered.tick();
        assert(journal.records.back().state == MessageState::OutcomeUnknown);
        radio.receive(":N0TEST-1 :" + prefix + "ZZZZZ");
        recovered.tick();
        assert(journal.records.back().state == MessageState::OutcomeUnknown);
        Settings changed;
        std::uint64_t revision = 0;
        assert(recovered.settings(changed, revision) == Error::None);
        changed.local_station.ssid = 2;
        assert(recovered.requestSettingsReplace(702, revision, changed).admission == Admission::Accepted);
        radio.receive(":N0TEST-2 :" + prefix + id);
        recovered.tick();
        assert(journal.records.back().state == MessageState::OutcomeUnknown);
        assert(recovered.settings(changed, revision) == Error::None);
        changed.local_station.ssid = 1;
        assert(recovered.requestSettingsReplace(703, revision, changed).admission == Admission::Accepted);
        journal.fail = true;
        radio.receive(receipt);
        recovered.tick();
        assert(journal.records.back().state == MessageState::OutcomeUnknown);
        std::array<MessageView, 4> visible{};
        PageResult page;
        assert(recovered.messages(journal.records.back().conversation, {0, 4}, visible.data(), visible.size(), page) == Error::None);
        assert(page.written == 1 && visible[0].state == MessageState::OutcomeUnknown);
        journal.fail = false;
        radio.receive(receipt);
        recovered.tick();
        const auto expected = reject ? MessageState::Rejected : MessageState::AprsAcked;
        assert(journal.records.back().state == expected);
        radio.events.push_back({1, TxProgress{transport.request, 1, TxEvidence::AcceptedByRadio, Error::None}});
        recovered.tick();
        assert(journal.records.back().state == expected);
        clock.now += 120000;
        recovered.tick();
        assert(radio.sends == 1);
    }
    {
        Clock clock;
        Radio radio;
        SettingsStore store;
        Journal journal;
        store.value.enabled = store.value.radio_tx_permitted = true;
        text(store.value.local_station.callsign, "N0TEST");
        store.value.local_station.ssid = 1;
        runtime::Service service(radio, clock, store, journal);
        assert(service.initialize() == Error::None);
        MessageRequest request;
        request.request = 704;
        request.request_ack = true;
        text(request.recipient.callsign, "N0CALL");
        request.recipient.ssid = 7;
        text(request.text, "NOT SUBMITTED YET");
        assert(service.requestMessage(request).admission == Admission::Accepted);
        const auto& identifier = journal.records.back().aprs_message_id;
        const std::string id(identifier.bytes.data(), identifier.size);
        radio.receive(":N0TEST-1 :ack" + id);
        service.tick();
        assert(radio.sends == 1 && journal.records.back().state == MessageState::Sending);
        // A genuine remote receipt can precede the local radio acceptance.
        radio.receive(":N0TEST-1 :ack" + id);
        service.tick();
        assert(journal.records.back().state == MessageState::AprsAcked);
        radio.events.push_back({1, TxProgress{radio.request.request, 1, TxEvidence::AcceptedByRadio, Error::None}});
        service.tick();
        assert(journal.records.back().state == MessageState::AprsAcked);
    }
}
void outboundIntentTests()
{
    auto configure = [](SettingsStore& store)
    {
        store.value.enabled = store.value.radio_tx_permitted = true;
        store.value.messages.maximum_attempts = 1;
        text(store.value.local_station.callsign, "N0TEST");
        store.value.local_station.ssid = 1;
    };
    auto message = []()
    {
        MessageRequest request;
        request.request = 801;
        request.request_ack = false;
        text(request.recipient.callsign, "N0CALL");
        request.recipient.ssid = 7;
        text(request.text, "DURABLE INTENT TEST");
        return request;
    };
    {
        Clock clock;
        Radio radio;
        SettingsStore store;
        Journal journal;
        configure(store);
        runtime::Service service(radio, clock, store, journal);
        assert(service.initialize() == Error::None);
        auto draft = message();
        communication::ContactView contact;
        contact.address = {communication::Protocol::Aprs, draft.recipient};
        contact.ignored = true;
        assert(service.requestContactUpdate(800, contact).admission == Admission::Accepted);
        LocalMessageId committed = 1;
        assert(service.submitMessage(draft, committed).admission == Admission::Rejected);
        assert(!committed && journal.records.empty() && !radio.submit_calls);
        ++draft.recipient.ssid;
        assert(service.submitMessage(draft, committed).admission == Admission::Accepted && committed == 1);
    }
    {
        MessageView candidate;
        candidate.outgoing = true;
        assert(runtime::IJournal::prepareAppend(candidate, 60466176, true) == Error::NoCapacity);
        assert(!candidate.local_id && !candidate.aprs_message_id.size);
        assert(runtime::IJournal::prepareAppend(candidate, 60466175, true) == Error::None);
        assert(candidate.aprs_message_id.size == 5 && !std::memcmp(candidate.aprs_message_id.bytes.data(), "ZZZZZ", 5));
    }
    {
        Clock clock;
        Radio radio;
        SettingsStore store;
        Journal journal;
        configure(store);
        runtime::Service service(radio, clock, store, journal);
        assert(service.initialize() == Error::None);
        assert(service.requestMessage(message()).admission == Admission::Accepted);
        assert(service.initialize() == Error::None);
        clock.now += 180000;
        service.tick();
        assert(!radio.submit_calls && journal.records.front().state == MessageState::Paused);
    }
    for (bool reject : {false, true})
    {
        Clock clock;
        Radio radio;
        SettingsStore store;
        Journal journal;
        configure(store);
        store.value.messages.maximum_attempts = 3;
        auto request = message();
        request.request_ack = true;
        {
            runtime::Service service(radio, clock, store, journal);
            assert(service.initialize() == Error::None);
            journal.fail = true;
            LocalMessageId committed = 77;
            assert(service.submitMessage(request, committed).error == Error::StorageUnavailable);
            assert(!committed && journal.records.empty() && !radio.submit_calls);
            journal.fail = false;
            journal.fail_replace_id = 1;
            assert(service.submitMessage(request, committed).admission == Admission::Accepted);
            assert(committed == 1 && journal.records.size() == 1);
            assert(!std::memcmp(journal.records.front().aprs_message_id.bytes.data(), "00001", 5));
            assert(service.submitMessage(request, committed).admission == Admission::AlreadyAccepted && committed == 1);
            journal.fail_replace_id = 0;
            service.tick();
            assert(radio.sends == 1);
            journal.fail = true;
            radio.receive(reject ? ":N0TEST-1 :rej00001" : ":N0TEST-1 :ack00001");
            service.tick();
            assert(journal.records.front().state == MessageState::Sending);
            radio.events.push_back({1, TxProgress{radio.request.request, 1, TxEvidence::AcceptedByRadio, Error::None}});
            clock.now += 30001;
            service.tick();
            assert(radio.sends == 1 && journal.records.front().state == MessageState::Sending);
            journal.fail = false;
            clock.now += 30001;
            if (!reject)
            {
                service.tick();
                assert(journal.records.front().state == MessageState::AprsAcked && radio.sends == 1);
            }
        }
        // A restart before the local receipt write loses the evidence,
        // but never restarts a job that was already handed to the radio.
        runtime::Service recovered(radio, clock, store, journal);
        assert(recovered.initialize() == Error::None);
        clock.now += 180000;
        recovered.tick();
        assert(radio.sends == 1);
        assert(journal.records.front().state == (reject ? MessageState::OutcomeUnknown : MessageState::AprsAcked));
    }
    {
        Clock clock;
        Radio radio;
        SettingsStore store;
        Journal journal;
        configure(store);
        runtime::Service service(radio, clock, store, journal);
        assert(service.initialize() == Error::None);
        assert(service.requestMessage(message()).admission == Admission::Accepted);
        journal.fail = true;
        service.tick();
        assert(radio.submit_calls == 0 && radio.sends == 0);
        assert(journal.records.back().state == MessageState::Queued);
        journal.fail = false;
        radio.before_submit = [&]
        { assert(journal.records.back().state == MessageState::Sending); };
        clock.now += 1000;
        service.tick();
        assert(radio.sends == 1 && journal.records.back().state == MessageState::Sending);
    }
    {
        Clock clock;
        Radio radio;
        SettingsStore store;
        Journal journal;
        configure(store);
        runtime::Service service(radio, clock, store, journal);
        assert(service.initialize() == Error::None);
        auto request = message();
        request.request_ack = true;
        assert(service.requestMessage(request).admission == Admission::Accepted);
        service.tick();
        const auto& identifier = journal.records.back().aprs_message_id;
        const std::string id(identifier.bytes.data(), identifier.size);
        journal.fail = true;
        radio.events.push_back({1, TxProgress{radio.request.request, 1, TxEvidence::AcceptedByRadio, Error::None}});
        service.tick();
        assert(journal.records.back().state == MessageState::Sending);
        journal.fail = false;
        radio.receive(":N0TEST-1 :ack" + id);
        service.tick();
        const auto resolved = journal.records.back().state;
        assert(resolved == MessageState::AprsAcked);
        assert(radio.sends == 1);
    }
    for (const auto rejection : {Error::Busy, Error::NoCapacity})
    {
        Clock clock;
        Radio radio;
        SettingsStore store;
        Journal journal;
        configure(store);
        runtime::Service service(radio, clock, store, journal);
        assert(service.initialize() == Error::None);
        assert(service.requestMessage(message()).admission == Admission::Accepted);
        radio.admission = {Admission::Rejected, rejection};
        radio.before_submit = [&]
        { assert(journal.records.back().state == MessageState::Sending); };
        service.tick();
        assert(radio.sends == 0 && radio.submit_calls == 1);
        assert(journal.records.back().state == MessageState::Queued);
        service.tick();
        assert(radio.submit_calls == 1);
        radio.admission = {Admission::Accepted, Error::None};
        clock.now += 1000;
        service.tick();
        assert(radio.sends == 1 && journal.records.back().state == MessageState::Sending);
        radio.events.push_back({1, TxProgress{radio.request.request, 1, TxEvidence::AcceptedByRadio, Error::None}});
        service.tick();
        assert(journal.records.back().state == MessageState::SubmittedToRadio);
        clock.now += 120000;
        service.tick();
        assert(radio.sends == 1);
    }
    for (const bool rejected : {false, true})
    {
        Clock clock;
        Radio radio;
        SettingsStore store;
        Journal journal;
        configure(store);
        {
            runtime::Service service(radio, clock, store, journal);
            assert(service.initialize() == Error::None);
            assert(service.requestMessage(message()).admission == Admission::Accepted);
            if (rejected) radio.admission = {Admission::Rejected, Error::Busy};
            radio.before_submit = [&]
            {
                assert(journal.records.back().state == MessageState::Sending);
                journal.fail = true;
            };
            service.tick();
            assert(journal.records.back().state == MessageState::Sending);
            assert(radio.sends == (rejected ? 0 : 1));
            journal.fail = false;
            clock.now += 10000;
            service.tick();
            assert(radio.submit_calls == 1);
        }
        radio.before_submit = {};
        runtime::Service restarted(radio, clock, store, journal);
        assert(restarted.initialize() == Error::None);
        assert(journal.records.back().state == MessageState::OutcomeUnknown);
        clock.now += 120000;
        restarted.tick();
        assert(radio.submit_calls == 1);
    }
    {
        Clock clock;
        Radio radio;
        SettingsStore store;
        Journal journal;
        configure(store);
        runtime::Service service(radio, clock, store, journal);
        assert(service.initialize() == Error::None);
        assert(service.requestMessage(message()).admission == Admission::Accepted);
        radio.admission = {Admission::Rejected, Error::BackendUnavailable};
        radio.before_submit = [&]
        { assert(journal.records.back().state == MessageState::Sending); };
        service.tick();
        assert(radio.sends == 0 && journal.records.back().state == MessageState::Failed);
        clock.now += 120000;
        service.tick();
        assert(radio.submit_calls == 1);
    }
}
void startupStorageTests()
{
    Clock clock;
    Radio radio;
    SettingsStore store;
    text(store.value.local_station.callsign, "N0TEST");
    auto peer = store.value.local_station;
    peer.ssid = 1;
    const communication::ConversationKey conversation{{communication::Protocol::Aprs, store.value.local_station}, {communication::Protocol::Aprs, peer}};
    for (const std::size_t count : {std::size_t(0), std::size_t(3), std::size_t(300)})
    {
        Journal journal;
        for (std::size_t i = 0; i < count; ++i)
        {
            MessageView message;
            message.conversation = conversation;
            message.sender = conversation.peer;
            message.state = MessageState::Incoming;
            assert(journal.append(message) == Error::None);
        }
        runtime::Service service(radio, clock, store, journal);
        assert(service.initialize() == Error::None);
        const auto retained = std::min<std::size_t>(256, count);
        assert(journal.read_capacity == retained);
        PageResult page;
        MessageView first;
        assert(service.messages(conversation, {0, 1}, &first, 1, page) == Error::None);
        assert(page.total == retained && page.written == (retained ? 1u : 0u));
        if (retained) assert(first.local_id == count - retained + 1);
    }
    Journal unavailable;
    unavailable.size_error = Error::StorageUnavailable;
    runtime::Service failed(radio, clock, store, unavailable);
    assert(failed.initialize() == Error::StorageUnavailable);
    assert(unavailable.read_capacity == 0 && radio.sends == 0);
}
void queryPagingTests()
{
    Clock clock;
    Radio radio;
    SettingsStore store;
    Journal journal;
    store.value.enabled = true;
    text(store.value.local_station.callsign, "N0TEST");
    auto peer = store.value.local_station;
    peer.ssid = 15;
    const communication::ConversationKey key{{communication::Protocol::Aprs, store.value.local_station}, {communication::Protocol::Aprs, peer}};
    for (unsigned i = 0; i < 10; ++i)
    {
        MessageView row;
        row.conversation = key;
        if (i < 8 && i % 2) std::get<StationId>(row.conversation.peer.value).ssid = 10;
        if (i == 8) std::get<StationId>(row.conversation.local.value).ssid = 3;
        if (i == 9)
        {
            communication::AprsGroupAddress group;
            text(group.addressee, "BLN0TEST");
            row.conversation.peer = {communication::Protocol::Aprs, group};
        }
        row.sender = row.conversation.peer;
        row.state = MessageState::Incoming;
        row.unread = true;
        assert(journal.append(row) == Error::None);
    }
    runtime::Service service(radio, clock, store, journal);
    assert(service.initialize() == Error::None);
    aprs::Snapshot snapshot;
    service.snapshot(snapshot);
    assert(snapshot.unread_messages == 10);
    PageResult result;
    MessageView message;
    for (std::uint32_t offset = 0; offset < 4; ++offset)
    {
        assert(service.messages(key, {offset, 1}, &message, 1, result) == Error::None);
        assert(result.total == 4 && result.written == 1 && message.local_id == offset * 2 + 1 && result.has_more == (offset < 3));
    }
    assert(service.messages(key, {UINT32_MAX, 1}, &message, 1, result) == Error::None && !result.written && !result.has_more);
    assert(service.messages(key, {0, 1}, nullptr, 1, result) == Error::InvalidInput);
    assert(service.messages(key, {0, 0}, nullptr, 0, result) == Error::None && result.total == 4 && result.has_more);
    auto row = std::make_unique<ConversationView>();
    assert(service.conversations({0, 1}, row.get(), 1, result) == Error::None);
    assert(result.total == 4 && row->latest.local_id == 10 && std::holds_alternative<communication::AprsGroupAddress>(row->key.peer.value));
    assert(service.conversations({3, 1}, row.get(), 1, result) == Error::None && row->latest.local_id == 7 && row->unread == 4);
    const auto revision = result.revision;
    // IDs 1, 3, 5 and 7 share the active conversation. The first replacement
    // is already durable when the second fails, so both projections must move.
    journal.fail_replace_id = 3;
    const auto partial = service.requestMarkRead(800, key);
    assert(partial.admission == Admission::Rejected && partial.error == Error::StorageUnavailable);
    assert(!journal.records[0].unread && journal.records[2].unread);
    service.snapshot(snapshot);
    assert(snapshot.unread_messages == 9);
    assert(service.conversations({3, 1}, row.get(), 1, result) == Error::None && result.revision > revision && row->unread == 3);
    const auto partial_revision = result.revision;
    journal.fail_replace_id = 0;
    assert(service.requestMarkRead(801, key).admission == Admission::Accepted);
    service.snapshot(snapshot);
    assert(snapshot.unread_messages == 6);
    assert(service.conversations({3, 1}, row.get(), 1, result) == Error::None && result.revision > partial_revision && row->unread == 0);
    assert(service.conversations({2, 1}, row.get(), 1, result) == Error::None && row->latest.local_id == 8 && row->unread == 4);
    assert(service.conversations({1, 1}, row.get(), 1, result) == Error::None && row->latest.local_id == 9 && row->unread == 1);
    assert(std::get<StationId>(row->key.local.value).ssid == 3 && std::get<StationId>(row->key.peer.value).ssid == 15);
    assert(service.requestMarkRead(802, row->key).admission == Admission::Accepted);
    service.snapshot(snapshot);
    assert(snapshot.unread_messages == 5 && !journal.records[8].unread && journal.records[9].unread);
    assert(service.conversations({3, 1}, row.get(), 1, result) == Error::None && row->unread == 0);

    // A numbered retransmission must not increment the badge or revive a read message.
    radio.receive(":N0TEST   :test{U1");
    service.tick();
    service.snapshot(snapshot);
    assert(snapshot.unread_messages == 6 && journal.records.size() == 11);
    radio.receive(":N0TEST   :test{U1");
    service.tick();
    service.snapshot(snapshot);
    assert(snapshot.unread_messages == 6 && journal.records.size() == 11);
    assert(service.requestMarkRead(803, journal.records.back().conversation).admission == Admission::Accepted);
    radio.receive(":N0TEST   :test{U1");
    service.tick();
    service.snapshot(snapshot);
    assert(snapshot.unread_messages == 5 && journal.records.size() == 11 && !journal.records.back().unread);
}
int main()
{
#if defined(_MSC_VER)
    _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#endif
    outboundIntentTests();
    startupStorageTests();
    queryPagingTests();
    lateAcknowledgementTests();
    {
        // FT5DR (APY05D) ends both the numbered message and ACK with CR.
        Clock clock;
        Radio radio;
        SettingsStore store;
        Journal journal;
        store.value.enabled = store.value.radio_tx_permitted = true;
        text(store.value.local_station.callsign, "N0TEST");
        store.value.local_station.ssid = 7;
        runtime::Service service(radio, clock, store, journal);
        assert(service.initialize() == Error::None);
        auto receive = [&](const char* info)
        {
            radio.receive(info, Completeness::Complete, "N0TEST");
            const auto original = radio.rx;
            service.tick();
            assert(original == radio.rx);
        };
        receive(":N0TEST-7 :TEST 183048{01\r");
        assert(journal.records.size() == 1 && radio.sends == 1);
        const auto& incoming = journal.records.front();
        assert(std::string_view(incoming.text.bytes.data(), incoming.text.size) == "TEST 183048");
        assert(std::string_view(incoming.aprs_message_id.bytes.data(), incoming.aprs_message_id.size) == "01");
        assert(std::string_view(reinterpret_cast<const char*>(radio.tx.data() + 16), radio.tx.size() - 16) == ":N0TEST   :ack01");
        receive(":N0TEST-7 :TEST 183048{01");
        assert(journal.records.size() == 1);
        MessageRequest message;
        message.request = 901;
        text(message.recipient.callsign, "N0TEST");
        text(message.text, "TEST 183048");
        message.request_ack = true;
        assert(service.requestMessage(message).admission == Admission::Accepted);
        service.tick();
        radio.events.push_back({1, TxProgress{radio.request.request, 1, TxEvidence::AcceptedByRadio, Error::None}});
        service.tick();
        receive(":N0TEST-7 :ack00002\r\r");
        receive(":N0TEST-7 :ack00\r002");
        receive(":N0TEST-6 :ack00002\r");
        assert(journal.records.back().state == MessageState::WaitingAprsAck);
        receive(":N0TEST-7 :ack00002\r");
        assert(journal.records.back().state == MessageState::AprsAcked);
    }
    {
        Clock smart_clock;
        Radio smart_radio;
        SettingsStore smart_store;
        Journal smart_journal;
        auto& settings = smart_store.value;
        settings.enabled = settings.radio_tx_permitted = true;
        text(settings.local_station.callsign, "N0TEST");
        settings.position.source = PositionSource::LocalGnss;
        settings.position.maximum_fix_age_ms = 5000;
        settings.beacon.automatic_enabled = true;
        settings.beacon.mode = BeaconMode::Smart;
        settings.beacon.minimum_gap_ms = 30000;
        auto& profile = settings.beacon.smart_profiles[0];
        profile.slow_knots = 1;
        profile.fast_knots = 10;
        profile.slow_interval_ms = 600000;
        profile.fast_interval_ms = 60000;
        profile.turn_minimum_knots = 1;
        profile.turn_angle_degrees = 30;
        profile.turn_slope = 0;
        profile.turn_minimum_gap_ms = 30000;
        runtime::Service smart(smart_radio, smart_clock, smart_store, smart_journal);
        assert(smart.initialize() == Error::None);
        runtime::LocalFix fix;
        fix.position.valid = true;
        fix.position.latitude = 25;
        fix.position.longitude = 102;
        fix.position.source.domain = communication::IngressDomain::Local;
        fix.has_speed = fix.has_course = true;
        fix.speed_knots = 10;
        fix.course_degrees = 350;
        auto observe = [&]
        { fix.position.source.observed_at_ms = smart_clock.now; smart.observeLocalFix(fix); };
        auto accepted = [&]
        {
            smart_radio.events.push_back({1, TxProgress{smart_radio.request.request, 1, TxEvidence::AcceptedByRadio, Error::None}});
            smart.tick();
        };
        smart_clock.now += 59999;
        observe();
        smart.tick();
        assert(smart_radio.sends == 0);
        aprs::Snapshot adaptive;
        smart.snapshot(adaptive);
        assert(adaptive.beacon.state == BeaconState::Scheduled && adaptive.beacon.remaining_ms == 1);
        ++smart_clock.now;
        observe();
        smart.tick();
        assert(smart_radio.sends == 1);
        accepted();
        smart_clock.now += 29999;
        fix.course_degrees = 40;
        observe();
        smart.tick();
        assert(smart_radio.sends == 1); // Turn threshold cannot bypass minimum gap.
        ++smart_clock.now;
        fix.speed_knots = 0.5;
        observe();
        smart.tick();
        assert(smart_radio.sends == 1); // Too slow for turn-triggered transmission.
        fix.speed_knots = 10;
        fix.course_degrees = 10; // 350 -> 10 is a 20-degree turn across north.
        observe();
        smart.tick();
        assert(smart_radio.sends == 1);
        fix.course_degrees = 40; // 50 degrees from the last accepted heading.
        observe();
        smart.tick();
        assert(smart_radio.sends == 2);
        smart.tick();
        assert(smart_radio.sends == 2); // One outstanding submission only.
        smart_radio.state.phase = Phase::Fault;
        smart_radio.events.push_back({1, TxProgress{smart_radio.request.request, 1, TxEvidence::OutcomeUnknown, Error::Disconnected}});
        smart.tick();
        smart_clock.now += 300000;
        observe();
        smart.tick();
        assert(smart_radio.sends == 2);
        smart_radio.state.phase = Phase::Receiving;
        smart.tick();
        assert(smart_radio.sends == 3);
        accepted();
        for (unsigned i = 0; i < 10; ++i) smart.tick();
        assert(smart_radio.sends == 3); // No catch-up burst after reconnect.
        smart_radio.state.phase = Phase::Suspended;
        smart_clock.now += 60000;
        observe();
        smart.tick();
        assert(smart_radio.sends == 3);
        smart_radio.state.phase = Phase::Receiving;
        smart.tick();
        assert(smart_radio.sends == 4);
        assert(smart_journal.records.empty());
    }
    {
        // Fixed stations use a real periodic deadline even without a GNSS fix.
        Clock timer;
        timer.now = UINT32_MAX - 500;
        Radio link;
        SettingsStore store;
        Journal journal;
        auto& config = store.value;
        config.enabled = true;
        text(config.local_station.callsign, "N0TEST");
        config.local_station.ssid = 7;
        config.position.source = PositionSource::Manual;
        config.position.manual.configured = true;
        config.position.manual.latitude = 25;
        config.position.manual.longitude = 102;
        config.beacon.automatic_enabled = true;
        config.beacon.mode = BeaconMode::Timed;
        config.beacon.interval_ms = 60000;
        config.beacon.minimum_gap_ms = 90000;
        runtime::Service fixed(link, timer, store, journal);
        assert(fixed.initialize() == Error::None);
        auto status = [&]
        {
            aprs::Snapshot result;
            fixed.snapshot(result);
            return result.beacon;
        };
        fixed.tick();
        assert(status().state == BeaconState::TxDisabled && !status().remaining_ms);
        auto replacement = config;
        replacement.radio_tx_permitted = true;
        assert(fixed.requestSettingsReplace(700, store.revision, replacement).admission == Admission::Accepted);
        fixed.tick();
        assert(status().state == BeaconState::Scheduled && status().remaining_ms == 60000);
        timer.now += 59999; // Wrap the 32-bit clock before the first opportunity.
        fixed.tick();
        assert(status().remaining_ms == 1 && !status().has_last_tx && link.sends == 0);
        ++timer.now;
        fixed.tick();
        assert(status().state == BeaconState::InFlight && status().remaining_ms == 0 && link.sends == 1);
        auto progress = [&](TxEvidence evidence)
        {
            link.events.push_back({1, TxProgress{link.request.request, 1, evidence, Error::None}});
            fixed.tick();
        };
        progress(TxEvidence::WrittenToDevice);
        assert(!status().has_last_tx && status().state == BeaconState::InFlight);
        progress(TxEvidence::AcceptedByRadio);
        assert(status().has_last_tx && status().last_tx == TxEvidence::AcceptedByRadio);
        assert(status().accepted_count == 1 && status().last_tx_age_ms == 0);
        assert(status().remaining_ms == 90000); // Minimum gap dominates the shorter interval.
        timer.now += 70000;
        fixed.tick();
        assert(status().remaining_ms == 20000 && status().last_tx_age_ms == 70000 && link.sends == 1);
        assert(fixed.requestBeacon(701).admission == Admission::Accepted);
        fixed.tick();
        assert(status().state == BeaconState::Pending && status().remaining_ms == 20000);
        timer.now += 20000;
        fixed.tick();
        assert(status().state == BeaconState::InFlight && link.sends == 2);
        progress(TxEvidence::OutcomeUnknown);
        assert(status().last_tx == TxEvidence::OutcomeUnknown && status().accepted_count == 1);
        assert(status().state == BeaconState::Scheduled && status().remaining_ms == 90000);
        timer.now += 90000;
        link.admission = {Admission::Rejected, Error::Busy};
        fixed.tick();
        assert(link.sends == 2 && status().remaining_ms == 90000);
        assert(status().last_tx_age_ms == 90000); // No new transport evidence on rejected admission.
        link.admission = {Admission::Accepted, Error::None};
        timer.now += 90000;
        fixed.tick();
        progress(TxEvidence::ConfirmedOnAir);
        assert(status().last_tx == TxEvidence::ConfirmedOnAir && status().accepted_count == 2);
        replacement.beacon.mode = BeaconMode::Smart;
        assert(fixed.requestSettingsReplace(702, store.revision, replacement).admission == Admission::Accepted);
        fixed.tick();
        assert(status().state == BeaconState::WaitingMotion && !status().remaining_ms);
        replacement.position.manual.configured = false;
        assert(fixed.requestSettingsReplace(703, store.revision, replacement).admission == Admission::Accepted);
        fixed.tick();
        assert(status().state == BeaconState::WaitingPosition && !status().remaining_ms);
        assert(journal.records.empty());
    }
    {
        Clock offline_clock;
        Radio offline_radio;
        SettingsStore offline_store;
        Journal offline_journal;
        offline_store.value.enabled = offline_store.value.radio_tx_permitted = true;
        text(offline_store.value.local_station.callsign, "N0TEST");
        offline_store.value.position.source = PositionSource::Manual;
        offline_store.value.position.manual.configured = true;
        offline_store.value.position.manual.latitude = 25;
        offline_store.value.position.manual.longitude = 102;
        runtime::Service offline(offline_radio, offline_clock, offline_store, offline_journal);
        assert(offline.initialize() == Error::None);
        offline_radio.state.phase = Phase::Fault;
        assert(offline.requestBeacon(900).admission == Admission::Accepted);
        offline_clock.now += 30001;
        offline.tick();
        aprs::Snapshot offline_status;
        offline.snapshot(offline_status);
        assert(offline_status.beacon.state == BeaconState::RadioUnavailable && !offline_status.beacon.remaining_ms);
        assert(offline_radio.sends == 0);
        offline_radio.state.phase = Phase::Receiving;
        offline.tick();
        offline.tick();
        assert(offline_radio.sends == 0); // An expired offline request is not replayed.
        offline.snapshot(offline_status);
        assert(offline_status.beacon.state == BeaconState::Manual);
        assert(offline.requestBeacon(901).admission == Admission::Accepted);
        offline.tick();
        assert(offline_radio.sends == 1);
    }
    {
        Clock beacon_clock;
        Radio beacon_radio;
        SettingsStore beacon_store;
        Journal beacon_journal;
        auto& configured = beacon_store.value;
        configured.enabled = configured.radio_tx_permitted = true;
        text(configured.local_station.callsign, "N0TEST");
        configured.position.source = PositionSource::LocalGnss;
        configured.position.maximum_fix_age_ms = 5000;
        configured.beacon.automatic_enabled = true;
        configured.beacon.mode = BeaconMode::Timed;
        configured.beacon.interval_ms = 30000;
        configured.beacon.minimum_gap_ms = 30000;
        runtime::Service beacons(beacon_radio, beacon_clock, beacon_store, beacon_journal);
        assert(beacons.initialize() == Error::None);
        beacon_clock.now += 30000;
        communication::PositionView fix;
        fix.valid = true;
        fix.stale = true;
        fix.latitude = 25;
        fix.longitude = 102;
        fix.source.domain = communication::IngressDomain::Local;
        fix.source.observed_at_ms = beacon_clock.now;
        beacons.observeLocalFix(fix);
        beacons.tick();
        assert(beacon_radio.sends == 0); // Explicit stale state must override a recent timestamp.
        fix.stale = false;
        fix.entity_kind = communication::AprsEntityKind::Object;
        beacons.observeLocalFix(fix);
        beacons.tick();
        assert(beacon_radio.sends == 0);
        fix.entity_kind = communication::AprsEntityKind::Station;
        fix.station.protocol = communication::Protocol::Aprs;
        beacons.observeLocalFix(fix);
        beacons.tick();
        assert(beacon_radio.sends == 0);
        fix.station = {};
        fix.source.observed_at_ms = beacon_clock.now;
        beacons.observeLocalFix(fix);
        beacons.tick();
        assert(beacon_radio.sends == 1);
        beacon_radio.events.push_back({1, TxProgress{beacon_radio.request.request, 1, TxEvidence::AcceptedByRadio, Error::None}});
        beacons.tick();
        beacon_clock.now += 30000;
        beacons.tick();
        assert(beacon_radio.sends == 1); // Expired GNSS cannot drive another automatic beacon.
        aprs::Snapshot beacon_status;
        beacons.snapshot(beacon_status);
        assert(beacon_status.beacon.state == BeaconState::WaitingPosition && !beacon_status.beacon.remaining_ms);
        fix.source.observed_at_ms = beacon_clock.now;
        fix.source.domain = communication::IngressDomain::Radio;
        fix.source.protocol = communication::Protocol::Aprs;
        beacons.observeLocalFix(fix);
        beacons.tick();
        assert(beacon_radio.sends == 1); // A remote APRS position never becomes our location.
        fix.source.domain = communication::IngressDomain::Local;
        fix.source.protocol = communication::Protocol::Unknown;
        beacons.observeLocalFix(fix);
        beacon_radio.state.phase = Phase::Idle;
        beacons.tick();
        assert(beacon_radio.sends == 1);
        beacon_radio.state.phase = Phase::Receiving;
        beacons.tick();
        assert(beacon_radio.sends == 2 && beacon_journal.records.empty());
        beacon_radio.events.push_back({1, TxProgress{beacon_radio.request.request, 1, TxEvidence::AcceptedByRadio, Error::None}});
        beacons.tick();
        beacon_clock.now += 30000;
        runtime::LocalFix moving;
        fix.source.observed_at_ms = beacon_clock.now;
        moving.position = fix;
        moving.has_speed = moving.has_course = true;
        moving.speed_knots = 7;
        moving.course_degrees = 90;
        beacons.observeLocalFix(moving);
        beacons.tick();
        assert(beacon_radio.sends == 3);
        assert(std::string(beacon_radio.tx.begin(), beacon_radio.tx.end()).find("090/007") != std::string::npos);
        beacon_radio.events.push_back({1, TxProgress{beacon_radio.request.request, 1, TxEvidence::AcceptedByRadio, Error::None}});
        beacons.tick();
        beacon_clock.now += 30000;
        fix.source.observed_at_ms = beacon_clock.now;
        beacons.observeLocalFix(fix);
        beacons.tick();
        assert(beacon_radio.sends == 4);
        assert(std::string(beacon_radio.tx.begin(), beacon_radio.tx.end()).find("090/007") == std::string::npos);
        beacon_radio.events.push_back({1, TxProgress{beacon_radio.request.request, 1, TxEvidence::AcceptedByRadio, Error::None}});
        beacons.tick();
        Settings gates;
        std::uint64_t gate_revision = 0;
        assert(beacons.settings(gates, gate_revision) == Error::None);
        gates.enabled = false;
        assert(beacons.requestSettingsReplace(400, gate_revision, gates).admission == Admission::Accepted);
        assert(beacons.requestBeacon(401).admission == Admission::Rejected);
        beacons.snapshot(beacon_status);
        assert(beacon_status.beacon.state == BeaconState::Disabled && !beacon_status.beacon.remaining_ms);
        beacon_clock.now += 30000;
        fix.source.observed_at_ms = beacon_clock.now;
        beacons.observeLocalFix(fix);
        beacons.tick();
        assert(beacon_radio.sends == 4);
        assert(beacons.settings(gates, gate_revision) == Error::None);
        gates.enabled = true;
        gates.radio_tx_permitted = false;
        assert(beacons.requestSettingsReplace(402, gate_revision, gates).admission == Admission::Accepted);
        assert(beacons.requestBeacon(403).admission == Admission::Rejected);
        beacon_clock.now += 30000;
        fix.source.observed_at_ms = beacon_clock.now;
        beacons.observeLocalFix(fix);
        beacons.tick();
        assert(beacon_radio.sends == 4);
        assert(beacons.settings(gates, gate_revision) == Error::None);
        gates.radio_tx_permitted = true;
        gates.beacon.automatic_enabled = false;
        assert(beacons.requestSettingsReplace(404, gate_revision, gates).admission == Admission::Accepted);
        beacon_clock.now += 60000;
        fix.source.observed_at_ms = beacon_clock.now;
        beacons.observeLocalFix(fix);
        beacons.tick();
        assert(beacon_radio.sends == 4);
        assert(beacons.requestBeacon(405).admission == Admission::Accepted);
        beacons.tick();
        assert(beacon_radio.sends == 5);
    }
    {
        Clock report_clock;
        Radio report_radio;
        SettingsStore report_store;
        Journal report_journal;
        report_store.value.enabled = true;
        text(report_store.value.local_station.callsign, "N0TEST");
        report_store.value.notifications.report_popup_mask = 127;
        runtime::Service reports(report_radio, report_clock, report_store, report_journal);
        assert(reports.initialize() == Error::None);
        report_radio.receive(">report notification test");
        reports.tick();
        aprs::Event event;
        unsigned notices = 0;
        while (reports.pollEvent(event))
            if (const auto* notice = std::get_if<ReportReceived>(&event.value))
            {
                assert(notice->category == 5);
                ++notices;
            }
        assert(notices == 1 && report_journal.records.empty() && report_radio.sends == 0);
        report_radio.receive("<unsupported payload");
        reports.tick();
        notices = 0;
        while (reports.pollEvent(event))
            if (const auto* notice = std::get_if<ReportReceived>(&event.value))
            {
                assert(notice->category == 6);
                ++notices;
            }
        assert(notices == 1 && report_journal.records.empty());
        report_radio.receive("!bad");
        reports.tick();
        while (reports.pollEvent(event)) assert(!std::holds_alternative<ReportReceived>(event.value));
    }
    {
        // Exact AX.25 normalized from the stock-radio RF capture on 2026-12-01.
        Clock captured_clock;
        Radio captured_radio;
        SettingsStore captured_settings;
        captured_settings.value.enabled = true;
        Journal captured_journal;
        runtime::Service captured_service(captured_radio, captured_clock, captured_settings, captured_journal);
        assert(captured_service.initialize() == Error::None);
        const char* hex = "82a0a4a6404060849270a886b07f03f03e544d2052582062656e63682042493854435820303234333439";
        for (std::size_t i = 0; i < std::strlen(hex); i += 2)
            captured_radio.rx.push_back(static_cast<std::uint8_t>(std::stoul(std::string(hex + i, 2), nullptr, 16)));
        RxMetadata metadata;
        metadata.completeness = Completeness::Complete;
        metadata.fcs = FcsEvidence::ReportedCheckedByRadio;
        metadata.source.protocol = communication::Protocol::Aprs;
        metadata.source.domain = communication::IngressDomain::Radio;
        metadata.source.bearer = communication::Bearer::BleGatt;
        metadata.source.session = 7;
        metadata.source.boot_id = 9;
        metadata.source.observed_at_ms = 1000;
        captured_radio.events.push_back({1, RxFrame{{0, 1}, metadata}});
        captured_service.tick();
        communication::ContactView contacts[2];
        PageResult page;
        assert(captured_service.contacts({}, contacts, 2, page) == Error::None && page.written == 1);
        assert(contacts[0].address.protocol == communication::Protocol::Aprs);
        const auto* station = std::get_if<communication::AprsStationId>(&contacts[0].address.value);
        assert(station && station->ssid == 15 && station->callsign.size == 6);
        assert(std::string(station->callsign.bytes.data(), station->callsign.size) == "BI8TCX");
        assert(contacts[0].last_heard.protocol == communication::Protocol::Aprs);
        assert(contacts[0].last_heard.domain == communication::IngressDomain::Radio);
        assert(contacts[0].last_heard.bearer == communication::Bearer::BleGatt);
        assert(contacts[0].last_heard.session == 7 && contacts[0].last_heard.boot_id == 9);
        communication::PositionView positions[2];
        assert(captured_service.stations({}, positions, 2, page) == Error::None && page.written == 0);
        assert(captured_journal.records.empty());
        assert(captured_radio.releases == 1 && captured_radio.sends == 0);
    }
    {
        Clock clock;
        Radio radio;
        SettingsStore store;
        store.value.enabled = store.value.radio_tx_permitted = true;
        text(store.value.local_station.callsign, "N0TEST");
        Journal journal;
        struct Arrivals
        {
            const Journal* journal;
            unsigned count;
        } arrivals{&journal, 0};
        const auto observe = [](void* context, const MessageView& message, const Settings&,
                                const communication::ContactView*, std::size_t)
        {
            auto& seen = *static_cast<Arrivals*>(context);
            assert(message.local_id && message.state == MessageState::Incoming && !message.outgoing);
            assert(!seen.journal->records.empty() && seen.journal->records.back().local_id == message.local_id);
            ++seen.count;
        };
        {
            runtime::Service first(radio, clock, store, journal);
            first.setIncomingObserver(observe, &arrivals);
            assert(first.initialize() == Error::None);
            journal.fail = true;
            radio.receive(":N0TEST   :first{A7");
            first.tick();
            assert(!arrivals.count && !radio.sends && journal.records.empty());
            journal.fail = false;
            radio.receive(":N0TEST   :first{A7");
            first.tick();
            assert(arrivals.count == 1 && radio.sends == 1 && journal.records.size() == 1);
            radio.receive(":N0TEST   :first{A7");
            first.tick();
            assert(arrivals.count == 1 && radio.sends == 2 && journal.records.size() == 1);
        }
        runtime::Service reopened(radio, clock, store, journal);
        reopened.setIncomingObserver(observe, &arrivals);
        assert(reopened.initialize() == Error::None);
        assert(arrivals.count == 1 && journal.records.front().unread);
        const auto key = journal.records.front().conversation;
        assert(reopened.requestMarkRead(90, key).admission == Admission::Accepted);
        radio.receive(":N0TEST   :first{A7");
        reopened.tick();
        assert(arrivals.count == 1 && radio.sends == 3 && !journal.records.front().unread);
        radio.receive(":N0TEST   :different{A7");
        reopened.tick();
        assert(arrivals.count == 1 && radio.sends == 3 && journal.records.size() == 1);
        radio.receive(":N0TEST   :next{A8");
        reopened.tick();
        assert(arrivals.count == 2 && radio.sends == 4 && journal.records.size() == 2);
    }
    Clock clock;
    Radio radio;
    SettingsStore store;
    Journal journal;
    runtime::Service service(radio, clock, store, journal);
    assert(service.initialize() == Error::None);
    Settings config;
    std::uint64_t revision;
    service.settings(config, revision);
    config.enabled = true;
    text(config.local_station.callsign, "N0TEST");
    config.local_station.ssid = 1;
    assert(service.requestSettingsReplace(1, 0, config).admission == Admission::Accepted);
    radio.receive(":N0TEST-1 :hello{A1");
    service.tick();
    assert(journal.records.size() == 1);
    assert(radio.sends == 0);
    assert(radio.releases == 1);
    radio.receive(":N0TEST-1 :hello{A1");
    service.tick();
    assert(journal.records.size() == 1);
    radio.receive(":N0TEST-1 :truncated{A2", Completeness::PossiblyTruncated);
    service.tick();
    assert(journal.records.size() == 1);
    service.settings(config, revision);
    config.radio_tx_permitted = true;
    assert(service.requestSettingsReplace(2, revision, config).admission == Admission::Accepted);
    journal.fail = true;
    radio.receive(":N0TEST-1 :persist first{B1");
    service.tick();
    assert(radio.sends == 0);
    journal.fail = false;
    radio.receive(":N0TEST-1 :persist first{B1");
    service.tick();
    assert(journal.records.size() == 2);
    assert(radio.sends == 1);
    radio.receive("!4903.50N/07201.75W>test");
    service.tick();
    communication::PositionView positions[4];
    PageResult page;
    assert(service.stations({}, positions, 4, page) == Error::None);
    assert(page.written == 1);
    assert(positions[0].valid && positions[0].source.protocol == communication::Protocol::Aprs);
    MessageRequest send;
    send.request = 10;
    text(send.recipient.callsign, "N0CALL");
    send.recipient.ssid = 7;
    text(send.text, "hello back");
    assert(service.requestMessage(send).admission == Admission::Accepted);
    service.tick();
    assert(radio.sends == 2);
    assert(journal.records.back().state == MessageState::Sending);
    radio.events.push_back({1, TxProgress{radio.request.request, 1, TxEvidence::AcceptedByRadio, Error::None}});
    service.tick();
    assert(journal.records.back().state == MessageState::WaitingAprsAck);
    const auto& id = journal.records.back().aprs_message_id;
    std::string ack = ":N0TEST-1 :ack" + std::string(id.bytes.data(), id.size);
    radio.receive(ack);
    service.tick();
    assert(journal.records.back().state == MessageState::AprsAcked);
    SettingsIssue issue;
    config.internet.enabled = true;
    assert(service.validateSettings(config, issue) != Error::None);
    config.internet.enabled = false;
    service.settings(config, revision);
    config.position.source = PositionSource::Manual;
    config.position.manual.configured = true;
    config.position.manual.latitude = 31.2;
    config.position.manual.longitude = 121.5;
    service.requestSettingsReplace(3, revision, config);
    assert(service.requestBeacon(40).admission == Admission::Accepted);
    service.tick();
    assert(radio.sends == 3);
    {
        // Reconstruct the service after a process exit, using only durable facts.
        Journal recovered;
        const MessageState before[] = {MessageState::Queued, MessageState::Sending,
                                       MessageState::WaitingAprsAck, MessageState::SubmittedToRadio,
                                       MessageState::AprsAcked, MessageState::Incoming};
        const MessageState after[] = {MessageState::Paused, MessageState::OutcomeUnknown,
                                      MessageState::OutcomeUnknown, MessageState::SubmittedToRadio,
                                      MessageState::AprsAcked, MessageState::Incoming};
        for (const auto state : before)
        {
            MessageView message;
            message.state = state;
            message.outgoing = state != MessageState::Incoming;
            assert(recovered.append(message) == Error::None);
        }
        Radio restarted_radio;
        runtime::Service restarted(restarted_radio, clock, store, recovered);
        assert(restarted.initialize() == Error::None);
        for (std::size_t i = 0; i < recovered.records.size(); ++i)
            assert(recovered.records[i].state == after[i]);
        Journal unavailable;
        MessageView interrupted;
        interrupted.state = MessageState::Sending;
        interrupted.outgoing = true;
        assert(unavailable.append(interrupted) == Error::None);
        unavailable.fail = true;
        runtime::Service failed_recovery(restarted_radio, clock, store, unavailable);
        assert(failed_recovery.initialize() == Error::StorageUnavailable);
        assert(unavailable.records.front().state == MessageState::Sending);
        assert(restarted_radio.sends == 0);
        restarted.tick();
        assert(restarted_radio.sends == 0);
        runtime::Service second_restart(restarted_radio, clock, store, recovered);
        assert(second_restart.initialize() == Error::None);
        for (std::size_t i = 0; i < recovered.records.size(); ++i)
            assert(recovered.records[i].state == after[i]);
    }
    std::cout << "APRS parsing, durable-before-ACK, dedup, truncation, typed station positions, message radio-vs-APRS evidence and manual beacon tests passed\n";
}
