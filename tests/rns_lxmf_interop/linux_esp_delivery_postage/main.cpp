// Host-only deterministic controls. The actual production owner is static;
// fixture buffers and fake admission ports are not an ESP memory measurement.
#include "chat/infra/lxmf/lxmf_delivery_postage_owner.h"
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>

using Owner = chat::lxmf::postage::DeliveryPostageOwner;
using Cost = chat::ReticulumDeliveryStampCost;
using CostState = chat::ReticulumDeliveryStampCostState;
static Owner owner;
static const uint8_t* adopted_pointer = nullptr;
static unsigned checks = 0, entropy_calls = 0;
static bool entropy_denied = false;
#define CHECK(condition)                                                \
    do                                                                  \
    {                                                                   \
        if (!(condition))                                               \
        {                                                               \
            std::cerr << "check failed line " << __LINE__ << std::endl; \
            std::abort();                                               \
        }                                                               \
        ++checks;                                                       \
    } while (false)

struct Fixture
{
    std::string name;
    Owner::Buffer raw;
    Owner::Binding binding;
};
static Owner::Time clockValue() { return {100, 1700000000.5, true}; }
static unsigned digit(char value)
{
    if (value >= '0' && value <= '9') return unsigned(value - '0');
    if (value >= 'a' && value <= 'f') return unsigned(value - 'a' + 10);
    CHECK(false);
    return 0;
}
static Owner::Buffer unhex(const std::string& text)
{
    CHECK(text.size() % 2 == 0);
    Owner::Buffer output;
    for (size_t i = 0; i < text.size(); i += 2) output.push_back(uint8_t(digit(text[i]) * 16 + digit(text[i + 1])));
    return output;
}
static std::string hex(const uint8_t* input, size_t size)
{
    constexpr char digits[] = "0123456789abcdef";
    std::string output;
    for (size_t i = 0; i < size; ++i)
    {
        output.push_back(digits[input[i] >> 4]);
        output.push_back(digits[input[i] & 15]);
    }
    return output;
}
static Fixture fixture(const char* path, size_t limit = Owner::kMaxEnvelopeBytes)
{
    Fixture output;
    std::ifstream input(path);
    std::string raw, hash, source, destination;
    CHECK(bool(input >> output.name >> raw >> hash >> source >> destination));
    output.raw = unhex(raw);
    auto hash_bytes = unhex(hash), source_bytes = unhex(source), destination_bytes = unhex(destination);
    CHECK(hash_bytes.size() == 32 && source_bytes.size() == 16 && destination_bytes.size() == 16);
    std::copy_n(hash_bytes.begin(), 32, output.binding.message_hash.begin());
    std::copy_n(source_bytes.begin(), 16, output.binding.source.begin());
    std::copy_n(destination_bytes.begin(), 16, output.binding.destination.begin());
    output.binding.message = 23;
    output.binding.generation = 7;
    output.binding.deadline_ms = 1000000;
    output.binding.cost = {1700000000, 0, CostState::AdvertisedNone};
    CHECK(output.raw.size() + 34 <= limit);
    return output;
}
static Owner::Buffer inputCopy(const Fixture& value)
{
    Owner::Buffer input;
    input.reserve(value.raw.size() + 34);
    input.insert(input.end(), value.raw.begin(), value.raw.end());
    return input;
}
static bool entropy(void*, uint8_t* output, size_t size)
{
    ++entropy_calls;
    if (entropy_denied) return false;
    std::fill_n(output, size, uint8_t(0));
    return true;
}
static Owner::TicketSnapshot ticket(const Owner::Binding& binding)
{
    Owner::TicketSnapshot value;
    value.ticket.key.local_source = binding.source;
    value.ticket.key.remote_destination = binding.destination;
    value.ticket.expires_s = clockValue().utc_s + 10;
    value.request = {37, 91};
    return value;
}
static Owner::Current adopt(const Fixture& value, const Owner::TicketSnapshot* snapshot = nullptr,
                            const Owner::Binding* binding = nullptr, Owner::Time time = clockValue())
{
    owner.reset();
    auto input = inputCopy(value);
    adopted_pointer = input.data();
    Owner::Current current{binding ? *binding : value.binding, snapshot ? snapshot->request : chat::LxmfTicketRequestBinding{}};
    CHECK(owner.adopt(std::move(input), current.binding, time, entropy, nullptr, snapshot) == Owner::Result::Pending);
    CHECK(input.empty() && input.capacity() == 0 && owner.retainedCapacity() == value.raw.size() + 34);
    CHECK(owner.active() && owner.retainedBytes() == value.raw.size());
    return current;
}
static const Owner::Buffer& ready(const Owner::Current& current, Owner::Time time = clockValue(),
                                  uint16_t rounds = 4, uint16_t candidates = 256, size_t bytes = 1024)
{
    for (unsigned polls = 0; polls < 10000; ++polls)
    {
        const auto previous_rounds = owner.expanded();
        const auto previous_candidates = owner.candidates();
        const auto previous_bytes = owner.canonicalHashedBytes();
        const auto result = owner.poll(current, time, rounds, candidates, bytes);
        CHECK(result == Owner::Result::Pending || result == Owner::Result::Ready);
        CHECK(owner.expanded() - previous_rounds <= std::min<uint16_t>(4, rounds));
        CHECK(owner.candidates() - previous_candidates <= std::min<uint16_t>(256, candidates));
        CHECK(owner.canonicalHashedBytes() - previous_bytes <= std::min<size_t>(1024, bytes));
        if (result == Owner::Result::Ready)
        {
            const auto* output = owner.readyEnvelope(current, time);
            CHECK(output && output->data() == adopted_pointer && owner.retainedBytes() <= owner.retainedCapacity() && owner.retainedCapacity() <= Owner::kMaxEnvelopeBytes);
            return *output;
        }
    }
    CHECK(false);
    std::abort();
}
static void emit(const Fixture& value, const char* kind, const Owner::Buffer& output, unsigned oracle_cost = 0, const Owner* subject = nullptr)
{
    const auto& reported = subject ? *subject : owner;
    std::cout << "READY {\"fixture\":\"" << value.name << "\",\"kind\":\"" << kind
              << "\",\"envelope_hex\":\"" << hex(output.data(), output.size()) << "\",\"capacity\":"
              << reported.retainedCapacity() << ",\"expanded\":" << reported.expanded() << ",\"candidates\":" << reported.candidates()
              << ",\"envelope_limit\":" << reported.envelopeLimit() << ",\"hash_budget\":" << reported.hashBytesPerPoll()
              << ",\"oracle_cost\":" << oracle_cost << "}" << std::endl;
}
static void platformProfiles(const Fixture& large, const Fixture& small)
{
    static Owner linux_owner(Owner::Profile::Linux);
    static Owner invalid_owner(static_cast<Owner::Profile>(255));
    CHECK(owner.envelopeLimit() == 65536 && owner.hashBytesPerPoll() == 1024);
    CHECK(linux_owner.envelopeLimit() == 3145728 && linux_owner.hashBytesPerPoll() == 8192);
    CHECK(large.raw.size() == linux_owner.envelopeLimit() - 34);
    auto invalid_input = inputCopy(small);
    CHECK(invalid_owner.adopt(std::move(invalid_input), small.binding, clockValue(), entropy, nullptr) == Owner::Result::Failed && !invalid_input.empty());
    auto binding = large.binding;
    binding.cost = {1700000000, 0, CostState::AdvertisedCostQ8};
    // The original Worker direct admission TTL is45s from enqueue, unchanged
    // by canonical hashing. This proof actually paces its polls every20ms.
    binding.deadline_ms = clockValue().now_ms + 45000;
    auto input = inputCopy(large);
    CHECK(owner.adopt(std::move(input), binding, clockValue(), entropy, nullptr) == Owner::Result::Failed && !input.empty());
    const auto* pointer = input.data();
    CHECK(linux_owner.adopt(std::move(input), binding, clockValue(), entropy, nullptr) == Owner::Result::Pending && input.empty());
    Owner::Current current{binding, {}};
    const auto began = std::chrono::steady_clock::now();
    auto next = began;
    uint64_t max_poll_us = 0;
    unsigned polls = 0;
    uint32_t elapsed_ms = 0;
    for (;;)
    {
        std::this_thread::sleep_until(next);
        const auto poll_started = std::chrono::steady_clock::now();
        elapsed_ms = uint32_t(std::chrono::duration_cast<std::chrono::milliseconds>(poll_started - began).count());
        auto time = clockValue();
        time.now_ms += elapsed_ms;
        time.utc_s += double(elapsed_ms) / 1000;
        const auto hashed = linux_owner.canonicalHashedBytes();
        const auto rounds = linux_owner.expanded();
        const auto candidates = linux_owner.candidates();
        const auto result = linux_owner.poll(current, time);
        const auto poll_us = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - poll_started).count();
        max_poll_us = std::max(max_poll_us, uint64_t(poll_us));
        ++polls;
        CHECK(result == Owner::Result::Pending || result == Owner::Result::Ready);
        CHECK(linux_owner.canonicalHashedBytes() - hashed <= 8192);
        CHECK(linux_owner.expanded() - rounds <= 4 && linux_owner.candidates() - candidates <= 256);
        CHECK(time.now_ms < binding.deadline_ms && polls < 3000);
        if (result == Owner::Result::Ready)
        {
            const auto* output = linux_owner.readyEnvelope(current, time);
            CHECK(output && output->data() == pointer && output->size() == 3145728 && linux_owner.retainedCapacity() == 3145728);
            emit(large, "pow", *output, 0, &linux_owner);
            std::cout << "PACING {\"profile\":\"linux\",\"period_ms\":20,\"deadline_ms\":45000,\"elapsed_ms\":" << elapsed_ms
                      << ",\"polls\":" << polls << ",\"max_poll_us\":" << max_poll_us << ",\"signed_bytes\":" << large.raw.size()
                      << ",\"ready_bytes\":" << output->size() << ",\"retained_capacity\":" << linux_owner.retainedCapacity() << "}" << std::endl;
            break;
        }
        next += std::chrono::milliseconds(20);
    }
    linux_owner.reset();
    CHECK(linux_owner.envelopeLimit() == 3145728 && linux_owner.hashBytesPerPoll() == 8192);
    auto snapshot = ticket(binding);
    snapshot.ticket.expires_s = clockValue().utc_s + 60;
    // Tail boundaries are capacity checks, not allocation-failure controls.
    for (size_t tail : {size_t(17), size_t(33)})
    {
        Owner::Buffer insufficient(large.raw.begin(), large.raw.end());
        insufficient.reserve(large.raw.size() + tail);
        CHECK(linux_owner.adopt(std::move(insufficient), binding, clockValue(), entropy, nullptr,
                                tail == 17 ? &snapshot : nullptr) == Owner::Result::Failed &&
              !insufficient.empty());
    }
    Owner::Buffer ticket_input(large.raw.begin(), large.raw.end());
    ticket_input.reserve(large.raw.size() + 18);
    CHECK(linux_owner.adopt(std::move(ticket_input), binding, clockValue(), entropy, nullptr, &snapshot) == Owner::Result::Pending);
    current.ticket_request = snapshot.request;
    for (unsigned i = 0; i < 1000; ++i)
    {
        const auto result = linux_owner.poll(current, clockValue());
        CHECK(result != Owner::Result::Failed);
        if (result == Owner::Result::Ready)
        {
            const auto* output = linux_owner.readyEnvelope(current, clockValue());
            CHECK(output && output->size() == large.raw.size() + 18 && linux_owner.retainedCapacity() == large.raw.size() + 18 && linux_owner.expanded() == 0);
            emit(large, "ticket", *output, 0, &linux_owner);
            linux_owner.reset();
            return;
        }
    }
    CHECK(false);
}
static void expectHashFailure(const Owner::Current& current)
{
    for (unsigned i = 0; i < 1000 && owner.active(); ++i) owner.poll(current, clockValue());
    CHECK(!owner.active() && owner.result() == Owner::Result::Failed && owner.retainedCapacity() == 0);
}
static Owner::Handoff unexpectedAttempt(void* opaque, Owner::Buffer&, const uint8_t*)
{
    ++*static_cast<unsigned*>(opaque);
    return Owner::Handoff::Retained;
}
static void bindingsAndCanonical(const Fixture& small)
{
    for (unsigned mutation = 0; mutation < 7; ++mutation)
    {
        auto current = adopt(small);
        ready(current);
        if (mutation == 0) current.binding.source[0] ^= 1;
        if (mutation == 1) current.binding.destination[0] ^= 1;
        if (mutation == 2) current.binding.message_hash[0] ^= 1;
        if (mutation == 3) ++current.binding.generation;
        if (mutation == 4) ++current.binding.message;
        if (mutation == 5) ++current.binding.cost.seen_s;
        if (mutation == 6) ++current.binding.deadline_ms;
        unsigned attempts = 0;
        CHECK(owner.tryHandoff(current, clockValue(), unexpectedAttempt, &attempts) == Owner::Handoff::Failed && !owner.active() && attempts == 0);
    }
    auto wrong_hash = small.binding;
    wrong_hash.message_hash[0] ^= 1;
    auto current = adopt(small, nullptr, &wrong_hash);
    expectHashFailure(current);
    owner.reset();
    auto noncanonical = inputCopy(small);
    // Official fixture uses float64 timestamp and bin8 title. Equivalent bin16
    // title keeps semantics/signature but is outside this canonical producer.
    CHECK(noncanonical[97] == 0xcb && noncanonical[106] == 0xc4);
    noncanonical[106] = 0xc5;
    noncanonical.insert(noncanonical.begin() + 107, 0);
    std::cout << "NONCANONICAL " << hex(noncanonical.data(), noncanonical.size()) << std::endl;
    CHECK(owner.adopt(std::move(noncanonical), small.binding, clockValue(), entropy, nullptr) == Owner::Result::Pending);
    expectHashFailure({small.binding, {}});
    auto invalid = inputCopy(small);
    invalid[0] ^= 1;
    CHECK(owner.adopt(std::move(invalid), small.binding, clockValue(), entropy, nullptr) == Owner::Result::Failed);
    CHECK(!invalid.empty());
}
static void tickets(const Fixture& small)
{
    auto snapshot = ticket(small.binding);
    for (auto cost : {Cost{1700000000, 0, CostState::AdvertisedNone}, Cost{1700000000, 25601, CostState::AdvertisedCostQ8}})
    {
        auto binding = small.binding;
        binding.cost = cost;
        const auto calls = entropy_calls;
        entropy_denied = true;
        auto current = adopt(small, &snapshot, &binding);
        const auto& output = ready(current);
        CHECK(entropy_calls == calls && owner.expanded() == 0 && owner.candidates() == 0);
        CHECK(output[96] == 0x95 && output[output.size() - 18] == 0xc4 && output[output.size() - 17] == 16);
        emit(small, "ticket", output);
        auto expired_time = clockValue();
        expired_time.utc_s = snapshot.ticket.expires_s;
        unsigned attempts = 0;
        CHECK(owner.tryHandoff(current, expired_time, unexpectedAttempt, &attempts) == Owner::Handoff::Failed && attempts == 0 && owner.retainedCapacity() == 0);
        entropy_denied = false;
    }
    for (unsigned mutation = 0; mutation < 3; ++mutation)
    {
        auto current = adopt(small, &snapshot);
        ready(current);
        auto time = clockValue();
        if (mutation == 0) ++current.ticket_request.token;
        if (mutation == 1) ++current.ticket_request.generation;
        if (mutation == 2) time.utc_trusted = false;
        unsigned attempts = 0;
        CHECK(owner.tryHandoff(current, time, unexpectedAttempt, &attempts) == Owner::Handoff::Failed && !owner.active() && attempts == 0);
    }
    auto invalid = snapshot;
    invalid.ticket.key.local_source[0] ^= 1;
    auto input = inputCopy(small);
    CHECK(owner.adopt(std::move(input), small.binding, clockValue(), entropy, nullptr, &invalid) == Owner::Result::Failed);
    CHECK(!input.empty() && !owner.active());
    auto untrusted = clockValue();
    untrusted.utc_trusted = false;
    CHECK(owner.adopt(std::move(input), small.binding, untrusted, entropy, nullptr, &snapshot) == Owner::Result::Failed);
    invalid = snapshot;
    invalid.ticket.expires_s = clockValue().utc_s;
    CHECK(owner.adopt(std::move(input), small.binding, clockValue(), entropy, nullptr, &invalid) == Owner::Result::Failed);
    CHECK(!input.empty());
    invalid = snapshot;
    invalid.ticket.key.remote_destination[0] ^= 1;
    CHECK(owner.adopt(std::move(input), small.binding, clockValue(), entropy, nullptr, &invalid) == Owner::Result::Failed && !input.empty());
    invalid = snapshot;
    invalid.ticket.expires_s = std::numeric_limits<double>::quiet_NaN();
    CHECK(owner.adopt(std::move(input), small.binding, clockValue(), entropy, nullptr, &invalid) == Owner::Result::Failed && !input.empty());
}
struct Port
{
    Owner::Handoff disposition = Owner::Handoff::Retained;
    Owner::Buffer accepted;
    std::array<uint8_t, 32> expected{};
    bool cancel = false, move = true;
    unsigned calls = 0;
};
static Owner::Handoff attempt(void* opaque, Owner::Buffer& input, const uint8_t* hash)
{
    auto& port = *static_cast<Port*>(opaque);
    ++port.calls;
    CHECK(!input.empty() && !std::memcmp(hash, port.expected.data(), 32));
    const auto byte = input.back();
    if (port.cancel) owner.cancel();
    CHECK(!input.empty() && input.back() == byte);
    if (port.disposition == Owner::Handoff::Transferred)
    {
        if (port.move) port.accepted.swap(input);
        else port.accepted.assign(input.begin(), input.end());
    }
    return port.disposition;
}
static void handoffAndLifecycle(const Fixture& small, const Fixture& large)
{
    auto current = adopt(small);
    auto output = ready(current);
    const auto* pointer = owner.readyEnvelope(current, clockValue())->data();
    Port port;
    port.expected = small.binding.message_hash;
    CHECK(owner.tryHandoff(current, clockValue(), attempt, &port) == Owner::Handoff::Retained);
    CHECK(owner.readyEnvelope(current, clockValue())->data() == pointer && *owner.readyEnvelope(current, clockValue()) == output);
    port.disposition = Owner::Handoff::Transferred;
    CHECK(owner.tryHandoff(current, clockValue(), attempt, &port) == Owner::Handoff::Transferred);
    CHECK(!owner.active() && owner.retainedCapacity() == 0 && port.accepted == output && port.calls == 2);
    CHECK(owner.tryHandoff(current, clockValue(), attempt, &port) == Owner::Handoff::Failed && port.calls == 2);
    for (auto disposition : {Owner::Handoff::Retained, Owner::Handoff::Transferred, Owner::Handoff::Failed})
    {
        current = adopt(small);
        output = ready(current);
        Port cancelled;
        cancelled.expected = small.binding.message_hash;
        cancelled.cancel = true;
        cancelled.move = false;
        cancelled.disposition = disposition;
        const auto result = owner.tryHandoff(current, clockValue(), attempt, &cancelled);
        CHECK(result == (disposition == Owner::Handoff::Transferred ? disposition : Owner::Handoff::Failed));
        CHECK(!owner.active() && owner.retainedCapacity() == 0 && cancelled.calls == 1);
        if (result == Owner::Handoff::Transferred) CHECK(cancelled.accepted == output);
    }
    current = adopt(large);
    CHECK(owner.poll(current, clockValue(), 0, 0, 1) == Owner::Result::Pending);
    auto other = inputCopy(small);
    CHECK(owner.adopt(std::move(other), small.binding, clockValue(), entropy, nullptr) == Owner::Result::Busy && !other.empty());
    owner.cancel();
    CHECK(!owner.active() && owner.retainedCapacity() == 0 && owner.expanded() == 0);
    auto binding = small.binding;
    binding.deadline_ms = 50;
    auto time = clockValue();
    time.now_ms = UINT32_MAX - 100;
    current = adopt(small, nullptr, &binding, time);
    ready(current, time);
    time.now_ms = 49;
    CHECK(owner.readyEnvelope(current, time));
    time.now_ms = 50;
    unsigned attempts = 0;
    CHECK(owner.tryHandoff(current, time, unexpectedAttempt, &attempts) == Owner::Handoff::Failed && attempts == 0 && !owner.active());
}
static void capacityAndFailure(const Fixture& small)
{
    owner.reset();
    auto binding = small.binding;
    binding.cost = {1700000000, 0, CostState::AdvertisedCostQ8};
    Owner::Buffer exact(small.raw.begin(), small.raw.end());
    CHECK(exact.capacity() == exact.size());
    CHECK(owner.adopt(std::move(exact), binding, clockValue(), entropy, nullptr) == Owner::Result::Failed && !exact.empty());
    auto oversized = inputCopy(small);
    oversized.reserve(Owner::kMaxEnvelopeBytes + 1);
    CHECK(owner.adopt(std::move(oversized), small.binding, clockValue(), entropy, nullptr) == Owner::Result::Failed && !oversized.empty());
    auto denied = inputCopy(small);
    entropy_denied = true;
    CHECK(owner.adopt(std::move(denied), binding, clockValue(), entropy, nullptr) == Owner::Result::Failed && !denied.empty() && !owner.active());
    entropy_denied = false;
    auto current = adopt(small);
    ready(current);
    unsigned attempts = 0;
    CHECK(owner.tryHandoff(current, clockValue(), unexpectedAttempt, &attempts) == Owner::Handoff::Retained && attempts == 1);
    owner.reset();
}
int main(int argc, char** argv)
{
    CHECK(argc == 5);
    const auto small = fixture(argv[1]), large = fixture(argv[2]), near_cap = fixture(argv[3]);
    const auto linux_cap = fixture(argv[4], Owner::kLinuxMaxEnvelopeBytes);
    auto current = adopt(small);
    emit(small, "none", ready(current));
    bindingsAndCanonical(small);
    tickets(small);
    auto cost = small.binding;
    cost.cost = {1700000000, 0, CostState::AdvertisedCostQ8};
    const auto calls = entropy_calls;
    current = adopt(small, nullptr, &cost);
    emit(small, "pow", ready(current, clockValue(), UINT16_MAX, UINT16_MAX, SIZE_MAX));
    CHECK(entropy_calls == calls + 1 && owner.expanded() == 3000 && owner.candidates() == 1);
    cost.cost.q8 = 12 * 256;
    current = adopt(small, nullptr, &cost);
    emit(small, "pow", ready(current, clockValue(), UINT16_MAX, UINT16_MAX, SIZE_MAX), 12);
    CHECK(owner.expanded() == 3000 && owner.candidates() > 0);
    auto stale_cost_time = clockValue();
    stale_cost_time.utc_s = cost.cost.seen_s + 45U * 24U * 60U * 60U + 1;
    unsigned stale_cost_attempts = 0;
    CHECK(owner.tryHandoff(current, stale_cost_time, unexpectedAttempt, &stale_cost_attempts) == Owner::Handoff::Failed && stale_cost_attempts == 0 && !owner.active());
    auto snapshot = ticket(near_cap.binding);
    current = adopt(near_cap, &snapshot);
    emit(near_cap, "ticket", ready(current));
    current = adopt(large);
    emit(large, "none", ready(current, clockValue(), 1, 1, 17));
    handoffAndLifecycle(small, large);
    capacityAndFailure(small);
    platformProfiles(linux_cap, small);
    owner.reset();
    std::cout << "SUMMARY {\"checks\":" << checks << ",\"owner_bytes\":" << sizeof(Owner)
              << ",\"job_bytes\":" << sizeof(Owner::Job) << ",\"sha_context_bytes\":" << sizeof(chat::lxmf::postage::SoftwareSha256::Context)
              << ",\"envelope_cap\":" << Owner::kMaxEnvelopeBytes << "}" << std::endl;
}
