#include "chat/infra/lxmf/lxmf_link_manager.h"
#include <cassert>
#include <cstdio>
#include <cstring>
namespace runtime = chat::lxmf::runtime;
int main()
{
    runtime::LinkManager manager;
    runtime::LinkSession session;
    uint8_t hash[32]{1}, random[4]{2}, map[4]{3}, request[16]{4};
    constexpr uint32_t mib = 1024U * 1024U;
    auto* large = manager.startIncomingResource(session, hash, random, hash, nullptr, 0, map, 4,
                                                2U * mib, 2U * mib + 64U, (2U * mib + 64U + 463U) / 464U, 1, 1, 1, true, false, false, false, 1, 4);
    assert(large && large->data_size == 2U * mib && large->parts.size() > runtime::kEspResourcePartLimit);
    manager.eraseIncomingResource(session, hash);
    assert(session.incoming_resources.empty());
    unsigned controls = 1;
    for (unsigned mode = 0; mode < 7; ++mode)
    {
        runtime::LinkResourceTransfer resource;
        assert(runtime::initialiseIncomingResourceTransfer(resource, hash, random, hash, request, 16,
                                                           map, 4, 8, 80, 1, 1, 2, 5, true, false, false, true, 1, 4));
        runtime::ResourcePayloadBuffer payload(4, 0x41);
        assert(runtime::appendResourceAssemblySegment(session, resource, payload, 1) == runtime::ResourceAssemblyResult::WaitingForNextSegment);
        resource.segment_index = 2;
        if (mode == 1) resource.total_segments = 3;
        if (mode == 2) resource.flags ^= 8;
        if (mode == 3) resource.request_id[0] ^= 1;
        if (mode == 4) resource.segment_index = 1;
        if (mode == 5) payload.resize(3U * mib);
        if (mode == 6) resource.segment_index = 3;
        const auto result = runtime::appendResourceAssemblySegment(session, resource, payload, 2);
        assert(result == (mode == 0 ? runtime::ResourceAssemblyResult::Complete : runtime::ResourceAssemblyResult::Rejected));
        assert(session.incoming_resource_assemblies.empty());
        if (mode == 0) assert(payload.size() == 8);
        ++controls;
    }
    std::printf("{\"linux_controls\":%u,\"esp_limit_applied_to_linux\":false}\n", controls);
}
