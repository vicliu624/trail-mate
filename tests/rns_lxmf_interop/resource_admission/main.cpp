#include "chat/infra/lxmf/lxmf_incoming_receipts.h"
#include "chat/infra/lxmf/lxmf_link_manager.h"
#include "chat/infra/lxmf/lxmf_resource_admission.h"
#include "chat/infra/lxmf/lxmf_resource_receive.h"
#include <cassert>
#include <cstdio>
#include <iostream>
#include <sstream>
#include <string>

struct Allocation
{
    void* pointer = nullptr;
    std::size_t size = 0;
};
static Allocation allocations[2048];
static std::size_t live_bytes, peak_bytes, calls;
static long fail_at = -1;
void* heap_caps_malloc(std::size_t size, unsigned)
{
    if (static_cast<long>(calls++) == fail_at) return nullptr;
    void* pointer = std::malloc(size);
    assert(pointer);
    for (auto& item : allocations)
        if (!item.pointer)
        {
            item = {pointer, size};
            live_bytes += size;
            peak_bytes = std::max(peak_bytes, live_bytes);
            return pointer;
        }
    std::abort();
}
void heap_caps_free(void* pointer)
{
    if (!pointer) return;
    for (auto& item : allocations)
        if (item.pointer == pointer)
        {
            live_bytes -= item.size;
            item = {};
            std::free(pointer);
            return;
        }
    std::abort();
}
namespace platform::ui::reticulum_receive
{
static unsigned starts, completes;
void begin(const uint8_t*, const uint8_t*, uint32_t, uint32_t) { ++starts; }
void update(const uint8_t*, uint32_t, uint32_t) {}
void complete(const uint8_t*) { ++completes; }
} // namespace platform::ui::reticulum_receive
namespace chat::lxmf
{
using runtime::LinkResourceTransfer;
using runtime::LinkSession;
using runtime::LocalDestinationKind;
struct QuietSerial
{
    template <typename... T>
    void printf(const char*, T...) {}
} Serial;
void formatHashPrefix(const uint8_t*, char* out, size_t size)
{
    if (size) out[0] = 0;
}
void copyHash(uint8_t* out, const uint8_t* in, size_t size) { std::memcpy(out, in, size); }
bool hashesEqual(const uint8_t* a, const uint8_t* b, size_t size) { return std::memcmp(a, b, size) == 0; }
bool fullHashJoined(const uint8_t* a, size_t an, const uint8_t* b, size_t bn, uint8_t* out) { return reticulum::fullHashJoined(a, an, b, bn, out); }
uint32_t now_ms = 1;
uint32_t millis() { return now_ms; }
size_t resourceHashmapSegmentCapacity(uint16_t mdu) { return (mdu - 134U) / 4U; }
class LxmfAdapter
{
  public:
    struct PendingNomadPageRequest
    {
    };
    enum class PageFailureKind
    {
        None
    };
    runtime::LinkManager link_manager_;
    struct ExcludedCustodyOwner
    {
        bool live = false;
        runtime::IncomingReceiptTransport transport;
    } pending_propagation_;
    unsigned rejects = 0, requests = 0, proofs = 0, deliveries = 0, token_ok = 0;
    bool fail_send = false, accept_delivery = true;
    std::string delivered, proof;
    bool handleLinkResourceAdvertisement(LinkSession&, const uint8_t*, size_t);
    bool requestNextResourceWindow(LinkSession&, LinkResourceTransfer&);
    bool handleLinkResourceHashmapUpdate(LinkSession&, const uint8_t*, size_t);
    bool handleLinkResourcePart(LinkSession&, const reticulum::ParsedPacket&);
    bool cancel(LinkSession&, const uint8_t*, size_t);
    bool sendLinkPacket(LinkSession&, reticulum::PacketType, reticulum::PacketContext context, const uint8_t* data, size_t size, bool)
    {
        if (context == reticulum::PacketContext::ResourceRcl) ++rejects;
        else if (context == reticulum::PacketContext::ResourceReq) ++requests;
        else if (context == reticulum::PacketContext::ResourcePrf)
        {
            ++proofs;
            proof.clear();
            const char* hex = "0123456789abcdef";
            for (std::size_t i = 0; i < size; ++i)
            {
                proof += hex[data[i] >> 4];
                proof += hex[data[i] & 15];
            }
        }
        else assert(false);
        return !fail_send;
    }
    bool acceptVerifiedEnvelope(const uint8_t* data, size_t size, const uint8_t*, size_t)
    {
        if (!accept_delivery) return false;
        ++deliveries;
        delivered.assign(reinterpret_cast<const char*>(data), size);
        return true;
    }
    bool acceptEnvelopeWithReceipt(const runtime::IncomingReceiptTransport& transport,
                                   const uint8_t* data, size_t size, const uint8_t* raw, size_t raw_size,
                                   uint8_t*, bool* awaiting_commit, LinkSession* session)
    {
        // Application acceptance was already an explicit synchronous port in
        // this resource-only fixture. Real inbox/custody commits are separate.
        assert(session && transport.kind == runtime::IncomingProofKind::LinkResource);
        assert(transport.link_generation == session->incarnation && !pending_propagation_.live);
        if (awaiting_commit) *awaiting_commit = false;
        return acceptVerifiedEnvelope(data, size, raw, raw_size);
    }
    bool handlePropagationRequest(LinkSession&, const DecodedLinkRequest&, const uint8_t*, size_t) { return true; }
    bool sendLinkResponse(LinkSession&, const uint8_t*, size_t, const uint8_t*, size_t, bool) { return true; }
    bool handlePropagationBatch(LinkSession&, const uint8_t*, size_t,
                                const runtime::IncomingReceiptTransport* = nullptr, bool* awaiting_commit = nullptr,
                                runtime::ResourceStorage<uint8_t>* = nullptr, LinkResourceTransfer* = nullptr)
    {
        if (awaiting_commit) *awaiting_commit = false;
        return true;
    }
    PendingNomadPageRequest* findPendingNomadPageRequestById(const uint8_t*, const uint8_t*, size_t) { return nullptr; }
    void updateNomadPageProgress(PendingNomadPageRequest&, unsigned, const char*, const char*, bool, bool, PageFailureKind) {}
};
namespace rtnet
{
struct Active
{
    struct
    {
        bool service_enabled = true;
    } propagation;
};
Active& active()
{
    static Active state;
    return state;
}
} // namespace rtnet
#include "resource_actual.inc"
} // namespace chat::lxmf

