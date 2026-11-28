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

// Acceptance prototype only. No product wiring or ESP backend is implied.
#include <array>
#include <cstdint>
#include <cstring>
#include <openssl/sha.h>

namespace acceptance::delivery_stamp
{
struct Parameters
{
    // The oracle supplies the pinned, authoritative RNS constants unchanged.
    // A production port must retain these as immutable shared/flash storage.
    std::array<uint64_t, 256> mantissa{};
    uint8_t mantissa_bits = 33;
    uint16_t max_cost_q8 = 100U * 256U;
};
struct Binding
{
    std::array<uint8_t, 32> message{};
    std::array<uint8_t, 16> recipient{};
    uint64_t generation = 0;
};
// The native prototype uses an explicit, fallible fixed-context backend.
// Production ESP SHA context cloning, timing and allocation behavior require
// separate acceptance. These callbacks must be bounded and nonblocking.
struct Backend
{
    void* context = nullptr;
    int (*init)(void*, SHA256_CTX*) = [](void*, SHA256_CTX* ctx)
    { return SHA256_Init(ctx); };
    int (*update)(void*, SHA256_CTX*, const void*, size_t) = [](void*, SHA256_CTX* ctx, const void* data, size_t size)
    { return SHA256_Update(ctx, data, size); };
    int (*final)(void*, uint8_t*, SHA256_CTX*) = [](void*, uint8_t* output, SHA256_CTX* ctx)
    { return SHA256_Final(output, ctx); };
    int (*clone)(void*, SHA256_CTX*, const SHA256_CTX*) = [](void*, SHA256_CTX* output, const SHA256_CTX* input)
    {
        *output = *input;
        return 1;
    };
};
class Job
{
  public:
    enum class State
    {
        Idle,
        Expanding,
        Searching,
        Complete,
        Failed,
        Cancelled,
        Expired
    };
    enum class Failure
    {
        None,
        Backend,
        Entropy,
        WorkLimit
    };
    enum class Begin
    {
        Started,
        Busy,
        Invalid,
        BackendError
    };
    using Entropy = bool (*)(void*, uint8_t output[32]);
    static constexpr uint16_t kRounds = 3000;
    static constexpr uint16_t kMaxExpandPerPoll = 4;
    static constexpr uint16_t kMaxSearchPerPoll = 256;
    explicit Job(const Parameters& parameters, Backend backend = {}) : parameters_(parameters), backend_(backend) {}
    Job(const Job&) = delete;
    Job& operator=(const Job&) = delete;

