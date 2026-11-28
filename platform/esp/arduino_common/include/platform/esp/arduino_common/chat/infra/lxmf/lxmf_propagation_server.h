#pragma once
#include "chat/infra/lxmf/lxmf_incoming_receipts.h"
#include "chat/infra/lxmf/lxmf_propagation_service_runtime.h"
#include "chat/infra/lxmf/lxmf_resource_storage.h"

namespace chat::lxmf::runtime
{
constexpr uint32_t kPropagationServerJobTimeoutMs = 60000;
constexpr uint32_t kPropagationServerProofRetryMs = 120000;
// The pre-payload grant has the existing maximum whole-owner allowance. It
// never renews on Offer retries; a consumed grant follows the pending receipt.
constexpr uint32_t kPropagationServerOfferTimeoutMs = 32 * kPropagationServerJobTimeoutMs + kPropagationServerProofRetryMs;
struct PropagationServerPending;
struct PropagationOfferGrant
{
    std::array<std::array<uint8_t, 32>, 32> ids{};
    std::array<uint8_t, 16> link{}, peer{};
    PropagationServerPending* owner = nullptr;
    uint64_t incarnation = 0, policy = 0, storage_generation = 0;
    uint32_t started_ms = 0, required_mask = 0, accepted_mask = 0;
    size_t count = 0;
    bool live = false, consumed = false;
};
static_assert(sizeof(PropagationOfferGrant) <= 1152, "One fixed PN writer grant, not a retained custody index");
// Public static-metadata ledger. Both objects are single process-wide members
// of Server, separate from dynamic Resource/consumer admissions (3 MiB).
constexpr size_t kPropagationServerAdmissionMetadataBytes = sizeof(PropagationOfferGrant) + sizeof(PropagationServiceScratch);
static_assert(kPropagationServerAdmissionMetadataBytes <= 5248, "PN shared metadata must remain bounded");
struct PropagationServerPending
{
    PropagationServerPending() = default;
    ~PropagationServerPending();
    PropagationServerPending(const PropagationServerPending&) = delete;
    PropagationServerPending& operator=(const PropagationServerPending&) = delete;
    ResourceStorage<uint8_t> payload;
#if defined(ESP_PLATFORM)
    ResourceAdmissionLease admission;
#endif
    IncomingReceiptTransport transport;
    PropagationBatchContext context;
    PropagationBatchCursor cursor;
    PropagationBatchAcceptance acceptance;
    PropagationMessageAcceptance message;
    postage::PnCanonicalView view;
    postage::PnPostageBinding binding;
    uint64_t storage_generation = 0;
    uint64_t config_generation = 0;
    uint32_t started_ms = 0;
    uint32_t durable_ms = 0;
    bool live = false;
    bool durable = false;
    bool offer_granted = false;
};

struct PropagationServerLocalDrain
{
    std::array<std::array<uint8_t, 32>, 32> done{};
    std::array<uint8_t, 16> destination{};
    IncomingReceiptTransport transport;
    ResourceStorage<uint8_t> input;
    uint64_t next_generation = 1;
    uint64_t pending_generation = 0;
    uint32_t last_attempt_ms = 0;
    size_t done_count = 0, replace_done = 0, next_item = 0;
    bool attempted = false;
};

// One process-wide, platform-local composition owns the literal custody files,
// validator slot, SHA state and service scratch across every adapter/router.
// The guard covers prepare/recover AND the complete synchronous operation.
class PropagationServerGuard
{
  public:
    PropagationServerGuard();
    ~PropagationServerGuard();
    PropagationServerGuard(const PropagationServerGuard&) = delete;
    explicit operator bool() const { return locked_; }
    const PropagationServiceStorage* prepare(bool response_needed = false);
    bool claim(PropagationServerPending&, const IncomingReceiptTransport&, uint32_t now_ms);
    bool reserveOffer(PropagationServerPending&, const uint8_t link[16], uint64_t incarnation,
                      const uint8_t peer[16], uint64_t policy, uint32_t now_ms,
                      uint32_t required_mask);
    const PropagationOfferGrant* offer(PropagationServerPending&, uint32_t now_ms);
    void releaseOffer(PropagationServerPending&);
    bool storageCurrent(uint64_t generation) const;
    bool owns(const PropagationServerPending&) const;
    void retire(PropagationServerPending&);
    void observe(chat::PropagationCustodyResult);
    PropagationValidationContext validation(PropagationServerPending&, uint32_t now_ms);

  private:
    bool locked_ = false;
};
} // namespace chat::lxmf::runtime
