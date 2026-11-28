#include "app/reticulum_network_records.h"
#include "chat/domain/reticulum_network_policy.h"
#include "chat/linux_reticulum_network_store.h"
#include <cassert>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>

namespace r = chat::reticulum;
namespace tms = app::tms;
using Store = platform::linux_runtime::LinuxReticulumNetworkStore;
static unsigned checks = 0;
static void check(bool value)
{
    ++checks;
    assert(value);
}

static r::ReticulumNetworkConfig configured()
{
    r::ReticulumNetworkConfig config;
    config.interface_count = 1;
    auto& interface = config.interfaces[0];
    std::strcpy(interface.id, "private");
    interface.type = r::NetworkInterfaceType::TcpClient;
    std::strcpy(interface.target_host, "test.example");
    std::strcpy(interface.access.network_name, "network %:=\n");
    std::strcpy(interface.access.passphrase, "secret %:=\n");
    interface.access.ifac_size_bits = 128;
    auto& stamp = config.stamps;
    stamp.checking_enabled = false;
    stamp.enforce_announces = stamp.enforce_path_requests = stamp.enforce_link_requests = true;
    stamp.stamp_destinations = stamp.stamp_path_requests = stamp.always_stamp_link_requests = true;
    stamp.stamp_link_requests = false;
    stamp.destination_cost_fp = 1537;
    stamp.destination_value_fp = 1793;
    stamp.path_request_cost_fp = 2049;
    stamp.path_request_value_fp = 2305;
    stamp.link_request_cost_fp = 2817;
    return config;
}
static std::string encode(const r::ReticulumNetworkConfig& config)
{
    std::string text;
    assert(Store::encode(config, app::AppConfig{}, text));
    return text;
}
static std::string without_prefix(const std::string& input, const std::string& prefix)
{
    std::string result;
    size_t start = 0;
    while (start < input.size())
    {
        const size_t end = input.find('\n', start);
        assert(end != std::string::npos);
        if (input.compare(start, prefix.size(), prefix)) result += input.substr(start, end - start + 1);
        start = end + 1;
    }
    return result;
}
static bool contains_extensions(uint16_t stamp_seen)
{
    struct
    {
        uint32_t seen = 0, cellular_seen = 0;
        uint64_t network_seen = 0;
        uint16_t stamp_seen;
        struct
        {
            uint32_t seen = 0;
        } companion;
    } s_state{0, 0, 0, stamp_seen, {0}};
#include "extension_condition.inc"
}
static void suite()
{
    auto original = configured();
    const auto text = encode(original);
    r::ReticulumNetworkConfig output;
    check(Store::decode(text.data(), text.size(), output));
    check(output.stamps == original.stamps && output.interfaces[0].access == original.interfaces[0].access);
    check(encode(output) == text);
    const auto old = without_prefix(text, "rt.net.stamps.");
    check(Store::decode(old.data(), old.size(), output));
    check(output.stamps == r::NetworkStampConfig{} && output.interfaces[0].access == original.interfaces[0].access);
    check(output.stamps.checking_enabled && output.stamps.stamp_link_requests && !output.stamps.always_stamp_link_requests);
    check(output.stamps.destination_cost_fp == 6016 && output.stamps.destination_value_fp == 6400 &&
          output.stamps.path_request_cost_fp == 4045 && output.stamps.path_request_value_fp == 4045 && output.stamps.link_request_cost_fp == 3200);
    auto preserved = encode(output);
    auto reject = [&](const std::string& bad)
    {
        check(!Store::decode(bad.data(), bad.size(), output));
        check(encode(output) == preserved);
    };
    unsigned fields = 0;
    size_t start = 0;
    while ((start = text.find("rt.net.stamps.", start)) != std::string::npos)
    {
        const auto end = text.find('\n', start) + 1;
        auto missing = text;
        missing.erase(start, end - start);
        reject(missing);
        auto duplicate = text;
        duplicate.insert(end, text.substr(start, end - start));
        reject(duplicate);
        ++fields;
        start = end;
    }
    check(fields == 14);
    auto replace = [&](const std::string& key, const std::string& value)
    {
        auto changed = text;
        const auto at = changed.find(key + '=');
        assert(at != std::string::npos);
        const auto end = changed.find('\n', at);
        changed.replace(at, end - at, key + '=' + value);
        return changed;
    };
    reject(replace("rt.net.stamps.version", "u16:2"));
    reject(replace("rt.net.stamps.version", "u16:0"));
    reject(replace("rt.net.stamps.checking_enabled", "bool:2"));
    reject(replace("rt.net.stamps.checking_enabled", "u8:1"));
    for (const auto* key : {"destination_cost_fp", "destination_value_fp", "path_request_cost_fp", "path_request_value_fp", "link_request_cost_fp"})
    {
        const std::string field = std::string("rt.net.stamps.") + key;
        reject(replace(field, "u16:65535"));
        reject(replace(field, "u16:-1"));
        reject(replace(field, "u16:1.5"));
        reject(replace(field, "u16:nan"));
    }
    auto unknown = text;
    unknown.insert(unknown.find("END\n"), "rt.net.stamps.unknown=bool:1\n");
    reject(unknown);
    auto partial = old;
    partial.insert(partial.find("END\n"), "rt.net.stamps.version=u16:1\n");
    reject(partial);
    auto maximum = original;
    maximum.stamps.destination_cost_fp = maximum.stamps.destination_value_fp = 25600;
    maximum.stamps.path_request_cost_fp = maximum.stamps.path_request_value_fp = 25600;
    maximum.stamps.link_request_cost_fp = 10240;
    auto valid = encode(maximum);
    check(Store::decode(valid.data(), valid.size(), output) && output.stamps == maximum.stamps);
    maximum.stamps.link_request_cost_fp = 10241;
    std::string unchanged = "unchanged";
    check(!Store::encode(maximum, app::AppConfig{}, unchanged) && unchanged == "unchanged");
    auto zero = original;
    zero.stamps.destination_cost_fp = zero.stamps.destination_value_fp = 0;
    zero.stamps.path_request_cost_fp = zero.stamps.path_request_value_fp = zero.stamps.link_request_cost_fp = 0;
    valid = encode(zero);
    check(Store::decode(valid.data(), valid.size(), output) && output.stamps == zero.stamps);
    r::network_config_policy::reset_config(&original);
    check(original.stamps == r::NetworkStampConfig{});
    uint64_t network_seen = 0;
    uint32_t access_seen = 0;
    uint16_t stamp_seen = 1;
    check(!tms::ReticulumNetworkRecords(original, network_seen, access_seen, stamp_seen).valid_network_records(2));
    check(contains_extensions(1) && !contains_extensions(0));
    check(sizeof(r::NetworkStampConfig) == 18);
}
int main(int argc, char** argv)
{
    if (argc == 3 && std::string(argv[1]) == "--write")
    {
        std::ofstream output(argv[2], std::ios::binary);
        output << encode(configured());
        return output.good() ? 0 : 2;
    }
    if (argc == 3 && std::string(argv[1]) == "--read")
    {
        std::ifstream input(argv[2], std::ios::binary);
        const std::string text{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
        r::ReticulumNetworkConfig output;
        check(Store::decode(text.data(), text.size(), output) && output.stamps == configured().stamps);
        check(output.interfaces[0].access == configured().interfaces[0].access);
    }
    else suite();
    std::printf("{\"checks\":%u,\"stamp_config_bytes\":%zu,\"network_config_bytes\":%zu}\n", checks, sizeof(r::NetworkStampConfig), sizeof(r::ReticulumNetworkConfig));
}
