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
 * @file lxmf_propagation_service_runtime.h
 * @brief LXMF propagation service request planning over propagation state.
 */

#pragma once

#include "chat/infra/lxmf/lxmf_memory.h"
#include "chat/infra/lxmf/lxmf_propagation_postage.h"
#include "chat/infra/lxmf/lxmf_propagation_runtime.h"
#include "chat/infra/lxmf/lxmf_wire.h"
#include "chat/ports/i_propagation_custody_store.h"
#include "chat/ports/propagation_custody_admission.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace chat::lxmf::runtime
{

enum class PropagationServicePath : uint8_t
{
    Offer = 0,
    Get = 1
};

struct PropagationServicePeerContext
{
    bool remote_identity_known = false;
    uint8_t remote_delivery_hash[reticulum::kTruncatedHashSize] = {};
    uint8_t remote_propagation_hash[reticulum::kTruncatedHashSize] = {};
    uint8_t remote_identity_hash[reticulum::kTruncatedHashSize] = {};
};

struct PropagationServiceLimits
{
    std::size_t max_transients = 0;
    std::size_t max_peers = 0;
    std::size_t base_response_size = 24;
    std::size_t per_message_overhead = 16;
};

struct PropagationServiceResponse
{
    bool send_response = false;
    bool response_data_is_nil = false;
    bool offer_validated = false;
    bool is_offer = false;
    bool offer_throttled = false;
    uint32_t offer_required_mask = 0;
    ResourcePayloadBuffer packed_response;
    // The serialized server owner lends this buffer through sendLinkResponse.
    // Production server responses do not allocate payload vectors on ESP.
    uint8_t* output = nullptr;
    std::size_t output_capacity = 0;
    std::size_t output_size = 0;
    chat::PropagationCustodyResult custody_result = chat::PropagationCustodyResult::Unavailable;
    const uint8_t* payloadData() const { return output ? output : packed_response.data(); }
    std::size_t payloadSize() const { return output ? output_size : packed_response.size(); }
};

// Caller-owned member/static scratch. Never instantiate this on an ESP task
// stack. One global custody lease protects it for the entire service operation.
struct PropagationServiceScratch
{
    std::array<chat::PropagationCustodyRecord, chat::PropagationCustodyLimits::kMaxEntries> records{};
    std::array<bool, chat::PropagationCustodyLimits::kMaxEntries> selected{};
    chat::PropagationCustodyRecord operation_record{};
    std::array<std::array<uint8_t, 32>, 32> offer_ids{};
    chat::PropagationCustodyAdmission admission{};
    uint8_t destination_prefix[16]{};
    std::size_t count = 0;
};
static_assert(sizeof(PropagationServiceScratch) <= 4096, "PN service metadata must remain bounded");

struct PropagationServiceStorage
{
    // Borrowed exclusively under a global guard across prepare/recover and all
    // put/list/read/erase calls. Generation changes invalidate pending batches.
    chat::IPropagationCustodyStore* store = nullptr;
    PropagationServiceScratch* scratch = nullptr;
    uint8_t* response_buffer = nullptr;
    std::size_t response_capacity = 0;
    uint64_t generation = 0;
    void* admission_context = nullptr;
    chat::PropagationCustodyResult (*admission_snapshot)(void*, const uint8_t*, size_t,
                                                         chat::PropagationCustodyAdmission&) = nullptr;
    void (*before_erase)(void*) = nullptr;
};

struct PropagationValidationContext
{
    postage::IPropagationPostageValidator* validator = nullptr;
    postage::PnCanonicalView* view = nullptr; // caller-owned, never a large automatic local
    postage::PnPostagePolicy policy;
    postage::PnPostageBinding binding;
    postage::PnPostageLease lease;
    postage::PnPostageBudget budget;
    uint32_t now_ms = 0;
};

enum class PropagationMessageAction : uint8_t
{
    Rejected = 0,
    Duplicate = 1,
    DeliverLocal = 2,
    Stored = 3
};

struct PropagationMessageContext
{
    bool local_delivery_hash_known = false;
    uint8_t local_delivery_hash[reticulum::kTruncatedHashSize] = {};
    bool remote_propagation_hash_known = false;
    uint8_t remote_propagation_hash[reticulum::kTruncatedHashSize] = {};
    uint32_t now_s = 0;
    std::size_t max_entries = 0;
    std::size_t max_transients = 0;
    const PropagationServiceStorage* custody = nullptr;
    PropagationValidationContext* validation = nullptr;
    const uint8_t* offered_ids = nullptr;
    size_t offered_count = 0;
    uint32_t* offered_accepted_mask = nullptr;
};

struct PropagationMessageAcceptance
{
    PropagationMessageAction action = PropagationMessageAction::Rejected;
    uint8_t transient_id[reticulum::kFullHashSize] = {};
    uint8_t destination_hash[reticulum::kTruncatedHashSize] = {};
    ResourcePayloadBuffer local_delivery_payload;
    // Action is exposed only after a confirmed durable put/duplicate. Local
    // delivery is a separate synchronous borrowed callback, never this proof's
    // durability authority and never an implicit erase.
    chat::PropagationCustodyResult custody_result = chat::PropagationCustodyResult::Unavailable;
    postage::PnPostageStatus postage_status = postage::PnPostageStatus::Unavailable;
    bool local_delivery = false;
};

using PropagationMessageAcceptanceList =
    std::vector<PropagationMessageAcceptance,
                PsramAllocator<PropagationMessageAcceptance>>;

struct PropagationBatchCursor
{
    const uint8_t* input = nullptr;
    std::size_t size = 0;
    std::size_t total = 0;
    std::size_t next = 0;
    postage::PnPostageBinding binding;
    uint64_t storage_generation = 0;
    bool initialized = false;
    bool failed = false;
    bool complete = false;
};

struct PropagationBatchContext
{
    bool offer_validated = false;
    const uint8_t* offered_ids = nullptr;
    size_t offered_count = 0;
    uint32_t offered_required_mask = 0;
    uint32_t* offered_accepted_mask = nullptr;
    bool local_delivery_hash_known = false;
    uint8_t local_delivery_hash[reticulum::kTruncatedHashSize] = {};
    PropagationServicePeerContext peer_context;
    uint32_t now_s = 0;
    const PropagationServiceStorage* custody = nullptr;
    PropagationValidationContext* validation = nullptr;
    PropagationBatchCursor* cursor = nullptr;
    PropagationMessageAcceptance* message_scratch = nullptr;
    void* committed_context = nullptr;
    void (*on_committed)(void*, const postage::PnCanonicalView&, const PropagationMessageAcceptance&) = nullptr;
};

struct PropagationBatchLimits
{
    std::size_t max_entries = 0;
    std::size_t max_transients = 0;
    std::size_t max_peers = 0;
    std::size_t max_messages_without_offer = 1;
};

struct PropagationBatchAcceptance
{
    bool remote_propagation_hash_known = false;
    uint8_t remote_propagation_hash[reticulum::kTruncatedHashSize] = {};
    PropagationMessageAcceptanceList messages;
    std::size_t accepted_count = 0;
    std::size_t total_count = 0;
    bool pending = false;
    bool all_durable = false;
};

void propagationServicePathHash(
    PropagationServicePath path,
    uint8_t out_hash[reticulum::kTruncatedHashSize]);

bool planPropagationServiceResponse(
    PropagationRuntime& propagation,
    const DecodedLinkRequest& request,
    const PropagationServicePeerContext& peer_context,
    uint32_t now_s,
    const PropagationServiceLimits& limits,
    PropagationServiceResponse* out_response,
    const PropagationServiceStorage* custody = nullptr);

bool planPropagationMessageAcceptance(
    PropagationRuntime& propagation,
    const uint8_t* lxmf_data,
    std::size_t lxmf_len,
    const PropagationMessageContext& context,
    PropagationMessageAcceptance* out_acceptance);

void notePropagationLocalDeliveryResult(
    PropagationRuntime& propagation,
    const uint8_t transient_id[reticulum::kFullHashSize],
    bool delivered,
    uint32_t now_s,
    std::size_t max_transients);

bool planPropagationBatchAcceptance(
    PropagationRuntime& propagation,
    const uint8_t* plaintext,
    std::size_t plaintext_len,
    const PropagationBatchContext& context,
    const PropagationBatchLimits& limits,
    PropagationBatchAcceptance* out_acceptance);

void notePropagationBatchMessageHandled(
    PropagationRuntime& propagation,
    const PropagationBatchAcceptance& acceptance);

} // namespace chat::lxmf::runtime
