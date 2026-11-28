#include "chat/infra/lxmf/lxmf_link_manager.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>

using namespace chat::lxmf::runtime;
using State = LinkState;
struct Case
{
    const char* name;
    std::vector<State> initial;
    size_t capacity;
    uint8_t preserve;
    bool internal_preserve_pointer;
    bool admit;
};

int main()
{
    const Case cases[] = {
        {"empty", {}, 2, 0, false, true},
        {"below_capacity", {State::Active}, 2, 0, false, true},
        {"full_live", {State::Active, State::Active}, 2, 0, false, false},
        {"active_before_closed", {State::Active, State::Closed}, 2, 0, false, true},
        {"handshake_before_closed", {State::Handshake, State::Closed}, 2, 0, false, true},
        {"pending_before_closed", {State::Pending, State::Closed}, 2, 0, false, true},
        {"stale_before_closed", {State::Stale, State::Closed}, 2, 0, false, true},
        {"one_live", {State::Active}, 1, 0, false, false},
        {"one_closed", {State::Closed}, 1, 0, false, true},
        {"preserved_active_and_closed", {State::Active, State::Closed}, 2, 1, false, true},
        {"preserved_closed_and_active", {State::Active, State::Closed}, 2, 2, false, false},
        {"two_closed_one_preserved", {State::Closed, State::Closed}, 2, 2, false, true},
        {"only_closed_is_preserved", {State::Closed}, 1, 1, false, false},
        {"unknown_preserve_id", {State::Closed, State::Active}, 2, 8, false, true},
        {"zero_retains_unbounded_api", {State::Active, State::Active}, 0, 0, false, true},
        {"reduced_capacity_reclaims_enough_closed", {State::Closed, State::Active, State::Closed, State::Closed, State::Closed, State::Active}, 4, 4, true, true},
        {"reduced_capacity_all_live", {State::Active, State::Handshake, State::Pending}, 2, 0, false, false},
        {"reduced_capacity_live_exceeds_limit", {State::Closed, State::Active, State::Active, State::Closed, State::Active}, 2, 0, false, false},
        {"preserved_call_does_not_evict_other_live", {State::Active, State::Active}, 2, 1, false, false},
    };
    unsigned failures = 0;
    for (const auto& test : cases)
    {
        LinkManager manager;
        for (size_t index = 0; index < test.initial.size(); ++index)
        {
            std::array<uint8_t, 16> id{};
            id.fill(uint8_t(index + 1));
            LinkSessionSpec seed;
            seed.link_id = id.data();
            seed.state = test.initial[index];
            auto* session = manager.openSession(0, seed);
            assert(session);
            if (seed.state == State::Closed) continue;
            session->call_runtime_started = true;
            session->destination = LocalDestinationKind::CallAudio;
            session->pending_requests.resize(1);
            session->pending_requests[0].request_id = {uint8_t(index + 1), 0x10};
            session->deferred_payloads.resize(1);
            session->deferred_payloads[0].message_id = uint32_t(100 + index);
            session->deferred_payloads[0].payload = {uint8_t(index + 1), 0x20};
            session->incoming_resources.resize(1);
            session->incoming_resources[0].parts.resize(1);
            session->incoming_resources[0].parts[0] = {uint8_t(index + 1), 0x30};
            session->incoming_resource_assemblies.resize(1);
            session->incoming_resource_assemblies[0].payload = {uint8_t(index + 1), 0x40};
            session->outgoing_resources.resize(1);
            session->outgoing_resources[0].waiting_for_proof = true;
            session->local_enc_priv[0] = uint8_t(index + 1);
        }
        std::array<uint8_t, 16> preserved{}, fresh{};
        preserved.fill(test.preserve);
        fresh.fill(9);
        const uint8_t* preserve = test.preserve ? preserved.data() : nullptr;
        if (test.internal_preserve_pointer)
        {
            auto* owner = manager.findSession(preserved.data());
            assert(owner);
            preserve = owner->link_id;
        }
        LinkSessionSpec spec;
        spec.link_id = fresh.data();
        spec.state = State::Handshake;
        spec.now_ms = 1234;
        auto* admitted = test.preserve ? manager.openSessionPreserving(test.capacity, spec, preserve)
                                       : manager.openSession(test.capacity, spec);
        bool compatible = bool(admitted) == test.admit;
        if (admitted)
            compatible &= admitted->state == State::Handshake && admitted->created_ms == 1234 &&
                          admitted->pending_requests.empty() && admitted->deferred_payloads.empty() &&
                          admitted->incoming_resources.empty() && !admitted->call_runtime_started;
        if (test.admit && test.capacity) compatible &= manager.size() <= test.capacity;
        unsigned live_preserved = 0;
        for (size_t index = 0; index < test.initial.size(); ++index)
        {
            std::array<uint8_t, 16> id{};
            id.fill(uint8_t(index + 1));
            auto* session = manager.findSession(id.data());
            if (test.initial[index] == State::Closed)
            {
                if (test.preserve == index + 1) compatible &= session && session->state == State::Closed;
                continue;
            }
            compatible &= session != nullptr;
            if (!session) continue;
            ++live_preserved;
            compatible &= session->state == test.initial[index] && session->call_runtime_started &&
                          session->destination == LocalDestinationKind::CallAudio &&
                          session->local_enc_priv[0] == index + 1 &&
                          session->pending_requests.size() == 1 &&
                          session->pending_requests[0].request_id.size() == 2 &&
                          session->pending_requests[0].request_id[0] == index + 1 &&
                          session->deferred_payloads.size() == 1 &&
                          session->deferred_payloads[0].message_id == 100 + index &&
                          session->deferred_payloads[0].payload.size() == 2 &&
                          session->incoming_resources.size() == 1 &&
                          session->incoming_resources[0].parts[0].size() == 2 &&
                          session->incoming_resources[0].parts[0][0] == index + 1 &&
                          session->incoming_resource_assemblies.size() == 1 &&
                          session->incoming_resource_assemblies[0].payload[0] == index + 1 &&
                          session->outgoing_resources.size() == 1 &&
                          session->outgoing_resources[0].waiting_for_proof;
        }
        std::printf("{\"name\":\"%s\",\"compatible\":%u,\"admitted\":%u,\"size\":%zu,\"live_preserved\":%u}\n",
                    test.name, unsigned(compatible), unsigned(admitted != nullptr), manager.size(), live_preserved);
        failures += !compatible;
    }
    {
        LinkManager manager;
        uint8_t previous[16]{1}, next[16]{9};
        LinkSessionSpec spec;
        spec.link_id = previous;
        spec.state = State::Active;
        auto* old = manager.openSession(1, spec);
        assert(old);
        old->pending_requests.resize(1);
        old->incoming_resources.resize(1);
        old->local_enc_priv[0] = 0xaa;
        bool compatible = manager.closeSession(*old, LinkCloseReason::LocalClose, 20) &&
                          old->state == State::Closed && old->pending_requests.empty() &&
                          old->incoming_resources.empty() && old->local_enc_priv[0] == 0;
        spec.link_id = next;
        auto* fresh = manager.openSession(1, spec);
        compatible &= fresh && manager.findSession(previous) == nullptr && manager.size() == 1;
        std::printf("{\"name\":\"normal_close_cleanup_then_reclaim\",\"compatible\":%u}\n", unsigned(compatible));
        failures += !compatible;
    }
    return failures ? 1 : 0;
}
