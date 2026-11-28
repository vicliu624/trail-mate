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

#pragma once

#include "chat/infra/lxmf/lxmf_stamp_target.h"
#include "chat/infra/lxmf/lxmf_stamp_work.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace chat::lxmf::postage
{
// This profile is LXMF PN postage, not RNS detached transport stamps and not
// the recipient's optional fifth-field delivery stamp inside the ciphertext.
enum class PnPostageProfile : uint8_t
{
    Lxmf13
};
enum class PnPostageStatus : uint8_t
{
    Pending,
    Invalid,
    Unavailable,
    Validated
};
struct PnPostagePolicy
{
    PnPostageProfile profile = PnPostageProfile::Lxmf13;
    uint16_t cost_q8 = 0;
    uint32_t timeout_ms = 30000;
    // Includes the outer 32-byte postage. This does not expand the existing
    // decoded whole-batch/resource admission limit, which the caller owns.
    uint32_t max_input_bytes = 65536;
};
struct PnPostageBinding
{
    uint64_t owner_token = 0;
    uint64_t owner_generation = 0;
    uint64_t policy_generation = 0;
};
struct PnPostageLease
{
    // Context and callback outlive the validator. Return true only while the
    // complete stamped input is immutable, retained and owned by this binding.
    // The callback must not dereference a retired input to discover retirement.
    void* context = nullptr;
    bool (*current)(void*, const PnPostageBinding&, const uint8_t*, size_t) = nullptr;
};
struct PnPostageBudget
{
    uint16_t input_bytes = 1024;
    uint16_t expand_rounds = 4;
};
struct PnCanonicalView
{
    // Borrowed canonical destination16 || opaque encrypted payload, without
    // PN postage. Consume synchronously under the same live lease/owner lock.
    // The original full stamped packet/resource remains unchanged for proofs.
    const uint8_t* data = nullptr;
    size_t size = 0;
    uint8_t transient[32]{};
    uint8_t destination[16]{};
    // Separate integrity field for the exact retained canonical bytes. In this
    // profile its digest equals transient; the custody port assumes no equality.
    uint8_t payload_hash[32]{};
    PnPostageBinding binding;
};

// Exactly one job per serialized owner. The same input/binding is resumed on
// each call. A different live owner cannot overwrite a Pending job. Reset only
// after consuming the result or explicitly retiring/cancelling its owner.
class IPropagationPostageValidator
{
  public:
    virtual ~IPropagationPostageValidator() = default;
    virtual PnPostageStatus validate(const uint8_t* full_stamped_item, size_t size,
                                     const PnPostagePolicy&, const PnPostageBinding&, PnPostageLease,
                                     uint32_t now_ms, PnPostageBudget, PnCanonicalView& output) = 0;
    virtual void cancel() = 0;
    virtual void reset() = 0;
};

// Header-only because the production SHA context type is selected by platform
// composition. The shared workblock owns exactly two fixed contexts, reused for
// canonical-input hashing before PN expansion. No test prototype is included.
template <class Sha256>
class PnPostageValidator final : public IPropagationPostageValidator
{
  public:
    static constexpr size_t kOfficialOverhead = 112;
    static constexpr size_t kPostageBytes = 32;
    static constexpr uint32_t kMaxInputBytes = 65536;
    static constexpr uint16_t kPnRounds = 1000;
    static constexpr uint16_t kMaxInputPerPoll = 1024;
    static constexpr uint16_t kMaxRoundsPerPoll = 4;
    PnPostageValidator()
    {
        static_assert(sizeof(PnPostageValidator) <= 1024, "PN job exceeds its fixed state budget");
        static_assert(sizeof(typename Sha256::Context) <= 128, "Audit the platform SHA context budget");
    }
    PnPostageValidator(const PnPostageValidator&) = delete;
    PnPostageValidator& operator=(const PnPostageValidator&) = delete;

    PnPostageStatus validate(const uint8_t* raw, size_t size, const PnPostagePolicy& policy,
                             const PnPostageBinding& binding, PnPostageLease lease,
                             uint32_t now, PnPostageBudget budget, PnCanonicalView& output) override
    {
        output = {};
        last_input_bytes_ = last_rounds_ = 0;
        if (occupied_)
        {
            if (stage_ == Stage::Terminal) return status_;
            if (!current(now)) return status_;
            // A second live caller never steals a retained job. Its owner must
            // retire/cancel it explicitly before using this single slot again.
            if (raw != raw_ || size != raw_size_ || !same(binding, binding_) || !same(policy, policy_) ||
                lease.context != lease_.context || lease.current != lease_.current) return PnPostageStatus::Unavailable;
        }
        else
        {
            if (policy.profile != PnPostageProfile::Lxmf13 || policy.cost_q8 > 25600 || !policy.timeout_ms ||
                policy.timeout_ms > INT32_MAX || policy.max_input_bytes > kMaxInputBytes ||
                policy.max_input_bytes <= kOfficialOverhead + kPostageBytes || !raw ||
                size <= kOfficialOverhead + kPostageBytes || size > policy.max_input_bytes) return PnPostageStatus::Invalid;
            if (!binding.owner_token || !binding.owner_generation || !binding.policy_generation ||
                !lease.current || !lease.current(lease.context, binding, raw, size)) return PnPostageStatus::Unavailable;
            raw_ = raw;
            raw_size_ = size;
            canonical_size_ = size - kPostageBytes;
            binding_ = binding;
            lease_ = lease;
            policy_ = policy;
            started_ = now;
            occupied_ = true;
            status_ = PnPostageStatus::Pending;
            std::memcpy(stamp_.data(), raw + canonical_size_, kPostageBytes);
            if (!targetFromQ8(policy.cost_q8, target_.data()) || !work_.beginInputHash()) return stop(PnPostageStatus::Unavailable);
            stage_ = Stage::Hashing;
        }
        if (stage_ == Stage::Validated) return expose(now, output);
        size_t input_budget = std::min<uint16_t>(budget.input_bytes, kMaxInputPerPoll);
        while (stage_ == Stage::Hashing && input_budget && hashed_ < canonical_size_)
        {
            if (!current(now)) return status_;
            const auto count = std::min<size_t>({256, input_budget, canonical_size_ - hashed_});
            if (!work_.updateInputHash(raw_ + hashed_, count)) return stop(PnPostageStatus::Unavailable);
            hashed_ += count;
            input_budget -= count;
            last_input_bytes_ += static_cast<uint16_t>(count);
        }
        if (stage_ == Stage::Hashing && hashed_ == canonical_size_)
        {
            if (!current(now)) return status_;
            if (!work_.finishInputHash(transient_.data())) return stop(PnPostageStatus::Unavailable);
            // At trusted local cost zero every 256-bit product meets the
            // inclusive target. This API exposes no stamp value. Keep strict
            // PN32 framing, the complete canonical hash and the final lease;
            // only the otherwise unobservable expansion/nonce hash is skipped.
            if (policy_.cost_q8 == 0)
            {
                if (!current(now)) return status_;
                stage_ = Stage::Validated;
                status_ = PnPostageStatus::Validated;
                return expose(now, output);
            }
            if (!work_.begin(transient_.data(), kPnRounds)) return stop(PnPostageStatus::Unavailable);
            stage_ = Stage::Expanding;
        }
        auto rounds = std::min<uint16_t>(budget.expand_rounds, kMaxRoundsPerPoll);
        while (stage_ == Stage::Expanding && rounds--)
        {
            if (!current(now)) return status_;
            const auto before = work_.expanded();
            const auto state = work_.poll(1);
            last_rounds_ += static_cast<uint16_t>(work_.expanded() - before);
            if (state == Work::State::Failed) return stop(PnPostageStatus::Unavailable);
            if (state == Work::State::Ready)
            {
                if (!current(now)) return status_;
                if (!work_.hashNonce(stamp_.data(), product_.data())) return stop(PnPostageStatus::Unavailable);
                if (!meetsTarget(product_.data(), target_.data())) return stop(PnPostageStatus::Invalid);
                stage_ = Stage::Validated;
                status_ = PnPostageStatus::Validated;
            }
        }
        return stage_ == Stage::Validated ? expose(now, output) : status_;
    }
    void cancel() override
    {
        occupied_ = true;
        stop(PnPostageStatus::Unavailable);
    }
    void reset() override
    {
        work_.reset();
        raw_ = nullptr;
        raw_size_ = canonical_size_ = hashed_ = 0;
        binding_ = {};
        lease_ = {};
        policy_ = {};
        started_ = 0;
        occupied_ = false;
        stage_ = Stage::Terminal;
        status_ = PnPostageStatus::Invalid;
        last_input_bytes_ = last_rounds_ = 0;
        transient_.fill(0);
        target_.fill(0);
        stamp_.fill(0);
        product_.fill(0);
    }
    uint16_t expanded() const { return work_.expanded(); }
    size_t inputHashed() const { return hashed_; }
    uint16_t lastInputBytes() const { return last_input_bytes_; }
    uint16_t lastRounds() const { return last_rounds_; }
    static constexpr size_t shaContextBytes() { return 2 * sizeof(typename Sha256::Context); }

  private:
    using Work = StampWorkblock<Sha256>;
    enum class Stage : uint8_t
    {
        Terminal,
        Hashing,
        Expanding,
        Validated
    };
    static bool same(const PnPostageBinding& a, const PnPostageBinding& b)
    {
        return a.owner_token == b.owner_token && a.owner_generation == b.owner_generation && a.policy_generation == b.policy_generation;
    }
    static bool same(const PnPostagePolicy& a, const PnPostagePolicy& b)
    {
        return a.profile == b.profile && a.cost_q8 == b.cost_q8 && a.timeout_ms == b.timeout_ms && a.max_input_bytes == b.max_input_bytes;
    }
    PnPostageStatus stop(PnPostageStatus status)
    {
        work_.reset();
        raw_ = nullptr;
        raw_size_ = canonical_size_ = hashed_ = 0;
        transient_.fill(0);
        stamp_.fill(0);
        stage_ = Stage::Terminal;
        status_ = status;
        return status;
    }
    bool current(uint32_t now)
    {
        if (uint32_t(now - started_) >= policy_.timeout_ms ||
            !lease_.current || !lease_.current(lease_.context, binding_, raw_, raw_size_))
        {
            stop(PnPostageStatus::Unavailable);
            return false;
        }
        return true;
    }
    PnPostageStatus expose(uint32_t now, PnCanonicalView& output)
    {
        if (!current(now)) return status_;
        output.data = raw_;
        output.size = canonical_size_;
        std::memcpy(output.transient, transient_.data(), 32);
        std::memcpy(output.destination, raw_, 16);
        std::memcpy(output.payload_hash, transient_.data(), 32);
        output.binding = binding_;
        return PnPostageStatus::Validated;
    }
    Work work_;
    const uint8_t* raw_ = nullptr;
    size_t raw_size_ = 0, canonical_size_ = 0, hashed_ = 0;
    PnPostageBinding binding_;
    PnPostageLease lease_;
    PnPostagePolicy policy_;
    std::array<uint8_t, 32> transient_{}, target_{}, stamp_{}, product_{};
    uint32_t started_ = 0;
    uint16_t last_input_bytes_ = 0, last_rounds_ = 0;
    Stage stage_ = Stage::Terminal;
    PnPostageStatus status_ = PnPostageStatus::Invalid;
    bool occupied_ = false;
};
} // namespace chat::lxmf::postage
