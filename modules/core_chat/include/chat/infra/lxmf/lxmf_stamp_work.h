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
#include <array>
#include <cstddef>
#include <cstdint>

namespace chat::lxmf::postage
{
// Sha256 supplies a fixed, owned Context and fallible static init/update/finish/
// clone operations. No operation may allocate or retain the supplied byte span.
// The caller owns scheduling, profile/domain validation, expiry and any lease.
template <class Sha256>
class StampWorkblock
{
  public:
    enum class State : uint8_t
    {
        Idle,
        InputHashing,
        Expanding,
        Ready,
        Failed
    };
    static constexpr uint16_t kMaxRoundsPerPoll = 4;
    static constexpr uint16_t kMaxRounds = 3000;
    StampWorkblock() = default;
    StampWorkblock(const StampWorkblock&) = delete;
    StampWorkblock& operator=(const StampWorkblock&) = delete;

    // Reuse work_ for canonical input hashing before expansion. The input span
    // is consumed synchronously; neither it nor a third context is retained.
    bool beginInputHash()
    {
        if (state_ != State::Idle) return false;
        state_ = Sha256::init(work_) ? State::InputHashing : State::Failed;
        return state_ == State::InputHashing;
    }
    bool updateInputHash(const uint8_t* bytes, size_t size)
    {
        if (state_ != State::InputHashing || (!bytes && size)) return false;
        if (size && !Sha256::update(work_, bytes, size))
        {
            state_ = State::Failed;
            return false;
        }
        return true;
    }
    bool finishInputHash(uint8_t output[32])
    {
        if (state_ != State::InputHashing || !output) return false;
        state_ = Sha256::finish(work_, output) ? State::Idle : State::Failed;
        return state_ == State::Idle;
    }
    bool begin(const uint8_t material[32], uint16_t rounds)
    {
        reset();
        if (!material || !rounds || rounds > kMaxRounds) return false;
        for (size_t i = 0; i < material_.size(); ++i) material_[i] = material[i];
        rounds_ = rounds;
        state_ = Sha256::init(base_) ? State::Expanding : State::Failed;
        return state_ == State::Expanding;
    }
    State poll(uint16_t budget)
    {
        if (budget > kMaxRoundsPerPoll) budget = kMaxRoundsPerPoll;
        while (state_ == State::Expanding && budget--)
        {
            if (!expandRound()) state_ = State::Failed;
            else if (++expanded_ == rounds_) state_ = State::Ready;
        }
        return state_;
    }
    bool hashNonce(const uint8_t nonce[32], uint8_t output[32])
    {
        if (state_ != State::Ready || !nonce || !output) return false;
        if (!Sha256::clone(work_, base_) || !Sha256::update(work_, nonce, 32) || !Sha256::finish(work_, output))
        {
            state_ = State::Failed;
            return false;
        }
        return true;
    }
    bool prefixDigest(uint8_t output[32])
    {
        if ((state_ != State::Expanding && state_ != State::Ready) || !output) return false;
        if (!Sha256::clone(work_, base_) || !Sha256::finish(work_, output))
        {
            state_ = State::Failed;
            return false;
        }
        return true;
    }
    void reset()
    {
        state_ = State::Idle;
        rounds_ = expanded_ = 0;
        material_.fill(0);
    }
    State state() const { return state_; }
    uint16_t expanded() const { return expanded_; }

  private:
    bool hmac(const uint8_t key[32], const uint8_t* first, size_t first_size,
              const uint8_t* second, size_t second_size, uint8_t output[32])
    {
        pad_.fill(0x36);
        for (size_t i = 0; i < 32; ++i) pad_[i] ^= key[i];
        if (!Sha256::init(work_) || !Sha256::update(work_, pad_.data(), pad_.size()) ||
            (first_size && !Sha256::update(work_, first, first_size)) ||
            (second_size && !Sha256::update(work_, second, second_size)) || !Sha256::finish(work_, inner_.data())) return false;
        pad_.fill(0x5c);
        for (size_t i = 0; i < 32; ++i) pad_[i] ^= key[i];
        return Sha256::init(work_) && Sha256::update(work_, pad_.data(), pad_.size()) &&
               Sha256::update(work_, inner_.data(), inner_.size()) && Sha256::finish(work_, output);
    }
    bool expandRound()
    {
        size_t encoded_size = 1;
        if (expanded_ <= 127) encoded_[0] = uint8_t(expanded_);
        else if (expanded_ <= 255)
        {
            encoded_[0] = 0xcc;
            encoded_[1] = uint8_t(expanded_);
            encoded_size = 2;
        }
        else
        {
            encoded_[0] = 0xcd;
            encoded_[1] = uint8_t(expanded_ >> 8);
            encoded_[2] = uint8_t(expanded_);
            encoded_size = 3;
        }
        if (!Sha256::init(work_) || !Sha256::update(work_, material_.data(), material_.size()) ||
            !Sha256::update(work_, encoded_.data(), encoded_size) || !Sha256::finish(work_, salt_.data()) ||
            !hmac(salt_.data(), material_.data(), material_.size(), nullptr, 0, prk_.data())) return false;
        for (uint8_t block = 1; block <= 8; ++block)
        {
            if (!hmac(prk_.data(), block == 1 ? nullptr : previous_.data(), block == 1 ? 0 : 32, &block, 1, previous_.data()) ||
                !Sha256::update(base_, previous_.data(), previous_.size())) return false;
        }
        return true;
    }
    typename Sha256::Context base_{}, work_{};
    std::array<uint8_t, 32> material_{}, salt_{}, prk_{}, previous_{}, inner_{};
    std::array<uint8_t, 64> pad_{};
    std::array<uint8_t, 3> encoded_{};
    uint16_t rounds_ = 0, expanded_ = 0;
    State state_ = State::Idle;
};
} // namespace chat::lxmf::postage
