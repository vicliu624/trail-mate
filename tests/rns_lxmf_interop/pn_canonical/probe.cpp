#include "chat/infra/lxmf/lxmf_propagation_postage.h"
#include "chat/linux_postage_sha256.h"
#if defined(PN_SOFTWARE_BACKEND)
#include "chat/infra/lxmf/lxmf_postage_sha256.h"
#endif
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace p = chat::lxmf::postage;
#if defined(PN_SOFTWARE_BACKEND)
using Sha = p::SoftwareSha256;
#else
using Sha = trailmate::linux_app::LinuxPostageSha256;
#endif
using Job = p::PnPostageValidator<Sha>;
using Status = p::PnPostageStatus;
static unsigned checks = 0;
#define CHECK(value)                                                  \
    do                                                                \
    {                                                                 \
        if (!(value))                                                 \
        {                                                             \
            std::fprintf(stderr, "check failed line %d\n", __LINE__); \
            std::abort();                                             \
        }                                                             \
        ++checks;                                                     \
    } while (false)
struct Owner
{
    bool live = true;
    p::PnPostageBinding binding{1, 2, 3};
    const uint8_t* input = nullptr;
    size_t size = 0;
    static bool current(void* context, const p::PnPostageBinding& binding, const uint8_t* bytes, size_t size)
    {
        const auto& self = *static_cast<Owner*>(context);
        return self.live && self.input == bytes && self.size == size &&
               self.binding.owner_token == binding.owner_token && self.binding.owner_generation == binding.owner_generation &&
               self.binding.policy_generation == binding.policy_generation;
    }
    p::PnPostageLease lease() { return {this, current}; }
};
static bool empty(const p::PnCanonicalView& view)
{
    const p::PnCanonicalView zero;
    return !view.data && !view.size && !std::memcmp(view.transient, zero.transient, 32) &&
           !std::memcmp(view.destination, zero.destination, 16) && !std::memcmp(view.payload_hash, zero.payload_hash, 32) &&
           !view.binding.owner_token && !view.binding.owner_generation && !view.binding.policy_generation;
}
static std::string hex(const uint8_t* data, size_t size)
{
    static constexpr char digits[] = "0123456789abcdef";
    std::string output;
    output.reserve(size * 2);
    for (size_t i = 0; i < size; ++i)
    {
        output.push_back(digits[data[i] >> 4]);
        output.push_back(digits[data[i] & 15]);
    }
    return output;
}
static std::vector<uint8_t> decode(const std::string& text)
{
    assert(text.size() % 2 == 0);
    const auto nibble = [](char c)
    { return c <= '9' ? c - '0' : c - 'a' + 10; };
    std::vector<uint8_t> bytes(text.size() / 2);
    for (size_t i = 0; i < bytes.size(); ++i) bytes[i] = uint8_t(nibble(text[2 * i]) * 16 + nibble(text[2 * i + 1]));
    return bytes;
}
static const char* name(Status status)
{
    switch (status)
    {
    case Status::Pending:
        return "Pending";
    case Status::Invalid:
        return "Invalid";
    case Status::Unavailable:
        return "Unavailable";
    case Status::Validated:
        return "Validated";
    }
    std::abort();
}
struct FailingSha : Sha
{
    static unsigned calls, fail;
    static bool ok() { return ++calls != fail; }
    static bool init(Context& context) { return ok() && Sha::init(context); }
    static bool update(Context& context, const uint8_t* data, size_t size) { return ok() && Sha::update(context, data, size); }
    static bool finish(Context& context, uint8_t output[32]) { return ok() && Sha::finish(context, output); }
    static bool clone(Context& out, const Context& in) { return ok() && Sha::clone(out, in); }
};
unsigned FailingSha::calls = 0, FailingSha::fail = 0;
struct RetiringSha : Sha
{
    static Owner* owner;
    static bool finish(Context& context, uint8_t output[32])
    {
        const bool ok = Sha::finish(context, output);
        owner->live = false;
        return ok;
    }
};
Owner* RetiringSha::owner = nullptr;
static void component()
{
    std::vector<uint8_t> raw(145, 7);
    Owner owner{true, {11, 22, 33}, raw.data(), raw.size()};
    p::PnPostagePolicy policy;
    p::PnCanonicalView output;
    Job job;
    CHECK(job.validate(raw.data(), raw.size(), policy, owner.binding, {}, 0, {}, output) == Status::Unavailable && empty(output));
    CHECK(job.validate(raw.data(), 144, policy, owner.binding, owner.lease(), 0, {}, output) == Status::Invalid && empty(output));
    policy.cost_q8 = 25601;
    CHECK(job.validate(raw.data(), raw.size(), policy, owner.binding, owner.lease(), 0, {}, output) == Status::Invalid);
    policy.cost_q8 = 0;
    policy.profile = static_cast<p::PnPostageProfile>(255);
    CHECK(job.validate(raw.data(), raw.size(), policy, owner.binding, owner.lease(), 0, {}, output) == Status::Invalid);
    policy.profile = p::PnPostageProfile::Lxmf13;
    // Pinned official validate_pn_stamp confirms this fixed input at Q8=1.
    // The original expansion lifecycle remains exercised on a nonzero target.
    policy.cost_q8 = 1;
    CHECK(job.validate(raw.data(), raw.size(), policy, owner.binding, owner.lease(), 0, {0, 0}, output) == Status::Pending && empty(output));
    CHECK(job.inputHashed() == 0 && job.expanded() == 0);
    auto other = owner.binding;
    ++other.owner_token;
    CHECK(job.validate(raw.data(), raw.size(), policy, other, owner.lease(), 0, {}, output) == Status::Unavailable && empty(output));
    CHECK(job.inputHashed() == 0 && job.expanded() == 0);
    CHECK(job.validate(raw.data(), raw.size(), policy, owner.binding, owner.lease(), 1, {65535, 65535}, output) == Status::Pending && empty(output));
    CHECK(job.lastInputBytes() <= 1024 && job.lastRounds() == 4);
    auto zero_policy = policy;
    zero_policy.cost_q8 = 0;
    CHECK(job.validate(raw.data(), raw.size(), zero_policy, owner.binding, owner.lease(), 1, {}, output) == Status::Unavailable && empty(output));
    CHECK(job.expanded() == 4); // A zero-cost caller cannot steal/reset a live nonzero job.
    owner.live = false;
    CHECK(job.validate(raw.data(), raw.size(), policy, owner.binding, owner.lease(), 2, {}, output) == Status::Unavailable && empty(output));
    owner.live = true;
    job.reset();
    CHECK(job.validate(raw.data(), raw.size(), policy, owner.binding, owner.lease(), UINT32_MAX - 10, {}, output) == Status::Pending);
    CHECK(job.validate(raw.data(), raw.size(), policy, owner.binding, owner.lease(), 0, {}, output) == Status::Pending);
    CHECK(job.validate(raw.data(), raw.size(), policy, owner.binding, owner.lease(), 30000, {}, output) == Status::Unavailable && empty(output));
    job.reset();
    CHECK(job.validate(raw.data(), raw.size(), policy, owner.binding, owner.lease(), 0, {}, output) == Status::Pending);
    job.cancel();
    CHECK(job.validate(raw.data(), raw.size(), policy, owner.binding, owner.lease(), 1, {}, output) == Status::Unavailable && empty(output));
    job.reset();
    CHECK(job.validate(raw.data(), raw.size(), policy, owner.binding, owner.lease(), 0, {}, output) == Status::Pending);
    ++owner.binding.policy_generation;
    CHECK(job.validate(raw.data(), raw.size(), policy, owner.binding, owner.lease(), 1, {}, output) == Status::Unavailable && empty(output));
    job.reset();
    Status status = Status::Pending;
    uint32_t polls = 0;
    while (status == Status::Pending)
    {
        status = job.validate(raw.data(), raw.size(), policy, owner.binding, owner.lease(), polls++, {}, output);
        CHECK(job.lastInputBytes() <= 1024 && job.lastRounds() <= 4);
        if (status == Status::Pending) CHECK(empty(output));
        CHECK(polls <= 1000);
    }
    CHECK(status == Status::Validated && output.data == raw.data() && output.size == 113 && job.expanded() == 1000);
    owner.live = false;
    CHECK(job.validate(raw.data(), raw.size(), policy, owner.binding, owner.lease(), polls, {}, output) == Status::Unavailable && empty(output));
    owner.live = true;
    // Ordinary fixed-backend failure controls, not allocation or OOM pressure.
    for (const unsigned failure : {1U, 2U, 3U, 4U, 5U, 20U})
    {
        p::PnPostageValidator<FailingSha> failed;
        FailingSha::calls = 0;
        FailingSha::fail = failure;
        Status result = Status::Pending;
        for (unsigned i = 0; i < 1000 && result == Status::Pending; ++i)
            result = failed.validate(raw.data(), raw.size(), policy, owner.binding, owner.lease(), i, {}, output);
        CHECK(result == Status::Unavailable && empty(output));
    }
    // Cost zero still hashes the entire retained canonical input. At normal
    // 100ms ticks the maximum raw input finishes inside the peer proof window.
    std::vector<uint8_t> large(65536, 9);
    owner = {true, {101, 102, 103}, large.data(), large.size()};
    policy.cost_q8 = 0;
    job.reset();
    status = Status::Pending;
    polls = 0;
    while (status == Status::Pending)
    {
        status = job.validate(large.data(), large.size(), policy, owner.binding, owner.lease(), polls * 100, {}, output);
        ++polls;
        CHECK(job.lastInputBytes() <= 1024 && job.lastRounds() == 0 && job.expanded() == 0);
        if (status == Status::Pending) CHECK(empty(output));
        CHECK(polls <= 64);
    }
    CHECK(status == Status::Validated && output.size == large.size() - 32 && polls == 64);
    owner.live = false;
    CHECK(job.validate(large.data(), large.size(), policy, owner.binding, owner.lease(), 6400, {}, output) == Status::Unavailable && empty(output));
    owner.live = true;
    job.reset();
    CHECK(job.validate(large.data(), large.size(), policy, owner.binding, owner.lease(), 0, {1, 4}, output) == Status::Pending && empty(output));
    ++owner.binding.policy_generation;
    CHECK(job.validate(large.data(), large.size(), policy, owner.binding, owner.lease(), 1, {}, output) == Status::Unavailable && empty(output));
    job.reset();
    CHECK(job.validate(large.data(), large.size(), policy, owner.binding, owner.lease(), 0, {1, 4}, output) == Status::Pending);
    job.cancel();
    CHECK(job.validate(large.data(), large.size(), policy, owner.binding, owner.lease(), 1, {}, output) == Status::Unavailable && empty(output));
    job.reset();
    CHECK(job.validate(large.data(), large.size(), policy, owner.binding, owner.lease(), UINT32_MAX - 10, {1, 4}, output) == Status::Pending);
    CHECK(job.validate(large.data(), large.size(), policy, owner.binding, owner.lease(), 30000, {}, output) == Status::Unavailable && empty(output));
    owner = {true, {201, 202, 203}, raw.data(), raw.size()};
    for (const unsigned failure : {1U, 2U, 3U})
    {
        p::PnPostageValidator<FailingSha> failed;
        FailingSha::calls = 0;
        FailingSha::fail = failure;
        CHECK(failed.validate(raw.data(), raw.size(), policy, owner.binding, owner.lease(), 0, {}, output) == Status::Unavailable && empty(output));
    }
    p::PnPostageValidator<RetiringSha> retired;
    RetiringSha::owner = &owner;
    CHECK(retired.validate(raw.data(), raw.size(), policy, owner.binding, owner.lease(), 0, {}, output) == Status::Unavailable && empty(output));
    std::printf("{\"component_checks\":%u,\"job_bytes\":%zu,\"sha_context_bytes\":%zu}\n", checks, sizeof(Job), Job::shaContextBytes());
}
int main(int argc, char** argv)
{
    if (argc == 2 && std::string(argv[1]) == "--component")
    {
        component();
        return 0;
    }
    std::string line;
    while (std::getline(std::cin, line))
    {
        std::istringstream stream(line);
        std::string command, input;
        unsigned cost, cap;
        assert(stream >> command >> cost >> cap >> input);
        assert(command == "CHECK" && cost <= UINT16_MAX);
        auto raw = decode(input);
        const auto original = raw;
        Owner owner{true, {1, 2, 3}, raw.data(), raw.size()};
        p::PnPostagePolicy policy;
        policy.cost_q8 = uint16_t(cost);
        policy.max_input_bytes = cap;
        p::PnCanonicalView output;
        Job job;
        Status status = Status::Pending;
        unsigned polls = 0, max_input = 0, max_rounds = 0;
        while (status == Status::Pending)
        {
            status = job.validate(raw.data(), raw.size(), policy, owner.binding, owner.lease(), polls++, {}, output);
            max_input = std::max<unsigned>(max_input, job.lastInputBytes());
            max_rounds = std::max<unsigned>(max_rounds, job.lastRounds());
            CHECK(polls < 2000);
            if (status != Status::Validated) CHECK(empty(output));
        }
        CHECK(raw == original);
        if (status == Status::Validated) CHECK(output.data == raw.data() && output.size == raw.size() - 32);
        std::printf("{\"status\":\"%s\",\"canonical_size\":%zu,\"transient\":\"%s\",\"destination\":\"%s\",\"payload_hash\":\"%s\",\"expanded\":%u,\"polls\":%u,\"max_input_step\":%u,\"max_round_step\":%u,\"input_unchanged\":true}\n",
                    name(status), output.size, hex(output.transient, 32).c_str(), hex(output.destination, 16).c_str(),
                    hex(output.payload_hash, 32).c_str(), job.expanded(), polls, max_input, max_rounds);
    }
}
