// Ordinary sender controls. NVS, UTC, interfaces and X25519 have explicit
// native ports; sender bodies, provider, signing, postage and carrier owners
// are production code. No allocation failure or pressure injection is used.
#include <nvs.h>

namespace platform::esp::arduino_common::storage
{
chat::infra::EspNvsLxmfTickets& lxmf_ticket_provider()
{
    static chat::infra::EspNvsLxmfTickets provider{1, {[](void*) noexcept
                                                       { return double(fixture_epoch); },
                                                       nullptr, nullptr, nullptr}};
    return provider;
}
} // namespace platform::esp::arduino_common::storage

namespace f02
{
using Provider = chat::infra::EspNvsLxmfTickets;
using Phase = Adapter::DeliveryContinuation::Phase;
using Buffer = chat::lxmf::runtime::ResourcePayloadBuffer;
using Lease = chat::lxmf::runtime::ResourceAdmissionLease;
using CostState = chat::ReticulumDeliveryStampCostState;
static Provider& provider() { return platform::esp::arduino_common::storage::lxmf_ticket_provider(); }
static void service()
{
    unsigned steps = 0;
    while (provider().pending())
    {
        check(provider().serviceOne());
        check(++steps < 256);
    }
}
static void resetStore()
{
    provider().stop();
    chat::LxmfTicketResult stopped;
    while (provider().takeResult(stopped))
    {
    }
    nvs_port::reset();
    fixture_epoch = 1794441600;
    clock_ms = 1000;
    provider().resume();
    service();
    chat::LxmfTicketResult result;
    while (provider().takeResult(result))
    {
    }
    check(provider().accepting());
}
static void setup(Adapter& adapter)
{
    bind(adapter);
    adapter.config_.tx_enabled = true;
    check(adapter.bindDeliveryTickets());
}
static chat::LxmfDeliveryTicket ticket(Adapter& adapter, const chat::lxmf::runtime::PeerInfo& recipient)
{
    chat::LxmfDeliveryTicket value;
    std::copy_n(adapter.identity_.destinationHash(), 16, value.key.local_source.begin());
    std::copy_n(recipient.destination_hash, 16, value.key.remote_destination.begin());
    value.expires_s = fixture_epoch + 100;
    value.bytes.fill(0x62);
    return value;
}
static void remember(Adapter& adapter, const chat::LxmfDeliveryTicket& value)
{
    check(adapter.delivery_tickets_.observeAuthenticated(value) == chat::LxmfTicketAdmission::Queued);
    check(nvs_port::commits == 0); // Queued is not a durable write.
    service();
    adapter.pumpDeliveryPostage();
    check(adapter.delivery_tickets_.statistics().writes_committed == 1);
}
static void pump(Adapter& adapter, unsigned turns = 1600)
{
    for (unsigned turn = 0; turn < turns && adapter.delivery_.phase != Phase::Transferred &&
                            adapter.delivery_.phase != Phase::Idle;
         ++turn)
    {
        adapter.pumpDeliveryPostage();
        service();
    }
}
static const Buffer* retained(Adapter& adapter)
{
    if (adapter.network_link_.has_payload) return &adapter.network_link_.deferred.payload;
    const Buffer* result = nullptr;
    adapter.link_manager_.forEachSession([&](const auto& session)
                                         {
        for (const auto& value : session.deferred_payloads)
            if (adapter.matchesDeliveryPayload(value.payload, value.message_id)) result = &value.payload; });
    return result;
}
static auto& busySession(Adapter& adapter, const chat::lxmf::runtime::PeerInfo& recipient)
{
    uint8_t id[16]{};
    id[0] = 0x76;
    chat::lxmf::runtime::LinkSessionSpec spec;
    spec.link_id = id;
    spec.remote_destination_hash = recipient.destination_hash;
    spec.state = Adapter::LinkState::Active;
    spec.destination = Adapter::LocalDestinationKind::Delivery;
    spec.now_ms = clock_ms;
    auto* session = adapter.link_manager_.openSession(12, spec);
    check(session != nullptr);
    chat::lxmf::runtime::DeferredLinkPayload custom;
    custom.payload.assign(110, 0x5a);
    custom.message_id = 0x9876;
    check(adapter.link_manager_.appendDeferredPayload(*session, std::move(custom)) != nullptr);
    return *session;
}
static std::vector<uint8_t> incoming(Adapter& adapter, const chat::lxmf::LxmfIdentity& remote, bool binary = true)
{
    // Canonical array4: timestamp, title, content, FIELD_TICKET(expiry,bin16).
    const uint32_t expiry = fixture_epoch + 100;
    std::vector<uint8_t> packed{0x94, 0xce, 0x6a, 0xf5, 0x02, 0x00, 0xa0, 0xa1, 'x',
                                0x81, 0x0c, 0x92, 0xce, uint8_t(expiry >> 24), uint8_t(expiry >> 16),
                                uint8_t(expiry >> 8), uint8_t(expiry)};
    if (binary)
    {
        packed.push_back(0xc4);
        packed.push_back(16);
    }
    else packed.push_back(0xb0); // Same bytes as a string must not be admitted.
    packed.insert(packed.end(), 16, 0x62);
    std::vector<uint8_t> signed_part(packed.size() + 64), wire(packed.size() + 96);
    size_t signed_size = signed_part.size(), size = wire.size();
    uint8_t hash[32]{}, signature[64]{};
    check(chat::lxmf::buildSignedPart(adapter.identity_.destinationHash(), remote.destinationHash(), packed.data(), packed.size(),
                                      signed_part.data(), &signed_size, hash));
    check(remote.sign(signed_part.data(), signed_size, signature));
    check(chat::lxmf::packMessage(adapter.identity_.destinationHash(), remote.destinationHash(), signature, packed.data(), packed.size(), wire.data(), &size));
    wire.resize(size);
    return wire;
}
static bool receive(Adapter& adapter, const std::vector<uint8_t>& wire)
{
    uint8_t hash[32]{};
    bool awaiting = false;
    return adapter.acceptVerifiedEnvelopeForDestination(adapter.identity_.destinationHash(), {}, false, true,
                                                        wire.data(), wire.size(), nullptr, 0, hash, &awaiting, nullptr);
}
static void selectionAndCapacity()
{
    // Explicit None and unknown both preserve the original unstamped envelope.
    for (const auto state : {CostState::Unknown, CostState::AdvertisedNone})
    {
        resetStore();
        {
            Adapter adapter;
            setup(adapter);
            chat::lxmf::LxmfIdentity remote;
            auto& recipient = peer(adapter, remote);
            route(adapter, recipient.destination_hash);
            recipient.delivery_stamp_cost = {fixture_epoch + 20, 0, state};
            const auto result = adapter.sendTextDetailed(chat::ChannelId::PRIMARY, "ordinary", 0, 42);
            check(result.ok && adapter.delivery_.phase == Phase::WaitingProvider && adapter.interfaces_.frames.empty());
            check(Lease::reservedBytes() == Adapter::kDeliveryPayloadReservation + Adapter::kDeliveryMetadataReservation + Adapter::kDeliveryTransientMetadataReservation);
            pump(adapter);
            const auto* payload = retained(adapter);
            check(payload && payload->at(96) == 0x94 && !adapter.delivery_.pow_mode && !adapter.delivery_.ticket_mode);
            adapter.resetDeliveryPostage(false);
            check(adapter.delivery_waiting_.capacity() == 0 && !adapter.delivery_admission_.active());
            check(adapter.delivery_metadata_admission_.active() && Lease::reservedBytes() == Adapter::kDeliveryMetadataReservation);
        }
        check(Lease::reservedBytes() == 0);
    }
    // A live ticket wins over a future nonzero advertised cost; no PoW fallback.
    resetStore();
    {
        Adapter adapter;
        setup(adapter);
        chat::lxmf::LxmfIdentity remote;
        auto& recipient = peer(adapter, remote);
        route(adapter, recipient.destination_hash);
        recipient.delivery_stamp_cost = {fixture_epoch + 20, 832, CostState::AdvertisedCostQ8};
        remember(adapter, ticket(adapter, recipient));
        check(adapter.sendTextDetailed(chat::ChannelId::PRIMARY, "ticket", 0, 42).ok);
        pump(adapter);
        const auto* payload = retained(adapter);
        check(payload && payload->at(96) == 0x95 && adapter.delivery_.ticket_mode && !adapter.delivery_.pow_mode);
        check(payload->at(payload->size() - 18) == 0xc4 && payload->at(payload->size() - 17) == 16);
    }
    check(Lease::reservedBytes() == 0);
    // The same future cost without a ticket fails after recall, once.
    resetStore();
    {
        Adapter adapter;
        setup(adapter);
        chat::lxmf::LxmfIdentity remote;
        auto& recipient = peer(adapter, remote);
        route(adapter, recipient.destination_hash);
        recipient.delivery_stamp_cost = {fixture_epoch + 20, 832, CostState::AdvertisedCostQ8};
        check(adapter.sendTextDetailed(chat::ChannelId::PRIMARY, "no-ticket", 0, 42).ok);
        pump(adapter);
        check(adapter.delivery_.phase == Phase::Idle && adapter.delivery_notifier_.failed_count == 1 && adapter.interfaces_.frames.empty());
        adapter.pumpDeliveryPostage();
        check(adapter.delivery_notifier_.failed_count == 1);
    }
}
static void busyAndLateGuards()
{
    resetStore();
    {
        Adapter adapter;
        setup(adapter);
        chat::lxmf::LxmfIdentity remote;
        auto& recipient = peer(adapter, remote);
        auto& session = busySession(adapter, recipient);
        const auto* custom = session.deferred_payloads.front().payload.data();
        check(adapter.sendTextDetailed(chat::ChannelId::PRIMARY, "busy", 0, 42).ok);
        pump(adapter);
        check(adapter.delivery_.phase == Phase::Postage && adapter.delivery_postage_.result() == Adapter::DeliveryOwner::Result::Ready && adapter.interfaces_.frames.empty());
        check(session.deferred_payloads.size() == 1 && session.deferred_payloads.front().payload.data() == custom);
        const auto current_message = adapter.delivery_.binding.message;
        check(adapter.sendTextDetailed(chat::ChannelId::PRIMARY, "second", 0, 42).failure == chat::MeshOperationFailure::Busy);
        check(adapter.delivery_.binding.message == current_message);
        session.deferred_payloads.clear();
        session.state = Adapter::LinkState::Pending;
        pump(adapter);
        check(retained(adapter) && adapter.delivery_.phase == Phase::Transferred);
        session.state = Adapter::LinkState::Active;
        session.mdu = 1;
        session.outgoing_resources.emplace_back();
        const auto* allocation = retained(adapter)->data();
        adapter.flushDeferredLinkPayloads(session);
        check(retained(adapter) && retained(adapter)->data() == allocation && adapter.interfaces_.frames.empty());
        ++adapter.network_config_generation_;
        adapter.pumpDeliveryPostage();
        check(adapter.delivery_.phase == Phase::Idle && session.deferred_payloads.empty() && adapter.delivery_notifier_.failed_count == 1);
        check(session.outgoing_resources.size() == 1); // Unrelated carrier is preserved.
        check(Lease::reservedBytes() == Adapter::kDeliveryMetadataReservation);
    }
    for (const bool ticket_mode : {true, false})
    {
        resetStore();
        Adapter adapter;
        setup(adapter);
        chat::lxmf::LxmfIdentity remote;
        auto& recipient = peer(adapter, remote);
        busySession(adapter, recipient);
        if (ticket_mode) remember(adapter, ticket(adapter, recipient));
        else recipient.delivery_stamp_cost = {fixture_epoch, 0, CostState::AdvertisedCostQ8};
        check(adapter.sendTextDetailed(chat::ChannelId::PRIMARY, "expiry", 0, 42).ok);
        pump(adapter);
        check(adapter.delivery_.phase == Phase::Postage && adapter.delivery_.ticket_mode == ticket_mode);
        fixture_epoch += ticket_mode ? 101 : 45U * 24U * 3600U + 1;
        adapter.pumpDeliveryPostage();
        check(adapter.delivery_.phase == Phase::Idle && adapter.delivery_notifier_.failed_count == 1 && adapter.interfaces_.frames.empty());
    }
}
static void observerAndFull()
{
    resetStore();
    {
        Adapter adapter;
        setup(adapter);
        chat::lxmf::LxmfIdentity remote;
        auto& recipient = peer(adapter, remote);
        auto bad_signature = incoming(adapter, remote);
        bad_signature[32] ^= 1;
        check(receive(adapter, bad_signature));
        check(adapter.delivery_tickets_.statistics().remember_admitted == 0);
        check(receive(adapter, incoming(adapter, remote, false)));
        check(adapter.delivery_tickets_.statistics().remember_admitted == 0);
        recipient.identity_hash[0] ^= 1;
        check(receive(adapter, incoming(adapter, remote)));
        check(adapter.delivery_tickets_.statistics().remember_admitted == 0);
        recipient.identity_hash[0] ^= 1;
        check(receive(adapter, incoming(adapter, remote)));
        check(adapter.delivery_tickets_.statistics().remember_admitted == 1 && nvs_port::commits == 0);
        service();
        adapter.pumpDeliveryPostage();
        check(adapter.delivery_tickets_.statistics().writes_committed == 1);
    }
    // The same signed optional field on an unverified author or a GROUP
    // boundary never enters the unicast ticket observer.
    for (const bool group : {false, true})
    {
        resetStore();
        Adapter adapter;
        setup(adapter);
        chat::lxmf::LxmfIdentity remote;
        if (group) peer(adapter, remote);
        const auto wire = incoming(adapter, remote);
        uint8_t hash[32]{};
        bool awaiting = false;
        check(adapter.acceptVerifiedEnvelopeForDestination(adapter.identity_.destinationHash(), {}, group, true,
                                                           wire.data(), wire.size(), nullptr, 0, hash, &awaiting, nullptr));
        check(adapter.delivery_tickets_.statistics().remember_admitted == 0);
    }
    resetStore();
    {
        Adapter adapter;
        setup(adapter);
        chat::lxmf::LxmfIdentity remote;
        peer(adapter, remote);
        auto value = ticket(adapter, *adapter.destination_registry_.findByDestinationHash(remote.destinationHash()));
        check(provider().recall(value.key, {provider().generation(), 1001}) == chat::LxmfTicketAdmission::Queued);
        check(provider().recall(value.key, {provider().generation(), 1002}) == chat::LxmfTicketAdmission::Queued);
        check(receive(adapter, incoming(adapter, remote)));
        check(adapter.delivery_tickets_.statistics().remember_admitted == 0 && adapter.delivery_tickets_.statistics().remember_dropped == 1);
        chat::MeshIncomingText text;
        check(adapter.text_receive_queue_.pop(&text)); // Optional ticket Full keeps ordinary delivery.
    }
}
static void fullDestinationAndRatchet()
{
    resetStore();
    {
        Adapter adapter;
        setup(adapter);
        chat::lxmf::LxmfIdentity first, second;
        peer(adapter, first);
        auto& desired = peer(adapter, second); // Same shortened NodeID.
        route(adapter, desired.destination_hash);
        const auto destination = chat::makeReticulumPeerIdentity(second.destinationHash(), second.identityHash());
        check(adapter.sendTextToReticulumDestination(chat::ChannelId::PRIMARY, "full destination", 0, destination).ok);
        check(!std::memcmp(adapter.delivery_.binding.destination.data(), second.destinationHash(), 16));
        pump(adapter);
        const auto* payload = retained(adapter);
        check(payload && !std::memcmp(payload->data(), second.destinationHash(), 16));
    }
    for (const bool invalid : {false, true})
    {
        resetStore();
        Adapter adapter;
        setup(adapter);
        chat::lxmf::LxmfIdentity remote;
        auto& recipient = peer(adapter, remote);
        route(adapter, recipient.destination_hash);
        check(adapter.sendTextDetailed(chat::ChannelId::PRIMARY, std::string(200, 'r') + " current ratchet", 0, 42).ok);
        adapter.pumpDeliveryPostage();
        adapter.pumpDeliveryPostage();
        service();
        uint8_t ratchet_private[32]{}, ratchet_public[32]{};
        Curve25519::dh1(ratchet_public, ratchet_private);
        recipient.has_ratchet = true;
        std::memcpy(recipient.ratchet_pub, ratchet_public, 32);
        if (invalid)
        {
            // Nonzero low-order X25519 key reaches the real crypto failure;
            // all-zero bytes mean "no usable ratchet" in the existing policy.
            std::memset(recipient.ratchet_pub, 0, 32);
            recipient.ratchet_pub[0] = 1;
        }
        pump(adapter);
        if (invalid)
            check(adapter.interfaces_.frames.empty() && adapter.delivery_notifier_.failed_count == 1);
        else
        {
            check(adapter.interfaces_.frames.size() == 1 && adapter.delivery_notifier_.sent_count == 1);
            const auto frame = parsed(adapter.interfaces_.frames.back());
            uint8_t shared[32]{}, key[r::kDerivedTokenKeySize]{}, plaintext[500]{};
            std::memcpy(shared, frame.payload, 32);
            check(Curve25519::dh2(shared, ratchet_private));
            check(r::hkdfSha256(shared, 32, recipient.identity_hash, 16, nullptr, 0, key, sizeof(key)));
            size_t size = sizeof(plaintext);
            check(r::tokenDecrypt(key, frame.payload + 32, frame.payload_len - 32, plaintext, &size));
            check(size > 80 && !std::memcmp(plaintext, adapter.identity_.destinationHash(), 16));
            emitted["f02_message"] = adapter.interfaces_.frames.back();
            emitted["f02_ratchet_private"] = {ratchet_private, ratchet_private + 32};
            uint8_t public_key[64]{};
            adapter.identity_.combinedPublicKey(public_key);
            emitted["f02_source_public"] = {public_key, public_key + 64};
            remote.combinedPublicKey(public_key);
            emitted["f02_recipient_public"] = {public_key, public_key + 64};
        }
    }
}
static void admissionAndCustomBoundary()
{
    resetStore();
    {
        Lease::ConsumerExtra occupied[3];
        for (unsigned i = 0; i < 3; ++i)
        {
            uint8_t owner[16]{};
            owner[0] = uint8_t(i + 1);
            check(occupied[i].acquire(owner));
        }
        Adapter adapter;
        setup(adapter);
        chat::lxmf::LxmfIdentity remote;
        auto& recipient = peer(adapter, remote);
        route(adapter, recipient.destination_hash);
        check(adapter.sendTextDetailed(chat::ChannelId::PRIMARY, "full slots", 0, 42).failure == chat::MeshOperationFailure::Busy);
        check(adapter.delivery_waiting_.capacity() == 0 && !adapter.delivery_admission_.active());
        for (auto& value : occupied) value.release();
        check(adapter.sendTextDetailed(chat::ChannelId::PRIMARY, "retry", 0, 42).ok);
        pump(adapter);
        check(retained(adapter) != nullptr);
        adapter.resetDeliveryPostage(false);
        // The permanent metadata owner does not retain the first peer's key.
        chat::lxmf::LxmfIdentity second;
        auto& other = peer(adapter, second);
        route(adapter, other.destination_hash);
        check(adapter.sendTextToReticulumDestination(chat::ChannelId::PRIMARY, "next recipient", 0,
                                                     chat::makeReticulumPeerIdentity(second.destinationHash(), second.identityHash()))
                  .ok);
        check(!std::memcmp(adapter.delivery_.binding.destination.data(), second.destinationHash(), 16));
        pump(adapter);
        check(retained(adapter) != nullptr);
    }
    check(Lease::reservedBytes() == 0);
    // Existing custom producers keep their original B carrier and bypass F02.
    resetStore();
    {
        Adapter adapter;
        setup(adapter);
        chat::lxmf::LxmfIdentity remote;
        auto& recipient = peer(adapter, remote);
        route(adapter, recipient.destination_hash);
        uint8_t payload[500]{};
        size_t size = sizeof(payload);
        const uint8_t data[] = {1, 2, 3};
        check(chat::lxmf::encodeCustomDataPayload(fixture_epoch, "", "", "fixture", {data, sizeof(data)}, payload, &size));
        Adapter::OutboundLxmfDispatch dispatch;
        check(adapter.dispatchLxmfPayload(recipient, payload, size, false, &dispatch, false));
        check(adapter.delivery_.phase == Phase::Idle && !adapter.delivery_admission_.active() && adapter.delivery_notifier_.queued_count == 0);
        check(adapter.network_link_.has_payload && adapter.link_manager_.size() == 0);
        check(adapter.sendTextDetailed(chat::ChannelId::PRIMARY, std::string(600, 'x'), 0, 42).failure == chat::MeshOperationFailure::EncodeFailed);
        check(!adapter.delivery_admission_.active() && adapter.delivery_waiting_.capacity() == 0);
    }
}
static void costCacheAndPlainAnnounce()
{
    resetStore();
    std::vector<uint8_t> required, legacy;
    Adapter emitter;
    bind(emitter);
    configuration().stamps.stamp_destinations = true;
    configuration().stamps.destination_value_fp = 0;
    configuration().stamps.link_request_cost_fp = 256;
    bool sent = emitter.sendAnnounce(Adapter::LocalDestinationKind::Delivery, r::PacketContext::None);
    for (unsigned turn = 0; !sent && turn < 32; ++turn)
    {
        emitter.pumpNetworkStampEgress(emitter.fixture_budget);
        sent = emitter.sendAnnounce(Adapter::LocalDestinationKind::Delivery, r::PacketContext::None);
    }
    check(sent);
    required = emitter.interfaces_.frames.back();
    configuration().stamps.stamp_destinations = false;
    check(emitter.sendAnnounce(Adapter::LocalDestinationKind::Delivery, r::PacketContext::None));
    legacy = emitter.interfaces_.frames.back();
    emitted["f02_announce"] = legacy;
    // The codec defines only len-18/c1 as an extension. A c1 elsewhere in
    // valid legacy binary application data must preserve the original path.
    const auto plain = parsed(legacy);
    std::vector<uint8_t> app(22, 0);
    app[0] = 0xc4;
    app[1] = 20;
    app[2] = 0xc1;
    std::vector<uint8_t> body(plain.payload, plain.payload + 148);
    body.insert(body.end(), app.begin(), app.end());
    std::vector<uint8_t> sign_domain(emitter.identity_.destinationHash(), emitter.identity_.destinationHash() + 16);
    sign_domain.insert(sign_domain.end(), body.begin(), body.begin() + 84);
    sign_domain.insert(sign_domain.end(), app.begin(), app.end());
    check(emitter.identity_.sign(sign_domain.data(), sign_domain.size(), body.data() + 84));
    legacy.resize(500);
    size_t size = legacy.size();
    check(r::buildHeader1Packet(r::PacketType::Announce, r::DestinationType::Single, r::PacketContext::None, false,
                                emitter.identity_.destinationHash(), body.data(), body.size(), legacy.data(), &size));
    legacy.resize(size);
    for (unsigned mode = 0; mode < 3; ++mode)
    {
        Adapter adapter;
        bind(adapter);
        auto& recipient = peer(adapter, emitter.identity_);
        auto& path = route(adapter, recipient.destination_hash);
        auto wire = mode == 2 ? legacy : required;
        if (mode == 1) wire.back() |= 0x80; // Existing codec's UnknownFormat.
        std::memcpy(path.cached_announce, wire.data(), wire.size());
        path.cached_announce_len = wire.size();
        r::NetworkLinkKeyView keys;
        const auto result = adapter.prepareNetworkLinkKeys(recipient.destination_hash, Adapter::LocalDestinationKind::Delivery, &recipient, keys);
        if (mode < 2)
        {
            check(result == r::NetworkEgressState::Pending);
            r::NetworkLinkKeyView unavailable;
            check(!adapter.network_stamp_egress_.linkKeys(recipient.destination_hash, clock_ms, unavailable));
            check(keys.signing_private == nullptr);
        }
        else
        {
            check(result == r::NetworkEgressState::Pending); // Curve owner still has one bounded turn.
            adapter.pumpNetworkStampEgress(adapter.fixture_budget);
            check(adapter.prepareNetworkLinkKeys(recipient.destination_hash, Adapter::LocalDestinationKind::Delivery, &recipient, keys) == r::NetworkEgressState::Ready);
            check(keys.signing_private != nullptr);
        }
    }
}
} // namespace f02
static int f02SenderControls(const char* output_path)
{
    f02::selectionAndCapacity();
    f02::busyAndLateGuards();
    f02::observerAndFull();
    f02::fullDestinationAndRatchet();
    f02::admissionAndCustomBoundary();
    f02::costCacheAndPlainAnnounce();
    f02::provider().stop();
    check(f02::Lease::reservedBytes() == 0);
    if (output_path)
    {
        std::ofstream output(output_path);
        output << '{';
        bool first = true;
        constexpr char digits[] = "0123456789abcdef";
        for (const auto& frame : emitted)
        {
            if (!first) output << ',';
            first = false;
            output << '"' << frame.first << "\":\"";
            for (uint8_t byte : frame.second) output << digits[byte >> 4] << digits[byte & 15];
            output << '"';
        }
        output << '}';
        check(bool(output));
    }
    std::cout << "ESP actual F02 ordinary controls=" << checks << '\n';
    return 0;
}
