#include "platform/esp/arduino_common/chat/infra/lxmf/lxmf_propagation_client.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace chat::lxmf
{
using runtime::LinkState;
using runtime::LocalDestinationKind;
using runtime::PendingPropagationUpload;
using runtime::PropagationPeerState;
struct QuietSerial
{
    template <typename... Args>
    void printf(const char*, Args...) {}
} Serial;
inline uint32_t currentTimestampSeconds() { return 1000; }
inline void formatHashPrefix(const uint8_t*, char* out, size_t size)
{
    if (size) out[0] = 0;
}
class LxmfAdapter
{
  public:
    struct LinkSession
    {
        LinkState state = LinkState::Pending;
        std::vector<runtime::DeferredLinkPayload> deferred_payloads;
    } session;
    runtime::PropagationClient propagation_client_;
    bool prepare_allowed = true, open_allowed = false;
    struct ExcludedDeliveryOwner
    {
        const uint8_t* payload = nullptr;
        size_t payload_size = 0, payload_capacity = 0;
        bool propagation_batch = false;
    } delivery_;
    bool matchesDeliveryUpload(const PendingPropagationUpload&) const
    {
        // These uploads belong to the actual PN client, never the separate
        // F02 delivery owner. Unexpected delivery ownership must fail loudly.
        if (delivery_.payload || delivery_.payload_size || delivery_.payload_capacity || delivery_.propagation_batch)
            throw std::runtime_error("unexpected F02 ownership in the PN retry fixture");
        return false;
    }
    bool deliveryPostageCurrent() const
    {
        throw std::runtime_error("unexpected F02 guard in the PN retry fixture");
    }
    struct Ledger
    {
        void removePropagationReceipt(const uint8_t*) {}
    } delivery_attempt_ledger_;
    struct Manager
    {
        runtime::ResourcePayloadBuffer wire;
        void appendDeferredPayload(LinkSession&, runtime::DeferredLinkPayload value) { wire = std::move(value.payload); }
    } link_manager_;
    bool preparePropagationPeer(const PropagationPeerState&, runtime::PeerInfo*) { return prepare_allowed; }
    LinkSession* ensureOutboundLinkSession(runtime::PeerInfo&, LocalDestinationKind, bool*) { return open_allowed ? &session : nullptr; }
    MessageId propagationUploadMessageId(const PendingPropagationUpload&) { return 1; }
    bool sendLinkIdentify(LinkSession&) { return true; }
    void flushDeferredLinkPayloads(LinkSession&) {}
    bool queueReadyPropagationUpload(PendingPropagationUpload&, const PropagationPeerState&);
};
#include "upload_queue_actual.inc"
} // namespace chat::lxmf

