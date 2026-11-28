/*
 * Reticulum License - RNS/LXMF-derived portions.
 * Derived from https://github.com/markqvist/Reticulum
 * Copyright (c) 2016-2026 Mark Qvist (Reticulum-derived portions).
 * Derived from https://github.com/markqvist/LXMF
 * Copyright (c) 2020-2026 Mark Qvist (LXMF-derived portions).
 * Full license: LICENSES/Reticulum-Derivatives.txt.
 * Original notices: LICENSES/Reticulum-RNS.txt and LICENSES/Reticulum-LXMF.txt.
 * Other contributions retain their applicable terms; see LICENSE.
 * Component scope: docs/licensing/reticulum-sources.csv.
 */

/**
 * @file lxmf_propagation_service_runtime.cpp
 * @brief LXMF propagation service request planning over propagation state.
 */

#include "chat/infra/lxmf/lxmf_propagation_service_runtime.h"

#include <algorithm>
#include <cstring>
#include <utility>

namespace chat::lxmf::runtime
{
namespace
{

constexpr const char* kPropagationOfferPath = "/offer";
constexpr const char* kPropagationGetPath = "/get";
constexpr uint32_t kPropagationErrorNoIdentity = 0xF0;
constexpr uint32_t kPropagationErrorInvalidKey = 0xF3;
constexpr uint32_t kPropagationErrorInvalidData = 0xF4;
constexpr uint32_t kPropagationErrorThrottled = 0xF6;

bool hashesEqual(const uint8_t* a, const uint8_t* b, std::size_t len)
{
    if ((!a || !b) && len != 0)
    {
        return false;
    }
    for (std::size_t index = 0; index < len; ++index)
    {
        if (a[index] != b[index])
        {
            return false;
        }
    }
    return true;
}

const char* pathText(PropagationServicePath path)
{
    return path == PropagationServicePath::Get ? kPropagationGetPath
                                               : kPropagationOfferPath;
}

struct ResponseWriter
{
    PropagationServiceResponse& response;
    bool byte(uint8_t value)
    {
        if (!response.output || response.output_size >= response.output_capacity) return false;
        response.output[response.output_size++] = value;
        return true;
    }
    bool array(std::size_t count)
    {
        if (count < 16) return byte(static_cast<uint8_t>(0x90U | count));
        return count <= 65535 && byte(0xDC) && byte(static_cast<uint8_t>(count >> 8)) &&
               byte(static_cast<uint8_t>(count));
    }
    bool bin(std::size_t size)
    {
        if (size <= 255) return byte(0xC4) && byte(static_cast<uint8_t>(size));
        return size <= 65535 && byte(0xC5) && byte(static_cast<uint8_t>(size >> 8)) &&
               byte(static_cast<uint8_t>(size));
    }
    bool bytes(const uint8_t* data, std::size_t size)
    {
        if (!data || size > response.output_capacity - response.output_size) return false;
        std::memcpy(response.output + response.output_size, data, size);
        response.output_size += size;
        return true;
    }
    bool finish()
    {
        response.send_response = true;
        return true;
    }
};

bool packUintResponse(uint32_t value, PropagationServiceResponse* out_response)
{
    if (!out_response || !out_response->output) return false;
    std::size_t size = out_response->output_capacity;
    if (!encodeMsgpackUint(value, out_response->output, &size)) return false;
    out_response->output_size = size;
    out_response->send_response = true;
    return true;
}

bool packBoolResponse(bool value, PropagationServiceResponse* out_response)
{
    if (!out_response || !out_response->output) return false;
    std::size_t size = out_response->output_capacity;
    if (!encodeMsgpackBool(value, out_response->output, &size)) return false;
    out_response->output_size = size;
    out_response->send_response = true;
    return true;
}

bool validId(const uint8_t* data, std::size_t size, void* context)
{
    if (!data || size != reticulum::kFullHashSize) return false;
    if (context) ++*static_cast<std::size_t*>(context);
    return true;
}

bool collectOfferId(const uint8_t* data, size_t size, void* opaque)
{
    if (!validId(data, size, nullptr)) return false;
    auto& scratch = *static_cast<PropagationServiceScratch*>(opaque);
    for (size_t i = 0; i < scratch.count; ++i)
        if (!std::memcmp(scratch.offer_ids[i].data(), data, 32)) return true;
    if (scratch.count == scratch.offer_ids.size()) return false;
    std::memcpy(scratch.offer_ids[scratch.count++].data(), data, 32);
    return true;
}
bool throttleOffer(PropagationServiceResponse* response)
{
    response->offer_throttled = true;
    return packUintResponse(kPropagationErrorThrottled, response);
}

bool planOfferResponse(PropagationRuntime& propagation,
                       const DecodedLinkRequest& request,
                       const PropagationServicePeerContext& peer_context,
                       PropagationServiceResponse* out_response,
                       const PropagationServiceStorage& storage)
{
    (void)propagation;
    (void)peer_context;
    std::size_t count = 0;
    DecodedPropagationOfferHeader offer{};
    if (request.data_is_nil ||
        !decodePropagationOfferPayload(request.packed_data.data(), request.packed_data.size(),
                                       validId, &count, &offer) ||
        count > chat::PropagationCustodyLimits::kMaxEntries)
        return packUintResponse(kPropagationErrorInvalidData, out_response);
    if (offer.peering_key_is_nil || !offer.peering_key.size)
        return packUintResponse(kPropagationErrorInvalidKey, out_response);
    auto& scratch = *storage.scratch;
    scratch.count = 0;
    scratch.admission = {};
    if (!decodePropagationOfferPayload(request.packed_data.data(), request.packed_data.size(),
                                       collectOfferId, &scratch, &offer))
        return packUintResponse(kPropagationErrorInvalidData, out_response);
    if (!storage.admission_snapshot)
        return throttleOffer(out_response);
    out_response->custody_result = storage.admission_snapshot(storage.admission_context,
                                                              scratch.offer_ids[0].data(), scratch.count, scratch.admission);
    if (out_response->custody_result != chat::PropagationCustodyResult::Ok)
        return throttleOffer(out_response);
    const uint32_t all = scratch.count == 32 ? UINT32_MAX : (uint32_t(1) << scratch.count) - 1;
    out_response->offer_required_mask = all & ~scratch.admission.present_mask;
    if (!out_response->offer_required_mask) return packBoolResponse(false, out_response);
    size_t missing = 0;
    for (size_t i = 0; i < scratch.count; ++i)
        if (out_response->offer_required_mask & (uint32_t(1) << i)) ++missing;
    const auto& usage = scratch.admission;
    if (!usage.entry_limit || !usage.payload_limit || !usage.byte_limit ||
        usage.used_entries > usage.entry_limit || usage.used_bytes > usage.byte_limit ||
        missing > usage.entry_limit - usage.used_entries ||
        uint64_t(missing) * usage.payload_limit > usage.byte_limit - usage.used_bytes)
        return throttleOffer(out_response);
    out_response->offer_validated = true;
    return packBoolResponse(true, out_response);
}

struct HaveContext
{
    const PropagationServiceStorage& storage;
    const uint8_t* destination;
    PropagationServiceResponse& response;
};
bool eraseHave(const uint8_t* data, std::size_t size, void* opaque)
{
    auto& context = *static_cast<HaveContext*>(opaque);
    if (!validId(data, size, nullptr)) return false;
    auto& key = context.storage.scratch->operation_record.key;
    std::memcpy(key.transient, data, sizeof(key.transient));
    std::memcpy(key.destination, context.destination, sizeof(key.destination));
    if (context.storage.before_erase) context.storage.before_erase(context.storage.admission_context);
    context.response.custody_result = context.storage.store->eraseAuthorized(key);
    return context.response.custody_result == chat::PropagationCustodyResult::Ok ||
           context.response.custody_result == chat::PropagationCustodyResult::NotFound;
}

struct WantContext
{
    PropagationServiceScratch& scratch;
};
bool selectWant(const uint8_t* data, std::size_t size, void* opaque)
{
    auto& scratch = static_cast<WantContext*>(opaque)->scratch;
    if (!validId(data, size, nullptr)) return false;
    for (std::size_t i = 0; i < scratch.count; ++i)
        if (hashesEqual(data, scratch.records[i].key.transient, size)) scratch.selected[i] = true;
    return true;
}

bool packIdListResponse(const PropagationServiceScratch& scratch,
                        PropagationServiceResponse* out_response)
{
    if (!out_response || !out_response->output || out_response->output_capacity < 3) return false;
    // Each full transient encodes as bin8(32). The caller's actual small
    // Resource limit bounds the reply even when storage permits more entries.
    const std::size_t count = std::min(scratch.count, (out_response->output_capacity - 3) / 34);
    ResponseWriter writer{*out_response};
    if (!writer.array(count)) return false;
    for (std::size_t i = 0; i < count; ++i)
        if (!writer.bin(32) || !writer.bytes(scratch.records[i].key.transient, 32)) return false;
    return writer.finish();
}

bool packMessageListResponse(const PropagationServiceStorage& storage,
                             const PropagationServicePeerContext& peer_context,
                             const DecodedPropagationGetRequestHeader& request,
                             const PropagationServiceLimits& limits,
                             PropagationPeerState& peer,
                             PropagationServiceResponse* response)
{
    auto& scratch = *storage.scratch;
    uint64_t budget = request.has_transfer_limit ? uint64_t(request.transfer_limit_kb) * 1000U : UINT64_MAX;
    uint64_t used = limits.base_response_size;
    std::size_t bytes = 3, count = 0;
    for (std::size_t i = 0; i < scratch.count; ++i)
    {
        if (!scratch.selected[i]) continue;
        const uint64_t cost = uint64_t(scratch.records[i].payload_size) + limits.per_message_overhead;
        const std::size_t encoded = std::size_t(scratch.records[i].payload_size) +
                                    (scratch.records[i].payload_size <= 255 ? 2 : 3);
        if (used > budget || cost > budget - used || bytes > response->output_capacity ||
            encoded > response->output_capacity - bytes)
        {
            scratch.selected[i] = false;
            continue;
        }
        used += cost;
        bytes += encoded;
        ++count;
    }
    ResponseWriter writer{*response};
    if (!writer.array(count)) return false;
    for (std::size_t i = 0; i < scratch.count; ++i)
    {
        if (!scratch.selected[i]) continue;
        const auto& record = scratch.records[i];
        if (!writer.bin(record.payload_size)) return false;
        std::size_t read = 0;
        response->custody_result = storage.store->read(record.key, 0,
                                                       response->output + response->output_size, record.payload_size, read, scratch.operation_record);
        const auto& actual = scratch.operation_record;
        if (response->custody_result != chat::PropagationCustodyResult::Ok ||
            read != record.payload_size || actual.payload_size != record.payload_size ||
            !hashesEqual(actual.payload_hash, record.payload_hash, 32) ||
            !hashesEqual(actual.key.transient, record.key.transient, 32) ||
            !hashesEqual(actual.key.destination, peer_context.remote_delivery_hash, 16) ||
            read < 16 || !hashesEqual(response->output + response->output_size, peer_context.remote_delivery_hash, 16)) return false;
        response->output_size += read;
    }
    notePropagationPeerServedMessages(peer, count);
    return writer.finish();
}

bool planGetResponse(PropagationRuntime& propagation,
                     const DecodedLinkRequest& request,
                     const PropagationServicePeerContext& peer_context,
                     uint32_t now_s,
                     const PropagationServiceLimits& limits,
                     PropagationPeerState& peer_state,
                     const PropagationServiceStorage& storage,
                     PropagationServiceResponse* out_response)
{
    (void)propagation;
    (void)now_s;
    DecodedPropagationGetRequestHeader get{};
    std::size_t want_count = 0, have_count = 0;
    // Complete structural and identifier preflight precedes every mutation.
    if (request.data_is_nil ||
        !decodePropagationGetRequestPayload(request.packed_data.data(), request.packed_data.size(),
                                            validId, &want_count, validId, &have_count, &get) ||
        want_count > chat::PropagationCustodyLimits::kMaxEntries ||
        have_count > chat::PropagationCustodyLimits::kMaxEntries)
        return packUintResponse(kPropagationErrorInvalidData, out_response);
    HaveContext haves{storage, peer_context.remote_delivery_hash, *out_response};
    if (!get.haves_is_nil &&
        !decodePropagationGetRequestPayload(request.packed_data.data(), request.packed_data.size(),
                                            validId, nullptr, eraseHave, &haves, &get)) return false;
    auto& scratch = *storage.scratch;
    scratch.count = 0;
    scratch.selected.fill(false);
    uint32_t cursor = 0;
    while (cursor < chat::PropagationCustodyLimits::kMaxEntries)
    {
        const uint32_t before = cursor;
        std::size_t count = 0;
        out_response->custody_result = storage.store->list(peer_context.remote_delivery_hash, cursor,
                                                           scratch.records.data() + scratch.count, scratch.records.size() - scratch.count, count);
        if (out_response->custody_result != chat::PropagationCustodyResult::Ok ||
            count > scratch.records.size() - scratch.count || cursor < before ||
            cursor > chat::PropagationCustodyLimits::kMaxEntries) return false;
        if (cursor == before)
        {
            if (count) return false;
            break;
        }
        for (std::size_t i = 0; i < count; ++i)
            if (!hashesEqual(scratch.records[scratch.count + i].key.destination,
                             peer_context.remote_delivery_hash, 16)) return false;
        scratch.count += count;
        if (scratch.count == scratch.records.size()) break;
    }
    if (get.wants_is_nil && get.haves_is_nil) return packIdListResponse(scratch, out_response);
    WantContext wants{scratch};
    if (!decodePropagationGetRequestPayload(request.packed_data.data(), request.packed_data.size(),
                                            selectWant, &wants, validId, nullptr, &get)) return false;
    return packMessageListResponse(storage, peer_context, get, limits, peer_state, out_response);
}

bool sameBinding(const postage::PnPostageBinding& a, const postage::PnPostageBinding& b)
{
    return a.owner_token == b.owner_token && a.owner_generation == b.owner_generation &&
           a.policy_generation == b.policy_generation;
}
struct BatchScan
{
    std::size_t count = 0, wanted = 0;
    const uint8_t* item = nullptr;
    std::size_t size = 0;
};
bool scanBatch(const uint8_t* data, std::size_t size, void* opaque)
{
    auto& scan = *static_cast<BatchScan*>(opaque);
    if (!data || !size || scan.count >= chat::PropagationCustodyLimits::kMaxEntries) return false;
    if (scan.count == scan.wanted)
    {
        scan.item = data;
        scan.size = size;
    }
    ++scan.count;
    return true;
}

} // namespace

void propagationServicePathHash(
    PropagationServicePath path,
    uint8_t out_hash[reticulum::kTruncatedHashSize])
{
    if (!out_hash)
    {
        return;
    }

#if defined(TRAIL_MATE_RETICULUM_PARSE_ONLY)
    std::memset(out_hash, 0, reticulum::kTruncatedHashSize);
    out_hash[0] = path == PropagationServicePath::Get ? 0x47 : 0x4F;
    out_hash[1] = path == PropagationServicePath::Get ? 0x45 : 0x46;
    out_hash[2] = path == PropagationServicePath::Get ? 0x54 : 0x46;
#else
    const char* text = pathText(path);
    reticulum::truncatedHash(reinterpret_cast<const uint8_t*>(text),
                             std::strlen(text),
                             out_hash);
#endif
}

bool planPropagationMessageAcceptance(
    PropagationRuntime& propagation, const uint8_t* lxmf_data, std::size_t lxmf_len,
    const PropagationMessageContext& context, PropagationMessageAcceptance* acceptance)
{
    (void)propagation;
    if (!acceptance) return false;
    acceptance->action = PropagationMessageAction::Rejected;
    acceptance->local_delivery = false;
    acceptance->local_delivery_payload.clear();
    acceptance->custody_result = chat::PropagationCustodyResult::Unavailable;
    acceptance->postage_status = postage::PnPostageStatus::Unavailable;
    const auto* storage = context.custody;
    auto* validation = context.validation;
    if (!storage || !storage->store || !storage->scratch || !storage->generation ||
        !validation || !validation->validator || !validation->view ||
        !validation->lease.current || !lxmf_data || !lxmf_len) return false;
    acceptance->postage_status = validation->validator->validate(
        lxmf_data, lxmf_len, validation->policy, validation->binding, validation->lease,
        validation->now_ms, validation->budget, *validation->view);
    if (acceptance->postage_status != postage::PnPostageStatus::Validated) return false;
    const auto& view = *validation->view;
    if (!sameBinding(view.binding, validation->binding) || view.data != lxmf_data ||
        view.size < 16 || lxmf_len < 32 || view.size != lxmf_len - 32 ||
        !hashesEqual(view.destination, view.data, 16) ||
        !validation->lease.current(validation->lease.context, validation->binding, lxmf_data, lxmf_len))
        return false;
    size_t offered_index = context.offered_count;
    if (context.offered_ids)
    {
        if (!context.offered_count || context.offered_count > 32 || !context.offered_accepted_mask) return false;
        for (size_t i = 0; i < context.offered_count; ++i)
            if (!std::memcmp(context.offered_ids + i * 32, view.transient, 32))
            {
                offered_index = i;
                break;
            }
        if (offered_index == context.offered_count) return false;
    }
    auto& record = storage->scratch->operation_record;
    record = {};
    std::memcpy(record.key.transient, view.transient, 32);
    std::memcpy(record.key.destination, view.destination, 16);
    std::memcpy(record.payload_hash, view.payload_hash, 32);
    record.payload_size = static_cast<uint32_t>(view.size);
    record.received_s = context.now_s;
    acceptance->custody_result = storage->store->putCommitted(record, view.data);
    if (acceptance->custody_result != chat::PropagationCustodyResult::Stored &&
        acceptance->custody_result != chat::PropagationCustodyResult::Duplicate) return false;
    // The write may have committed while media/policy ownership retired. Keep
    // that record, but never turn its old lease into a current proof.
    if (!validation->lease.current(validation->lease.context, validation->binding, lxmf_data, lxmf_len))
        return false;
    if (context.offered_ids) *context.offered_accepted_mask |= uint32_t(1) << offered_index;
    acceptance->action = acceptance->custody_result == chat::PropagationCustodyResult::Stored
                             ? PropagationMessageAction::Stored
                             : PropagationMessageAction::Duplicate;
    std::memcpy(acceptance->transient_id, view.transient, 32);
    std::memcpy(acceptance->destination_hash, view.destination, 16);
    acceptance->local_delivery = context.local_delivery_hash_known &&
                                 hashesEqual(view.destination, context.local_delivery_hash, 16);
    return true;
}

void notePropagationLocalDeliveryResult(
    PropagationRuntime& propagation,
    const uint8_t transient_id[reticulum::kFullHashSize],
    bool delivered,
    uint32_t now_s,
    std::size_t max_transients)
{
    if (!delivered)
    {
        return;
    }

    rememberPropagationTransient(propagation,
                                 transient_id,
                                 true,
                                 now_s,
                                 max_transients);
}

bool planPropagationBatchAcceptance(
    PropagationRuntime& propagation, const uint8_t* plaintext, std::size_t plaintext_len,
    const PropagationBatchContext& context, const PropagationBatchLimits& limits,
    PropagationBatchAcceptance* acceptance)
{
    if (!acceptance) return false;
    acceptance->messages.clear();
    acceptance->pending = false;
    acceptance->all_durable = false;
    acceptance->accepted_count = 0;
    acceptance->total_count = 0;
    auto* cursor = context.cursor;
    auto* validation = context.validation;
    if (!cursor || (context.offer_validated && (!context.offered_ids || !context.offered_count || !context.offered_accepted_mask)) ||
        !context.custody || !context.custody->generation || !validation ||
        !validation->validator || !validation->view || !context.message_scratch ||
        !validation->lease.current ||
        !validation->lease.current(validation->lease.context, validation->binding, plaintext, plaintext_len))
        return false;
    if (cursor->initialized &&
        (cursor->input != plaintext || cursor->size != plaintext_len ||
         cursor->storage_generation != context.custody->generation ||
         !sameBinding(cursor->binding, validation->binding)))
    {
        cursor->failed = true;
        return false;
    }
    if (cursor->failed) return false;
    if (cursor->complete)
    {
        acceptance->accepted_count = cursor->next;
        acceptance->total_count = cursor->total;
        acceptance->all_durable = true;
        return true;
    }
    BatchScan scan{};
    scan.wanted = cursor->initialized ? cursor->next : 0;
    double timebase = 0;
    if (!decodePropagationBatch(plaintext, plaintext_len, scanBatch, &scan, &timebase) ||
        !scan.count || (!context.offer_validated && scan.count > limits.max_messages_without_offer))
    {
        cursor->failed = true;
        return false;
    }
    if (!cursor->initialized)
    {
        cursor->input = plaintext;
        cursor->size = plaintext_len;
        cursor->total = scan.count;
        cursor->binding = validation->binding;
        cursor->storage_generation = context.custody->generation;
        cursor->initialized = true;
    }
    acceptance->total_count = cursor->total;
    acceptance->accepted_count = cursor->next;
    if (scan.count != cursor->total || !scan.item)
    {
        cursor->failed = true;
        return false;
    }
    PropagationMessageContext message{};
    message.local_delivery_hash_known = context.local_delivery_hash_known;
    std::memcpy(message.local_delivery_hash, context.local_delivery_hash, 16);
    message.now_s = context.now_s;
    message.custody = context.custody;
    message.validation = validation;
    message.offered_ids = context.offered_ids;
    message.offered_count = context.offered_count;
    message.offered_accepted_mask = context.offered_accepted_mask;
    if (!planPropagationMessageAcceptance(propagation, scan.item, scan.size, message, context.message_scratch))
    {
        acceptance->pending = context.message_scratch->postage_status == postage::PnPostageStatus::Pending;
        if (!acceptance->pending) cursor->failed = true;
        return false;
    }
    // Consumption is synchronous while the exact immutable input and global
    // custody lease are retained. Only this reservation holder resets its job.
    if (context.on_committed)
        context.on_committed(context.committed_context, *validation->view, *context.message_scratch);
    validation->validator->reset();
    ++cursor->next;
    acceptance->accepted_count = cursor->next;
    cursor->complete = cursor->next == cursor->total;
    if (cursor->complete && context.offer_validated &&
        ((*context.offered_accepted_mask & context.offered_required_mask) != context.offered_required_mask))
    {
        cursor->failed = true;
        cursor->complete = false;
        return false;
    }
    acceptance->all_durable = cursor->complete;
    acceptance->pending = !cursor->complete;
    return cursor->complete;
}

void notePropagationBatchMessageHandled(
    PropagationRuntime& propagation,
    const PropagationBatchAcceptance& acceptance)
{
    if (!acceptance.remote_propagation_hash_known)
    {
        return;
    }

    PropagationPeerState* peer =
        findPropagationPeer(propagation, acceptance.remote_propagation_hash);
    if (peer)
    {
        notePropagationPeerIncomingMessage(*peer);
    }
}

bool planPropagationServiceResponse(
    PropagationRuntime& propagation, const DecodedLinkRequest& request,
    const PropagationServicePeerContext& peer_context, uint32_t now_s,
    const PropagationServiceLimits& limits, PropagationServiceResponse* response,
    const PropagationServiceStorage* custody)
{
    if (!response) return false;
    response->send_response = false;
    response->offer_validated = false;
    response->is_offer = false;
    response->offer_throttled = false;
    response->offer_required_mask = 0;
    response->response_data_is_nil = false;
    response->packed_response.clear();
    response->output_size = 0;
    response->custody_result = chat::PropagationCustodyResult::Unavailable;
    response->output = custody ? custody->response_buffer : nullptr;
    response->output_capacity = custody ? custody->response_capacity : 0;
    if (!custody || !custody->store || !custody->scratch || !custody->generation ||
        !response->output || !response->output_capacity) return false;
    response->custody_result = chat::PropagationCustodyResult::Ok;
    if (!peer_context.remote_identity_known)
        return packUintResponse(kPropagationErrorNoIdentity, response);
    uint8_t path[reticulum::kTruncatedHashSize]{};
    propagationServicePathHash(PropagationServicePath::Offer, path);
    if (hashesEqual(request.path_hash, path, sizeof(path)))
    {
        response->is_offer = true;
        return planOfferResponse(propagation, request, peer_context, response, *custody);
    }
    propagationServicePathHash(PropagationServicePath::Get, path);
    if (!hashesEqual(request.path_hash, path, sizeof(path)))
        return packUintResponse(kPropagationErrorInvalidData, response);
    auto& peer = upsertPropagationPeer(propagation, peer_context.remote_propagation_hash,
                                       peer_context.remote_delivery_hash, peer_context.remote_identity_hash, limits.max_peers);
    markPropagationPeerSeen(peer, now_s);
    return planGetResponse(propagation, request, peer_context, now_s, limits, peer, *custody, response);
}

} // namespace chat::lxmf::runtime
