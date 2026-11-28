#include "chat/infra/lxmf/lxmf_announce_projection.h"
#include "chat/infra/lxmf/lxmf_consumer_scope.h"
#include "chat/infra/lxmf/lxmf_delivery_attempt_ledger.h"
#include "chat/infra/lxmf/lxmf_delivery_planner.h"
#include "chat/infra/lxmf/lxmf_delivery_runtime.h"
#include "chat/infra/lxmf/lxmf_delivery_view.h"
#include "chat/infra/lxmf/lxmf_incoming_envelope.h"
#include "chat/infra/lxmf/lxmf_incoming_receipts.h"
#include "chat/infra/lxmf/lxmf_link_manager.h"
#include "chat/infra/lxmf/lxmf_path_manager.h"
#include "chat/infra/lxmf/lxmf_peer_directory.h"
#include "chat/infra/lxmf/lxmf_propagation_runtime.h"
#include "chat/infra/lxmf/lxmf_runtime_state.h"
#include "chat/infra/lxmf/lxmf_signature_view.h"
#include "chat/infra/mesh_incoming_queue.h"
#include "chat/infra/mesh_peer_directory_core.h"
#include "chat/infra/meshcore/crypto/ed25519/ed_25519.h"
#include "chat/infra/reticulum/announce_verifier.h"
#include "chat/infra/reticulum/link_handshake_wire.h"
#include "chat/infra/reticulum/path_request_wire.h"
#include "chat/ports/track_delivery_binding.h"
#include "platform/esp/arduino_common/chat/infra/lxmf/lxmf_propagation_server.h"
#include "platform/ui/reticulum_group_keys.h"
#include "platform/ui/reticulum_network_config_runtime.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <openssl/evp.h>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

uint32_t clock_ms = 1000;
uint32_t millis() { return clock_ms; }
#define LXMF_LINK_PROOF_LOG(...)
// Explicit host curve port. Packet/KDF/Token/signing/routing code stays actual.
// Deterministic ephemeral bytes are fixture input, not a device entropy claim.
struct Curve25519
{
    static void dh1(uint8_t* public_key, uint8_t* private_key)
    {
        for (size_t i = 0; i < 32; ++i) private_key[i] = static_cast<uint8_t>(0x40 + i);
        EVP_PKEY* key = EVP_PKEY_new_raw_private_key(EVP_PKEY_X25519, nullptr, private_key, 32);
        size_t size = 32;
        const bool ok = key && EVP_PKEY_get_raw_public_key(key, public_key, &size) == 1 && size == 32;
        EVP_PKEY_free(key);
        if (!ok) throw std::runtime_error("host X25519 public key");
    }
    static bool dh2(uint8_t* peer_and_secret, const uint8_t* private_key)
    {
        EVP_PKEY* own = EVP_PKEY_new_raw_private_key(EVP_PKEY_X25519, nullptr, private_key, 32);
        EVP_PKEY* peer = EVP_PKEY_new_raw_public_key(EVP_PKEY_X25519, nullptr, peer_and_secret, 32);
        EVP_PKEY_CTX* context = own ? EVP_PKEY_CTX_new(own, nullptr) : nullptr;
        size_t size = 32;
        const bool ok = context && peer && EVP_PKEY_derive_init(context) == 1 &&
                        EVP_PKEY_derive_set_peer(context, peer) == 1 && EVP_PKEY_derive(context, peer_and_secret, &size) == 1 && size == 32;
        EVP_PKEY_CTX_free(context);
        EVP_PKEY_free(peer);
        EVP_PKEY_free(own);
        return ok;
    }
};
namespace chat::reticulum::interfaces
{
using InterfaceId = uint8_t;
constexpr InterfaceId kInvalidInterfaceId = 0;
enum class InterfaceKind
{
    LoRa,
    WifiGateway,
    Auto
};
} // namespace chat::reticulum::interfaces

namespace sys
{
struct NodePositionUpdateEvent
{
    template <typename... Args>
    explicit NodePositionUpdateEvent(Args...) {}
};
struct EventBus
{
    static void publish(NodePositionUpdateEvent* event, int) { delete event; }
};
} // namespace sys
namespace platform::esp::arduino_common::voice::vmp_session
{
#include "vmp_port_actual.inc"
bool acceptLxmfEnvelope(uint32_t, const uint8_t*, size_t)
{
    throw std::runtime_error("unexpected VMP voice path");
}
} // namespace platform::esp::arduino_common::voice::vmp_session
namespace platform::ui::reticulum_network_config
{
const chat::reticulum::ReticulumNetworkConfig& active()
{
    static const chat::reticulum::ReticulumNetworkConfig config{};
    return config;
}
} // namespace platform::ui::reticulum_network_config
namespace platform::ui::reticulum_call
{
void mark_link_active(const uint8_t*) { throw std::runtime_error("unexpected call activation"); }
} // namespace platform::ui::reticulum_call