using namespace chat::lxmf;
using namespace chat::lxmf::runtime;
using Bytes = std::vector<uint8_t>;
static size_t checks = 0, failures = 0;
static void check(bool value, const char* reason)
{
    ++checks;
    if (!value)
    {
        ++failures;
        std::cerr << "CHECK_FAIL " << reason << '\n';
    }
}
static std::string hex(const uint8_t* bytes, size_t size)
{
    static const char chars[] = "0123456789abcdef";
    std::string result;
    for (size_t i = 0; i < size; ++i)
    {
        result += chars[bytes[i] >> 4];
        result += chars[bytes[i] & 15];
    }
    return result;
}
static Bytes canonical()
{
    // A small opaque destination+ciphertext container. This target validates
    // PN postage/canonical ownership, not recipient decryption or signatures.
    Bytes value(320);
    for (size_t i = 0; i < value.size(); ++i) value[i] = uint8_t(17U + i * 31U);
    return value;
}
static PendingPropagationUpload upload(const Bytes& original)
{
    PendingPropagationUpload value;
    value.transient_data.assign(original.begin(), original.end());
    chat::reticulum::fullHash(original.data(), original.size(), value.transient_id);
    value.created_ms = 100;
    return value;
}
static PropagationPeerState node(uint8_t id, uint8_t cost)
{
    PropagationPeerState value;
    std::memset(value.propagation_hash, id, sizeof(value.propagation_hash));
    value.stamp_cost = cost;
    return value;
}
static bool stamp(PropagationClient& client, PendingPropagationUpload& pending)
{
    if (!client.beginUploadStamp(pending)) return false;
    unsigned polls = 0;
    while (client.stamp().state() != PropagationStampRuntime::State::Complete &&
           client.stamp().state() != PropagationStampRuntime::State::Failed && ++polls < 10000)
        client.stamp().poll();
    uint8_t result[32];
    return client.stamp().takeStamp(result) && client.completeUploadStamp(pending, result);
}
static void witness(const char* label, LxmfAdapter& adapter, PendingPropagationUpload& pending,
                    const PropagationPeerState& peer, const Bytes& original)
{
    uint8_t expected[32], actual[32];
    chat::reticulum::fullHash(original.data(), original.size(), expected);
    check(pending.state == PropagationUploadState::Ready, "upload ready");
    check(pending.transient_data.size() == original.size() + 32, "exactly one outer32 suffix");
    check(std::equal(original.begin(), original.end(), pending.transient_data.begin()), "canonical prefix unchanged");
    check(!std::memcmp(expected, pending.transient_id, 32), "original transient ID unchanged");
    chat::reticulum::fullHash(pending.transient_data.data(), pending.transient_data.size() - 32, actual);
    check(!std::memcmp(expected, actual, 32), "receiver canonical hash matches original transient");
    adapter.open_allowed = true;
    check(adapter.queueReadyPropagationUpload(pending, peer), "actual Adapter queue succeeds after Link recovery");
    std::cout << "PN_RETRY_CAPTURE {\"label\":\"" << label << "\",\"cost\":" << unsigned(peer.stamp_cost)
              << ",\"canonical_hex\":\"" << hex(original.data(), original.size())
              << "\",\"transient_hex\":\"" << hex(expected, 32)
              << "\",\"wire_hex\":\"" << hex(adapter.link_manager_.wire.data(), adapter.link_manager_.wire.size()) << "\"}\n";
}
static void retryCase(const char* label, unsigned mode)
{
    auto adapter = std::make_unique<LxmfAdapter>();
    auto& client = adapter->propagation_client_;
    const auto original = canonical();
    auto pending = upload(original);
    auto peer = node(0x31, 2);
    client.bindUploadNode(pending, peer);
    check(stamp(client, pending), "initial real incremental PN stamp");
    const auto ready = pending.transient_data;
    check(!adapter->queueReadyPropagationUpload(pending, peer), "actual Adapter Link-open failure retains pending");
    check(pending.state == PropagationUploadState::Ready && pending.transient_data == ready, "Ready bytes retained on open failure");
    if (mode == 0)
    {
        check(!client.bindUploadNode(pending, peer), "same node unchanged");
        check(pending.transient_data == ready, "same node retry retains stamp");
    }
    else
    {
        if (mode == 1) client.markUploadWaitingForNode(pending);
        if (mode == 2 || mode == 5) peer.propagation_hash[0]++;
        if (mode == 3) peer.stamp_cost = 3;
        if (mode == 4) peer.stamp_cost = 1;
        client.bindUploadNode(pending, peer);
        check(stamp(client, pending), "real PN stamp after rebind");
        if (mode == 5)
        {
            peer.stamp_cost = 3;
            client.bindUploadNode(pending, peer);
            peer.stamp_cost = 1;
            client.bindUploadNode(pending, peer);
            check(stamp(client, pending), "repeated rebind replaces one stamp");
        }
    }
    witness(label, *adapter, pending, peer, original);
}
int main()
{
    try
    {
        retryCase("same_node_open_recovery", 0);
        retryCase("waiting_node_recovery", 1);
        retryCase("changed_node", 2);
        retryCase("increased_cost", 3);
        retryCase("decreased_cost", 4);
        retryCase("repeated_rebind", 5);
        PropagationClient client;
        auto peer = node(0x51, 2);
        auto value = upload(canonical());
        auto* pending = client.queueUpload(std::move(value), 2);
        check(pending != nullptr, "actual pending queue");
        client.bindUploadNode(*pending, peer);
        check(client.beginUploadStamp(*pending), "begin before cancellation");
        auto cancelled = client.takeAllPendingUploads();
        client.resetForDisabled();
        check(cancelled.size() == 1 && !client.hasPendingUploads(), "actual owner cancellation drains queue");
        check(client.stamp().state() == PropagationStampRuntime::State::Idle, "cancel resets stamp worker");
        value = upload(canonical());
        pending = client.queueUpload(std::move(value), 2);
        client.bindUploadNode(*pending, peer);
        check(stamp(client, *pending), "stamp before expiry");
        client.markExpiredUploads(1101, 1000);
        auto expired = client.takeFailedUploads();
        check(expired.size() == 1 && !client.hasPendingUploads(), "expiry reports failed upload once");
        check(client.takeFailedUploads().empty(), "expiry does not repeat result");
        value = upload(canonical());
        client.bindUploadNode(value, peer);
        check(stamp(client, value), "stamp before canonical corruption");
        value.transient_data[16] ^= 1;
        const auto corrupted = value.transient_data;
        peer.stamp_cost++;
        check(!client.bindUploadNode(value, peer) && value.state == PropagationUploadState::Failed,
              "rebind rejects changed canonical domain");
        check(value.transient_data == corrupted, "failed canonical ownership never truncates bytes");
        value = upload(canonical());
        client.bindUploadNode(value, peer);
        check(stamp(client, value), "stamp before unexpected suffix");
        value.transient_data.insert(value.transient_data.end(), 32, 0x6b);
        const auto double_suffix = value.transient_data;
        client.markUploadWaitingForNode(value);
        check(value.state == PropagationUploadState::Failed && value.transient_data == double_suffix,
              "waiting transition rejects unowned second suffix without truncation");
        value = upload(canonical());
        client.bindUploadNode(value, peer);
        value.transient_id[0] ^= 1;
        const auto wrong_id = value.transient_data;
        check(!client.beginUploadStamp(value) && value.state == PropagationUploadState::Failed && value.transient_data == wrong_id,
              "begin rejects changed transient binding");
        value = upload(canonical());
        client.bindUploadNode(value, peer);
        check(client.beginUploadStamp(value), "begin before payload mutation");
        value.transient_data[20] ^= 1;
        const auto mutated = value.transient_data;
        uint8_t unused_stamp[32]{};
        check(!client.completeUploadStamp(value, unused_stamp) && value.state == PropagationUploadState::Failed && value.transient_data == mutated,
              "completion rejects mutated canonical payload without appending");
        client.resetForDisabled();
        std::cout << "PN_UPLOAD_RETRY checks=" << checks << " failures=" << failures << '\n';
        return failures ? 1 : 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 2;
    }
}
