#include "chat/infra/lxmf/lxmf_delivery_attempt_ledger.h"
#include "chat/infra/lxmf/lxmf_incoming_receipts.h"
#include "chat/infra/lxmf/lxmf_link_manager.h"
#include "chat/infra/reticulum/network_stamp_link_wire.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>

uint32_t clock_ms;
uint32_t millis() { return clock_ms; }
struct QuietSerial
{
    template <class... Args>
    void printf(const char*, Args...) {}
} Serial;
unsigned call_closures;
namespace platform::ui::reticulum_call
{
int snapshot() { return 0; }
void notify_link_closed(const uint8_t*) { ++call_closures; }
} // namespace platform::ui::reticulum_call
#define TRAIL_MATE_ENABLE_MESHCHAT_CALL_AUDIO_COMPAT 0
namespace chat::lxmf
{
namespace
{
#include "constants.inc"
bool hashesEqual(const uint8_t* a, const uint8_t* b, size_t n)
{
    return std::memcmp(a, b, n) == 0;
}
bool isZeroBytes(const uint8_t* p, size_t n)
{
    for (size_t i = 0; i < n; ++i)
        if (p[i]) return false;
    return true;
}
void formatHashPrefix(const uint8_t*, char* out, size_t n)
{
    if (n) out[0] = 0;
}
} // namespace
class LxmfAdapter
{
  public:
    using LinkSession = runtime::LinkSession;
    using LinkState = runtime::LinkState;
    using LinkCloseReason = runtime::LinkCloseReason;
    using LocalDestinationKind = runtime::LocalDestinationKind;
    struct PeerInfo
    {
        uint8_t destination_hash[16]{};
    };
    runtime::LinkManager link_manager_;
    runtime::DeliveryAttemptLedger delivery_attempt_ledger_;
    runtime::IncomingReceiptLedger<24> incoming_receipts_;
    void releaseIncomingReceipt(const runtime::IncomingReceipt&)
    {
        assert(false && "Typed incoming receipts are outside this Link lifecycle fixture");
    }
    struct Notifier
    {
        std::vector<uint32_t> failures;
        void failed(uint32_t id) { failures.push_back(id); }
    } delivery_notifier_;
    struct Paths
    {
        unsigned removed = 0, expired = 0;
        void removeLinkRelay(const uint8_t*) { ++removed; }
        void expirePath(const uint8_t*) { ++expired; }
        void resetPeerPathRequest(PeerInfo&) {}
    } path_manager_;
    struct Registry
    {
        template <class Fn>
        void forEach(Fn&&) {}
    } destination_registry_;
    struct Calls
    {
        unsigned dispatched = 0;
        bool phaseTimedOut(const LinkSession&, uint32_t) { return false; }
        const reticulum::lxst::call::State& state(const LinkSession& s) { return s.lxst_call; }
        bool dispatch(LinkSession&, reticulum::lxst::call::Event, uint32_t, void*)
        {
            ++dispatched;
            return true;
        }
    } lxst_telephony_client_;
    bool accept_tx = true;
    unsigned keepalives = 0, flushes = 0;
    bool sendPathRequest(PeerInfo&) { return true; }
    bool dispatchLxstCallEvent(LinkSession&, reticulum::lxst::call::Event) { return true; }
    void flushDeferredLinkPayloads(LinkSession&) { ++flushes; }
    bool sendLinkPacket(LinkSession& s, reticulum::PacketType, reticulum::PacketContext context, const uint8_t* p, size_t n, bool)
    {
        assert(context == reticulum::PacketContext::Keepalive && n == 1 && p[0] == 0xff);
        ++keepalives;
        if (accept_tx) s.last_outbound_ms = millis();
        return accept_tx;
    }
    bool sendLinkKeepalive(LinkSession&);
    void closeLinkSession(LinkSession&, LinkCloseReason);
    void cullLinkSessions();
};
#include "adapter.inc"
} // namespace chat::lxmf
using namespace chat::lxmf;
using namespace chat::lxmf::runtime;
unsigned failures;
void result(const char* name, bool compatible)
{
    std::printf("{\"name\":\"%s\",\"compatible\":%u}\n", name, unsigned(compatible));
    failures += !compatible;
}
LinkSession* seed(LxmfAdapter& adapter, uint32_t now, LinkState state = LinkState::Active, LocalDestinationKind kind = LocalDestinationKind::Delivery)
{
    uint8_t id[16]{1}, remote[16]{2};
    LinkSessionSpec spec;
    spec.link_id = id;
    spec.remote_destination_hash = remote;
    spec.now_ms = now;
    spec.state = state;
    spec.destination = kind;
    spec.initiator = true;
    auto* s = adapter.link_manager_.openSession(12, spec);
    assert(s);
    s->last_outbound_ms = now;
    call_closures = 0;
    return s;
}
int main()
{
    for (unsigned mode = 0; mode < 4; ++mode)
    {
        LxmfAdapter a;
        const uint32_t start = mode >= 2 ? 0xfff00000U : 1000;
        auto* s = seed(a, start, LinkState::Active, mode % 2 ? LocalDestinationKind::CallAudio : LocalDestinationKind::Delivery);
        s->incoming_resources.resize(1);
        s->incoming_resources[0].parts.resize(1);
        s->incoming_resources[0].parts[0] = {1, 2, 3};
        s->pending_requests.resize(1);
        bool compatible = true;
        for (uint32_t elapsed = 15000; elapsed <= 3600000; elapsed += 15000)
        {
            clock_ms = start + elapsed;
            s = a.link_manager_.findSession(std::array<uint8_t, 16>{1}.data());
            if (!s)
            {
                compatible = false;
                break;
            }
            s->last_inbound_ms = clock_ms - 1;
            s->last_outbound_ms = clock_ms - 2;
            s->incoming_resources[0].last_activity_ms = clock_ms - 1;
            s->pending_requests[0].created_ms = clock_ms - 1;
            a.cullLinkSessions();
            compatible &= a.link_manager_.size() == 1 && s->state == LinkState::Active &&
                          s->incoming_resources.size() == 1 && s->pending_requests.size() == 1;
        }
        compatible &= call_closures == 0 && a.path_manager_.removed == 0 && a.delivery_notifier_.failures.empty();
        const char* names[] = {"healthy_resource_one_hour", "healthy_call_one_hour", "healthy_resource_one_hour_wrap", "healthy_call_one_hour_wrap"};
        result(names[mode], compatible);
    }
    for (unsigned initiator = 0; initiator < 2; ++initiator)
    {
        LxmfAdapter a;
        auto* s = seed(a, 1000);
        s->initiator = initiator;
        s->keepalive_interval_ms = 360000;
        s->stale_timeout_ms = 720000;
        clock_ms = 301001;
        a.cullLinkSessions();
        bool good = a.link_manager_.size() == 1;
        if (good)
        {
            clock_ms = 361001;
            a.cullLinkSessions();
            good = a.link_manager_.size() == 1 && s->state == LinkState::Active && a.keepalives == initiator;
        }
        result(initiator ? "quiet_initiator_six_minute_keepalive" : "quiet_responder_six_minute_keepalive", good);
    }
    for (unsigned state = 0; state < 2; ++state)
    {
        LxmfAdapter a;
        auto* s = seed(a, 1000, state ? LinkState::Handshake : LinkState::Pending);
        clock_ms = 1000 + kLinkHandshakeTimeoutMs + 1;
        s->last_outbound_ms = clock_ms - 1;
        a.cullLinkSessions();
        result(state ? "handshake_traffic_cannot_extend_deadline" : "pending_traffic_cannot_extend_deadline",
               a.link_manager_.size() == 1 && s->state == LinkState::Closed && a.path_manager_.removed == 1);
    }
    {
        LxmfAdapter a;
        auto* s = seed(a, 1000, LinkState::Active, LocalDestinationKind::CallAudio);
        s->rtt_s = 1;
        s->deferred_payloads.resize(1);
        s->deferred_payloads[0].message_id = 11;
        s->pending_requests.resize(1);
        s->pending_requests[0].created_ms = 1000;
        s->incoming_resources.resize(1);
        s->incoming_resources[0].last_activity_ms = 1000;
        s->incoming_resource_assemblies.resize(1);
        s->incoming_resource_assemblies[0].last_activity_ms = 1000;
        s->local_enc_priv[0] = 0xa1;
        uint8_t hash[32]{3};
        a.delivery_attempt_ledger_.noteLinkPacketReceipt(hash, s->link_id, 12, 1000, 16);
        hash[0] = 4;
        a.delivery_attempt_ledger_.noteLinkResourceReceipt(hash, s->link_id, 13, 1000, 16);
        a.accept_tx = false;
        clock_ms = 31000;
        a.cullLinkSessions();
        bool good = a.link_manager_.size() == 1 && s->state == LinkState::Stale;
        clock_ms = 40001;
        a.cullLinkSessions();
        a.cullLinkSessions();
        auto ids = a.delivery_notifier_.failures;
        std::sort(ids.begin(), ids.end());
        good &= a.link_manager_.size() == 1 && s->state == LinkState::Closed &&
                s->close_reason == LinkCloseReason::Timeout && ids == std::vector<uint32_t>({11, 12, 13}) &&
                call_closures == 1 && a.path_manager_.removed == 1 && a.path_manager_.expired == 1 &&
                a.delivery_attempt_ledger_.size() == 0 && s->pending_requests.empty() && s->deferred_payloads.empty() &&
                s->incoming_resources.empty() && s->incoming_resource_assemblies.empty() && s->local_enc_priv[0] == 0;
        clock_ms += 5001;
        a.cullLinkSessions();
        good &= a.link_manager_.size() == 0 && call_closures == 1;
        result("loss_closes_once_notifies_and_cleans_owners", good);
    }
    {
        LxmfAdapter a;
        auto* s = seed(a, 1000);
        clock_ms = 31000;
        a.cullLinkSessions();
        bool good = a.link_manager_.size() == 1 && s->state == LinkState::Stale;
        s->last_inbound_ms = 31001;
        good &= a.link_manager_.reactivateSessionIfStale(*s);
        clock_ms = 40000;
        a.cullLinkSessions();
        result("verified_inbound_reactivates_before_close", good && a.link_manager_.size() == 1 && s->state == LinkState::Active && !a.path_manager_.removed);
    }
    {
        LxmfAdapter a;
        auto* s = seed(a, 1, LinkState::Closed);
        s->last_outbound_ms = 0xffffd8efU;
        s->last_inbound_ms = 30;
        clock_ms = 40;
        LinkRuntimeLimits limits{};
        limits.closed_retention_ms = 5000;
        a.link_manager_.removeExpiredSessions(clock_ms, limits);
        result("closed_retention_compares_elapsed_across_wrap", a.link_manager_.size() == 1);
    }
    for (auto state : {LinkState::Active, LinkState::Stale, LinkState::Pending, LinkState::Handshake})
    {
        LxmfAdapter a;
        seed(a, 1000, state);
        clock_ms = 1000000;
        LinkRuntimeLimits limits{12, 60000, 30000, 300000, 600000, 5000, 4, 5000};
        a.link_manager_.removeExpiredSessions(clock_ms, limits);
        const char* names[] = {"collector_cannot_erase_pending", "collector_cannot_erase_handshake", "collector_cannot_erase_active", "collector_cannot_erase_stale"};
        result(names[unsigned(state)], a.link_manager_.size() == 1);
    }
    {
        LxmfAdapter a;
        auto* s = seed(a, 1000);
        s->last_outbound_ms = 1000;
        clock_ms = 17000;
        s->last_inbound_ms = clock_ms - 1;
        a.cullLinkSessions();
        result("chatty_inbound_still_sends_initiator_keepalive", a.link_manager_.size() == 1 && s->state == LinkState::Active && a.keepalives == 1 && s->last_keepalive_ms == clock_ms);
    }
    {
        LxmfAdapter a;
        auto* s = seed(a, 1000);
        s->outgoing_resources.resize(1);
        s->outgoing_resources[0].last_activity_ms = 1000;
        s->outgoing_resources[0].resource_hash[0] = 4;
        a.delivery_attempt_ledger_.noteLinkResourceReceipt(s->outgoing_resources[0].resource_hash, s->link_id, 21, 1000, 16);
        clock_ms = 61001;
        s->last_inbound_ms = clock_ms - 1;
        a.cullLinkSessions();
        a.cullLinkSessions();
        result("operation_expires_once_without_closing_healthy_link", a.link_manager_.size() == 1 && s->state == LinkState::Active &&
                                                                          s->outgoing_resources.empty() && a.delivery_attempt_ledger_.size() == 0 &&
                                                                          a.delivery_notifier_.failures == std::vector<uint32_t>({21}) && !a.path_manager_.removed);
    }
    for (unsigned wrap = 0; wrap < 2; ++wrap)
    {
        const uint32_t start = wrap ? 0xfffffff0U : 1000;
        LxmfAdapter a;
        auto* s = seed(a, start, LinkState::Active, LocalDestinationKind::CallAudio);
        clock_ms = start + 30000;
        s->last_outbound_ms = clock_ms - 1;
        a.cullLinkSessions();
        bool good = a.link_manager_.size() == 1 && s->state == LinkState::Stale;
        clock_ms = start + 35001;
        s->last_outbound_ms = clock_ms - 1;
        a.cullLinkSessions();
        result(wrap ? "outbound_traffic_does_not_mask_inbound_loss_wrap" : "outbound_traffic_does_not_mask_inbound_loss",
               good && a.link_manager_.size() == 1 && s->state == LinkState::Closed && call_closures == 1 && a.path_manager_.removed == 1);
    }
    {
        LxmfAdapter a;
        auto* s = seed(a, 0xfffffff0U, LinkState::Handshake);
        clock_ms = uint32_t(0xfffffff0U + kLinkHandshakeTimeoutMs + 1);
        s->last_outbound_ms = clock_ms - 1;
        a.cullLinkSessions();
        result("handshake_deadline_survives_millis_wrap", a.link_manager_.size() == 1 && s->state == LinkState::Closed && a.path_manager_.removed == 1);
    }
    {
        LxmfAdapter a;
        auto* s = seed(a, 0, LinkState::Pending);
        clock_ms = kLinkHandshakeTimeoutMs + 1;
        a.cullLinkSessions();
        result("boot_zero_request_still_times_out", a.link_manager_.size() == 1 && s->state == LinkState::Closed && a.path_manager_.removed == 1);
    }
    {
        LxmfAdapter a;
        auto* s = seed(a, 0xfffe0000U);
        clock_ms = 0;
        a.closeLinkSession(*s, LinkCloseReason::LocalClose);
        clock_ms = 1;
        a.cullLinkSessions();
        result("close_at_wrap_zero_retains_closed_owner", a.link_manager_.size() == 1);
    }
    {
        LxmfAdapter a;
        auto* s = seed(a, 0xfffe0000U);
        a.link_manager_.touchInbound(*s, 0);
        clock_ms = 1;
        a.cullLinkSessions();
        result("inbound_at_wrap_zero_keeps_active_link", a.link_manager_.size() == 1 && s->state == LinkState::Active);
    }
    {
        LxmfAdapter a;
        auto* s = seed(a, 0xffffb1e0U); // Twenty seconds before wrap.
        clock_ms = 0;
        a.cullLinkSessions();
        const unsigned first = a.keepalives;
        clock_ms = 1;
        a.cullLinkSessions();
        result("keepalive_at_wrap_zero_respects_retry_interval", first == 1 && a.keepalives == 1 && s->state == LinkState::Active);
    }
    {
        LxmfAdapter a;
        auto* s = seed(a, 0xfffe0000U, LinkState::Handshake);
        s->request_ms = 0; // Actual sendLinkRequest writes millis(), including zero.
        clock_ms = 1;
        a.cullLinkSessions();
        result("request_at_wrap_zero_has_full_handshake_window", a.link_manager_.size() == 1 && s->state == LinkState::Handshake);
    }
    return failures ? 1 : 0;
}
