#include "chat/linux_delivery_postage.h"
#include <cassert>
#include <cstdio>

using Sha = trailmate::linux_app::LinuxPostageSha256;
using Job = chat::lxmf::postage::DeliveryStampJob<Sha>;
static bool entropy(void*, uint8_t* output, size_t size)
{
    for (size_t i = 0; i < size; ++i) output[i] = uint8_t(i);
    return true;
}
static bool noEntropy(void*, uint8_t*, size_t) { return false; }
static void hex(const uint8_t* bytes, size_t size)
{
    for (size_t i = 0; i < size; ++i) std::printf("%02x", bytes[i]);
}
static Job::Binding binding()
{
    Job::Binding value;
    value.message = 4;
    value.generation = 7;
    value.deadline_ms = 45000;
    value.cost = {1500, 833, chat::ReticulumDeliveryStampCostState::AdvertisedCostQ8};
    value.destination[0] = 1;
    value.source[0] = 2;
    for (size_t i = 0; i < 32; ++i) value.message_hash[i] = uint8_t(i);
    return value;
}
struct FallibleSha : Sha
{
    static inline bool failed = false;
    static bool init(Context& value) { return !failed && Sha::init(value); }
    static bool update(Context& value, const uint8_t* bytes, size_t size) { return !failed && Sha::update(value, bytes, size); }
    static bool finish(Context& value, uint8_t output[32]) { return !failed && Sha::finish(value, output); }
    static bool clone(Context& output, const Context& input) { return !failed && Sha::clone(output, input); }
};
int main()
{
    Job job;
    auto value = binding();
    std::array<uint8_t, 32> stamp{};
    size_t stamp_size = 0;
    assert(!job.copyStamp(stamp.data(), stamp_size));
    for (uint16_t cost : {uint16_t(0), uint16_t(833)})
    {
        value.cost.q8 = cost;
        assert(job.begin(value, 0, 1500, entropy, nullptr));
        while (job.state() == Job::State::Expanding || job.state() == Job::State::Searching)
        {
            const auto rounds = job.expanded();
            const auto candidates = job.candidates();
            job.poll(value, 1, 1500, 65535, 65535);
            assert(job.expanded() - rounds <= 4 && job.candidates() - candidates <= 256);
        }
        assert(job.state() == Job::State::Complete && job.expanded() == 3000);
        assert(job.copyStamp(stamp.data(), stamp_size) && stamp_size == 32);
        std::printf("STAMP %u ", cost);
        hex(value.message_hash.data(), 32);
        std::printf(" ");
        hex(stamp.data(), 32);
        std::puts("");
    }
    value = binding();
    assert(!job.begin(value, 0, 0, entropy, nullptr) && job.state() == Job::State::Failed);
    assert(!job.begin(value, 0, 1499, entropy, nullptr) && job.state() == Job::State::Failed);
    assert(!job.begin(value, 0, 1500, noEntropy, nullptr) && job.state() == Job::State::Failed);
    for (auto state : {chat::ReticulumDeliveryStampCostState::Unknown, chat::ReticulumDeliveryStampCostState::AdvertisedNone})
    {
        auto no_cost = value;
        no_cost.cost = {1500, 0, state};
        assert(job.begin(no_cost, 0, 1500, noEntropy, nullptr) && job.state() == Job::State::Complete);
        assert(job.copyStamp(stamp.data(), stamp_size) && stamp_size == 0);
    }
    auto old = value;
    old.cost.seen_s = 1;
    assert(job.begin(old, 0, 45 * 86400 + 2, noEntropy, nullptr) && job.state() == Job::State::Complete);
    assert(!job.begin(value, value.deadline_ms, 1500, entropy, nullptr) && job.state() == Job::State::Expired);
    assert(job.begin(value, 0, 1500, entropy, nullptr));
    assert(job.poll(value, value.deadline_ms, 1500) == Job::State::Expired);
    assert(job.begin(value, 0, 1500, entropy, nullptr));
    assert(job.poll(value, 1, 1500 + 45 * 86400 + 1) == Job::State::Expired);
    unsigned cancelled = 0;
    for (unsigned changed = 0; changed < 9; ++changed)
    {
        assert(job.begin(value, 0, 1500, entropy, nullptr));
        auto current = value;
        switch (changed)
        {
        case 0:
            ++current.generation;
            break;
        case 1:
            ++current.message;
            break;
        case 2:
            ++current.destination[0];
            break;
        case 3:
            ++current.source[0];
            break;
        case 4:
            ++current.message_hash[0];
            break;
        case 5:
            ++current.cost.q8;
            break;
        case 6:
            ++current.cost.seen_s;
            break;
        case 7:
            current.cost.state = chat::ReticulumDeliveryStampCostState::AdvertisedNone;
            break;
        case 8:
            ++current.deadline_ms;
            break;
        }
        assert(job.poll(current, 1, 1500) == Job::State::Cancelled && !job.copyStamp(stamp.data(), stamp_size));
        ++cancelled;
    }
    value.deadline_ms = 20;
    assert(job.begin(value, UINT32_MAX - 10, 1500, entropy, nullptr));
    assert(job.poll(value, 19, 1500) == Job::State::Expanding);
    assert(job.poll(value, 20, 1500) == Job::State::Expired);
    chat::lxmf::postage::DeliveryStampJob<FallibleSha> fallible;
    decltype(fallible)::Binding failure_binding;
    failure_binding.message = 1;
    failure_binding.generation = 1;
    failure_binding.deadline_ms = 100;
    failure_binding.cost = {1500, 833, chat::ReticulumDeliveryStampCostState::AdvertisedCostQ8};
    assert(fallible.begin(failure_binding, 0, 1500, entropy, nullptr));
    FallibleSha::failed = true;
    assert(fallible.poll(failure_binding, 1, 1500) == decltype(fallible)::State::Failed);
    job.cancel();
    assert(job.state() == Job::State::Cancelled && !job.copyStamp(stamp.data(), stamp_size));
    std::printf("FSM %u\nSIZE %zu %zu\n", cancelled, sizeof(Job), sizeof(trailmate::linux_app::LinuxDeliveryPostage));
}
