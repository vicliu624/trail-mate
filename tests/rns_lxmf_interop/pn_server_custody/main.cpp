#include "server_fixture.inc"

#if 1 // Keep the generated adapter declaration before its explicit business port.
#include "business_ports.h"
#include "chat/infra/lxmf/lxmf_msgpack.h"
#include "chat/infra/lxmf/lxmf_postage_sha256.h"
#include "chat/infra/store/ram_store.h"
#include "platform/esp/arduino_common/storage/sd_card_runtime.h"
#endif
#include <unistd.h>
using namespace chat;
using namespace chat::lxmf;
namespace sd = platform::esp::arduino_common::storage;
using Bytes = std::vector<uint8_t>;
static size_t checks = 0;
static void require(bool value, const char* reason)
{
    ++checks;
    if (!value) throw std::runtime_error(reason);
}
static Bytes batch(const std::vector<Bytes>& items)
{
    Bytes out(65536);
    size_t size = out.size();
    require(encodePropagationBatch(1794441600., items, out.data(), &size), "encode batch");
    out.resize(size);
    return out;
}
static Bytes opaque(const uint8_t dest[16], uint8_t tag, uint8_t stamp = 0x44)
{
    Bytes out(160, stamp);
    std::memcpy(out.data(), dest, 16);
    for (size_t i = 16; i < 128; ++i) out[i] = uint8_t(tag + i);
    return out;
}
static Bytes encryptIdentity(LxmfAdapter& adapter, const Bytes& plain)
{
    uint8_t pub[32], priv[32], secret[32], key[64], iv[16]{};
    Curve25519::dh1(pub, priv);
    std::memcpy(secret, adapter.identity_.encryptionPublicKey(), 32);
    require(Curve25519::dh2(secret, priv), "identity DH");
    require(reticulum::hkdfSha256(secret, 32, adapter.identity_.identityHash(), 16, nullptr, 0, key, 64), "identity KDF");
    Bytes out(plain.size() + 128);
    std::memcpy(out.data(), pub, 32);
    size_t size = out.size() - 32;
    require(reticulum::tokenEncrypt(key, iv, plain.data(), plain.size(), out.data() + 32, &size), "identity token");
    out.resize(size + 32);
    return out;
}
static Bytes packet(LxmfAdapter& adapter, runtime::LinkSession& session, const Bytes& plain, bool direct)
{
    Bytes encrypted;
    uint8_t destination[16];
    if (direct)
    {
        encrypted = encryptIdentity(adapter, plain);
        adapter.localDestinationHash(runtime::LocalDestinationKind::Propagation, destination);
    }
    else
    {
        encrypted.resize(plain.size() + 128);
        size_t size = encrypted.size();
        uint8_t iv[16]{};
        require(reticulum::tokenEncrypt(session.derived_key, iv, plain.data(), plain.size(), encrypted.data(), &size), "link token");
        encrypted.resize(size);
        std::memcpy(destination, session.link_id, 16);
    }
    Bytes wire(500);
    size_t size = wire.size();
    require(reticulum::buildHeader1Packet(reticulum::PacketType::Data,
                                          direct ? reticulum::DestinationType::Single : reticulum::DestinationType::Link,
                                          reticulum::PacketContext::None, false, destination, encrypted.data(), encrypted.size(), wire.data(), &size),
            "wire packet");
    wire.resize(size);
    return wire;
}
static std::array<uint8_t, 32> observed_packet_hash{};
static Bytes observed_wire_packet;
static bool receiveRaw(LxmfAdapter& adapter, runtime::LinkSession& session, const Bytes& wire,
                       bool direct = false, bool enforce_packet_filter = false)
{
    reticulum::ParsedPacket parsed;
    require(reticulum::parsePacket(wire.data(), wire.size(), &parsed), "parse receive");
    reticulum::computePacketHash(wire.data(), wire.size(), observed_packet_hash.data());
    observed_wire_packet = wire;
    // Same actual PathManager gate that precedes dispatch in processPacket.
    // Normal failure/retry controls opt into this gate over identical bytes.
    if (enforce_packet_filter && adapter.path_manager_.isDuplicatePacket(observed_packet_hash.data())) return false;
    adapter.path_manager_.rememberPacket(observed_packet_hash.data(), millis(), 96);
    return direct ? adapter.handleDataPacket(wire.data(), wire.size(), parsed) : adapter.handleLinkDataPacket(session, wire.data(), wire.size(), parsed);
}
static bool receive(LxmfAdapter& adapter, runtime::LinkSession& session, const Bytes& plain, bool direct = false)
{
    const auto wire = packet(adapter, session, plain, direct);
    return receiveRaw(adapter, session, wire, direct);
}
static runtime::LinkSession* open(LxmfAdapter& adapter)
{
    uint8_t id[16];
    for (size_t i = 0; i < 16; ++i) id[i] = uint8_t(i + 1);
    runtime::LinkSessionSpec spec;
    spec.link_id = id;
    spec.destination = runtime::LocalDestinationKind::Propagation;
    spec.state = runtime::LinkState::Active;
    spec.interface_id = 1;
    spec.now_ms = clock_ms;
    auto* session = adapter.link_manager_.openSession(12, spec);
    require(session && session->incarnation, "real incarnation");
    for (size_t i = 0; i < 64; ++i) session->derived_key[i] = uint8_t(i);
    session->propagation_offer_validated = false;
    return session;
}
static void pump(LxmfAdapter& adapter, size_t limit = 800)
{
    for (size_t i = 0; i < limit && adapter.pending_propagation_.live; ++i)
    {
        ++clock_ms;
        adapter.pumpPropagationCustody();
    }
}
static size_t proofs(const LxmfAdapter& adapter)
{
    size_t count = 0;
    for (const auto& frame : adapter.interfaces_.frames)
    {
        reticulum::ParsedPacket p;
        require(reticulum::parsePacket(frame.data(), frame.size(), &p), "parse proof");
        if (p.packet_type == reticulum::PacketType::Proof) ++count;
    }
    return count;
}
static size_t retained(const uint8_t dest[16])
{
    runtime::PropagationServerGuard guard;
    require(bool(guard), "custody lock");
    auto* storage = guard.prepare();
    require(storage, "custody ready");
    uint32_t cursor = 0;
    size_t count = 0;
    require(storage->store->list(dest, cursor, storage->scratch->records.data(), 32, count) == PropagationCustodyResult::Ok, "custody list");
    return count;
}
static Bytes observed_resource_data;
static std::array<uint8_t, 4> observed_resource_nonce{};
static uint32_t observed_resource_start = 0;
static bool resourceReceive(LxmfAdapter& adapter, runtime::LinkSession& session, const Bytes& data, bool invalid_original = false,
                            Bytes* last_part = nullptr)
{
    resource_diagnostics = true;
    adapter.interfaces_.frames.clear();
    static uint8_t attempt = 0;
    uint8_t random[4] = {3, 1, 4, 1}, hash[32], maphash[32], original[32]{};
    random[3] = ++attempt;
    require(reticulum::fullHashJoined(data.data(), data.size(), random, 4, hash), "resource hash");
    std::memcpy(original, hash, 32); // Single-segment original is this exact Resource hash.
    if (invalid_original) std::memset(original, 0, 32);
    Bytes stream(4, 0x44);
    stream.insert(stream.end(), data.begin(), data.end());
    Bytes wire(stream.size() + 128);
    size_t size = wire.size();
    uint8_t iv[16]{};
    require(reticulum::tokenEncrypt(session.derived_key, iv, stream.data(), stream.size(), wire.data(), &size), "resource token");
    wire.resize(size);
    const size_t cap = session.mtu - reticulum::kPacketHeader2Size - 1U, parts = (wire.size() + cap - 1) / cap;
    Bytes hashmap;
    for (size_t pos = 0; pos < wire.size(); pos += cap)
    {
        require(reticulum::fullHashJoined(wire.data() + pos, std::min(cap, wire.size() - pos), random, 4, maphash), "part hash");
        hashmap.insert(hashmap.end(), maphash, maphash + 4);
    }
    Bytes adv(500);
    size = adv.size();
    const size_t map_capacity = resourceHashmapSegmentCapacity(session.mdu);
    require(encodeResourceAdvertisement(wire.size(), data.size(), parts, hash, random, original, 1, 1, nullptr, 0,
                                        1, hashmap.data(), std::min(hashmap.size(), map_capacity * 4), adv.data(), &size),
            "resource advert encode");
    require(adapter.handleLinkResourceAdvertisement(session, adv.data(), size), "actual resource advertisement");
    if (invalid_original || data.size() > runtime::kEspResourceDataLimit)
    {
        require(!adapter.link_manager_.findIncomingResource(session, hash) && !adapter.pending_propagation_.live &&
                    proofs(adapter) == 0 && runtime::ResourceAdmissionLease::reservedBytes() == 0,
                "invalid original hash rejected without admission or proof");
        resource_diagnostics = false;
        return false;
    }
    require(adapter.link_manager_.findIncomingResource(session, hash) != nullptr, "advertisement created admitted transfer");
    for (size_t offset = map_capacity; offset < parts; offset += map_capacity)
    {
        Bytes update(500);
        std::memcpy(update.data(), hash, 32);
        size_t size = update.size() - 32;
        require(encodeResourceHashmapUpdate(offset / map_capacity, hashmap.data() + offset * 4,
                                            std::min(map_capacity, parts - offset) * 4, update.data() + 32, &size),
                "hashmap update encode");
        require(adapter.handleLinkResourceHashmapUpdate(session, update.data(), size + 32), "actual admitted hashmap update");
    }
    adapter.interfaces_.frames.clear();
    bool handled = false;
    for (size_t pos = 0; pos < wire.size(); pos += cap)
    {
        reticulum::ParsedPacket p;
        p.payload = wire.data() + pos;
        p.payload_len = std::min(cap, wire.size() - pos);
        handled = adapter.handleLinkResourcePart(session, p) || handled;
        if (last_part && pos + cap >= wire.size()) last_part->assign(p.payload, p.payload + p.payload_len);
    }
    resource_diagnostics = false;
    observed_resource_data = data;
    std::memcpy(observed_resource_nonce.data(), random, 4);
    observed_resource_start = clock_ms;
    return handled;
}
static Bytes localItem(LxmfAdapter& adapter, bool invalid_signature = false)
{
    uint8_t seed[32], pub[32], priv[64], combined[64], ihash[32], name[10], source[16];
    for (size_t i = 0; i < 32; ++i) seed[i] = uint8_t(0x30 + i);
    ed25519_create_keypair(pub, priv, seed);
    std::memcpy(combined, adapter.identity_.encryptionPublicKey(), 32);
    std::memcpy(combined + 32, pub, 32);
    reticulum::fullHash(combined, 64, ihash);
    reticulum::computeNameHash("lxmf", "delivery", name);
    reticulum::computeDestinationHash(name, ihash, source);
    std::memcpy(adapter.author.destination_hash, source, 16);
    std::memcpy(adapter.author.identity_hash, ihash, 16);
    std::memcpy(adapter.author.sig_pub, pub, 32);
    adapter.author.node_id = reticulum::nodeIdFromDestinationHash(source);
    adapter.destination_registry_.upsertDestination(source) = adapter.author;
    uint8_t payload[256], signed_part[512], message_hash[32], signature[64], message[512];
    size_t plen = sizeof(payload), slen = sizeof(signed_part), mlen = sizeof(message);
    require(encodeTextPayload(1794441600., "", "PN durable local", payload, &plen), "local text");
    require(buildSignedPart(adapter.identity_.destinationHash(), source, payload, plen, signed_part, &slen, message_hash), "local signed part");
    ed25519_sign(signature, signed_part, slen, pub, priv);
    if (invalid_signature) signature[0] ^= 1;
    require(packMessage(adapter.identity_.destinationHash(), source, signature, payload, plen, message, &mlen), "local envelope");
    auto cipher = encryptIdentity(adapter, Bytes(message + 16, message + mlen));
    Bytes result(adapter.identity_.destinationHash(), adapter.identity_.destinationHash() + 16);
    result.insert(result.end(), cipher.begin(), cipher.end());
    result.resize(result.size() + 32, 0x71);
    return result;
}
static void testLocal(LxmfAdapter& adapter, runtime::LinkSession& session, const std::string& mode)
{
    auto item = localItem(adapter);
    if (mode != "verify")
    {
        require(receive(adapter, session, batch({localItem(adapter, true)}), true), "invalid recipient envelope custody");
        pump(adapter);
        require(proofs(adapter) == 1, "opaque custody does not claim inbox validity");
        adapter.interfaces_.frames.clear();
    }
    if (mode == "seed")
    {
        require(receive(adapter, session, batch({item}), true), "cold seed direct");
        require(proofs(adapter) == 0, "pending direct no proof");
        pump(adapter);
        require(proofs(adapter) == 1, "durable direct proof");
        std::cout << "SEED " << checks << std::endl;
        _exit(0); // Real cold process death after synced custody; no destructors.
    }
    BusinessPort port(adapter);
    trailmate::linux_app::LinuxSqliteChatStore store;
    size_t conversations = 0;
    store.loadConversationPage(0, 0, &conversations);
    ChatModel model;
    ChatService service(model, port, store, MeshProtocol::Reticulum);
    if (mode == "local")
    {
        require(receive(adapter, session, batch({item}), true), "local PN direct receive");
        pump(adapter);
        require(proofs(adapter) == 1, "local custody receipt");
        adapter.pumpPropagationLocalDelivery();
        require(!adapter.local_propagation_.pending_generation && adapter.text_receive_queue_.size() == 0,
                "true without typed receipt does not block local drain");
        clock_ms += 1001;
        adapter.pumpPropagationLocalDelivery();
        require(adapter.text_receive_queue_.size() == 1 && adapter.local_propagation_.pending_generation, "local typed receipt");
        MeshIncomingText rejected;
        require(adapter.text_receive_queue_.pop(&rejected), "pop explicit business rejection");
        adapter.commitIncomingText(rejected, IncomingDeliveryAcceptance::Rejected);
        require(!adapter.local_propagation_.pending_generation && !adapter.local_propagation_.done_count,
                "typed rejection releases local receipt for custody retry");
        const auto retry_queue = [&]()
        {
            for (size_t i = 0; i < 4 && !adapter.text_receive_queue_.size(); ++i)
            {
                clock_ms += 1001;
                adapter.pumpPropagationLocalDelivery();
            }
            require(adapter.text_receive_queue_.size() == 1 && adapter.local_propagation_.pending_generation,
                    "custody requeues after rejected or volatile conclusion");
        };
        retry_queue();
        RamStore ram_store;
        ChatModel ram_model;
        ChatService ram_service(ram_model, port, ram_store, MeshProtocol::Reticulum);
        ram_service.processIncoming();
        adapter.pumpIncomingReceipts(true);
        require(port.volatile_commits == 1 && !adapter.local_propagation_.pending_generation && !adapter.local_propagation_.done_count,
                "actual volatile business acceptance cannot complete local durable receipt");
        retry_queue();
        executeSql("CREATE TRIGGER pn_inbox_failure BEFORE INSERT ON chat_messages BEGIN SELECT RAISE(FAIL,'normal storage failure'); END;");
        service.processIncoming();
        adapter.pumpIncomingReceipts(true);
        require(countRows("chat_messages") == 0 && adapter.local_propagation_.pending_generation &&
                    !adapter.local_propagation_.done_count,
                "failed inbox remains owned by actual deferred business retry");
        clock_ms += 1001;
        adapter.pumpPropagationLocalDelivery();
        require(adapter.text_receive_queue_.size() == 0, "pending business retry is not requeued by custody drain");
        executeSql("DROP TRIGGER pn_inbox_failure;");
    }
    for (size_t i = 0; i < 40 && adapter.local_propagation_.done_count == 0; ++i)
    {
        clock_ms += 1001;
        adapter.pumpPropagationLocalDelivery();
        service.processIncoming();
        adapter.pumpIncomingReceipts(true);
    }
    // A cold replay executes actual inbox dedup again; rows stay one.
    if (mode == "verify")
    {
        clock_ms += 1001;
        adapter.pumpPropagationLocalDelivery();
        service.processIncoming();
        adapter.pumpIncomingReceipts(true);
    }
    require(countRows("chat_messages") == 1 && countRows("chat_reticulum_received_hashes") == 1, "local persisted once");
    require(adapter.local_propagation_.done_count == 1 && !adapter.local_propagation_.pending_generation, "done only after durable");
    for (size_t i = 0; i < 20; ++i)
    {
        clock_ms += 1001;
        adapter.pumpPropagationLocalDelivery();
    }
    require(adapter.text_receive_queue_.size() == 0, "completed local no reinjection");
    require(retained(adapter.identity_.destinationHash()) == 2, "local never erases custody");
}
static std::vector<Bytes> get(LxmfAdapter& adapter, runtime::LinkSession& session,
                              const uint8_t identity[16], const std::vector<Bytes>* wants = nullptr, const std::vector<Bytes>* haves = nullptr,
                              bool authenticated = true)
{
    session.remote_identity_known = authenticated;
    std::memcpy(session.remote_identity_hash, identity, 16);
    DecodedLinkRequest request;
    runtime::propagationServicePathHash(runtime::PropagationServicePath::Get, request.path_hash);
    request.packed_data.resize(4096);
    size_t size = request.packed_data.size();
    require(encodePropagationGetRequestPayload(wants, haves, false, 0, request.packed_data.data(), &size), "get request encode");
    request.packed_data.resize(size);
    const uint8_t request_id[16] = {1};
    require(adapter.handlePropagationRequest(session, request, request_id, 16), "actual service request");
    std::vector<Bytes> result;
    require(decodePropagationMessageListPayload(adapter.last_response.data(), adapter.last_response.size(), &result), "actual service payload");
    return result;
}
static uint32_t offer(LxmfAdapter& adapter, runtime::LinkSession& session, const uint8_t identity[16], const std::vector<Bytes>& items)
{
    session.remote_identity_known = true;
    std::memcpy(session.remote_identity_hash, identity, 16);
    DecodedLinkRequest request;
    runtime::propagationServicePathHash(runtime::PropagationServicePath::Offer, request.path_hash);
    request.packed_data = {0x92, 0xC4, 1, 0x42};
    if (items.size() < 16) request.packed_data.push_back(0x90 | uint8_t(items.size()));
    else request.packed_data.insert(request.packed_data.end(), {0xDC, uint8_t(items.size() >> 8), uint8_t(items.size())});
    for (const auto& item : items)
    {
        uint8_t transient[32];
        reticulum::fullHash(item.data(), item.size() - 32, transient);
        request.packed_data.insert(request.packed_data.end(), {0xC4, 32});
        request.packed_data.insert(request.packed_data.end(), transient, transient + 32);
    }
    const uint8_t id[16] = {1};
    require(adapter.handlePropagationRequest(session, request, id, 16), "actual authenticated Offer response");
    if (adapter.last_response.size() == 1 && adapter.last_response[0] == 0xC2) return 0;
    if (adapter.last_response.size() == 1 && adapter.last_response[0] == 0xC3) return 1;
    msgpack::Reader reader(adapter.last_response.data(), adapter.last_response.size());
    uint64_t result = 0;
    require(reader.unsignedInteger(result) && reader.finished(), "Offer uses standard bool or unsigned code");
    return static_cast<uint32_t>(result);
}
static void authorizeOffer(LxmfAdapter& adapter, runtime::LinkSession& session, const uint8_t identity[16], const std::vector<Bytes>& items)
{
    require(offer(adapter, session, identity, items) == 1 && session.propagation_offer_validated,
            "actual authenticated Offer grants exact bounded IDs");
}
static void checkTypedScope(const uint8_t destination[16], const runtime::LinkSession& session)
{
    runtime::ConsumerAdmissionScope link, local;
    require(!link.acquire(session.link_id, 0, nullptr, 0), "Link cannot use zero incarnation");
    require(link.acquire(session.link_id, session.incarnation, nullptr, 128) && link.ownerCurrent(), "real Link scope current");
    link.token.release();
    require(!link.ownerCurrent(), "released Link scope invalid");
    require(!local.acquireServerLocal(destination, 0, 128), "local cannot use zero reservation");
    require(local.acquireServerLocal(destination, 88, 160) && local.ownerCurrent(), "typed local scope current");
    require(local.link_incarnation == 0 && local.owner_kind == runtime::ConsumerAdmissionScope::OwnerKind::ServerLocal,
            "local does not fabricate Link incarnation");
    local.token.release();
    require(!local.ownerCurrent(), "released local scope invalid");
}
struct RetireAfterPut final : IPropagationCustodyStore
{
    IPropagationCustodyStore& inner;
    bool& live;
    RetireAfterPut(IPropagationCustodyStore& store, bool& current) : inner(store), live(current) {}
    PropagationCustodyResult recover() override { return inner.recover(); }
    PropagationCustodyResult putCommitted(const PropagationCustodyRecord& r, const uint8_t* p) override
    {
        const auto result = inner.putCommitted(r, p);
        live = false; // Explicit owner/policy retirement after a confirmed put.
        return result;
    }
    PropagationCustodyResult list(const uint8_t* d, uint32_t& c, PropagationCustodyRecord* r, size_t n, size_t& count) override
    {
        return inner.list(d, c, r, n, count);
    }
    PropagationCustodyResult read(const PropagationCustodyKey& k, uint32_t o, uint8_t* p, size_t n, size_t& count, PropagationCustodyRecord& r) override
    {
        return inner.read(k, o, p, n, count, r);
    }
    PropagationCustodyResult eraseAuthorized(const PropagationCustodyKey& k) override { return inner.eraseAuthorized(k); }
};
static void checkPostPutRetirement(const Bytes& item)
{
    runtime::PropagationServerGuard guard;
    auto* prepared = guard.prepare();
    require(prepared, "post-put store prepared");
    bool live = true;
    RetireAfterPut retiring(*prepared->store, live);
    auto storage = *prepared;
    storage.store = &retiring;
    postage::PnPostageValidator<postage::SoftwareSha256> validator;
    postage::PnCanonicalView view;
    runtime::PropagationValidationContext validation;
    validation.validator = &validator;
    validation.view = &view;
    validation.binding = {177, 177, 1};
    validation.lease = {&live, [](void* p, const postage::PnPostageBinding&, const uint8_t*, size_t)
                        { return *static_cast<bool*>(p); }};
    runtime::PropagationMessageContext context;
    context.custody = &storage;
    context.validation = &validation;
    runtime::PropagationMessageAcceptance result;
    runtime::PropagationRuntime state;
    bool accepted = false;
    for (size_t i = 0; i < 400; ++i)
    {
        validation.now_ms = ++clock_ms;
        accepted = runtime::planPropagationMessageAcceptance(state, item.data(), item.size(), context, &result);
        if (result.postage_status != postage::PnPostageStatus::Pending) break;
    }
    require(!accepted && !live && result.custody_result == PropagationCustodyResult::Duplicate &&
                result.action == runtime::PropagationMessageAction::Rejected,
            "confirmed durable duplicate after owner retirement cannot become acceptance");
}
static void testRemote(LxmfAdapter& adapter, runtime::LinkSession*& session)
{
    uint8_t dest[16], identity[16];
    std::memset(identity, 0xA8, 16);
    destinationHashForAspect(identity, "delivery", dest);
    checkTypedScope(dest, *session);
    auto first = opaque(dest, 1);
    require(receive(adapter, *session, batch({first})), "link pending admitted");
    require(proofs(adapter) == 0 && adapter.pending_propagation_.live, "link no premature proof");
    const auto active_hash = adapter.pending_propagation_.transport.proof_hash;
    const auto active_token = adapter.pending_propagation_.binding.owner_token;
    const auto* active_bytes = adapter.pending_propagation_.payload.data();
    const auto same_wire = observed_wire_packet;
    require(receiveRaw(adapter, *session, same_wire), "exact live pending retransmission joins owner");
    require(adapter.pending_propagation_.binding.owner_token == active_token &&
                adapter.pending_propagation_.payload.data() == active_bytes &&
                adapter.path_manager_.isDuplicatePacket(active_hash.data()) && proofs(adapter) == 0,
            "live join preserves immutable owner and marker without proof");
    {
        LxmfAdapter foreign_adapter;
        auto* foreign_session = open(foreign_adapter);
        const uint64_t token = adapter.pending_propagation_.binding.owner_token;
        require(!receive(foreign_adapter, *foreign_session, batch({opaque(dest, 2)})), "foreign adapter cannot steal pending owner");
        require(!foreign_adapter.path_manager_.isDuplicatePacket(observed_packet_hash.data()), "busy refusal releases new packet dedup");
        require(adapter.pending_propagation_.binding.owner_token == token && adapter.pending_propagation_.live,
                "foreign unavailable preserves holder");
        require(adapter.path_manager_.isDuplicatePacket(active_hash.data()), "foreign refusal does not clear holder marker");
    }
    pump(adapter);
    require(proofs(adapter) == 1 && retained(dest) == 1, "link durable proof");
    checkPostPutRetirement(first);
    require(retained(dest) == 1, "post-put retirement keeps committed record");
    auto listed = get(adapter, *session, identity);
    require(listed.size() == 1 && listed[0].size() == 32, "recipient scoped list");
    auto fetched = get(adapter, *session, identity, &listed);
    require(fetched.size() == 1 && fetched[0] == Bytes(first.begin(), first.end() - 32), "GET retains exact unstamped canonical blob");
    uint8_t foreign[16];
    std::memset(foreign, 0xA9, 16);
    require(get(adapter, *session, foreign).empty(), "foreign recipient cannot list");
    std::vector<Bytes> empty;
    require(get(adapter, *session, foreign, &empty, &listed).empty() && retained(dest) == 1, "foreign explicit have cannot erase recipient");
    require(get(adapter, *session, identity, &empty, &listed).empty() && retained(dest) == 0, "authenticated explicit have erases");
    require(receive(adapter, *session, batch({first})), "restoring after explicit have");
    pump(adapter);
    require(retained(dest) == 1, "serve/list never erase, explicit have only");
    adapter.interfaces_.frames.clear();
    auto postage_variant = first;
    postage_variant.back() ^= 0x22;
    require(receive(adapter, *session, batch({postage_variant})), "duplicate retry admitted");
    pump(adapter);
    require(proofs(adapter) == 1 && retained(dest) == 1, "canonical durable duplicate");
    for (bool sync_failure : {false, true})
    {
        adapter.interfaces_.frames.clear();
        auto data = batch({opaque(dest, sync_failure ? 3 : 2)});
        require(receive(adapter, *session, data), "failing receive admitted");
        if (sync_failure) sd::test_fail_sync = 1;
        else sd::test_fail_write = 1;
        pump(adapter);
        require(proofs(adapter) == 0 && !adapter.pending_propagation_.live, "storage failure no proof");
        sd::test_fail_sync = sd::test_fail_write = 0;
        require(receive(adapter, *session, data), "storage retry admitted");
        pump(adapter);
        require(proofs(adapter) == 1, "recovered storage retry proof");
    }
    adapter.interfaces_.frames.clear();
    auto two = batch({opaque(dest, 4), opaque(dest, 5)});
    authorizeOffer(adapter, *session, identity, {opaque(dest, 4), opaque(dest, 5)});
    require(receive(adapter, *session, two), "partial batch admitted");
    for (size_t i = 0; i < 400 && !adapter.pending_propagation_.cursor.next; ++i)
    {
        ++clock_ms;
        adapter.pumpPropagationCustody();
    }
    require(adapter.pending_propagation_.cursor.next == 1 && proofs(adapter) == 0, "durable prefix withholds aggregate");
    sd::test_fail_write = 1;
    pump(adapter);
    require(proofs(adapter) == 0 && retained(dest) == 4, "failed suffix preserves committed prefix");
    authorizeOffer(adapter, *session, identity, {opaque(dest, 4), opaque(dest, 5)});
    require(receive(adapter, *session, two), "partial retry admitted");
    pump(adapter);
    require(proofs(adapter) == 1 && retained(dest) == 5, "prefix duplicate resolves aggregate retry");
    adapter.interfaces_.frames.clear();
    require(receive(adapter, *session, batch({opaque(dest, 6)})), "media pending admitted");
    ++sd::test_session;
    pump(adapter);
    require(proofs(adapter) == 0 && !adapter.pending_propagation_.live, "media retirement no proof");
    require(receive(adapter, *session, batch({opaque(dest, 6)})), "media retry admitted");
    pump(adapter);
    require(proofs(adapter) == 1, "media recover exact retry");
    adapter.interfaces_.frames.clear();
    require(receive(adapter, *session, batch({opaque(dest, 18)})), "retire during put admitted");
    sd::test_retire_sync = 3;
    pump(adapter);
    require(proofs(adapter) == 0 && !adapter.pending_propagation_.live, "commit sync media retirement withholds proof");
    require(receive(adapter, *session, batch({opaque(dest, 18)})), "retire during put exact retry");
    pump(adapter);
    require(proofs(adapter) == 1, "post retirement recover duplicate or commit");
    auto post_retire = get(adapter, *session, identity);
    require(post_retire.size() == 7, "committed record preserved through retirement");
    Bytes removed(32);
    reticulum::fullHash(opaque(dest, 18).data(), 128, removed.data());
    std::vector<Bytes> remove{removed};
    require(get(adapter, *session, identity, &empty, &remove).empty() && retained(dest) == 6, "authorized cleanup for quota test");
    adapter.interfaces_.frames.clear();
    require(receive(adapter, *session, batch({opaque(dest, 7)})), "send failure admitted");
    adapter.interfaces_.fail_send = true;
    pump(adapter, 300);
    require(adapter.pending_propagation_.durable && proofs(adapter) == 0, "proof send failure retains owner");
    const uint64_t old = session->incarnation;
    adapter.link_manager_.clear();
    session = open(adapter);
    require(session->incarnation != old, "link incarnation changes on slot reuse");
    adapter.interfaces_.fail_send = false;
    pump(adapter);
    require(proofs(adapter) == 0 && !adapter.pending_propagation_.live, "old proof never reaches new incarnation");
    adapter.interfaces_.frames.clear();
    require(resourceReceive(adapter, *session, batch({opaque(dest, 8)})), "actual resource receive");
    require(proofs(adapter) == 0 && adapter.pending_propagation_.live && runtime::ResourceAdmissionLease::reservedBytes(), "resource pending retains lease");
    pump(adapter);
    require(proofs(adapter) == 1, "resource durable proof");
    adapter.link_manager_.cullResources(*session, millis(), {60000});
    require(runtime::ResourceAdmissionLease::reservedBytes() == 0, "resource admission reclaimed once");
    adapter.interfaces_.frames.clear();
    require(resourceReceive(adapter, *session, batch({opaque(dest, 8)})), "resource duplicate readmission");
    for (size_t i = 0; i < 900 && adapter.pending_propagation_.live; ++i)
    {
        clock_ms += 100;
        adapter.pumpPropagationCustody();
        adapter.link_manager_.cullResources(*session, millis(), {60000});
    }
    require(proofs(adapter) == 1 && retained(dest) == 8, "resource retry exact durable duplicate");
    adapter.link_manager_.cullResources(*session, millis(), {60000});
    require(runtime::ResourceAdmissionLease::reservedBytes() == 0, "duplicate resource releases admission once");
    for (uint8_t tag = 9; tag <= 16; ++tag)
    {
        adapter.interfaces_.frames.clear();
        require(receive(adapter, *session, batch({opaque(dest, tag)})), "fill receive");
        pump(adapter);
        require(proofs(adapter) == 1, "fill durable");
    }
    require(retained(dest) == 16, "store quota full");
    adapter.interfaces_.frames.clear();
    require(receive(adapter, *session, batch({opaque(dest, 17)})), "full receive admitted");
    pump(adapter);
    require(proofs(adapter) == 0 && retained(dest) == 16, "full rejects new no eviction");
    adapter.interfaces_.frames.clear();
    require(resourceReceive(adapter, *session, batch({opaque(dest, 17)})), "full resource receive admitted");
    auto rejected_hash = adapter.pending_propagation_.transport.resource_hash;
    pump(adapter);
    require(proofs(adapter) == 0 && !adapter.pending_propagation_.live &&
                !adapter.link_manager_.findIncomingResource(*session, rejected_hash.data()) &&
                runtime::ResourceAdmissionLease::reservedBytes() == 0,
            "resource terminal failure erases transfer and releases lease");
    size_t recalls = 0;
    for (const auto& frame : adapter.interfaces_.frames)
    {
        reticulum::ParsedPacket p;
        require(reticulum::parsePacket(frame.data(), frame.size(), &p), "parse resource recall");
        if (p.context == static_cast<uint8_t>(reticulum::PacketContext::ResourceRcl)) ++recalls;
    }
    require(recalls == 1 && retained(dest) == 16, "failed resource sends exactly one recall, keeps custody prefix");
    for (bool direct : {false, true})
    {
        adapter.interfaces_.frames.clear();
        auto retry = first;
        retry.back() ^= direct ? 0x14 : 0x13;
        const auto same_retry_wire = packet(adapter, *session, batch({retry}), direct);
        sd::test_ready = false;
        require(!receiveRaw(adapter, *session, same_retry_wire, direct, true), "no SD refuses remote custody");
        const auto refused = observed_packet_hash;
        require(!adapter.path_manager_.isDuplicatePacket(refused.data()), "admission refusal permits identical packet retry");
        sd::test_ready = true;
        require(receiveRaw(adapter, *session, same_retry_wire, direct, true) && observed_packet_hash == refused, "identical raw packet readmitted after storage recovery");
        pump(adapter);
        require(proofs(adapter) == 1 && retained(dest) == 16, "recovered duplicate packet proves durable custody");
    }
}
static void hexBytes(const uint8_t* data, size_t size)
{
    constexpr char digits[] = "0123456789abcdef";
    for (size_t i = 0; i < size; ++i) std::cout << digits[data[i] >> 4] << digits[data[i] & 15];
}
static void emitResourceBridge(const LxmfAdapter& adapter, const char* label)
{
    bool found = false;
    for (const auto& frame : adapter.interfaces_.frames)
    {
        reticulum::ParsedPacket packet;
        require(reticulum::parsePacket(frame.data(), frame.size(), &packet), "bridge frame parse");
        if (packet.packet_type != reticulum::PacketType::Proof ||
            packet.context != static_cast<uint8_t>(reticulum::PacketContext::ResourcePrf)) continue;
        require(!found && packet.payload_len == 64, "one actual complete Resource proof");
        found = true;
        std::cout << "CAPTURE {\"label\":\"" << label << "\",\"proof_elapsed_ms\":"
                  << uint32_t(clock_ms - observed_resource_start) << ",\"rtt_ms\":10,\"poll_interval_ms\":100,\"random_hash_hex\":\"";
        hexBytes(observed_resource_nonce.data(), 4);
        std::cout << "\",\"resource_data_hex\":\"";
        hexBytes(observed_resource_data.data(), observed_resource_data.size());
        std::cout << "\",\"proof_payload_hex\":\"";
        hexBytes(packet.payload, packet.payload_len);
        std::cout << "\",\"wire_frame_hex\":\"";
        hexBytes(frame.data(), frame.size());
        std::cout << "\"}" << std::endl;
    }
    require(found, "actual wire Resource proof observed");
}
static void scheduledPump(LxmfAdapter& adapter, runtime::LinkSession& session, size_t max_polls = 12000)
{
    for (size_t i = 0; i < max_polls && adapter.pending_propagation_.live; ++i)
    {
        clock_ms += 100;
        adapter.pumpPropagationCustody();
        adapter.link_manager_.cullResources(session, millis(), {60000});
    }
}
static void testBounds(LxmfAdapter& adapter, runtime::LinkSession& session)
{
    uint8_t identity[16], dest[16];
    std::memset(identity, 0xB8, 16);
    destinationHashForAspect(identity, "delivery", dest);
    require(!resourceReceive(adapter, session, batch({opaque(dest, 1)}), true), "malformed original is negative control");
    require(!resourceReceive(adapter, session, Bytes(65537, 0x7A)), "Resource cap plus one rejects before admission");
    Bytes large(65522, 0x7A);
    std::memcpy(large.data(), dest, 16);
    for (size_t i = 16; i < large.size() - 32; ++i) large[i] = uint8_t(i + 17);
    clock_ms = UINT32_MAX - 2000;
    const auto large_data = batch({large});
    require(large_data.size() == 65536, "full advertised64KiB batch boundary");
    require(resourceReceive(adapter, session, large_data), "near64KiB actual Resource/HMU receive");
    scheduledPump(adapter, session);
    require(proofs(adapter) == 1 && !adapter.pending_propagation_.live, "near64KiB Resource durable before proof");
    emitResourceBridge(adapter, "near64k");
    require(uint32_t(clock_ms - observed_resource_start) < 35000, "current advertised zero cost fits lowRTT proof window");
    auto ids = get(adapter, session, identity);
    auto fetched = get(adapter, session, identity, &ids);
    require(fetched.size() == 1 && fetched[0] == Bytes(large.begin(), large.end() - 32), "near64KiB exact canonical GET");
    std::vector<Bytes> empty;
    require(get(adapter, session, identity, &empty, &ids).empty() && retained(dest) == 0, "large explicit have frees quota");
    std::vector<Bytes> sixteen;
    for (uint8_t tag = 1; tag <= 16; ++tag) sixteen.push_back(opaque(dest, tag));
    authorizeOffer(adapter, session, identity, sixteen);
    require(resourceReceive(adapter, session, batch(sixteen)), "sixteen unique actual Resource");
    scheduledPump(adapter, session);
    require(proofs(adapter) == 1 && retained(dest) == 16, "sixteen unique all durable");
    emitResourceBridge(adapter, "sixteen");
    require(uint32_t(clock_ms - observed_resource_start) < 35000, "sixteen zero-cost items fit official window");
    auto thirtytwo = sixteen;
    thirtytwo.insert(thirtytwo.end(), sixteen.begin(), sixteen.end());
    ids = get(adapter, session, identity);
    require(get(adapter, session, identity, &empty, &ids).empty() && retained(dest) == 0, "separate32-wire admission starts with free quota");
    authorizeOffer(adapter, session, identity, thirtytwo);
    require(resourceReceive(adapter, session, batch(thirtytwo)), "thirtytwo duplicate actual Resource");
    scheduledPump(adapter, session);
    require(proofs(adapter) == 1 && retained(dest) == 16, "thirtytwo duplicates aggregate all durable");
    emitResourceBridge(adapter, "thirtytwo");
    require(uint32_t(clock_ms - observed_resource_start) < 35000, "thirtytwo zero-cost items fit official window");
    auto overflow = thirtytwo;
    overflow.push_back(sixteen.front());
    require(resourceReceive(adapter, session, batch(overflow)), "oversized batch admitted as Resource");
    scheduledPump(adapter, session);
    require(proofs(adapter) == 0 && !adapter.pending_propagation_.live && retained(dest) == 16 &&
                runtime::ResourceAdmissionLease::reservedBytes() == 0,
            "batch count33 rejects before aggregate proof");
    require(resourceReceive(adapter, session, batch({sixteen.front()})), "resource proof failure admitted");
    adapter.interfaces_.fail_send = true;
    scheduledPump(adapter, session, 1000);
    require(adapter.pending_propagation_.durable && proofs(adapter) == 0, "failed Resource proof retains durable owner");
    adapter.interfaces_.fail_send = false;
    clock_ms = adapter.pending_propagation_.durable_ms + runtime::kPropagationServerProofRetryMs + 1;
    adapter.pumpPropagationCustody();
    require(!adapter.pending_propagation_.live && proofs(adapter) == 0 &&
                runtime::ResourceAdmissionLease::reservedBytes() == 0,
            "separate proof deadline releases failed transfer without proof");
    require(resourceReceive(adapter, session, batch({sixteen.front()})), "fresh resource retry after proof expiry");
    scheduledPump(adapter, session);
    require(proofs(adapter) == 1 && retained(dest) == 16, "fresh resource retries persistent duplicate");
    emitResourceBridge(adapter, "after_proof_expiry");
}
static void emitOfferBridge(LxmfAdapter& adapter, const char* label, const std::vector<Bytes>& items)
{
    std::cout << "OFFER_CAPTURE {\"label\":\"" << label << "\",\"response_hex\":\"";
    hexBytes(adapter.last_response.data(), adapter.last_response.size());
    std::cout << "\",\"offered_ids_hex\":[";
    for (size_t i = 0; i < items.size(); ++i)
    {
        uint8_t hash[32];
        reticulum::fullHash(items[i].data(), items[i].size() - 32, hash);
        if (i) std::cout << ',';
        std::cout << '"';
        hexBytes(hash, 32);
        std::cout << '"';
    }
    std::cout << "]}" << std::endl;
}
static void testQuota(LxmfAdapter& adapter, runtime::LinkSession*& session, bool cold)
{
    uint8_t identity[16], dest[16];
    std::memset(identity, 0xD8, 16);
    destinationHashForAspect(identity, "delivery", dest);
    std::vector<Bytes> sixteen, thirtytwo;
    for (uint8_t tag = 1; tag <= 32; ++tag) thirtytwo.push_back(opaque(dest, tag));
    sixteen.assign(thirtytwo.begin(), thirtytwo.begin() + 16);
    if (!cold)
    {
        require(offer(adapter, *session, identity, thirtytwo) == 0xF6 && !session->propagation_offer_validated &&
                    retained(dest) == 0,
                "32 unknown IDs defer before any Resource or prefix");
        emitOfferBridge(adapter, "unknown32_throttled", thirtytwo);
        std::vector<Bytes> repeats(32, sixteen.front());
        authorizeOffer(adapter, *session, identity, repeats);
        uint32_t started = 0;
        {
            runtime::PropagationServerGuard guard;
            const auto* grant = guard.offer(adapter.pending_propagation_, millis());
            require(grant && grant->count == 1 && grant->required_mask == 1, "32 identical IDs reserve one unique slot");
            started = grant->started_ms;
        }
        clock_ms += 1000;
        authorizeOffer(adapter, *session, identity, repeats);
        {
            runtime::PropagationServerGuard guard;
            require(guard.offer(adapter.pending_propagation_, millis())->started_ms == started, "Offer retransmission never renews grant");
        }
        {
            LxmfAdapter other;
            auto* other_session = open(other);
            require(!receive(other, *other_session, batch({opaque(dest, 0x70)}), true), "foreign Direct cannot consume reserved writer headroom");
            require(!receive(other, *other_session, batch({opaque(dest, 0x70)})), "foreign Link cannot consume reserved writer headroom");
        }
        clock_ms = started + runtime::kPropagationServerOfferTimeoutMs + 1;
        adapter.pumpPropagationCustody();
        {
            runtime::PropagationServerGuard guard;
            require(!guard.offer(adapter.pending_propagation_, millis()), "unconsumed grant has bounded nonrenewing expiry");
        }
        require(resourceReceive(adapter, *session, batch({sixteen[0], sixteen[1]})), "expired grant Resource reaches actual receiver");
        scheduledPump(adapter, *session);
        require(proofs(adapter) == 0 && retained(dest) == 0, "expired grant cannot authorize a multi-item batch");
        authorizeOffer(adapter, *session, identity, {sixteen[0], sixteen[1]});
        require(resourceReceive(adapter, *session, batch({sixteen[2]})), "unoffered ID reaches actual retained receive path");
        scheduledPump(adapter, *session);
        require(proofs(adapter) == 0 && retained(dest) == 0, "unoffered canonical ID rejected before put");
        authorizeOffer(adapter, *session, identity, {sixteen[0], sixteen[1]});
        require(resourceReceive(adapter, *session, batch({sixteen[0]})), "missing-requested suffix actual Resource");
        scheduledPump(adapter, *session);
        require(proofs(adapter) == 0 && retained(dest) == 1, "omitted unknown ID withholds aggregate proof and preserves prefix");
        authorizeOffer(adapter, *session, identity, {sixteen[0], sixteen[1]});
        require(resourceReceive(adapter, *session, batch({sixteen[1]})), "already-known offered ID may be omitted from retry subset");
        scheduledPump(adapter, *session);
        require(proofs(adapter) == 1 && retained(dest) == 2, "all requested unknown IDs durable before subset proof");
        authorizeOffer(adapter, *session, identity, {sixteen[0], sixteen[2]});
        auto ids = get(adapter, *session, identity);
        Bytes removed(32);
        reticulum::fullHash(sixteen[0].data(), sixteen[0].size() - 32, removed.data());
        std::vector<Bytes> empty, haves{removed};
        require(get(adapter, *session, identity, &empty, &haves).empty() && retained(dest) == 1, "authenticated have erases a known granted ID");
        require(resourceReceive(adapter, *session, batch({sixteen[0], sixteen[2]})), "stale grant after haves reaches actual Resource");
        scheduledPump(adapter, *session);
        require(proofs(adapter) == 0 && retained(dest) == 1, "haves invalidates whole grant before reupload demand changes");
        authorizeOffer(adapter, *session, identity, {sixteen[0], sixteen[2]});
        require(resourceReceive(adapter, *session, batch({sixteen[0], sixteen[2]})), "fresh capacity snapshot after haves");
        scheduledPump(adapter, *session);
        require(proofs(adapter) == 1 && retained(dest) == 3, "recovered grant commits exact reupload and new ID");
        sd::test_fail_read = 1;
        require(offer(adapter, *session, identity, {sixteen[3]}) == 0xF6 && !session->propagation_offer_validated, "snapshot read failure defers without positive responsibility receipt");
        emitOfferBridge(adapter, "snapshot_io_throttled", {sixteen[3]});
        {
            runtime::PropagationServerGuard guard;
            const auto* storage = guard.prepare();
            require(storage, "snapshot recovery after read failure");
            PropagationCustodyAdmission usage;
            sd::test_read_calls = 0;
            require(storage->admission_snapshot(storage->admission_context, nullptr, 0, usage) == PropagationCustodyResult::Ok,
                    "actual metadata-only snapshot succeeds");
            const uint32_t reads = sd::test_read_calls;
            require(reads && usage.used_entries == 3 && usage.entry_limit == 16, "actual occupancy comes from current durable provider");
            sd::test_retire_read = static_cast<int>(reads);
            require(storage->admission_snapshot(storage->admission_context, nullptr, 0, usage) != PropagationCustodyResult::Ok &&
                        usage.used_entries == 0 && usage.entry_limit == 0 && usage.used_bytes == 0 && usage.byte_limit == 0 &&
                        usage.payload_limit == 0 && usage.present_mask == 0,
                    "close/session failure clears every admission output");
            guard.observe(PropagationCustodyResult::Unavailable);
        }
        authorizeOffer(adapter, *session, identity, {sixteen[3], sixteen[4]});
        ++adapter.network_config_generation_;
        adapter.pumpPropagationCustody();
        {
            runtime::PropagationServerGuard guard;
            require(!guard.offer(adapter.pending_propagation_, millis()), "policy retirement cancels pre-payload grant");
        }
        authorizeOffer(adapter, *session, identity, {sixteen[3], sixteen[4]});
        const auto incarnation = session->incarnation;
        adapter.link_manager_.clear();
        session = open(adapter);
        require(session->incarnation != incarnation, "actual Link reincarnation for pre-payload grant");
        adapter.pumpPropagationCustody();
        {
            runtime::PropagationServerGuard guard;
            require(!guard.offer(adapter.pending_propagation_, millis()), "retired Link cannot retain reservation");
        }
        authorizeOffer(adapter, *session, identity, sixteen);
        require(resourceReceive(adapter, *session, batch(sixteen)), "quota grant hands off actual16-record Resource");
        scheduledPump(adapter, *session);
        require(proofs(adapter) == 1 && retained(dest) == 16, "current grants and actual provider occupancy agree at capacity");
    }
    require(retained(dest) == 16 && adapter.propagation_client_.state().entries.empty(), "full durable store without RAM custody authority");
    require(offer(adapter, *session, identity, sixteen) == 0 && !session->propagation_offer_validated, "all-known full Offer confirmed by durable metadata");
    emitOfferBridge(adapter, cold ? "cold_known16_false" : "known16_false", sixteen);
    auto duplicated = sixteen;
    duplicated.insert(duplicated.end(), sixteen.begin(), sixteen.end());
    require(offer(adapter, *session, identity, duplicated) == 0, "32 known wire IDs remain16 unique durable identities");
    require(offer(adapter, *session, identity, {sixteen[0], thirtytwo[16]}) == 0xF6 && !session->propagation_offer_validated,
            "mixed known and unknown full offer defers whole responsibility");
    emitOfferBridge(adapter, cold ? "cold_mixed_full_throttled" : "mixed_full_throttled", {sixteen[0], thirtytwo[16]});
    if (!cold)
    {
        require(offer(adapter, *session, identity, thirtytwo) == 0xF6, "32 distinct offered IDs never overpromise16 slots");
        emitOfferBridge(adapter, "full_unknown32_throttled", thirtytwo);
    }
    std::cout << "MEMORY_LEDGER {\"shared_offer_grant_bytes\":" << sizeof(runtime::PropagationOfferGrant)
              << ",\"shared_service_scratch_bytes\":" << sizeof(runtime::PropagationServiceScratch)
              << ",\"shared_admission_metadata_bytes\":" << runtime::kPropagationServerAdmissionMetadataBytes
              << ",\"admission_snapshot_bytes\":" << sizeof(PropagationCustodyAdmission)
              << ",\"resource_global_cap_bytes\":" << runtime::kEspResourceGlobalBytes << "}" << std::endl;
    adapter.link_manager_.cullResources(*session, millis(), {60000});
}
static void testColdRemote(LxmfAdapter& adapter, runtime::LinkSession& session, const std::string& mode)
{
    uint8_t identity[16], dest[16];
    std::memset(identity, 0xC8, 16);
    destinationHashForAspect(identity, "delivery", dest);
    auto one = opaque(dest, 0x21), two = opaque(dest, 0x22);
    auto data = batch({one, two});
    require(adapter.propagation_client_.state().entries.empty() && adapter.propagation_client_.state().transients.empty(),
            "cold server starts with no RAM custody or seen authority");
    if (mode == "prefix_seed")
    {
        authorizeOffer(adapter, session, identity, {one, two});
        require(resourceReceive(adapter, session, data), "cold prefix actual Resource receive");
        for (size_t i = 0; i < 1000 && !adapter.pending_propagation_.cursor.next; ++i)
        {
            clock_ms += 100;
            adapter.pumpPropagationCustody();
        }
        require(adapter.pending_propagation_.cursor.next == 1 && proofs(adapter) == 0 && retained(dest) == 1,
                "cold death preserves committed prefix without aggregate proof");
        std::cout << "PREFIX_SEED " << checks << std::endl;
        _exit(0);
    }
    auto listed = get(adapter, session, identity);
    require(listed.size() == (mode == "prefix_verify" ? 1 : 2), "cold GET recovers actual durable server records");
    auto fetched = get(adapter, session, identity, &listed);
    require(fetched.size() == listed.size() && fetched.front() == Bytes(one.begin(), one.end() - 32), "cold GET exact canonical prefix");
    if (mode == "prefix_verify") authorizeOffer(adapter, session, identity, {one, two});
    else require(offer(adapter, session, identity, {one, two}) == 0, "cold all-known Offer uses durable store authority");
    require(resourceReceive(adapter, session, mode == "prefix_verify" ? data : batch({one})), "cold real Resource retry");
    scheduledPump(adapter, session);
    require(proofs(adapter) == 1 && retained(dest) == 2, "cold prefix duplicate plus missing suffix completes aggregate");
    emitResourceBridge(adapter, mode == "prefix_verify" ? "cold_prefix_retry" : "cold_duplicate_retry");
}
static void testPendingPartReplay(LxmfAdapter& adapter, runtime::LinkSession& session)
{
    uint8_t identity[16], destination[16];
    std::memset(identity, 0x71, sizeof(identity));
    destinationHashForAspect(identity, "delivery", destination);
    Bytes last_part;
    require(resourceReceive(adapter, session, batch({opaque(destination, 0x31)}), false, &last_part),
            "small actual Resource reaches pending custody");
    auto& pending = adapter.pending_propagation_;
    require(pending.live && !last_part.empty() && proofs(adapter) == 0, "pending Resource has no premature proof");
    const auto owner = pending.binding.owner_token;
    const auto hash = pending.transport.resource_hash;
    const auto* bytes = pending.payload.data();
    const auto size = pending.payload.size();
    const auto cursor = pending.cursor.next;
    const auto reserved = runtime::ResourceAdmissionLease::reservedBytes();
    const auto frames = adapter.interfaces_.frames.size();
    auto* resource = adapter.link_manager_.findIncomingResource(session, hash.data());
    require(resource && !resource->complete && reserved, "matching admitted transfer retained");
    const auto received = resource->received_bytes;
    reticulum::ParsedPacket repeated;
    repeated.payload = last_part.data();
    repeated.payload_len = last_part.size();
    require(adapter.handleLinkResourcePart(session, repeated), "actual duplicate part is handled while custody pending");
    require(pending.live && pending.binding.owner_token == owner && pending.payload.data() == bytes &&
                pending.payload.size() == size && pending.cursor.next == cursor,
            "duplicate part preserves exact pending owner and immutable payload");
    require(adapter.link_manager_.findIncomingResource(session, hash.data()) == resource && !resource->complete &&
                resource->received_bytes == received && runtime::ResourceAdmissionLease::reservedBytes() == reserved,
            "duplicate part neither reallocates nor completes or releases transfer");
    require(proofs(adapter) == 0 && adapter.interfaces_.frames.size() == frames && retained(destination) == 0,
            "duplicate part does not reacknowledge or write before custody pump");
    pump(adapter);
    require(!pending.live && proofs(adapter) == 1 && retained(destination) == 1,
            "normal pump commits once and emits one durable Resource proof");
    adapter.link_manager_.cullResources(session, millis(), {60000});
    require(runtime::ResourceAdmissionLease::reservedBytes() == 0,
            "normal completed duplicate-part transfer releases admission once");
}

