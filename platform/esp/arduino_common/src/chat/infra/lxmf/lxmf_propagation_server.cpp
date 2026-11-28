#include "platform/esp/arduino_common/chat/infra/lxmf/lxmf_propagation_server.h"
#include "chat/infra/lxmf/lxmf_postage_sha256.h"
#include "platform/esp/arduino_common/storage/sd_card_runtime.h"
#include "platform/esp/arduino_common/storage/sd_record_file_io.h"
#include "platform/esp/common/storage/propagation_custody_file_store.h"
#include "platform/esp/common/storage/snapshot_stream_sha256.h"
#include <cstring>
#include <mutex>

namespace chat::lxmf::runtime
{
namespace
{
namespace sd = ::platform::esp::arduino_common::storage;
namespace storage = ::platform::esp::storage;
using EspPnSha256 = postage::SoftwareSha256;
struct Server
{
    std::mutex mutex;
    sd::SdRecordFileIo io;
    mbedtls_sha256_context hash_context;
    storage::SnapshotStreamSha256 hash{hash_context};
    storage::PropagationCustodyFileStore store{"/trailmate/lxmf/custody.bin", "/trailmate/lxmf/custody.tmp", io, hash, {16, 65536, 16U * 65536U}};
    postage::PnPostageValidator<EspPnSha256> validator;
    PropagationServiceScratch scratch;
    ResourceStorage<uint8_t> response;
    PropagationServiceStorage storage;
    PropagationOfferGrant grant;
    PropagationServerPending* owner = nullptr;
    uint64_t next_token = 1, generation = 0;
    uint32_t session = 0;
    bool ready = false;
};
Server& server()
{
    static Server instance;
    return instance;
}
bool mediaCurrent(const Server& s)
{
    return s.ready && sd::sd_card_ready() && !sd::sd_external_block_owner_active() &&
           sd::sd_media_session() == s.session;
}
void clearGrant(PropagationOfferGrant& grant)
{
    // No full-struct temporary on an ESP task stack. The ID slots contain
    // public hashes, and are inaccessible once owner/count are retired.
    grant.live = grant.consumed = false;
    grant.owner = nullptr;
    grant.count = 0;
    grant.incarnation = grant.policy = grant.storage_generation = 0;
    grant.started_ms = grant.required_mask = grant.accepted_mask = 0;
}
chat::PropagationCustodyResult admissionSnapshot(void* opaque, const uint8_t* ids, size_t count,
                                                 chat::PropagationCustodyAdmission& output)
{
    auto& s = *static_cast<Server*>(opaque);
    output = {};
    if (!mediaCurrent(s)) return chat::PropagationCustodyResult::Unavailable;
    const auto result = s.store.admissionSnapshot(ids, count, output);
    if (result != chat::PropagationCustodyResult::Ok || !mediaCurrent(s))
    {
        output = {};
        return result == chat::PropagationCustodyResult::Ok ? chat::PropagationCustodyResult::Unavailable : result;
    }
    return result;
}
void beforeErase(void* opaque)
{
    // Deleting a previously known offered ID changes its admission demand.
    // Invalidate the whole grant conservatively; the holder retires itself.
    static_cast<Server*>(opaque)->grant.live = false;
}
bool grantCurrent(Server& s, uint32_t now)
{
    if (s.grant.live && (!mediaCurrent(s) || s.grant.storage_generation != s.generation ||
                         (!s.grant.consumed && uint32_t(now - s.grant.started_ms) >= kPropagationServerOfferTimeoutMs)))
        s.grant.live = false;
    return s.grant.live;
}
bool current(void* opaque, const postage::PnPostageBinding& binding, const uint8_t* data, size_t size)
{
    const auto& s = server();
    const auto* pending = static_cast<PropagationServerPending*>(opaque);
    // Check ownership before reading any borrowed input or owner state.
    if (!pending || s.owner != pending || !mediaCurrent(s) || !pending->live ||
        pending->storage_generation != s.generation ||
        binding.owner_token != pending->binding.owner_token ||
        binding.owner_generation != pending->binding.owner_generation ||
        binding.policy_generation != pending->binding.policy_generation) return false;
    if (pending->offer_granted && (!s.grant.live || !s.grant.consumed || s.grant.owner != pending ||
                                   s.grant.storage_generation != s.generation)) return false;
    const auto begin = reinterpret_cast<uintptr_t>(pending->payload.data());
    const auto address = reinterpret_cast<uintptr_t>(data);
    return address >= begin && address - begin <= pending->payload.size() &&
           size <= pending->payload.size() - (address - begin);
}
} // namespace
PropagationServerPending::~PropagationServerPending()
{
    // Destruction cannot leave the validator borrowing freed input/context.
    auto& s = server();
    std::lock_guard<std::mutex> lock(s.mutex);
    if (s.grant.owner == this) clearGrant(s.grant);
    if (s.owner == this)
    {
        s.validator.cancel();
        s.validator.reset();
        s.owner = nullptr;
    }
    live = false;
}
PropagationServerGuard::PropagationServerGuard() : locked_(server().mutex.try_lock()) {}
PropagationServerGuard::~PropagationServerGuard()
{
    if (locked_) server().mutex.unlock();
}
const PropagationServiceStorage* PropagationServerGuard::prepare(bool response_needed)
{
    if (!locked_) return nullptr;
    auto& s = server();
    const uint32_t captured = sd::sd_media_session();
    if (!mediaCurrent(s))
    {
        s.grant.live = false;
        s.ready = false;
        if (!sd::sd_card_ready() || sd::sd_external_block_owner_active()) return nullptr;
        if (s.session != captured)
        {
            s.session = captured;
            if (++s.generation == 0) return nullptr;
            if (s.owner)
            {
                s.validator.cancel();
                // The holder retires its private state on the generation mismatch.
            }
        }
        if ((!sd::sd_is_directory("/trailmate") && !sd::sd_mkdir("/trailmate", captured)) ||
            (!sd::sd_is_directory("/trailmate/lxmf") && !sd::sd_mkdir("/trailmate/lxmf", captured)) ||
            captured != sd::sd_media_session() || !sd::sd_card_ready() ||
            sd::sd_external_block_owner_active()) return nullptr;
        s.io.bindSession(captured);
        if (s.store.recover() != chat::PropagationCustodyResult::Ok ||
            captured != sd::sd_media_session() || !sd::sd_card_ready() ||
            sd::sd_external_block_owner_active()) return nullptr;
        s.ready = true;
    }
    if (!s.generation && ++s.generation == 0) return nullptr;
    // The response ceiling is the already admitted ESP single Resource size.
    if (response_needed && !s.response.resize(65536)) return nullptr;
    s.storage = {&s.store, &s.scratch, s.response.data(), s.response.size(), s.generation,
                 &s, admissionSnapshot, beforeErase};
    return &s.storage;
}
bool PropagationServerGuard::storageCurrent(uint64_t generation) const
{
    return locked_ && generation == server().generation && mediaCurrent(server());
}
const PropagationOfferGrant* PropagationServerGuard::offer(PropagationServerPending& pending, uint32_t now)
{
    if (!locked_) return nullptr;
    auto& s = server();
    return grantCurrent(s, now) && s.grant.owner == &pending ? &s.grant : nullptr;
}
void PropagationServerGuard::releaseOffer(PropagationServerPending& pending)
{
    if (locked_ && server().grant.owner == &pending) server().grant.live = false;
}
bool PropagationServerGuard::reserveOffer(PropagationServerPending& pending, const uint8_t link[16], uint64_t incarnation,
                                          const uint8_t peer[16], uint64_t policy, uint32_t now, uint32_t required)
{
    if (!locked_ || !link || !peer || !incarnation || !policy || !required) return false;
    auto& s = server();
    if (s.owner || !mediaCurrent(s) || !s.scratch.count || s.scratch.count > 32) return false;
    if (grantCurrent(s, now))
        return s.grant.owner == &pending && s.grant.incarnation == incarnation && s.grant.policy == policy &&
               !std::memcmp(s.grant.link.data(), link, 16) && !std::memcmp(s.grant.peer.data(), peer, 16) &&
               s.grant.count == s.scratch.count && s.grant.required_mask == required &&
               !std::memcmp(s.grant.ids.data(), s.scratch.offer_ids.data(), s.grant.count * 32);
    clearGrant(s.grant);
    std::memcpy(s.grant.ids.data(), s.scratch.offer_ids.data(), s.scratch.count * 32);
    std::memcpy(s.grant.link.data(), link, 16);
    std::memcpy(s.grant.peer.data(), peer, 16);
    s.grant.owner = &pending;
    s.grant.incarnation = incarnation;
    s.grant.policy = policy;
    s.grant.storage_generation = s.generation;
    s.grant.started_ms = now;
    s.grant.required_mask = required;
    s.grant.count = s.scratch.count;
    s.grant.live = true;
    return true;
}
bool PropagationServerGuard::claim(PropagationServerPending& pending, const IncomingReceiptTransport& transport, uint32_t now)
{
    if (!locked_) return false;
    auto& s = server();
    if (s.owner || !s.next_token || !mediaCurrent(s)) return false;
    pending.offer_granted = false;
    if (grantCurrent(s, now))
    {
        if (s.grant.owner != &pending || transport.kind == IncomingProofKind::DirectPacket ||
            s.grant.incarnation != transport.link_generation || s.grant.policy != pending.config_generation + 1 ||
            s.grant.link != transport.link_id || s.grant.peer != transport.peer_identity_hash) return false;
        s.grant.consumed = true;
        pending.offer_granted = true;
    }
    pending.binding = {s.next_token++, transport.link_generation, pending.config_generation + 1};
    if (!pending.binding.owner_generation) pending.binding.owner_generation = pending.binding.owner_token;
    if (!pending.binding.policy_generation) return false;
    pending.storage_generation = s.generation;
    pending.live = true;
    s.owner = &pending;
    return true;
}
bool PropagationServerGuard::owns(const PropagationServerPending& pending) const
{
    return locked_ && server().owner == &pending;
}
void PropagationServerGuard::retire(PropagationServerPending& pending)
{
    if (!owns(pending)) return;
    auto& s = server();
    s.validator.cancel();
    s.validator.reset();
    if (s.grant.owner == &pending) clearGrant(s.grant);
    pending.live = false;
    pending.durable = false;
    pending.offer_granted = false;
    pending.payload.clear();
#if defined(ESP_PLATFORM)
    pending.admission = {};
#endif
    pending.cursor = {};
    pending.context = {};
    pending.view = {};
    s.owner = nullptr;
}
void PropagationServerGuard::observe(chat::PropagationCustodyResult result)
{
    if (!locked_) return;
    if (result != chat::PropagationCustodyResult::Ok && result != chat::PropagationCustodyResult::Stored &&
        result != chat::PropagationCustodyResult::Duplicate && result != chat::PropagationCustodyResult::NotFound &&
        result != chat::PropagationCustodyResult::Full && result != chat::PropagationCustodyResult::Invalid)
        server().ready = false;
}
PropagationValidationContext PropagationServerGuard::validation(PropagationServerPending& pending, uint32_t now)
{
    PropagationValidationContext result;
    if (!owns(pending)) return result;
    result.validator = &server().validator;
    if (pending.offer_granted)
    {
        auto& grant = server().grant;
        pending.context.offer_validated = true;
        pending.context.offered_ids = grant.ids[0].data();
        pending.context.offered_count = grant.count;
        pending.context.offered_required_mask = grant.required_mask;
        pending.context.offered_accepted_mask = &grant.accepted_mask;
    }
    result.view = &pending.view;
    // Matches packPropagationAnnounceAppData's explicit [0,0,0] stamp tuple.
    // Lxmf13 still requires strict PN32 framing at advertised cost zero.
    result.policy.profile = postage::PnPostageProfile::Lxmf13;
    result.policy.cost_q8 = 0;
    result.policy.timeout_ms = kPropagationServerJobTimeoutMs;
    result.policy.max_input_bytes = 65536;
    result.binding = pending.binding;
    result.lease = {&pending, current};
    result.now_ms = now;
    result.budget = {1024, 4};
    return result;
}
} // namespace chat::lxmf::runtime