namespace chat::lxmf
{
struct QuietSerial
{
    template <typename... Args>
    void printf(const char*, Args...) {}
} Serial;
void formatHashPrefix(const uint8_t*, char* out, size_t size)
{
    if (size) *out = 0;
}
void formatHashHex(const uint8_t*, size_t, char* out, size_t size)
{
    if (size) *out = 0;
}
void formatLogTextPreview(const std::string&, char* out, size_t size)
{
    if (size) *out = 0;
}
template <typename Tx>
const char* txBearerName(const Tx&) { return "lora"; }
namespace rtnet = ::platform::ui::reticulum_network_config;
constexpr size_t kPathRequestTagSize = reticulum::kTruncatedHashSize, kMaxPendingPathRequests = 32;
constexpr uint32_t kPathRequestMinIntervalMs = 20000, kPathTtlMs = 3600000;
constexpr uint32_t kPendingPathRequestTtlMs = 45000, kPathRefreshAgeS = 300;
constexpr size_t kSignedPartMaxLen = reticulum::kReticulumMtu, kMaxLxmfMessageLen = reticulum::kReticulumMtu;
constexpr size_t kMaxPacketLen = reticulum::kReticulumMtu, kMaxPendingDeliveryReceipts = 32;
constexpr size_t kLinkRequestBaseLen = 64, kLinkSignallingLen = 3, kMaxLinkSessions = 12;
constexpr uint8_t kLinkModeAes256Cbc = 1;
constexpr uint32_t kLinkKeepaliveMaxMs = 360000, kLinkKeepaliveMinMs = 5000;
constexpr float kLinkKeepaliveMaxRttS = 1.75f;
enum class PageFailureKind
{
    None
};
template <typename... Args>
void logNomadLinkProofEvent(Args...) {}
bool isNomadNetworkNodeAnnounce(const reticulum::ParsedAnnounce&) { throw std::runtime_error("unexpected Nomad path"); }
const char* localDestinationKindLabel(runtime::LocalDestinationKind) { return "delivery"; }
bool isLoRaPath(const runtime::PathEntry* path) { return path && path->interface_id == 1; }
bool isZeroBytes(const uint8_t* data, size_t size)
{
    for (size_t i = 0; i < size; ++i)
        if (data[i]) return false;
    return true;
}
void fillRandomBytes(uint8_t* data, size_t size) { std::memset(data, 0x44, size); }
struct LxmfIdentity
{
    static constexpr size_t kSigPubKeySize = 32, kSigPrivKeySize = 64, kSignatureSize = 64, kEncPubKeySize = 32, kEncPrivKeySize = 32;
    static bool verify(const uint8_t*, const uint8_t*, const uint8_t*, size_t);
    bool sign(const uint8_t*, size_t, uint8_t*) const;
    void combinedPublicKey(uint8_t*) const;
    bool ready_ = true;
    std::array<uint8_t, 32> enc_pub_{}, sig_pub_{};
    std::array<uint8_t, 64> sig_priv_{};
    LxmfIdentity()
    {
        std::array<uint8_t, 32> seed{}, private_enc{};
        for (size_t i = 0; i < seed.size(); ++i) seed[i] = static_cast<uint8_t>(0xa0 + i);
        ed25519_create_keypair(sig_pub_.data(), sig_priv_.data(), seed.data());
        Curve25519::dh1(enc_pub_.data(), private_enc.data());
        uint8_t combined[64], hash[32], name[10];
        std::memcpy(combined, enc_pub_.data(), 32);
        std::memcpy(combined + 32, sig_pub_.data(), 32);
        reticulum::fullHash(combined, sizeof(combined), hash);
        std::memcpy(identity_hash.data(), hash, identity_hash.size());
        reticulum::computeNameHash("lxmf", "delivery", name);
        reticulum::computeDestinationHash(name, hash, destination.data());
    }
    bool isReady() const { return true; }
    bool identityStorageError() const { return false; }
    uint32_t authorGeneration() const { return 1; }
    const uint8_t* identityHash() const { return identity_hash.data(); }
    const uint8_t* encryptionPublicKey() const { return enc_pub_.data(); }
    const uint8_t* signingPublicKey() const { return sig_pub_.data(); }
    const uint8_t* destinationHash() const { return destination.data(); }
    uint32_t nodeId() const { return 0x12345678; }
    std::array<uint8_t, 16> destination{};
    std::array<uint8_t, 16> identity_hash{};
};
#include "ingestor_decl.inc"
struct Blob final : IMeshPeerDirectoryBlobStore
{
    std::vector<uint8_t> saved;
    MeshPeerDirectoryBlobLoadResult loadBlob(std::vector<uint8_t>& out) override
    {
        out = saved;
        return saved.empty() ? MeshPeerDirectoryBlobLoadResult::Missing : MeshPeerDirectoryBlobLoadResult::Loaded;
    }
    bool saveBlob(const uint8_t* data, size_t size) override
    {
        saved.assign(data, data + size);
        return true;
    }
    void clearBlob() override { saved.clear(); }
};
class LxmfAdapter
{
  public:
    using PeerInfo = runtime::PeerInfo;
    using LinkSession = runtime::LinkSession;
    using PathEntry = runtime::PathEntry;
    using PendingPathRequest = runtime::PendingPathRequest;
    using LocalDestinationKind = runtime::LocalDestinationKind;
    using LinkState = runtime::LinkState;
    struct OutboundLxmfDispatch
    {
        bool ok = false, result_event_deferred = false;
        MessageId message_id = 0;
        MeshOperationFailure failure = MeshOperationFailure::None;
        uint8_t message_hash[32]{};
        const char* path = "none";
    };
    LxmfIdentity identity_;
    PeerInfo author{};
    bool known_author = true, geocaching_only_ = false;
    unsigned path_requests = 0, forgotten = 0;
    runtime::PathManager path_manager_;
    runtime::DestinationRegistry destination_registry_;
    Blob blob_;
    MeshPeerDirectoryCore directory_{blob_};
    runtime::PeerDirectoryService peer_directory_service_{&directory_};
    runtime::AnnounceIngestor announce_ingestor_;
    runtime::LinkManager link_manager_;
    runtime::DeliveryAttemptLedger delivery_attempt_ledger_;
    runtime::IncomingReceiptLedger<24> incoming_receipts_;
    runtime::PropagationServerLocalDrain local_propagation_;
    const runtime::IncomingReceiptTransport* active_incoming_receipt_ = nullptr;
    bool* active_incoming_receipt_failed_ = nullptr;
    // Ordinary verified-envelope cases have no outer receipt transport. Keep
    // the actual reserve/release methods linked; PN is a separate owner and
    // must fail loudly if this fixture ever enters that excluded path.
    struct
    {
        runtime::PropagationRuntime& state() { throw std::runtime_error("unexpected propagation receipt state"); }
        bool registerDeliveryCommit(const uint8_t*, const uint8_t*, size_t, uint64_t)
        {
            throw std::runtime_error("unexpected propagation receipt registration");
        }
        void markSyncFailed() { throw std::runtime_error("unexpected propagation receipt cancellation"); }
    } propagation_client_;
    unsigned link_fallbacks = 0;
    struct
    {
        unsigned sent_count = 0, delivered_count = 0;
        void sent(MessageId) { ++sent_count; }
        void publish(MessageId, MessageStatus status)
        {
            if (status == MessageStatus::Delivered) ++delivered_count;
        }
    } delivery_notifier_;
    struct
    {
        bool runtimeStarted(const LinkSession&) { return false; }
    } lxst_telephony_client_;
    size_t link_request_packet_len_ = 0;
    struct Interfaces
    {
        size_t radio_capacity = 500;
        size_t packetCapacity(uint8_t id) const { return id == 1 ? radio_capacity : 500; }
        std::vector<std::vector<uint8_t>> frames;
        template <typename... Args>
        bool sendPacketOn(uint8_t id, const uint8_t* data, size_t size, Args...)
        {
            if (id != 1) return false;
            if (size > packetCapacity(id)) return false;
            tx.sent_interface = id;
            frames.emplace_back(data, data + size);
            return true;
        }
        bool sendPacket(const uint8_t* data, size_t size) { return sendPacketOn(1, data, size); }
        template <typename... Args>
        bool sendPacketWifiOnly(const uint8_t*, size_t, Args...) { return false; }
        bool isInterfaceSelected(uint8_t id) const { return id == 1; }
        struct TxResult
        {
            uint8_t sent_interface = 1;
            bool reachedRequiredInterfaces() const { return true; }
        } tx;
        const TxResult& lastTxResult() const { return tx; }
    } interfaces_;
    struct
    {
        uint8_t path_request_packet[500]{}, routed_packet[500]{}, encrypted_payload[500]{}, lxmf_tx_packet[500]{};
        uint8_t link_request_payload[500]{}, link_request_packet[500]{}, link_request_routed[500]{}, link_wire_payload[500]{}, link_packet[500]{};
    } scratch_;
    MeshConfig config_;
    std::array<::platform::ui::reticulum_group_keys::Secret, 4> group_keys_{};
    ::chat::infra::IncomingTextQueue<12, reticulum::kReticulumMtu> text_receive_queue_;
    ::chat::infra::IncomingDataQueue<12, reticulum::kReticulumMtu> data_receive_queue_;
    const TrackDeliveryBinding* track_delivery_binding_ = nullptr;
    CustomDeliveryHandler geocaching_handler_ = nullptr;
    void* geocaching_handler_context_ = nullptr;
    LxmfAdapter()
    {
        if (!directory_.begin().succeeded()) throw std::runtime_error("directory init");
        // Ordinary interoperability uses the real default ingress policy with
        // enforcement disabled. Activation/reconfiguration is a separate scope.
        reticulum::NetworkStampIngressOptions stamp_options;
        if (!announce_ingestor_.networkStampIngress().configure(stamp_options)) throw std::runtime_error("stamp ingress init");
    }
    PeerInfo* findOrLoadPeerByDestinationHash(const uint8_t*);
    PeerInfo* findOrLoadPeerByNodeId(NodeId);
    bool shouldRequestPath(const PeerInfo&) const;
    MeshSendResult sendTextDetailed(ChannelId, const std::string&, MessageId, NodeId);
    MeshSendResult sendTextToReticulumDestination(ChannelId, const std::string&, MessageId, const ReticulumPeerIdentity&);
    const ReticulumGroupDestinationConfig* findConfiguredGroupDestination(const uint8_t*) const;
    bool isConfiguredGroupDestination(const ReticulumPeerIdentity&) const;
    bool buildGroupMessagePacket(const ReticulumPeerIdentity&, const uint8_t*, size_t, uint8_t*, size_t*, uint8_t*);
    bool dispatchLxmfPayload(PeerInfo&, const uint8_t*, size_t, bool, OutboundLxmfDispatch*, bool = true);
    LinkSession* findActiveLinkSessionByDestination(const uint8_t* destination, LocalDestinationKind kind)
    {
        return link_manager_.findActiveSessionByDestination(destination, kind);
    }
    struct PropagationPeerState
    {
    };
    const PropagationPeerState* selectActivePropagationPeer() { return nullptr; }
    template <typename... Args>
    bool queuePropagationUpload(Args...) { throw std::runtime_error("unexpected propagation"); }
    LinkSession* ensureOutboundLinkSession(PeerInfo&, LocalDestinationKind, bool*);
    void flushDeferredLinkPayloads(LinkSession&);
    bool prepareLinkRequest(LinkSession&);
    bool sendLinkRequest(LinkSession&);
    bool generateLinkSigningKey(uint8_t*, uint8_t*);
    static uint16_t linkMduForMtu(uint16_t);
    bool signWithKey(const uint8_t*, const uint8_t*, const uint8_t*, size_t, uint8_t*);
    bool deriveLinkKey(LinkSession&);
    bool encryptLinkPayload(const LinkSession&, const uint8_t*, size_t, uint8_t*, size_t*) const;
    bool decryptLinkPayload(const LinkSession&, const uint8_t*, size_t, runtime::ResourcePayloadBuffer*) const;
    bool sendLinkPacket(LinkSession&, reticulum::PacketType, reticulum::PacketContext, const uint8_t*, size_t, bool, bool = false, uint8_t* = nullptr);
    bool sendLinkRtt(LinkSession&);
    bool sendLinkIdentify(LinkSession&);
    bool handleLinkProofPacket(LinkSession&, const uint8_t*, size_t, const reticulum::ParsedPacket&);
    bool handleLinkResourceProof(LinkSession&, const reticulum::ParsedPacket&) { throw std::runtime_error("unexpected resource proof"); }
    template <typename... Args>
    bool queueOutgoingResource(Args...) { throw std::runtime_error("unexpected large message"); }
    template <typename... Args>
    void updateNomadPageProgressForDestination(Args...) { throw std::runtime_error("unexpected Nomad progress"); }
    void updateCallRuntimePeer(LinkSession&, const PeerInfo*) { throw std::runtime_error("unexpected call peer"); }
    bool dispatchLxstCallEvent(LinkSession&, const reticulum::lxst::call::Event&) { throw std::runtime_error("unexpected call event"); }
    bool sendPathRequest(PeerInfo&);
    bool sendPathRequestForDestination(const uint8_t*, bool = false);
    bool routeAndSendPacket(const uint8_t*, size_t, bool, bool = false);
    bool buildSignedMessagePacket(const PeerInfo&, const uint8_t*, size_t, uint8_t*, size_t*, uint8_t*);
    bool encryptForPeer(const PeerInfo&, const uint8_t*, size_t, uint8_t*, size_t*);
    bool buildEncryptedPacketForPeer(const PeerInfo&, const uint8_t*, size_t, uint8_t*, size_t*);
    bool isReady() const { return true; }
    uint32_t currentTimestampSeconds() const { return 1794441600; }
    void populateRxMeta(RxMeta*) {}
    bool respondToSidebandTelemetryRequest(PeerInfo&, const SidebandTelemetryRequest&) { return false; }
    static uint32_t messageIdFromHash(const uint8_t[32]);
    void releaseIncomingReceipt(const runtime::IncomingReceipt&);
    runtime::IncomingReceiptLedger<24>::Reservation reserveIncomingReceipt(
        const MeshIncomingText&, const uint8_t*, const uint8_t*, LinkSession*);
    bool acceptVerifiedEnvelopeForDestination(const uint8_t*, const ReticulumPeerIdentity&, bool, bool,
                                              const uint8_t*, size_t, const uint8_t*, size_t,
                                              uint8_t*, bool*, LinkSession*);
};
#include "envelope_actual.inc"
#include "ingestor_actual.inc"
#include "receipt_runtime_actual.inc"
} // namespace chat::lxmf

