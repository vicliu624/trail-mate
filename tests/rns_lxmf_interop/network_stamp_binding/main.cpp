#include "chat/domain/reticulum_network_validation.h"
#include "chat/infra/lxmf/lxmf_delivery_postage_owner.h"
#include "chat/infra/lxmf/lxmf_ticket_coordinator.h"
#include "chat/infra/reticulum/network_stamp_config_binding.h"
#include "chat/infra/reticulum/network_stamp_jobs.h"
#include "chat/linux_postage_sha256.h"
#include "chat/linux_reticulum_links.h"
#include <algorithm>
#include <climits>
#include <openssl/rand.h>
#include <type_traits>
// Read-only inspection of the wrapper's two real retained buffers is local to
// this TU. Its dependencies retain their original access controls and bodies.
#define private public
#include "chat/linux_delivery_postage.h"
#undef private
#include "chat/linux_reticulum_ingress.h"
#include "platform/esp/arduino_common/chat/infra/lxmf/lxmf_announce_ingestor.h"
#include "platform/ui/reticulum_network_stamp_store.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <deque>
#include <filesystem>
#include <mutex>
#include <string>
#include <unistd.h>
#include <vector>

namespace r = chat::reticulum;
using Identity = platform::linux_runtime::LinuxReticulumIdentity;
static unsigned checks = 0;
static void check(bool value)
{
    ++checks;
    assert(value);
}
namespace platform::ui::settings_store
{
BlobReadResult read_blob_into(const char*, const char*, void*, size_t, size_t*)
{
    // Binding has no proof load/save operation in this fixture.
    std::abort();
}
bool put_blob(const char*, const char*, const void*, size_t) { std::abort(); }
} // namespace platform::ui::settings_store
namespace trailmate::linux_app
{
namespace r = chat::reticulum;
namespace state = chat::lxmf::runtime;
// No sessions are created in this probe. The destructor port only destroys
// empty members; signed-envelope creation and F02 prepare/poll/reset are real.
LinuxReticulumLinks::~LinuxReticulumLinks() = default;
#include "envelope.inc"
struct LinuxReticulumAuto
{
    bool configuredAs(const r::ReticulumNetworkConfig&) const { return true; }
    bool configure(const r::ReticulumNetworkConfig&) { return true; }
};
class LinuxReticulumNetwork
{
  public:
    struct Impl
    {
        struct Tcp
        {
            bool accepted = true;
            unsigned calls = 0;
            bool configure(const r::ReticulumNetworkConfig&)
            {
                ++calls;
                return accepted;
            }
        } tcp;
        std::unique_ptr<LinuxReticulumAuto> automatic = std::make_unique<LinuxReticulumAuto>();
        LinuxReticulumIngress ingress;
        LinuxReticulumLinks links;
        const Identity& identity;
        r::NetworkStampEgress network_stamps;
        uint64_t stamp_transport_generation = 1;
        struct Calls
        {
            void cancelPreparation() {}
        } calls;
        struct PendingCall
        {
        } pending_call;
        struct AnnounceBinding
        {
            void bindNetworkStampEgress(r::NetworkStampEgress&, const r::NetworkStampConfig&) {}
        } announce;
        r::ReticulumNetworkConfig config;
        bool anonymous = false;
        char name[33]{};
        struct Interface
        {
            bool delivery_announced = true, call_announced = true;
        };
        std::array<Interface, 1> interfaces{};
        unsigned synchronized = 0;
        explicit Impl(const Identity& identity) : ingress(identity), links(identity), identity(identity) {}
        void synchronize() { ++synchronized; }
#include "network_owner.inc"
    };
    std::unique_ptr<Impl> impl_;
    explicit LinuxReticulumNetwork(const Identity& id) : impl_(std::make_unique<Impl>(id)) {}
    bool configure(const r::ReticulumNetworkConfig&, bool, const char*);
    void bindStampPolicyGeneration(uint64_t);
};
#include "network_configure.inc"
class LinuxMeshWorker
{
  public:
    struct Impl
    {
        std::mutex mutex;
        r::ReticulumNetworkConfig pending_network;
        bool pending_network_explicit = false, network_pending = false;
        struct Wake
        {
            unsigned calls = 0;
            void notify_one() { ++calls; }
        } wake;
    };
    std::unique_ptr<Impl> impl_ = std::make_unique<Impl>();
    void applyReticulumNetworkConfig(const r::ReticulumNetworkConfig&);
};
#include "worker_queue.inc"
} // namespace trailmate::linux_app