    static bool target(const Parameters& parameters, uint16_t cost_q8, uint8_t output[32])
    {
        if (!output || parameters.mantissa_bits != 33 || cost_q8 > parameters.max_cost_q8 ||
            parameters.max_cost_q8 > 100U * 256U) return false;
        std::memset(output, cost_q8 ? 0 : 0xff, 32);
        if (!cost_q8) return true; // Official target 2^256 accepts every 256-bit digest.
        const uint32_t complement = 256U * 256U - cost_q8;
        const unsigned exponent = complement / 256U;
        const auto mantissa = parameters.mantissa[complement % 256U];
        for (unsigned bit = 0; bit <= 33; ++bit)
        {
            const int position = static_cast<int>(exponent + bit) - 33;
            if ((mantissa & (uint64_t(1) << bit)) && position >= 0 && position < 256)
                output[31U - static_cast<unsigned>(position) / 8U] |= static_cast<uint8_t>(1U << (position % 8));
        }
        return true;
    }
    static bool meets(const uint8_t digest[32], const uint8_t target[32])
    {
        return std::memcmp(digest, target, 32) <= 0;
    }
    Begin begin(const Binding& binding, uint16_t cost_q8, uint32_t now_ms, uint32_t timeout_ms,
                uint32_t max_trials, Entropy entropy, void* context)
    {
        if (state_ != State::Idle) return Begin::Busy;
        if (!entropy || !timeout_ms || timeout_ms > INT32_MAX || !max_trials ||
            !target(parameters_, cost_q8, target_.data())) return Begin::Invalid;
        binding_ = binding;
        entropy_ = entropy;
        entropy_context_ = context;
        started_ = now_ms;
        timeout_ = timeout_ms;
        max_trials_ = max_trials;
        cost_q8_ = cost_q8;
        if (!backend_.init || !backend_.update || !backend_.final || !backend_.clone || !hashInit(base_))
        {
            fail(Failure::Backend);
            return Begin::BackendError;
        }
        state_ = State::Expanding;
        return Begin::Started;
    }
    State poll(uint32_t now_ms, uint16_t expand_budget, uint16_t search_budget)
    {
        if (state_ != State::Expanding && state_ != State::Searching) return state_;
        if (expire(now_ms)) return state_;
        if (expand_budget > kMaxExpandPerPoll) expand_budget = kMaxExpandPerPoll;
        if (search_budget > kMaxSearchPerPoll) search_budget = kMaxSearchPerPoll;
        while (state_ == State::Expanding && expand_budget--)
        {
            if (!expandRound())
            {
                fail(Failure::Backend);
                break;
            }
            if (++expanded_ == kRounds) state_ = State::Searching;
        }
        while (state_ == State::Searching && search_budget--)
        {
            if (!entropy_(entropy_context_, nonce_.data()))
            {
                fail(Failure::Entropy);
                break;
            }
            if (!hashClone(work_, base_) || !hashUpdate(work_, nonce_.data(), nonce_.size()) ||
                !hashFinal(digest_.data(), work_))
            {
                fail(Failure::Backend);
                break;
            }
            ++searched_;
            if (meets(digest_.data(), target_.data()))
            {
                stamp_ = nonce_;
                state_ = State::Complete;
            }
            else if (searched_ == max_trials_) fail(Failure::WorkLimit);
        }
        return state_;
    }
    bool take(const Binding& binding, uint32_t now_ms, uint8_t output[32], uint16_t current_cost_q8)
    {
        if (state_ != State::Complete || expire(now_ms) || !output || current_cost_q8 != cost_q8_ ||
            binding.generation != binding_.generation || binding.message != binding_.message ||
            binding.recipient != binding_.recipient) return false;
        std::memcpy(output, stamp_.data(), stamp_.size());
        reset();
        return true;
    }
    bool baseDigest(uint8_t output[32])
    {
        return expanded_ == kRounds && prefixDigest(output);
    }
    // Diagnostic digest of the streamed prefix; never exposes a postage nonce.
    bool prefixDigest(uint8_t output[32])
    {
        if (!output || (state_ != State::Expanding && state_ != State::Searching && state_ != State::Complete)) return false;
        if (!hashClone(work_, base_) || !hashFinal(output, work_))
        {
            fail(Failure::Backend);
            return false;
        }
        return true;
    }
    void cancel()
    {
        if (state_ == State::Expanding || state_ == State::Searching || state_ == State::Complete)
        {
            state_ = State::Cancelled;
            stamp_.fill(0);
        }
    }
    void reset()
    {
        state_ = State::Idle;
        failure_ = Failure::None;
        expanded_ = 0;
        searched_ = 0;
        started_ = timeout_ = max_trials_ = 0;
        cost_q8_ = 0;
        binding_ = {};
        stamp_.fill(0);
        entropy_ = nullptr;
        entropy_context_ = nullptr;
    }
    State state() const { return state_; }
    Failure failure() const { return failure_; }
    uint16_t expanded() const { return expanded_; }
    uint32_t searched() const { return searched_; }