static std::vector<uint8_t> bytes(const std::string& hex)
{
    if (hex == "-") return {};
    if (hex.size() % 2) throw std::runtime_error("odd hex");
    std::vector<uint8_t> result(hex.size() / 2);
    for (size_t i = 0; i < result.size(); ++i) result[i] = static_cast<uint8_t>(std::stoul(hex.substr(i * 2, 2), nullptr, 16));
    return result;
}
static void printHex(const uint8_t* data, size_t size)
{
    static const char digits[] = "0123456789abcdef";
    if (!size)
    {
        std::cout << '-';
        return;
    }
    for (size_t i = 0; i < size; ++i) std::cout << digits[data[i] >> 4] << digits[data[i] & 15];
}
static void exerciseAnnounceOnly(chat::lxmf::LxmfAdapter& adapter, const std::vector<uint8_t>& wire)
{
    using namespace chat;
    using namespace chat::lxmf;
    runtime::AnnounceIngestOptions options;
    options.now_ms = millis();
    options.now_s = 1794441600;
    options.path_ttl_ms = 3600000;
    options.pending_path_request_ttl_ms = 45000;
    options.max_paths = 96;
    options.max_transport_hops = 128;
    options.ingress_interface_id = 1;
    options.ingress_interface = reticulum::interfaces::InterfaceKind::LoRa;
    reticulum::ParsedPacket packet{};
    runtime::AnnounceIngestResult result;
    const bool parsed = reticulum::parsePacket(wire.data(), wire.size(), &packet);
    const bool handled = parsed && adapter.announce_ingestor_.ingest(wire.data(), wire.size(), packet, adapter.identity_,
                                                                     adapter.destination_registry_, adapter.path_manager_, options, &result);
    const bool accepted = handled && result.status == runtime::AnnounceIngestResult::Status::Accepted;
    const bool learned = accepted && result.learned_peer;
    const size_t registry_size = adapter.destination_registry_.size();
    const bool path_present = parsed && adapter.path_manager_.findAnyPath(packet.destination_hash);
    const bool persisted = learned && adapter.peer_directory_service_.recordPeer(*result.learned_peer, MeshPeerSource::DiscoveryResponse, false, false, options.now_s).succeeded() &&
                           adapter.directory_.flush().succeeded() && !adapter.blob_.saved.empty();
    MeshPeerDirectoryCore restored(adapter.blob_);
    const bool reopened = restored.begin().succeeded();
    adapter.destination_registry_.clear();
    adapter.peer_directory_service_.setDirectory(&restored);
    const auto* recalled = parsed && reopened ? adapter.findOrLoadPeerByDestinationHash(packet.destination_hash) : nullptr;
    std::cout << "ANNOUNCE " << parsed << ' ' << handled << ' ' << accepted << ' ' << learned << ' '
              << registry_size << ' ' << path_present << ' ' << persisted << ' ' << reopened << ' '
              << (recalled != nullptr) << ' ' << adapter.blob_.saved.size() << ' ';
    if (parsed) printHex(packet.destination_hash, 16);
    else std::cout << '-';
    std::cout << ' ';
    if (recalled)
    {
        printHex(recalled->enc_pub, 32);
        printHex(recalled->sig_pub, 32);
    }
    else std::cout << '-';
    std::cout << ' ';
    const char* reason = !parsed ? "invalid_packet" : (result.reason ? result.reason : "");
    printHex(reinterpret_cast<const uint8_t*>(reason), std::strlen(reason));
    std::cout << '\n';
    adapter.peer_directory_service_.setDirectory(&adapter.directory_);
}
static void exerciseAuthorFlow(chat::lxmf::LxmfAdapter& adapter,
                               const std::vector<uint8_t>& wire,
                               const std::vector<uint8_t>& destination,
                               const std::vector<uint8_t>& announcement,
                               bool omit_destination, bool outgoing = false, bool public_sender = false)
{
    using namespace chat;
    using namespace chat::lxmf;
    const size_t offset = omit_destination ? 16 : 0;
    std::array<uint8_t, 32> hash{};
    bool awaiting = false;
    DecodedTextPayload original;
    if (!unpackTextPayload(wire.data() + 96, wire.size() - 96, &original)) throw std::runtime_error("flow text parse");
    const auto requested = makeReticulumDestinationIdentity(wire.data() + 16);
    bool consumed;
    if (public_sender)
    {
        const auto attempt = adapter.sendTextToReticulumDestination(ChannelId::PRIMARY, original.content, 0, requested);
        consumed = !attempt.ok && attempt.failure == MeshOperationFailure::NotReady && attempt.detail == 1 &&
                   hasReticulumDestinationIdentity(attempt.reticulum_identity) && !std::memcmp(attempt.reticulum_identity.destination_hash, requested.destination_hash, 16);
    }
    else consumed = outgoing ? adapter.sendPathRequestForDestination(wire.data() + 16)
                             : adapter.acceptVerifiedEnvelopeForDestination(destination.data(), {}, false, true,
                                                                            wire.data() + offset, wire.size() - offset, nullptr, 0, hash.data(), &awaiting, nullptr);
    MeshIncomingText first;
    const bool queued_unknown = adapter.text_receive_queue_.pop(&first);
    const auto* pending = adapter.path_manager_.findPendingPathRequest(wire.data() + 16);
    const bool pending_created = pending && !pending->resolved;
    runtime::AnnounceIngestOptions options;
    options.now_ms = millis();
    options.now_s = 1794441600;
    options.path_ttl_ms = 3600000;
    options.pending_path_request_ttl_ms = 45000;
    options.max_paths = 96;
    options.max_transport_hops = 128;
    options.ingress_interface_id = 1;
    options.ingress_interface = reticulum::interfaces::InterfaceKind::LoRa;
    const auto ingest = [&](const std::vector<uint8_t>& bytes, runtime::AnnounceIngestResult& result)
    {
        reticulum::ParsedPacket packet;
        return reticulum::parsePacket(bytes.data(), bytes.size(), &packet) &&
               adapter.announce_ingestor_.ingest(bytes.data(), bytes.size(), packet, adapter.identity_,
                                                 adapter.destination_registry_, adapter.path_manager_, options, &result);
    };
    auto corrupted = announcement;
    if (corrupted.empty()) throw std::runtime_error("missing announcement");
    corrupted.back() ^= 1;
    runtime::AnnounceIngestResult rejected_signature;
    const bool accepts_bad_signature = ingest(corrupted, rejected_signature);
    auto wrong_destination = announcement;
    reticulum::ParsedPacket parsed;
    if (!reticulum::parsePacket(announcement.data(), announcement.size(), &parsed)) throw std::runtime_error("bad reference announcement");
    wrong_destination[parsed.destination_hash - announcement.data()] ^= 1;
    runtime::AnnounceIngestResult rejected_binding;
    const bool accepts_wrong_binding = ingest(wrong_destination, rejected_binding);
    runtime::AnnounceIngestResult verified;
    const bool learned = ingest(announcement, verified) &&
                         verified.status == runtime::AnnounceIngestResult::Status::Accepted && verified.learned_peer;
    pending = adapter.path_manager_.findPendingPathRequest(wire.data() + 16);
    const bool resolved = !pending && adapter.path_manager_.findAnyPath(wire.data() + 16);
    const bool persisted = learned && adapter.peer_directory_service_.recordPeer(*verified.learned_peer, MeshPeerSource::DiscoveryResponse, false, false, options.now_s).succeeded() &&
                           adapter.directory_.flush().succeeded() && !adapter.blob_.saved.empty();
    MeshPeerDirectoryCore restored(adapter.blob_);
    if (!restored.begin().succeeded()) throw std::runtime_error("directory restore failed");
    adapter.destination_registry_.clear();
    const bool cold = adapter.destination_registry_.size() == 0;
    adapter.peer_directory_service_.setDirectory(&restored);
    const bool accepted_after = adapter.acceptVerifiedEnvelopeForDestination(destination.data(), {}, false, true,
                                                                             wire.data() + offset, wire.size() - offset, nullptr, 0, hash.data(), &awaiting, nullptr);
    MeshIncomingText after;
    const bool queued_verified = adapter.text_receive_queue_.pop(&after);
    auto forged = wire;
    forged[32] ^= 1;
    adapter.acceptVerifiedEnvelopeForDestination(destination.data(), {}, false, true,
                                                 forged.data() + offset, forged.size() - offset, nullptr, 0, nullptr, nullptr, nullptr);
    MeshIncomingText bad;
    const bool queued_forged = adapter.text_receive_queue_.pop(&bad);
    std::cout << (outgoing ? "OUTFLOW " : "FLOW ") << consumed << ' ' << queued_unknown << ' ' << first.source_unverified << ' '
              << pending_created << ' ' << accepts_bad_signature << ' ' << accepts_wrong_binding << ' '
              << learned << ' ' << resolved << ' ' << persisted << ' ' << cold << ' '
              << accepted_after << ' ' << queued_verified << ' ' << after.source_unverified << ' ' << queued_forged << ' ';
    printHex(after.reticulum_lxmf_hash, 32);
    std::cout << ' ';
    if (adapter.interfaces_.frames.size() != 1) throw std::runtime_error("unexpected path-request count");
    printHex(adapter.interfaces_.frames.front().data(), adapter.interfaces_.frames.front().size());
    std::cout << ' ';
    printHex(reinterpret_cast<const uint8_t*>(after.text.data()), after.text.size());
    if (outgoing)
    {
        auto* recipient = adapter.findOrLoadPeerByDestinationHash(wire.data() + 16);
        std::array<uint8_t, 500> packet{};
        std::array<uint8_t, 32> outgoing_hash{};
        size_t packet_size = packet.size();
        bool built, sent;
        if (public_sender)
        {
            const auto retry = adapter.sendTextToReticulumDestination(ChannelId::PRIMARY, original.content, 0, requested);
            built = retry.ok && adapter.link_manager_.size() == 0 && adapter.delivery_notifier_.sent_count == 1;
            sent = retry.ok && adapter.interfaces_.frames.size() == 2;
            std::array<uint8_t, 500> encoded{};
            size_t encoded_size = encoded.size();
            if (!encodeTextPayload(adapter.currentTimestampSeconds(), "", original.content.c_str(), encoded.data(), &encoded_size))
                throw std::runtime_error("public outgoing canonical payload");
            computeMessageHash(requested.destination_hash, adapter.identity_.destinationHash(), encoded.data(), encoded_size, outgoing_hash.data());
            built = built && retry.msg_id == adapter.messageIdFromHash(outgoing_hash.data());
            reticulum::ParsedPacket parsed_out;
            if (sent && reticulum::parsePacket(adapter.interfaces_.frames.back().data(), adapter.interfaces_.frames.back().size(), &parsed_out))
            {
                uint8_t packet_hash[32];
                reticulum::computePacketHash(adapter.interfaces_.frames.back().data(), adapter.interfaces_.frames.back().size(), packet_hash);
                auto* receipt = adapter.delivery_attempt_ledger_.findReceiptByProofHash(packet_hash);
                if (!receipt || receipt->message_id != retry.msg_id || receipt->kind != runtime::DeliveryAttemptKind::DirectPacket)
                    throw std::runtime_error("outgoing proof ledger missing");
            }
        }
        else
        {
            built = recipient && adapter.buildSignedMessagePacket(*recipient, wire.data() + 96, wire.size() - 96,
                                                                  packet.data(), &packet_size, outgoing_hash.data());
            sent = built && adapter.routeAndSendPacket(packet.data(), packet_size, true);
        }
        std::cout << ' ' << built << ' ' << sent << ' ';
        printHex(outgoing_hash.data(), outgoing_hash.size());
        std::cout << ' ';
        uint8_t combined[64];
        std::memcpy(combined, adapter.identity_.encryptionPublicKey(), 32);
        std::memcpy(combined + 32, adapter.identity_.signingPublicKey(), 32);
        printHex(combined, sizeof(combined));
        std::cout << ' ';
        if (sent) printHex(adapter.interfaces_.frames.back().data(), adapter.interfaces_.frames.back().size());
        else std::cout << '-';
    }
    std::cout << '\n';
    adapter.peer_directory_service_.setDirectory(&adapter.directory_);
}
static void exercisePublicLinkFlow(chat::lxmf::LxmfAdapter& adapter,
                                   const std::vector<uint8_t>& address,
                                   const std::vector<uint8_t>& body,
                                   const std::vector<uint8_t>& announcement)
{
    using namespace chat;
    using namespace chat::lxmf;
    const std::string text(body.begin(), body.end());
    const auto destination = makeReticulumDestinationIdentity(address.data());
    const auto initial = adapter.sendTextToReticulumDestination(ChannelId::PRIMARY, text, 0, destination);
    if (adapter.interfaces_.frames.size() != 1) throw std::runtime_error("missing initial path request");
    std::cout << "PATH " << initial.ok << ' ' << static_cast<unsigned>(initial.failure) << ' ' << initial.detail << ' ';
    printHex(adapter.interfaces_.frames.front().data(), adapter.interfaces_.frames.front().size());
    std::cout << '\n';
    reticulum::ParsedPacket packet;
    runtime::AnnounceIngestOptions options;
    options.now_ms = millis();
    options.now_s = adapter.currentTimestampSeconds();
    options.path_ttl_ms = kPathTtlMs;
    options.pending_path_request_ttl_ms = kPendingPathRequestTtlMs;
    options.max_paths = 96;
    options.max_transport_hops = 128;
    options.ingress_interface_id = 1;
    runtime::AnnounceIngestResult result;
    const bool learned = reticulum::parsePacket(announcement.data(), announcement.size(), &packet) &&
                         adapter.announce_ingestor_.ingest(announcement.data(), announcement.size(), packet, adapter.identity_,
                                                           adapter.destination_registry_, adapter.path_manager_, options, &result) &&
                         result.status == runtime::AnnounceIngestResult::Status::Accepted && result.learned_peer;
    if (!learned || !adapter.peer_directory_service_.recordPeer(*result.learned_peer, MeshPeerSource::DiscoveryResponse, false, false, options.now_s).succeeded() || !adapter.directory_.flush().succeeded())
        throw std::runtime_error(std::string("link recipient discovery/persistence: ") + result.reason);
    MeshPeerDirectoryCore restored(adapter.blob_);
    if (!restored.begin().succeeded()) throw std::runtime_error("link recipient restore");
    adapter.destination_registry_.clear();
    adapter.peer_directory_service_.setDirectory(&restored);
    const auto queued = adapter.sendTextToReticulumDestination(ChannelId::PRIMARY, text, 0, destination);
    auto* session = adapter.link_manager_.findOpenSessionByDestination(address.data(), runtime::LocalDestinationKind::Delivery);
    if (!session || adapter.interfaces_.frames.size() != 2) throw std::runtime_error("link request not emitted");
    std::cout << "LINK_REQUEST " << queued.ok << ' ' << adapter.link_manager_.deferredPayloadCount(*session) << ' '
              << adapter.delivery_notifier_.delivered_count << ' ' << queued.msg_id << ' ';
    printHex(session->link_id, 16);
    std::cout << ' ';
    uint8_t public_key[64];
    adapter.identity_.combinedPublicKey(public_key);
    printHex(public_key, sizeof(public_key));
    std::cout << ' ';
    printHex(adapter.interfaces_.frames.back().data(), adapter.interfaces_.frames.back().size());
    std::cout << std::endl;
    std::string reply, operation, wire_hex;
    if (!std::getline(std::cin, reply)) throw std::runtime_error("missing peer link proof");
    std::istringstream proof_input(reply);
    proof_input >> operation >> wire_hex;
    if (operation != "PROOF") throw std::runtime_error("expected PROOF");
    auto proof = bytes(wire_hex);
    reticulum::ParsedPacket proof_packet;
    if (!reticulum::parsePacket(proof.data(), proof.size(), &proof_packet)) throw std::runtime_error("proof packet parse");
    auto forged = proof;
    forged[proof_packet.payload - proof.data()] ^= 1;
    reticulum::ParsedPacket forged_packet;
    if (!reticulum::parsePacket(forged.data(), forged.size(), &forged_packet)) throw std::runtime_error("forged proof packet parse");
    const bool bad_handshake = adapter.handleLinkProofPacket(*session, forged.data(), forged.size(), forged_packet);
    const bool pending_after_bad = session->state == runtime::LinkState::Pending;
    const size_t before_frames = adapter.interfaces_.frames.size();
    clock_ms = 1500;
    const bool established = adapter.handleLinkProofPacket(*session, proof.data(), proof.size(), proof_packet);
    std::cout << "LINK_FRAMES " << bad_handshake << ' ' << pending_after_bad << ' ' << established << ' '
              << (session->state == runtime::LinkState::Active) << ' ' << adapter.delivery_notifier_.delivered_count << ' '
              << adapter.interfaces_.frames.size() - before_frames;
    for (size_t i = before_frames; i < adapter.interfaces_.frames.size(); ++i)
    {
        std::cout << ' ';
        printHex(adapter.interfaces_.frames[i].data(), adapter.interfaces_.frames[i].size());
    }
    std::cout << std::endl;
    if (!std::getline(std::cin, reply)) throw std::runtime_error("missing peer packet receipt");
    std::istringstream receipt_input(reply);
    receipt_input >> operation >> wire_hex;
    if (operation != "RECEIPT") throw std::runtime_error("expected RECEIPT");
    auto receipt = bytes(wire_hex);
    reticulum::ParsedPacket receipt_packet;
    if (!reticulum::parsePacket(receipt.data(), receipt.size(), &receipt_packet) || receipt_packet.payload_len < 96)
        throw std::runtime_error("receipt packet parse");
    auto bad_receipt = receipt;
    bad_receipt[(receipt_packet.payload - receipt.data()) + 32] ^= 1;
    reticulum::ParsedPacket bad_receipt_packet;
    if (!reticulum::parsePacket(bad_receipt.data(), bad_receipt.size(), &bad_receipt_packet)) throw std::runtime_error("bad receipt parse");
    const bool accepts_bad_receipt = adapter.handleLinkProofPacket(*session, bad_receipt.data(), bad_receipt.size(), bad_receipt_packet);
    const unsigned after_bad_receipt = adapter.delivery_notifier_.delivered_count;
    const bool accepts_receipt = adapter.handleLinkProofPacket(*session, receipt.data(), receipt.size(), receipt_packet);
    const bool accepts_duplicate = adapter.handleLinkProofPacket(*session, receipt.data(), receipt.size(), receipt_packet);
    std::cout << "DONE " << accepts_bad_receipt << ' ' << after_bad_receipt << ' ' << accepts_receipt << ' '
              << accepts_duplicate << ' ' << adapter.delivery_notifier_.delivered_count << ' '
              << adapter.delivery_attempt_ledger_.size() << ' ' << adapter.link_manager_.deferredPayloadCount(*session) << '\n';
    adapter.peer_directory_service_.setDirectory(&adapter.directory_);
}
int esp_envelope_review_main()
{
    std::string line;
    while (std::getline(std::cin, line))
    {
        std::istringstream input(line);
        std::string mode, key_hex, source_hex, destination_hex, wire_hex;
        input >> mode;
        if (mode == "announce_only")
        {
            input >> wire_hex;
            clock_ms = 1000;
            chat::lxmf::LxmfAdapter adapter;
            exerciseAnnounceOnly(adapter, bytes(wire_hex));
            continue;
        }
        input >> key_hex >> source_hex >> destination_hex >> wire_hex;
        auto key = bytes(key_hex), source = bytes(source_hex), destination = bytes(destination_hex), wire = bytes(wire_hex);
        if (key.size() != 64 || source.size() != 16 || destination.size() != 16) return 2;
        clock_ms = 1000;
        chat::lxmf::LxmfAdapter adapter;
        if (mode == "link_public")
        {
            std::string announcement_hex;
            input >> announcement_hex;
            exercisePublicLinkFlow(adapter, source, wire, bytes(announcement_hex));
            continue;
        }
        if (mode == "flow" || mode == "flow_tail" || mode == "outflow" || mode == "public_outflow")
        {
            std::string announcement_hex;
            input >> announcement_hex;
            exerciseAuthorFlow(adapter, wire, destination, bytes(announcement_hex), mode == "flow_tail",
                               mode == "outflow" || mode == "public_outflow", mode == "public_outflow");
            continue;
        }
        adapter.known_author = mode != "unknown";
        std::copy(destination.begin(), destination.end(), adapter.identity_.destination.begin());
        std::memcpy(adapter.author.destination_hash, source.data(), 16);
        std::memcpy(adapter.author.sig_pub, key.data() + 32, 32);
        uint8_t identity_hash[32];
        chat::reticulum::fullHash(key.data(), key.size(), identity_hash);
        std::memcpy(adapter.author.identity_hash, identity_hash, 16);
        adapter.author.node_id = chat::reticulum::nodeIdFromDestinationHash(source.data());
        if (adapter.known_author) adapter.destination_registry_.upsertDestination(source.data()) = adapter.author;
        chat::lxmf::runtime::LinkSession session{};
        session.destination = chat::lxmf::runtime::LocalDestinationKind::Delivery;
        std::array<uint8_t, 32> hash{};
        hash.fill(0xa5);
        bool awaiting = true;
        const auto conversation = mode == "group" ? chat::makeReticulumDestinationIdentity(destination.data()) : chat::ReticulumPeerIdentity{};
        const bool accepted = adapter.acceptVerifiedEnvelopeForDestination(destination.data(), conversation, mode == "group", true,
                                                                           wire.data(), wire.size(), nullptr, 0, hash.data(), &awaiting, mode == "link" ? &session : nullptr);
        chat::MeshIncomingText incoming;
        const bool queued = adapter.text_receive_queue_.pop(&incoming);
        std::cout << accepted << ' ' << awaiting << ' ' << queued << ' ' << incoming.source_unverified << ' ' << incoming.encrypted << ' ';
        printHex(hash.data(), hash.size());
        std::cout << ' ';
        printHex(incoming.reticulum_lxmf_hash, 32);
        std::cout << ' ';
        printHex(incoming.reticulum_identity.destination_hash, 16);
        std::cout << ' ';
        printHex(reinterpret_cast<const uint8_t*>(incoming.text.data()), incoming.text.size());
        std::cout << ' ' << adapter.interfaces_.frames.size() << ' ' << adapter.forgotten << ' ' << session.remote_identity_known << ' ';
        printHex(session.peer_identity_sig_pub, 32);
        std::cout << '\n';
    }
    return 0;
}
int main()
{
    try
    {
        return esp_envelope_review_main();
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 4;
    }
}
