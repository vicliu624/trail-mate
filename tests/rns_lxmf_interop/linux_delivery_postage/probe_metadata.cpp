#include "chat/infra/lxmf/lxmf_peer_directory.h"
#include "chat/infra/lxmf/lxmf_wire.h"
#include "platform/linux/peer_directory.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

namespace c = chat;
using Cost = c::ReticulumDeliveryStampCost;
using State = c::ReticulumDeliveryStampCostState;
struct FileBlob : c::IMeshPeerDirectoryBlobStore
{
    std::filesystem::path path;
    explicit FileBlob(const char* value) : path(value) {}
    c::MeshPeerDirectoryBlobLoadResult loadBlob(std::vector<uint8_t>& out) override
    {
        std::ifstream input(path, std::ios::binary);
        if (!input) return c::MeshPeerDirectoryBlobLoadResult::Missing;
        out.assign(std::istreambuf_iterator<char>(input), {});
        return c::MeshPeerDirectoryBlobLoadResult::Loaded;
    }
    bool saveBlob(const uint8_t* bytes, size_t size) override
    {
        std::ofstream output(path, std::ios::binary | std::ios::trunc);
        output.write(reinterpret_cast<const char*>(bytes), size);
        return output.good();
    }
    void clearBlob() override { std::filesystem::remove(path); }
};
static c::MeshPeerRecord peer()
{
    uint8_t destination[16]{1}, identity[16]{2};
    c::MeshPeerRecord record{};
    record.valid = true;
    record.identity = c::makeMeshPeerReticulumIdentity(c::makeReticulumPeerIdentity(destination, identity));
    record.reticulum.identity = record.identity.reticulum;
    record.reticulum.has_public_keys = true;
    record.reticulum.enc_pub[0] = 3;
    record.reticulum.sig_pub[0] = 4;
    record.reticulum.has_ratchet = true;
    record.reticulum.ratchet_pub[0] = 5;
    record.reticulum.ratchet_seen_s = 1200;
    record.reticulum.delivery = true;
    record.reticulum.delivery_stamp_cost = {1500, 833, State::AdvertisedCostQ8};
    std::strcpy(record.display_name, "Fractional peer");
    std::strcpy(record.user_alias, "local alias");
    record.flags.favorite = true;
    return record;
}
static void common(const c::MeshPeerRecord& record)
{
    assert(record.flags.favorite && record.reticulum.has_ratchet && record.reticulum.ratchet_pub[0] == 5);
    assert(record.reticulum.ratchet_seen_s == 1200 && record.reticulum.has_public_keys);
    assert(record.reticulum.enc_pub[0] == 3 && record.reticulum.sig_pub[0] == 4);
    assert(std::string(record.display_name) == "Fractional peer");
}
int main(int argc, char** argv)
{
    if (argc == 2 && std::string(argv[1]) == "cost")
    {
        std::string line;
        while (std::getline(std::cin, line))
        {
            std::vector<uint8_t> bytes;
            for (size_t i = 0; i < line.size(); i += 2) bytes.push_back(uint8_t(std::stoul(line.substr(i, 2), nullptr, 16)));
            Cost cost{};
            char name[32];
            const bool ok = c::lxmf::unpackPeerAnnounceDeliveryData(bytes.data(), bytes.size(), name, sizeof(name), cost, 1500);
            std::cout << ok << ' ' << unsigned(cost.state) << ' ' << cost.q8 << ' ' << cost.seen_s << '\n';
        }
        return 0;
    }
    assert(argc == 3);
    const auto original = peer();
    if (std::string(argv[1]) == "write")
    {
        FileBlob blob(argv[2]);
        platform::linux_runtime::LinuxPeerDirectory directory(blob);
        assert(directory.begin().succeeded());
        assert(directory.record(original).succeeded());
        assert(directory.setUserFlags(original.identity, original.flags).succeeded());
        assert(directory.setUserAlias(original.identity, original.user_alias).succeeded());
        c::MeshPeerRecord non_rns{};
        non_rns.valid = true;
        non_rns.identity.protocol = c::MeshProtocol::Meshtastic;
        non_rns.identity.kind = c::MeshPeerIdentityKind::NodeId;
        non_rns.identity.node_id = 42;
        std::strcpy(non_rns.user_alias, "mesh alias");
        non_rns.meshtastic.has_public_key = true;
        non_rns.meshtastic.public_key[0] = 7;
        assert(directory.record(non_rns).succeeded());
        assert(directory.setUserAlias(non_rns.identity, non_rns.user_alias).succeeded());
        assert(directory.flush().succeeded());
        directory.shutdown();
        std::puts("WRITE 2");
        return 0;
    }
    assert(std::string(argv[1]) == "read");
    FileBlob blob(argv[2]);
    platform::linux_runtime::LinuxPeerDirectory directory(blob);
    assert(directory.begin().succeeded());
    c::MeshPeerRecord restored;
    assert(directory.find(original.identity, restored).succeeded());
    common(restored);
    assert(restored.reticulum.delivery_stamp_cost == original.reticulum.delivery_stamp_cost);
    assert(std::string(restored.user_alias) == "local alias");
    c::lxmf::runtime::DestinationRegistry registry;
    c::lxmf::runtime::PeerDirectoryService service(&directory);
    auto* loaded = service.applyRecord(registry, restored, 1600);
    assert(loaded && loaded->delivery_stamp_cost == original.reticulum.delivery_stamp_cost);
    loaded->delivery_stamp_cost = {1600, 0, State::AdvertisedNone};
    assert(service.recordPeer(*loaded, c::MeshPeerSource::RuntimeRx, false, false, 1600).succeeded());
    assert(directory.find(original.identity, restored).succeeded());
    assert(restored.reticulum.delivery_stamp_cost.state == State::AdvertisedNone);
    auto unknown = original;
    unknown.reticulum.delivery_stamp_cost = {};
    assert(directory.record(unknown).succeeded());
    assert(directory.find(original.identity, restored).succeeded());
    assert(restored.reticulum.delivery_stamp_cost.state == State::AdvertisedNone);
    assert(directory.findByNodeId(c::MeshProtocol::Meshtastic, 42, restored).succeeded());
    assert(restored.meshtastic.public_key[0] == 7 && std::string(restored.user_alias) == "mesh alias");
    // Produce one-entry V3 with the actual codec, then strip only the documented
    // appended V3 and V2 bytes to exercise both old wire layouts independently.
    for (uint8_t version : {uint8_t(1), uint8_t(2)})
    {
        std::vector<uint8_t> bytes;
        c::MeshPeerDirectoryCore::encodeBlob(bytes, {original});
        bytes.resize(bytes.size() - 8 - (version == 1 ? 13 : 0));
        bytes[4] = version;
        const auto crc = c::MeshPeerDirectoryCore::computeBlobCrc(bytes.data() + 16, bytes.size() - 16);
        std::memcpy(bytes.data() + 12, &crc, 4);
        std::vector<c::MeshPeerRecord> records;
        assert(c::MeshPeerDirectoryCore::decodeBlob(records, bytes.data(), bytes.size()) && records.size() == 1);
        common(records.front());
        assert(records.front().reticulum.delivery_stamp_cost.state == State::Unknown);
        assert(std::string(records.front().user_alias) == (version == 2 ? "local alias" : ""));
    }
    assert(original.reticulum.delivery_stamp_cost.fresh(1500));
    assert(!original.reticulum.delivery_stamp_cost.fresh(1499));
    assert(!original.reticulum.delivery_stamp_cost.fresh(1500 + 45 * 86400 + 1));
    assert(!original.reticulum.delivery_stamp_cost.fresh(0));
    directory.shutdown();
    std::puts("READ provider mappings merge V1 V2 V3 alias ratchet other-protocol expiry");
}
