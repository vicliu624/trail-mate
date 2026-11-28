#include "delivery_stamp_job.h"
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <iostream>
#include <limits>
#include <new>
#include <openssl/crypto.h>
#include <sstream>
#include <string>
#include <type_traits>

bool forbid_allocations = false;
size_t attempted_allocations = 0;
void* operator new(size_t size)
{
    if (forbid_allocations)
    {
        ++attempted_allocations;
        throw std::bad_alloc();
    }
    if (auto* value = std::malloc(size ? size : 1)) return value;
    throw std::bad_alloc();
}
void* operator new[](size_t size) { return ::operator new(size); }
void operator delete(void* value) noexcept { std::free(value); }
void operator delete[](void* value) noexcept { std::free(value); }
void operator delete(void* value, size_t) noexcept { std::free(value); }
void operator delete[](void* value, size_t) noexcept { std::free(value); }
void* cryptoMalloc(size_t size, const char*, int)
{
    if (forbid_allocations)
    {
        ++attempted_allocations;
        return nullptr;
    }
    return std::malloc(size);
}
void* cryptoRealloc(void* value, size_t size, const char*, int)
{
    if (forbid_allocations)
    {
        ++attempted_allocations;
        return nullptr;
    }
    return std::realloc(value, size);
}
void cryptoFree(void* value, const char*, int) { std::free(value); }
struct Guard
{
    Guard()
    {
        assert(!forbid_allocations);
        forbid_allocations = true;
    }
    ~Guard() { forbid_allocations = false; }
};
using namespace acceptance::delivery_stamp;
std::string hex(const uint8_t* bytes, size_t size)
{
    constexpr char digits[] = "0123456789abcdef";
    std::string result(size * 2, '0');
    for (size_t i = 0; i < size; ++i)
    {
        result[2 * i] = digits[bytes[i] >> 4];
        result[2 * i + 1] = digits[bytes[i] & 15];
    }
    return result;
}
template <size_t N>
std::array<uint8_t, N> unhex(const std::string& encoded)
{
    assert(encoded.size() == N * 2);
    std::array<uint8_t, N> result{};
    for (size_t i = 0; i < N; ++i) result[i] = static_cast<uint8_t>(std::stoul(encoded.substr(i * 2, 2), nullptr, 16));
    return result;
}
struct Generator
{
    std::array<uint8_t, 32> material{};
    uint32_t counter = 0, fail_after = UINT32_MAX;
    SHA256_CTX context{};
    static bool fill(void* pointer, uint8_t output[32])
    {
        auto& self = *static_cast<Generator*>(pointer);
        if (self.counter == self.fail_after) return false;
        const std::array<uint8_t, 4> tag{static_cast<uint8_t>(self.counter >> 24), static_cast<uint8_t>(self.counter >> 16),
                                         static_cast<uint8_t>(self.counter >> 8), static_cast<uint8_t>(self.counter)};
        ++self.counter;
        return SHA256_Init(&self.context) == 1 && SHA256_Update(&self.context, self.material.data(), 32) == 1 &&
               SHA256_Update(&self.context, tag.data(), tag.size()) == 1 && SHA256_Final(output, &self.context) == 1;
    }
};
struct FaultBackend
{
    uint32_t calls = 0, fail_at = UINT32_MAX;
    bool allow() { return calls++ != fail_at; }
    Backend operations()
    {
        Backend backend;
        backend.context = this;
        backend.init = [](void* p, SHA256_CTX* ctx)
        { return static_cast<FaultBackend*>(p)->allow() ? SHA256_Init(ctx) : 0; };
        backend.update = [](void* p, SHA256_CTX* ctx, const void* data, size_t size)
        { return static_cast<FaultBackend*>(p)->allow() ? SHA256_Update(ctx, data, size) : 0; };
        backend.final = [](void* p, uint8_t* out, SHA256_CTX* ctx)
        { return static_cast<FaultBackend*>(p)->allow() ? SHA256_Final(out, ctx) : 0; };
        backend.clone = [](void* p, SHA256_CTX* out, const SHA256_CTX* in)
        {
            if (!static_cast<FaultBackend*>(p)->allow()) return 0;
            *out = *in;
            return 1;
        };
        return backend;
    }
};
static_assert(!std::is_copy_constructible<Job>::value && !std::is_move_constructible<Job>::value, "A job has one owner");
void expand(Job& job, uint32_t now)
{
    while (job.state() == Job::State::Expanding) job.poll(now, 4, 0);
    assert(job.state() == Job::State::Searching);
}
unsigned selfTests(Job& job, const Parameters& parameters)
{
    Guard guard;
    Binding binding;
    for (size_t i = 0; i < 32; ++i) binding.message[i] = static_cast<uint8_t>(i);
    binding.recipient[0] = 9;
    binding.generation = uint64_t(1) << 40;
    Generator random;
    random.material = binding.message;
    std::array<uint8_t, 32> output;
    output.fill(0xa5);
    unsigned cases = 0;
    assert(job.begin(binding, parameters.max_cost_q8 + 1, 100, 100, 100, Generator::fill, &random) == Job::Begin::Invalid);
    ++cases;
    assert(job.begin(binding, 0, 100, 0, 100, Generator::fill, &random) == Job::Begin::Invalid);
    ++cases;
    assert(job.begin(binding, 0, 100, 100, 0, Generator::fill, &random) == Job::Begin::Invalid);
    ++cases;
    assert(job.begin(binding, 0, 100, 100, 100, nullptr, nullptr) == Job::Begin::Invalid);
    ++cases;
    assert(job.begin(binding, 0, 100, 100, 100, Generator::fill, &random) == Job::Begin::Started);
    assert(job.begin(binding, 0, 100, 100, 100, Generator::fill, &random) == Job::Begin::Busy);
    ++cases;
    assert(job.poll(100, 0, 0) == Job::State::Expanding && !job.expanded() && !job.searched());
    ++cases;
    assert(job.poll(100, 1, 256) == Job::State::Expanding && job.expanded() == 1 && !job.searched());
    ++cases;
    assert(!job.baseDigest(output.data()) && output.front() == 0xa5);
    ++cases;
    job.cancel();
    assert(job.state() == Job::State::Cancelled && !job.take(binding, 100, output.data(), 0) && output.front() == 0xa5);
    ++cases;
    assert(job.begin(binding, 0, 100, 100, 100, Generator::fill, &random) == Job::Begin::Busy);
    ++cases;
    job.reset();
    assert(job.begin(binding, 0, 100, 10, 100, Generator::fill, &random) == Job::Begin::Started);
    assert(job.poll(110, 4, 256) == Job::State::Expired && !job.expanded() && !job.searched());
    ++cases;
    job.reset();
    assert(job.begin(binding, 0, UINT32_MAX - 4, 10, 100, Generator::fill, &random) == Job::Begin::Started);
    assert(job.poll(4, 1, 0) == Job::State::Expanding && job.expanded() == 1);
    assert(job.poll(5, 4, 256) == Job::State::Expired);
    ++cases;
    job.reset();
    assert(job.begin(binding, 0, 100, 10, 100, Generator::fill, &random) == Job::Begin::Started);
    expand(job, 100);
    assert(job.poll(110, 0, 256) == Job::State::Expired && !job.searched());
    ++cases;
    job.reset();
    random.counter = 0;
    random.fail_after = 0;
    assert(job.begin(binding, 0, 100, 10, 100, Generator::fill, &random) == Job::Begin::Started);
    expand(job, 100);
    assert(job.poll(100, 0, 1) == Job::State::Failed && job.failure() == Job::Failure::Entropy && !job.searched());
    ++cases;
    job.reset();
    random.counter = 0;
    random.fail_after = UINT32_MAX;
    assert(job.begin(binding, parameters.max_cost_q8, 100, 10, 1, Generator::fill, &random) == Job::Begin::Started);
    expand(job, 100);
    assert(job.poll(100, 0, 1) == Job::State::Failed && job.failure() == Job::Failure::WorkLimit && job.searched() == 1);
    ++cases;
    job.reset();
    random.counter = 0;
    assert(job.begin(binding, 0, 100, 10, 100, Generator::fill, &random) == Job::Begin::Started);
    expand(job, 100);
    assert(job.poll(100, 0, 0) == Job::State::Searching && !job.searched());
    ++cases;
    assert(job.poll(100, 0, 1) == Job::State::Complete && job.searched() == 1);
    assert(job.begin(binding, 0, 100, 10, 100, Generator::fill, &random) == Job::Begin::Busy);
    ++cases;
    auto stale = binding;
    stale.message[0] ^= 1;
    assert(!job.take(stale, 100, output.data(), 0) && output.front() == 0xa5);
    ++cases;
    stale = binding;
    stale.recipient[0] ^= 1;
    assert(!job.take(stale, 100, output.data(), 0) && output.front() == 0xa5);
    ++cases;
    stale = binding;
    ++stale.generation;
    assert(!job.take(stale, 100, output.data(), 0) && output.front() == 0xa5);
    ++cases;
    stale = binding;
    stale.message.back() ^= 1;
    assert(!job.take(stale, 100, output.data(), 0));
    ++cases;
    stale = binding;
    stale.recipient.back() ^= 1;
    assert(!job.take(stale, 100, output.data(), 0));
    ++cases;
    stale = binding;
    stale.generation ^= uint64_t(1) << 32;
    assert(!job.take(stale, 100, output.data(), 0));
    ++cases;
    assert(!job.take(binding, 100, output.data(), 1) && output.front() == 0xa5);
    ++cases;
    assert(job.take(binding, 100, output.data(), 0) && job.state() == Job::State::Idle);
    assert(!job.take(binding, 100, output.data(), 0));
    ++cases;
    random.counter = 0;
    assert(job.begin(binding, 0, 100, 10, 100, Generator::fill, &random) == Job::Begin::Started);
    expand(job, 100);
    assert(job.poll(100, 0, 1) == Job::State::Complete);
    output.fill(0xa5);
    assert(!job.take(binding, 110, output.data(), 0) && job.state() == Job::State::Expired && output.front() == 0xa5);
    ++cases;
    job.reset();
    random.counter = 0;
    assert(job.begin(binding, 0, 100, 10, 100, Generator::fill, &random) == Job::Begin::Started);
    expand(job, 100);
    assert(job.poll(100, 0, 1) == Job::State::Complete);
    job.cancel();
    assert(!job.take(binding, 100, output.data(), 0) && job.state() == Job::State::Cancelled && output.front() == 0xa5);
    ++cases;
    job.reset();
    random.counter = 0;
    assert(job.begin(binding, 0, 100, 10, 1000, Generator::fill, &random) == Job::Begin::Started);
    assert(job.poll(100, UINT16_MAX, 0) == Job::State::Expanding && job.expanded() == Job::kMaxExpandPerPoll);
    ++cases;
    expand(job, 100);
    job.cancel();
    assert(job.state() == Job::State::Cancelled && !job.take(binding, 100, output.data(), 0));
    ++cases;
    job.reset();
    random.counter = 0;
    assert(job.begin(binding, parameters.max_cost_q8, 100, 10, 1000, Generator::fill, &random) == Job::Begin::Started);
    expand(job, 100);
    job.poll(100, 0, UINT16_MAX);
    assert(job.searched() <= Job::kMaxSearchPerPoll && job.searched() > 0);
    ++cases;
    job.reset();
    assert(!attempted_allocations);
    return cases;
}
unsigned backendTests(const Parameters& parameters)
{
    Guard guard;
    static FaultBackend fault;
    static Job job(parameters, fault.operations());
    Binding binding;
    Generator random;
    std::array<uint8_t, 32> out{};
    unsigned cases = 0;
    fault = {};
    assert(job.begin(binding, 0, 100, 100, 1000, Generator::fill, &random) == Job::Begin::Started);
    assert(job.poll(100, 1, 0) == Job::State::Expanding);
    const auto round_calls = fault.calls;
    job.reset();
    for (uint32_t point = 0; point < round_calls; ++point)
    {
        fault.calls = 0;
        fault.fail_at = point;
        auto begun = job.begin(binding, 0, 100, 100, 1000, Generator::fill, &random);
        if (point == 0) assert(begun == Job::Begin::BackendError);
        else
        {
            assert(begun == Job::Begin::Started);
            job.poll(100, 1, 0);
        }
        assert(job.state() == Job::State::Failed && job.failure() == Job::Failure::Backend);
        assert(!job.take(binding, 100, out.data(), 0) && !job.expanded() && !job.searched());
        job.reset();
        ++cases;
    }
    for (uint32_t point = 0; point < 3; ++point)
    {
        fault = {};
        assert(job.begin(binding, 0, 100, 100, 1000, Generator::fill, &random) == Job::Begin::Started);
        expand(job, 100);
        fault.fail_at = fault.calls + point; // Clone, nonce update, digest final.
        job.poll(100, 0, 1);
        assert(job.state() == Job::State::Failed && job.failure() == Job::Failure::Backend && !job.searched());
        assert(!job.take(binding, 100, out.data(), 0));
        job.reset();
        ++cases;
    }
    for (uint32_t point = 0; point < 2; ++point)
    {
        fault = {};
        assert(job.begin(binding, 0, 100, 100, 1000, Generator::fill, &random) == Job::Begin::Started);
        job.poll(100, 1, 0);
        fault.fail_at = fault.calls + point; // Diagnostic prefix clone/final.
        assert(!job.prefixDigest(out.data()) && job.state() == Job::State::Failed && job.failure() == Job::Failure::Backend);
        job.reset();
        ++cases;
    }
    return cases;
}
uint64_t threadCpuNs()
{
    timespec value{};
    assert(clock_gettime(CLOCK_THREAD_CPUTIME_ID, &value) == 0);
    return uint64_t(value.tv_sec) * 1000000000ULL + uint64_t(value.tv_nsec);
}
int main()
{
    assert(CRYPTO_set_mem_functions(cryptoMalloc, cryptoRealloc, cryptoFree) == 1);
    static Parameters parameters;
    std::string line;
    assert(std::getline(std::cin, line));
    std::istringstream initial(line);
    std::string operation;
    unsigned bits, cap;
    initial >> operation >> bits >> cap;
    assert(operation == "INIT" && bits == 33 && cap == 100U * 256U);
    parameters.mantissa_bits = static_cast<uint8_t>(bits);
    parameters.max_cost_q8 = static_cast<uint16_t>(cap);
    for (auto& value : parameters.mantissa) assert(initial >> value);
    static Job job(parameters);
    const auto self_test_cases = selfTests(job, parameters) + backendTests(parameters);
    std::cout << "READY " << sizeof(Job) << ' ' << sizeof(parameters) << ' ' << self_test_cases << ' ' << sizeof(Generator) << std::endl;
    while (std::getline(std::cin, line))
    {
        std::istringstream input(line);
        unsigned q8 = 0;
        input >> operation;
        if (operation != "PREFIXES" && operation != "VERSION") input >> q8;
        if (operation == "VERSION")
        {
            const char* compiled = OPENSSL_VERSION_TEXT;
            const char* runtime = OpenSSL_version(OPENSSL_VERSION);
            std::cout << "VERSION " << hex(reinterpret_cast<const uint8_t*>(compiled), std::strlen(compiled)) << ' '
                      << hex(reinterpret_cast<const uint8_t*>(runtime), std::strlen(runtime)) << std::endl;
        }
        else if (operation == "TARGET" || operation == "CHECK")
        {
            std::array<uint8_t, 32> target{};
            bool ok;
            {
                Guard guard;
                ok = q8 <= UINT16_MAX && Job::target(parameters, static_cast<uint16_t>(q8), target.data());
            }
            if (operation == "TARGET") std::cout << "TARGET " << ok << ' ' << hex(target.data(), 32) << std::endl;
            else
            {
                std::string encoded;
                input >> encoded;
                const auto digest = unhex<32>(encoded);
                bool meets;
                {
                    Guard guard;
                    meets = ok && Job::meets(digest.data(), target.data());
                }
                std::cout << "CHECK " << ok << ' ' << meets << std::endl;
            }
        }
        else if (operation == "PREFIXES")
        {
            std::string message;
            input >> message;
            Binding binding;
            binding.message = unhex<32>(message);
            Generator random;
            std::array<uint8_t, 32> digest{};
            {
                Guard guard;
                job.reset();
                assert(job.begin(binding, 0, 100, 60000, 1, Generator::fill, &random) == Job::Begin::Started);
            }
            std::cout << "PREFIXES";
            for (const uint16_t checkpoint : {0, 1, 127, 128, 129, 255, 256, 257, 2999, 3000})
            {
                {
                    Guard guard;
                    while (job.expanded() < checkpoint) job.poll(100, static_cast<uint16_t>(checkpoint - job.expanded()), 0);
                    assert(job.prefixDigest(digest.data()));
                }
                std::cout << ' ' << checkpoint << ' ' << hex(digest.data(), 32);
            }
            job.reset();
            std::cout << std::endl;
        }
        else if (operation == "RUN")
        {
            std::string message, recipient;
            Binding binding;
            unsigned expand_budget, search_budget;
            input >> message >> recipient >> binding.generation >> expand_budget >> search_budget;
            assert(q8 <= parameters.max_cost_q8 && expand_budget && expand_budget <= UINT16_MAX && search_budget && search_budget <= UINT16_MAX);
            binding.message = unhex<32>(message);
            binding.recipient = unhex<16>(recipient);
            Generator random;
            random.material = binding.message;
            uint64_t max_poll_ns = 0, max_poll_cpu_ns = 0, total_poll_cpu_ns = 0;
            uint16_t max_expand_delta = 0;
            uint32_t max_search_delta = 0;
            unsigned polls = 0;
            {
                Guard guard;
                job.reset();
                assert(job.begin(binding, static_cast<uint16_t>(q8), 100, 60000, 1U << 20, Generator::fill, &random) == Job::Begin::Started);
            }
            while (job.state() == Job::State::Expanding || job.state() == Job::State::Searching)
            {
                const auto before_expanded = job.expanded();
                const auto before_searched = job.searched();
                const auto started = std::chrono::steady_clock::now();
                const auto cpu_started = threadCpuNs();
                {
                    Guard guard;
                    job.poll(100, static_cast<uint16_t>(expand_budget), static_cast<uint16_t>(search_budget));
                }
                const auto cpu_elapsed = threadCpuNs() - cpu_started;
                total_poll_cpu_ns += cpu_elapsed;
                if (cpu_elapsed > max_poll_cpu_ns) max_poll_cpu_ns = cpu_elapsed;
                const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - started).count();
                if (static_cast<uint64_t>(elapsed) > max_poll_ns) max_poll_ns = static_cast<uint64_t>(elapsed);
                assert(job.expanded() - before_expanded <= expand_budget && job.searched() - before_searched <= search_budget);
                max_expand_delta = std::max<uint16_t>(max_expand_delta, job.expanded() - before_expanded);
                max_search_delta = std::max(max_search_delta, job.searched() - before_searched);
                assert(max_expand_delta <= Job::kMaxExpandPerPoll && max_search_delta <= Job::kMaxSearchPerPoll);
                assert(++polls <= 100000);
            }
            const auto expanded = job.expanded();
            const auto searched = job.searched();
            const auto state = job.state();
            std::array<uint8_t, 32> base{}, stamp{};
            bool taken;
            {
                Guard guard;
                assert(job.baseDigest(base.data()));
                taken = job.take(binding, 100, stamp.data(), static_cast<uint16_t>(q8));
            }
            assert(!attempted_allocations);
            std::cout << "RUN " << taken << ' ' << static_cast<unsigned>(state) << ' ' << expanded << ' ' << searched << ' '
                      << polls << ' ' << hex(base.data(), 32) << ' ' << hex(stamp.data(), 32) << ' '
                      << attempted_allocations << ' ' << max_poll_ns << ' ' << max_poll_cpu_ns << ' ' << total_poll_cpu_ns << ' '
                      << max_expand_delta << ' ' << max_search_delta << std::endl;
        }
        else assert(false);
    }
}
