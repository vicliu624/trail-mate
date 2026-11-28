#include "chat/infra/lxmf/lxmf_consumer_storage.h"
#include "chat/infra/lxmf/lxmf_consumer_scope.h"
#include "chat/infra/lxmf/lxmf_signature_view.h"
#include "chat/infra/lxmf/lxmf_envelope_view.h"
#include "chat/infra/lxmf/lxmf_payload_view.h"
#include "chat/infra/lxmf/lxmf_resource_storage.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

using namespace chat::lxmf;
namespace
{
struct Allocator
{
    size_t calls = 0, fail = 0, live = 0;
    static void* allocate(size_t size, void* context)
    {
        auto& state = *static_cast<Allocator*>(context);
        if (++state.calls == state.fail) return nullptr;
        void* pointer = std::malloc(size);
        if (pointer) ++state.live;
        return pointer;
    }
    static void free(void* pointer, void* context)
    {
        if (pointer) --static_cast<Allocator*>(context)->live;
        std::free(pointer);
    }
};
bool countItem(const uint8_t*, size_t, void* context)
{
    ++*static_cast<size_t*>(context);
    return true;
}
void componentChecks()
{
    using Lease = runtime::ResourceAdmissionLease;
    uint8_t link[16] = {1}, second_link[16] = {2};
    {
        Lease inactive, owner;
        runtime::ConsumerAdmissionScope rejected, accepted;
        assert(!rejected.acquire(link, 1, &inactive));
        assert(owner.acquire(link, 8, 0));
        assert(!rejected.acquire(second_link, 1, &owner));
        assert(accepted.acquire(link, 1, &owner));
        assert(Lease::reservedBytes() == 8);
    }
    assert(Lease::reservedBytes() == 0);
    {
        Lease first, second, too_many;
        assert(first.acquire(link, 1024, 128));
        assert(second.acquire(link, 1024, 128));
        Lease::ConsumerExtra consumer;
        assert(consumer.acquire(link));
        assert(consumer.tryReserveExtra(4096, 1024));
        assert(!too_many.acquire(link, 1, 0));
        assert(Lease::reservedBytes() == 7168);
        assert(!consumer.tryReserveExtra(0, Lease::kConsumerLinkMetadata));
        assert(Lease::reservedBytes() == 7168);
        first.release();
        second.release();
        assert(Lease::reservedBytes() == 5120);
        // Live consumer pin survives source-lease release and slot reuse.
        Lease other;
        assert(other.acquire(second_link, 512, 0));
        consumer.release();
        assert(Lease::reservedBytes() == 512);
    }
    assert(Lease::reservedBytes() == 0);
    {
        Lease pressure;
        assert(pressure.acquire(link, runtime::kEspResourceGlobalBytes - 8, 0));
        Lease::ConsumerExtra consumer;
        assert(consumer.acquire(link));
        assert(consumer.tryReserveExtra(4, 4));
        assert(!consumer.tryReserveExtra(1, 0));
        consumer.releaseExtra(4, 4);
        assert(Lease::reservedBytes() == runtime::kEspResourceGlobalBytes - 8);
    }
    assert(Lease::reservedBytes() == 0);
    for (size_t fail = 0; fail <= 2; ++fail)
    {
        Allocator allocator{0, fail, 0};
        runtime::ConsumerMemory memory;
        memory.limit = 96;
        memory.allocate = Allocator::allocate;
        memory.free = Allocator::free;
        memory.context = &allocator;
        {
            runtime::ConsumerBuffer bytes(memory);
            const uint8_t input[] = {1, 2, 3};
            const bool first = bytes.append(input, sizeof(input));
            assert(first == (fail != 1));
            if (first)
            {
                const bool growth = bytes.reserve(64);
                assert(growth == (fail != 2));
                assert(bytes.size() == 3 && !std::memcmp(bytes.data(), input, 3));
                assert(!bytes.reserve(97));
                assert(memory.used == bytes.capacity());
            }
        }
        assert(memory.used == 0 && allocator.live == 0);
        if (!fail) assert(memory.peak == 67);
    }
    const uint8_t text[] = {0x94, 1, 0xc4, 0, 0xc4, 2, 'o', 'k', 0x81, 0x70, 0x91, 0xc0};
    TextPayloadView view;
    assert(unpackTextPayloadView(text, sizeof(text), &view));
    assert(view.content.size == 2 && view.content.data == text + 6);
    FieldViewIterator iterator(view);
    FieldView field;
    assert(iterator.next(field) && field.numeric_key && field.key == 0x70);
    assert(field.encoded_value.size == 2 && iterator.finished());
    uint8_t envelope[96 + sizeof(text)] = {};
    std::memcpy(envelope + 96, text, sizeof(text));
    EnvelopeView decoded;
    assert(unpackEnvelopeViewForDestination(envelope, envelope, sizeof(envelope), &decoded));
    assert(decoded.embedded_destination && decoded.packed_payload.data == envelope + 96);
    assert(unpackEnvelopeViewForDestination(envelope, envelope + 16, sizeof(envelope) - 16, &decoded));
    // Zeroed identities deliberately make this tail ambiguous, matching legacy
    // full-prefix precedence. Use a nonmatching source to check tail layout.
    envelope[16] = 1;
    assert(unpackEnvelopeViewForDestination(envelope, envelope + 16, sizeof(envelope) - 16, &decoded));
    assert(!decoded.embedded_destination && decoded.packed_payload.data == envelope + 96);
    const uint8_t valid_list[] = {0x92, 0xc4, 1, 'a', 0xc4, 1, 'b'};
    const uint8_t invalid_list[] = {0x92, 0xc4, 1, 'a', 0xc4, 2, 'b'};
    size_t calls = 0;
    assert(visitPropagationMessageListView(valid_list, sizeof(valid_list), countItem, &calls) && calls == 2);
    calls = 0;
    assert(!visitPropagationMessageListView(invalid_list, sizeof(invalid_list), countItem, &calls) && calls == 0);
}
std::vector<uint8_t> unhex(const std::string& value)
{
    std::vector<uint8_t> bytes;
    assert(value.size() % 2 == 0);
    for (size_t i = 0; i < value.size(); i += 2)
    {
        char pair[3] = {value[i], value[i + 1], 0};
        bytes.push_back(static_cast<uint8_t>(std::strtoul(pair, nullptr, 16)));
    }
    return bytes;
}
} // namespace
int main(int argc, char** argv)
{
    if (argc == 1)
    {
        componentChecks();
        std::puts("borrowed component and checked-storage controls passed; actual consumer integration pending");
        return 0;
    }
    assert(argc == 2 && std::strcmp(argv[1], "--payload-lines") == 0);
    std::string line;
    while (std::getline(std::cin, line))
    {
        const auto bytes = unhex(line);
        TextPayloadView view;
        const bool parsed = unpackTextPayloadView(bytes.data(), bytes.size(), &view);
        ByteSpan type, data;
        const auto custom = parsed ? extractCustomDataView(view, &type, &data) : CustomDataResult::Invalid;
        std::cout << parsed << ' ' << static_cast<unsigned>(custom) << ' ' << view.content.size << '\n';
    }
}