static std::vector<uint8_t> unhex(const std::string& hex)
{
    std::vector<uint8_t> bytes;
    for (std::size_t i = 0; i < hex.size(); i += 2) bytes.push_back(std::stoul(hex.substr(i, 2), nullptr, 16));
    return bytes;
}
int main()
{
    std::string line;
    while (std::getline(std::cin, line))
    {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        const auto name = line;
        assert(live_bytes == 0 && chat::lxmf::runtime::ResourceAdmissionLease::reservedBytes() == 0);
        calls = peak_bytes = 0;
        fail_at = -1;
        platform::ui::reticulum_receive::starts = platform::ui::reticulum_receive::completes = 0;
        {
            chat::lxmf::LxmfAdapter adapter;
            chat::lxmf::runtime::LinkSession sessions[5];
            for (unsigned i = 0; i < 5; ++i)
            {
                sessions[i].link_id[0] = i + 1;
                sessions[i].mdu = 431;
                for (unsigned j = 0; j < 64; ++j) sessions[i].derived_key[j] = j;
            }
            while (std::getline(std::cin, line))
            {
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (line == "end") break;
                std::istringstream input(line);
                std::string command, hex;
                unsigned link = 0;
                input >> command >> link >> hex;
                assert(link < 5);
                auto& session = sessions[link];
                if (command == "fail") fail_at = static_cast<long>(calls) + std::stol(hex);
                else if (command == "zero_lease")
                {
                    chat::lxmf::runtime::ResourceAdmissionLease zero, occupied[4], extra;
                    assert(!zero.acquire(session.link_id, 0, 0) && !zero.active());
                    assert(chat::lxmf::runtime::ResourceAdmissionLease::reservedBytes() == 0);
                    for (unsigned i = 0; i < 4; ++i) assert(occupied[i].acquire(sessions[i].link_id, 1, 0));
                    assert(!extra.acquire(sessions[4].link_id, 1, 0));
                    assert(chat::lxmf::runtime::ResourceAdmissionLease::reservedBytes() == 4);
                }
                else if (command == "sendfail") adapter.fail_send = std::stoul(hex);
                else if (command == "deliveryfail") adapter.accept_delivery = !std::stoul(hex);
                else if (command == "cull")
                {
                    chat::lxmf::now_ms = std::stoul(hex);
                    adapter.link_manager_.cullResources(session, chat::lxmf::now_ms, {60000});
                }
                else if (command == "close") adapter.link_manager_.closeSession(session, chat::lxmf::runtime::LinkCloseReason::RemoteClose, 3);
                else if (command == "pending" || command == "pn_pending")
                {
                    const auto id = unhex(hex);
                    session.destination = command == "pending" ? chat::lxmf::runtime::LocalDestinationKind::NomadPage : chat::lxmf::runtime::LocalDestinationKind::Propagation;
                    adapter.link_manager_.queuePendingRequest(session, id.data(), id.size(), 1, true);
                }
                else if (command == "token")
                {
                    auto token = unhex(hex);
                    std::vector<uint8_t> scratch(token.size(), 0xaa), output(token.size(), 0xcc);
                    std::size_t size = link == 3 ? 1 : output.size();
                    auto* scratch_pointer = link == 2 ? token.data() : scratch.data();
                    auto* output_pointer = link == 4 ? output.data() : scratch_pointer;
                    const bool ok = chat::reticulum::tokenDecryptWithScratch(session.derived_key, 64, token.data(), token.size(),
                                                                             output_pointer, &size, scratch_pointer, link == 1 ? 1 : scratch.size());
                    adapter.token_ok += ok;
                    assert(ok || size == 0);
                }
                else
                {
                    const auto bytes = unhex(hex);
                    if (command == "adv") adapter.handleLinkResourceAdvertisement(session, bytes.data(), bytes.size());
                    else if (command == "hmu") adapter.handleLinkResourceHashmapUpdate(session, bytes.data(), bytes.size());
                    else if (command == "cancel") adapter.cancel(session, bytes.data(), bytes.size());
                    else if (command == "part")
                    {
                        chat::reticulum::ParsedPacket packet{};
                        packet.payload = bytes.data();
                        packet.payload_len = bytes.size();
                        adapter.handleLinkResourcePart(session, packet);
                    }
                    else
                    {
                        std::fprintf(stderr, "unknown command: %s\n", command.c_str());
                        assert(false);
                    }
                }
            }
            unsigned resources = 0;
            for (auto& session : sessions) resources += session.incoming_resources.size();
            unsigned ready = 0;
            for (const auto& session : sessions)
                for (const auto& pending : session.pending_requests) ready += pending.response_ready;
            std::size_t pending_capacity = 0;
            for (const auto& session : sessions)
            {
                pending_capacity += session.pending_requests.capacity() * sizeof(chat::lxmf::runtime::LinkPendingRequest);
                for (const auto& pending : session.pending_requests) pending_capacity += pending.request_id.capacity() + pending.response.capacity();
            }
            std::printf("{\"name\":\"%s\",\"resources\":%u,\"requests\":%u,\"rejects\":%u,\"proofs\":%u,\"deliveries\":%u,\"starts\":%u,\"completes\":%u,\"live\":%zu,\"peak\":%zu,\"calls\":%zu,\"reserved\":%zu,\"ready\":%u,\"token_ok\":%u,\"resource_live\":%zu,\"proof\":\"%s\"}\n",
                        name.c_str(), resources, adapter.requests, adapter.rejects, adapter.proofs, adapter.deliveries,
                        platform::ui::reticulum_receive::starts, platform::ui::reticulum_receive::completes,
                        live_bytes, peak_bytes, calls, chat::lxmf::runtime::ResourceAdmissionLease::reservedBytes(), ready, adapter.token_ok,
                        live_bytes - pending_capacity, adapter.proof.c_str());
        }
        assert(live_bytes == 0 && chat::lxmf::runtime::ResourceAdmissionLease::reservedBytes() == 0);
        chat::lxmf::now_ms = 1;
    }
}
