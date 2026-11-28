#if defined(F02_SOFTWARE_SHA)
// Keep this separate so include sorting preserves the collision regression.
#include <openssl/sha.h>
#endif
#include "chat/infra/lxmf/lxmf_stamp_target.h"
#include "chat/infra/lxmf/lxmf_stamp_work.h"
#include "chat/linux_postage_sha256.h"
#if defined(F02_SOFTWARE_SHA)
#include "chat/infra/lxmf/lxmf_postage_sha256.h"
#include "chat/infra/lxmf/lxmf_propagation_postage.h"
#endif
#include <array>
#include <cassert>
#include <cstdio>
#include <cstring>

#if defined(F02_SOFTWARE_SHA)
using Sha = chat::lxmf::postage::SoftwareSha256;
#else
using Sha = trailmate::linux_app::LinuxPostageSha256;
#endif
using Work = chat::lxmf::postage::StampWorkblock<Sha>;
static void hex(const uint8_t* bytes, size_t size)
{
    for (size_t i = 0; i < size; ++i) std::printf("%02x", bytes[i]);
}
int main()
{
#if defined(F02_SOFTWARE_SHA)
    Sha::Context original, copy;
    uint8_t unused[32]{};
    assert(!Sha::update(original, unused, 1) && !Sha::finish(original, unused) && !Sha::clone(copy, original));
    assert(Sha::init(original) && Sha::update(original, nullptr, 0));
    assert(!Sha::update(original, unused, SIZE_MAX));
    assert(Sha::clone(copy, original) && Sha::finish(original, unused));
    assert(!Sha::finish(original, unused) && !Sha::clone(copy, original));
    chat::lxmf::postage::PnPostageValidator<Sha> pn;
    std::printf("PN_SIZE %zu\n", sizeof(pn));
#endif
    Work work;
    std::array<uint8_t, 32> material{}, digest{}, nonce{}, target{};
    assert(!work.updateInputHash(nullptr, 0));
    assert(!work.finishInputHash(digest.data()));
    assert(work.beginInputHash());
    assert(!work.beginInputHash());
    const uint8_t input[] = {'a', 'b', 'c'};
    assert(work.updateInputHash(input, 1));
    assert(work.updateInputHash(nullptr, 0));
    assert(work.updateInputHash(input + 1, 2));
    assert(work.finishInputHash(digest.data()));
    std::printf("INPUT ");
    hex(digest.data(), 32);
    std::puts("");
    assert(!work.begin(nullptr, 1000));
    assert(!work.begin(material.data(), 0));
    assert(!work.begin(material.data(), 3001));
    for (unsigned sample = 0; sample < 2; ++sample)
    {
        for (size_t i = 0; i < 32; ++i) material[i] = uint8_t(sample ? 255 - i * 7 : i);
        for (uint16_t rounds : {uint16_t(1000), uint16_t(3000)})
        {
            assert(work.begin(material.data(), rounds));
            assert(!work.beginInputHash());
            assert(!work.updateInputHash(input, 3));
            assert(!work.finishInputHash(digest.data()));
            assert(!work.hashNonce(nonce.data(), digest.data()));
            assert(work.poll(0) == Work::State::Expanding && work.expanded() == 0);
            while (work.state() == Work::State::Expanding)
            {
                const auto previous = work.expanded();
                work.poll(65535);
                assert(work.expanded() > previous && work.expanded() - previous <= Work::kMaxRoundsPerPoll);
                if (work.expanded() == 128 || work.expanded() == 256 || work.expanded() == rounds)
                {
                    assert(work.prefixDigest(digest.data()));
                    std::printf("PREFIX %u %u %u ", sample, rounds, work.expanded());
                    hex(digest.data(), 32);
                    std::puts("");
                }
            }
            assert(work.state() == Work::State::Ready && work.expanded() == rounds);
            assert(!work.beginInputHash());
            for (unsigned n = 0; n < 3; ++n)
            {
                for (size_t i = 0; i < 32; ++i) nonce[i] = uint8_t(n * 67 + i);
                assert(work.hashNonce(nonce.data(), digest.data()));
                std::printf("NONCE %u %u %u ", sample, rounds, n);
                hex(digest.data(), 32);
                std::puts("");
            }
            work.reset();
        }
    }
    for (unsigned cost = 0; cost <= chat::lxmf::postage::kMaxCostQ8; ++cost)
    {
        assert(chat::lxmf::postage::targetFromQ8(uint16_t(cost), target.data()));
        assert(chat::lxmf::postage::meetsTarget(target.data(), target.data()));
        std::printf("TARGET %u ", cost);
        hex(target.data(), 32);
        std::puts("");
    }
    assert(!chat::lxmf::postage::targetFromQ8(25601, target.data()));
    assert(!chat::lxmf::postage::targetFromQ8(0, nullptr));
    assert(!chat::lxmf::postage::meetsTarget(nullptr, target.data()));
    std::printf("SIZE %zu %zu\n", sizeof(Work), sizeof(Sha::Context));
}