class DelayedLocalCommitPort final : public IMeshAdapter, public IIncomingDeliveryCommitPort
{
  public:
    explicit DelayedLocalCommitPort(LxmfAdapter& adapter) : source_(adapter) {}
    bool sendText(ChannelId channel, const std::string& text, MessageId* id, NodeId to) override
    {
        return source_.sendText(channel, text, id, to);
    }
    bool sendAppData(ChannelId channel, uint32_t port, const uint8_t* data, size_t size, NodeId to,
                     bool reply, MessageId request, bool ack) override
    {
        return source_.sendAppData(channel, port, data, size, to, reply, request, ack);
    }
    bool pollIncomingText(MeshIncomingText* out) override { return source_.pollIncomingText(out); }
    bool pollIncomingData(MeshIncomingData* out) override { return source_.pollIncomingData(out); }
    bool pollIncomingRawPacket(uint8_t* data, size_t& size, size_t cap) override { return source_.pollIncomingRawPacket(data, size, cap); }
    void applyConfig(const MeshConfig& config) override { source_.applyConfig(config); }
    NodeId getNodeId() const override { return source_.getNodeId(); }
    bool isReady() const override { return source_.isReady(); }
    IIncomingDeliveryCommitPort* incomingDeliveryCommitPort() override { return this; }
    void commitIncomingText(const MeshIncomingText& message, bool durable) override
    {
        commitIncomingText(message, durable ? IncomingDeliveryAcceptance::Persistent : IncomingDeliveryAcceptance::Rejected);
    }
    void commitIncomingText(const MeshIncomingText& message, IncomingDeliveryAcceptance result) override
    {
        require(!pending, "one bounded actual business callback slot");
        captured = message;
        acceptance = result;
        pending = true;
    }
    void forwardActual()
    {
        require(pending, "forward a captured actual business result");
        pending = false;
        source_.commitIncomingText(captured, acceptance);
    }
    void staleRejectedControl() { source_.commitIncomingText(captured, IncomingDeliveryAcceptance::Rejected); }
    MeshIncomingText captured{};
    IncomingDeliveryAcceptance acceptance = IncomingDeliveryAcceptance::Rejected;
    bool pending = false;