  private:
    bool hashInit(SHA256_CTX& ctx) { return backend_.init(backend_.context, &ctx) == 1; }
    bool hashUpdate(SHA256_CTX& ctx, const void* data, size_t size) { return backend_.update(backend_.context, &ctx, data, size) == 1; }
    bool hashFinal(uint8_t output[32], SHA256_CTX& ctx) { return backend_.final(backend_.context, output, &ctx) == 1; }
    bool hashClone(SHA256_CTX& output, const SHA256_CTX& input) { return backend_.clone(backend_.context, &output, &input) == 1; }
    bool expire(uint32_t now_ms)
    {
        if (uint32_t(now_ms - started_) < timeout_) return false;
        state_ = State::Expired;
        stamp_.fill(0);
        return true;
    }
    void fail(Failure failure)
    {
        state_ = State::Failed;
        failure_ = failure;
        stamp_.fill(0);
    }
    bool hmac(const uint8_t key[32], const uint8_t* first, size_t first_size,
              const uint8_t* second, size_t second_size, uint8_t output[32])
    {
        pad_.fill(0x36);
        for (size_t i = 0; i < 32; ++i) pad_[i] ^= key[i];
        if (!hashInit(work_) || !hashUpdate(work_, pad_.data(), pad_.size()) ||
            (first_size && !hashUpdate(work_, first, first_size)) ||
            (second_size && !hashUpdate(work_, second, second_size)) ||
            !hashFinal(inner_.data(), work_)) return false;
        pad_.fill(0x5c);
        for (size_t i = 0; i < 32; ++i) pad_[i] ^= key[i];
        return hashInit(work_) && hashUpdate(work_, pad_.data(), pad_.size()) &&
               hashUpdate(work_, inner_.data(), inner_.size()) && hashFinal(output, work_);
    }
    bool expandRound()
    {
        size_t encoded_size = 1;
        if (expanded_ <= 127) encoded_[0] = static_cast<uint8_t>(expanded_);
        else if (expanded_ <= 255)
        {
            encoded_[0] = 0xcc;
            encoded_[1] = static_cast<uint8_t>(expanded_);
            encoded_size = 2;
        }
        else
        {
            encoded_[0] = 0xcd;
            encoded_[1] = static_cast<uint8_t>(expanded_ >> 8);
            encoded_[2] = static_cast<uint8_t>(expanded_);
            encoded_size = 3;
        }
        if (!hashInit(work_) || !hashUpdate(work_, binding_.message.data(), 32) ||
            !hashUpdate(work_, encoded_.data(), encoded_size) || !hashFinal(salt_.data(), work_) ||
            !hmac(salt_.data(), binding_.message.data(), 32, nullptr, 0, prk_.data())) return false;
        // HKDF-Expand's eight 32-byte blocks form the official 256-byte chunk.
        // Consume each block immediately; retain neither the chunk nor workblock.
        for (uint8_t block = 1; block <= 8; ++block)
        {
            if (!hmac(prk_.data(), block == 1 ? nullptr : previous_.data(), block == 1 ? 0 : 32,
                      &block, 1, previous_.data()) ||
                !hashUpdate(base_, previous_.data(), 32)) return false;
        }
        return true;
    }
    const Parameters& parameters_;
    const Backend backend_;
    Binding binding_{};
    SHA256_CTX base_{}, work_{};
    std::array<uint8_t, 64> pad_{};
    std::array<uint8_t, 32> salt_{}, prk_{}, previous_{}, inner_{}, target_{}, digest_{}, nonce_{}, stamp_{};
    std::array<uint8_t, 3> encoded_{};
    Entropy entropy_ = nullptr;
    void* entropy_context_ = nullptr;
    uint32_t started_ = 0, timeout_ = 0, max_trials_ = 0, searched_ = 0;
    uint16_t expanded_ = 0, cost_q8_ = 0;
    State state_ = State::Idle;
    Failure failure_ = Failure::None;
};
static_assert(sizeof(Job) <= 1024, "Prototype fixed-job retained state exceeds 1 KiB");
} // namespace acceptance::delivery_stamp