namespace test
{
using Links = trailmate::linux_app::LinuxReticulumLinks;
using Network = trailmate::linux_app::LinuxReticulumNetwork;
// No ticket storage is exercised here. The physical provider port returns an
// explicit Missing result; the actual coordinator drives that result normally.
struct MissingTickets : chat::ILxmfTicketProvider
{
    chat::LxmfTicketResult result;
    bool pending = false;
    uint64_t generation = 0;
    chat::LxmfTicketAdmission remember(const chat::LxmfDeliveryTicket&, chat::LxmfTicketRequestBinding) override
    {
        std::abort();
    }
    chat::LxmfTicketAdmission recall(const chat::LxmfTicketKey& key, chat::LxmfTicketRequestBinding binding) override
    {
        assert(!pending && binding.generation == generation);
        result = {};
        result.key = key;
        result.binding = binding;
        result.status = chat::LxmfTicketResultStatus::Missing;
        pending = true;
        return chat::LxmfTicketAdmission::Queued;
    }
    bool takeResult(chat::LxmfTicketResult& output) override
    {
        if (!pending) return false;
        output = result;
        pending = false;
        return true;
    }
    bool advanceGeneration(uint64_t epoch) override
    {
        if (!epoch || epoch < generation) return false;
        generation = epoch;
        pending = false;
        return true;
    }
};
struct Postage : trailmate::linux_app::LinuxDeliveryPostage
{
    using LinuxDeliveryPostage::LinuxDeliveryPostage;
    struct Retained
    {
        size_t bytes, reserved;
        size_t size() const { return bytes; }
        size_t capacity() const { return reserved; }
        bool empty() const { return bytes == 0; }
    };
    Retained envelope() const
    {
        return {waiting_.size() + owner_.retainedBytes(), waiting_.capacity() + owner_.retainedCapacity()};
    }
    const uint8_t* messageHash() const { return binding_.message_hash.data(); }
    Result poll(const uint8_t destination[16], uint64_t generation, const chat::ReticulumDeliveryStampCost& cost,
                uint32_t now, uint32_t utc)
    {
        tickets_.tick(utc, utc != 0);
        tickets_.tick(utc, utc != 0);
        return LinuxDeliveryPostage::poll(destination, binding_.source.data(), generation, cost, now, utc);
    }
};
using Failure = chat::delivery::SendFailureKind;
struct Command
{
    uint64_t generation = 0;
    chat::MessageId message = 0;
    std::string text;
};
struct Pending
{
    Command command;
};
struct Result
{
    chat::MessageId message;
    chat::MeshProtocol protocol;
    chat::MessageStatus status;
    Failure failure;
};
struct Settings
{
    chat::MeshProtocol protocol = chat::MeshProtocol::Reticulum;
    chat::MeshConfig config;
    r::ReticulumNetworkConfig network;
    bool network_explicit = true;
    std::string name = "test";
};
struct WorkerProbe
{
    trailmate::linux_app::LinuxReticulumIngress reticulum_ingress;
    Links reticulum_links;
    Network reticulum_network;
    const Identity& reticulum_identity;
    MissingTickets ticket_provider;
    chat::lxmf::DeliveryTicketCoordinator tickets{ticket_provider};
    Postage delivery_postage;
    r::NetworkStampEgress radio_stamps;
    r::NetworkStampConfig radio_stamp_config;
    struct AnnounceBinding
    {
        void bindNetworkStampEgress(r::NetworkStampEgress&, const r::NetworkStampConfig&) {}
        void bindNetworkStampIngress(const r::NetworkStampIngress&) {}
    } radio_announce;
    std::deque<Pending> pending_texts;
    std::vector<Result> outcomes;
    std::mutex mutex;
    uint64_t generation = 1;
    std::string action_error;
    r::LxmfPropagationClientConfig propagation_config;
    bool propagation_allowed = false;
    explicit WorkerProbe(const Identity& identity)
        : reticulum_ingress(identity), reticulum_links(identity), reticulum_network(identity), reticulum_identity(identity), delivery_postage(tickets)
    {
        assert(tickets.bind(identity.destinationHash(), 1));
    }
    void result(Result value) { outcomes.push_back(value); }
    r::ReticulumNetworkConfig legacyNetwork(const chat::MeshConfig&) { return r::ReticulumNetworkConfig{}; }
    void cleanup(uint64_t applied_epoch)
    {
#include "worker_cleanup.inc"
    }
    void apply(const Settings& settings, uint64_t applied_epoch)
    {
#include "worker_binding.inc"
    }
};
namespace rtnet
{
static r::ReticulumNetworkConfig config;
static const auto& active() { return config; }
} // namespace rtnet
struct EspProbe
{
    chat::lxmf::runtime::AnnounceIngestor announce_ingestor_;
    struct IdentityPort
    {
        std::array<uint8_t, 16> owner{1};
        uint64_t authorGeneration() const { return 1; }
        const uint8_t* identityHash() const { return owner.data(); }
    } identity_;
    uint64_t network_stamp_transport_generation_ = 1;
    r::NetworkStampEgress network_stamp_egress_;
    void cancelNetworkLinkPreparation(bool keep_queued)
    {
        assert(!keep_queued); // No Link preparation exists in this binding fixture.
    }
    struct Status
    {
        bool valid;
        uint32_t generation;
    };
    void apply(Status network_status)
    {
        namespace reticulum = chat::reticulum;
#include "esp_binding.inc"
    }
};
static r::NetworkStampConfig policy()
{
    r::NetworkStampConfig value;
    value.checking_enabled = false;
    value.enforce_announces = value.enforce_path_requests = value.enforce_link_requests = true;
    value.destination_cost_fp = 1234;
    value.path_request_cost_fp = 2345;
    value.link_request_cost_fp = 10240;
    return value;
}
static void matches(const r::NetworkStampIngress& owner, const r::NetworkStampConfig& config, uint64_t epoch)
{
    check(owner.policyGeneration() == epoch);
    const auto& p = owner.policy();
    check(p.enabled == config.checking_enabled && p.enforce_announces == config.enforce_announces &&
          p.enforce_path_requests == config.enforce_path_requests && p.enforce_link_requests == config.enforce_link_requests);
    check(p.destination_cost_fp == config.destination_cost_fp && p.path_request_cost_fp == config.path_request_cost_fp && p.link_request_cost_fp == config.link_request_cost_fp);
}
static void cancellation(Identity& identity)
{
    WorkerProbe worker(identity);
    auto& owner = worker.delivery_postage;
    const chat::ReticulumDeliveryStampCost cost{1000, 25600, chat::ReticulumDeliveryStampCostState::AdvertisedCostQ8};
    check(owner.prepare(worker.reticulum_links, identity.destinationHash().data(), "prepared", 1000, 10, 4, cost, 5000, 100, 1000) == Postage::Result::Pending);
    check(owner.active() && owner.envelope().capacity() && owner.envelope().size() > 97);
    worker.pending_texts = {{{5, 20, "keep"}}, {{4, 10, "old"}}, {{5, 21, "keep2"}}, {{3, 11, "older"}}};
    const Command current{4, 99, "current command is not a pending admission"};
    worker.cleanup(5);
    check(!owner.active() && owner.envelope().empty() && owner.envelope().capacity() == 0);
    check(std::all_of(owner.messageHash(), owner.messageHash() + 32, [](uint8_t b)
                      { return b == 0; }));
    check(worker.outcomes.size() == 2 && worker.outcomes[0].message == 10 && worker.outcomes[1].message == 11);
    check(worker.outcomes[0].status == chat::MessageStatus::Failed && worker.outcomes[1].status == chat::MessageStatus::Failed);
    check(worker.pending_texts.size() == 2 && worker.pending_texts[0].command.message == 20 && worker.pending_texts[1].command.text == "keep2");
    check(current.message == 99 && current.generation == 4 && worker.outcomes[0].message != current.message && worker.outcomes[1].message != current.message);
    worker.cleanup(5);
    check(worker.outcomes.size() == 2 && worker.pending_texts.size() == 2);
    // The real Worker rebinds the coordinator after generation cleanup and
    // identity activation, before accepting another preparation.
    check(worker.tickets.bind(identity.destinationHash(), 5));
    const chat::ReticulumDeliveryStampCost unstamped{1000, 0, chat::ReticulumDeliveryStampCostState::AdvertisedNone};
    check(owner.prepare(worker.reticulum_links, identity.destinationHash().data(), "ready but waiting", 1000, 12, 4,
                        unstamped, 5000, 100, 1000) == Postage::Result::Pending);
    check(owner.poll(identity.destinationHash().data(), 4, unstamped, 101, 1000) == Postage::Result::Ready);
    check(owner.active() && owner.envelope().capacity());
    worker.pending_texts.push_back({{4, 12, "ready older"}});
    worker.cleanup(5);
    check(!owner.active() && owner.envelope().capacity() == 0 && worker.pending_texts.size() == 2);
    check(worker.outcomes.size() == 3 && worker.outcomes.back().message == 12);
}
static void activation(Identity& identity)
{
    WorkerProbe worker(identity);
    Settings settings;
    settings.network.interface_count = 1;
    std::strcpy(settings.network.interfaces[0].id, "tcp");
    settings.network.interfaces[0].type = r::NetworkInterfaceType::TcpClient;
    std::strcpy(settings.network.interfaces[0].target_host, "test.example");
    settings.network.stamps = policy();
    settings.config.reticulum_interface_policy = chat::ReticulumInterfacePolicy::LoRaOnly;
    settings.config.reticulum_wifi_gateway_enabled = true;
    worker.generation = 7;
    worker.apply(settings, 7);
    check(worker.action_error.empty() && worker.reticulum_network.impl_->config.interface_count == 0);
    check(worker.reticulum_network.impl_->config.stamps == settings.network.stamps);
    matches(worker.reticulum_ingress.networkStampIngress(), settings.network.stamps, 7);
    matches(worker.reticulum_network.impl_->ingress.networkStampIngress(), settings.network.stamps, 7);
    uint8_t payload[64];
    std::memset(payload, 0x42, sizeof(payload));
    uint8_t raw[128];
    size_t size = sizeof(raw);
    check(r::buildHeader1Packet(r::PacketType::LinkRequest, r::DestinationType::Single, r::PacketContext::None, false,
                                identity.destinationHash().data(), payload, sizeof(payload), raw, &size));
    r::ParsedPacket packet;
    check(r::parsePacket(raw, size, &packet));
    check(!worker.reticulum_links.verifyNetworkLinkRequest(packet)); // Checking off does not disable LR enforcement.
    settings.network.stamps.enforce_link_requests = false;
    settings.config.reticulum_interface_policy = chat::ReticulumInterfacePolicy::WifiGatewayOnly;
    worker.generation = 8;
    worker.apply(settings, 8);
    matches(worker.reticulum_ingress.networkStampIngress(), settings.network.stamps, 8);
    matches(worker.reticulum_network.impl_->ingress.networkStampIngress(), settings.network.stamps, 8);
    check(worker.reticulum_links.verifyNetworkLinkRequest(packet));
    EspProbe esp;
    rtnet::config.stamps = settings.network.stamps;
    esp.apply({true, 8});
    matches(esp.announce_ingestor_.networkStampIngress(), settings.network.stamps, 8);
    rtnet::config.stamps = policy();
    esp.apply({false, 9});
    matches(esp.announce_ingestor_.networkStampIngress(), settings.network.stamps, 8);
    esp.apply({true, 9});
    matches(esp.announce_ingestor_.networkStampIngress(), rtnet::config.stamps, 9);
    auto& ip = worker.reticulum_network;
    const auto old = ip.impl_->config;
    auto invalid = old;
    invalid.stamps.link_request_cost_fp = 10241;
    const auto calls = ip.impl_->tcp.calls;
    check(!ip.configure(invalid, false, "test") && ip.impl_->tcp.calls == calls && ip.impl_->config.stamps == old.stamps);
    ip.impl_->tcp.accepted = false;
    auto valid = old;
    valid.stamps.enforce_link_requests = true;
    check(!ip.configure(valid, false, "test") && ip.impl_->config.stamps == old.stamps);
    ip.impl_->tcp.accepted = true;
    auto replay_config = old;
    replay_config.stamps.enforce_path_requests = false;
    check(ip.configure(replay_config, false, "test"));
    auto& state = ip.impl_->ingress.networkStampIngress();
    uint8_t destination[16]{1}, tag[16]{2};
    r::NetworkPathRequestView request{destination, nullptr, tag, nullptr};
    check(state.bind(identity.identityHash().data(), identity.generation()));
    check(state.admitPathRequest(request, 1) == r::NetworkPathAdmission::Accepted);
    check(ip.configure(replay_config, false, "test"));
    check(state.bind(identity.identityHash().data(), identity.generation()));
    check(state.admitPathRequest(request, 2) == r::NetworkPathAdmission::Duplicate);
    const auto changed = [&]()
    {
        check(ip.configure(replay_config, false, "test"));
        check(state.bind(identity.identityHash().data(), identity.generation()));
        check(state.admitPathRequest(request, 3) == r::NetworkPathAdmission::Accepted);
    };
    for (auto field : {&r::NetworkStampConfig::checking_enabled, &r::NetworkStampConfig::enforce_announces,
                       &r::NetworkStampConfig::enforce_path_requests, &r::NetworkStampConfig::enforce_link_requests,
                       &r::NetworkStampConfig::stamp_destinations, &r::NetworkStampConfig::stamp_path_requests,
                       &r::NetworkStampConfig::stamp_link_requests, &r::NetworkStampConfig::always_stamp_link_requests})
    {
        replay_config.stamps.*field = !(replay_config.stamps.*field);
        changed();
    }
    for (auto field : {&r::NetworkStampConfig::destination_cost_fp, &r::NetworkStampConfig::destination_value_fp,
                       &r::NetworkStampConfig::path_request_cost_fp, &r::NetworkStampConfig::path_request_value_fp,
                       &r::NetworkStampConfig::link_request_cost_fp})
    {
        --(replay_config.stamps.*field);
        changed();
    }
    state.bindPolicyGeneration(9);
    check(state.bind(identity.identityHash().data(), identity.generation()));
    check(state.admitPathRequest(request, 4) == r::NetworkPathAdmission::Accepted && state.policyGeneration() == 9);
    trailmate::linux_app::LinuxMeshWorker queue;
    queue.applyReticulumNetworkConfig(invalid);
    check(!queue.impl_->network_pending && queue.impl_->wake.calls == 0);
    queue.applyReticulumNetworkConfig(valid);
    check(queue.impl_->network_pending && queue.impl_->pending_network.stamps == valid.stamps && queue.impl_->wake.calls == 1);
}
} // namespace test
int main()
{
    const auto directory = std::filesystem::temp_directory_path() / ("trailmate-stamp-binding-" + std::to_string(getpid()));
    std::filesystem::create_directories(directory);
    {
        Identity identity(directory / "identity.db");
        check(identity.begin());
        test::cancellation(identity);
        test::activation(identity);
    }
    std::filesystem::remove_all(directory);
    std::printf("{\"checks\":%u,\"owner_bytes\":%zu,\"unintegrated_jobs_bytes\":%zu}\n",
                checks, sizeof(r::NetworkStampIngress), sizeof(r::NetworkStampJobs));
}