  private:
    BusinessPort source_;
};

static void testLateLocalGeneration(LxmfAdapter& adapter, runtime::LinkSession& session)
{
    const auto item = localItem(adapter);
    require(receive(adapter, session, batch({item}), true), "actual local custody receive");
    pump(adapter);
    require(proofs(adapter) == 1 && retained(adapter.identity_.destinationHash()) == 1,
            "local ciphertext durably held before inbox attempts");
    adapter.interfaces_.frames.clear();
    adapter.pumpPropagationLocalDelivery();
    require(adapter.text_receive_queue_.size() == 1 && adapter.local_propagation_.pending_generation,
            "actual old-generation local delivery queued before business acceptance");
    const auto old_generation = adapter.local_propagation_.pending_generation;
    DelayedLocalCommitPort port(adapter);
    trailmate::linux_app::LinuxSqliteChatStore store;
    size_t conversations = 0;
    store.loadConversationPage(0, 0, &conversations);
    ChatModel model;
    ChatService service(model, port, store, MeshProtocol::Reticulum);
    service.processIncoming();
    require(port.pending && port.acceptance == IncomingDeliveryAcceptance::Persistent &&
                countRows("chat_messages") == 1 && countRows("chat_reticulum_received_hashes") == 1,
            "old actual SQLite transaction precedes captured real Persistent callback");
    std::array<uint8_t, 32> actual_hash;
    std::memcpy(actual_hash.data(), port.captured.reticulum_lxmf_hash, actual_hash.size());
    require(adapter.local_propagation_.pending_generation == old_generation && !adapter.local_propagation_.done_count && proofs(adapter) == 0,
            "delayed real callback leaves old local receipt unacknowledged");
    clock_ms += 120001;
    adapter.pumpIncomingReceipts(true);
    require(!adapter.local_propagation_.pending_generation && adapter.incoming_receipts_.size() == 0 &&
                !adapter.local_propagation_.done_count,
            "actual receipt expiry retires old local owner without marking done");
    adapter.pumpPropagationLocalDelivery();
    const auto generation = adapter.local_propagation_.pending_generation;
    require(generation && generation != old_generation && adapter.incoming_receipts_.size() == 1 &&
                adapter.text_receive_queue_.size() == 1,
            "actual custody drain reserves a new generation for the same canonical message");
    port.forwardActual();
    require(adapter.local_propagation_.pending_generation == generation && adapter.incoming_receipts_.size() == 1 &&
                !adapter.local_propagation_.done_count && adapter.text_receive_queue_.size() == 1,
            "actual old canonical durability records acceptance without premature current-owner completion");
    port.staleRejectedControl();
    require(adapter.local_propagation_.pending_generation == generation && adapter.incoming_receipts_.size() == 1 &&
                proofs(adapter) == 0 && retained(adapter.identity_.destinationHash()) == 1,
            "stale rejection cannot retract actual canonical durability before proof pump");
    adapter.pumpIncomingReceipts(true);
    require(adapter.local_propagation_.done_count == 1 && !adapter.local_propagation_.pending_generation &&
                adapter.incoming_receipts_.size() == 0 && proofs(adapter) == 0 &&
                retained(adapter.identity_.destinationHash()) == 1,
            "current generation completes from actual durable fact without wire proof or custody deletion");
    service.processIncoming();
    require(port.pending && port.acceptance == IncomingDeliveryAcceptance::Persistent &&
                port.captured.has_reticulum_lxmf_hash &&
                std::memcmp(actual_hash.data(), port.captured.reticulum_lxmf_hash, actual_hash.size()) == 0 &&
                countRows("chat_messages") == 1 && countRows("chat_reticulum_received_hashes") == 1,
            "actual queued duplicate reuses persistent canonical identity without second write");
    port.forwardActual();
    adapter.pumpIncomingReceipts(true);
    require(adapter.local_propagation_.done_count == 1 && !adapter.local_propagation_.pending_generation &&
                adapter.incoming_receipts_.size() == 0 && proofs(adapter) == 0 &&
                retained(adapter.identity_.destinationHash()) == 1,
            "duplicate actual callback neither resurrects expired owner nor adds proof or deletes custody");
}

int main(int argc, char** argv)
{
    try
    {
        require(argc == 3, "mode and isolated state root");
        const std::string mode = argv[1];
        const std::filesystem::path state = argv[2];
        require(state.is_absolute(), "absolute test root");
        std::filesystem::create_directories(state);
        sd::test_root = (state / "sd").string();
        require(platform::linux_runtime::configure_runtime_paths({state, state / "sd", state / "cache", state}), "isolated paths");
        LxmfAdapter adapter;
        auto* session = open(adapter);
        if (mode == "part_pending_replay") testPendingPartReplay(adapter, *session);
        else if (mode == "local_generation_late") testLateLocalGeneration(adapter, *session);
        else if (mode == "remote") testRemote(adapter, session);
        else if (mode == "bounds") testBounds(adapter, *session);
        else if (mode == "quota" || mode == "quota_verify") testQuota(adapter, session, mode == "quota_verify");
        else if (mode == "prefix_seed" || mode == "prefix_verify" || mode == "remote_verify") testColdRemote(adapter, *session, mode);
        else testLocal(adapter, *session, mode);
        require(runtime::ResourceAdmissionLease::reservedBytes() == 0, "all dynamic admission released");
        std::cout << "PASS " << mode << " checks=" << checks << " pending=" << adapter.pending_propagation_.live << std::endl;
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << "FAIL " << checks << " " << error.what() << std::endl;
        return 1;
    }
}
