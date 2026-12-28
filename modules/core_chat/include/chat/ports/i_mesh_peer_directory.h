#pragma once

#include "chat/domain/mesh_peer_directory.h"

#include <cstddef>
#include <cstdint>

namespace chat
{

enum class MeshPeerDirectoryStatusCode : uint8_t
{
    Ok = 0,
    NotFound = 1,
    InvalidArgument = 2,
    StorageUnavailable = 3,
    IoError = 4,
    CapacityExceeded = 5,
    Unsupported = 6,
    Busy = 7,
    DeviceUnavailable = 8,
};

struct MeshPeerDirectoryStatus
{
    MeshPeerDirectoryStatusCode code = MeshPeerDirectoryStatusCode::Ok;

    bool succeeded() const
    {
        return code == MeshPeerDirectoryStatusCode::Ok;
    }

    static MeshPeerDirectoryStatus success()
    {
        return MeshPeerDirectoryStatus{};
    }

    static MeshPeerDirectoryStatus fail(MeshPeerDirectoryStatusCode failure)
    {
        MeshPeerDirectoryStatus status{};
        status.code = failure == MeshPeerDirectoryStatusCode::Ok
                          ? MeshPeerDirectoryStatusCode::InvalidArgument
                          : failure;
        return status;
    }
};

struct MeshPeerDirectoryCapacity
{
    constexpr MeshPeerDirectoryCapacity(std::size_t persisted = 0,
                                        std::size_t hot_cache = 0)
        : persisted_records(persisted), hot_cache_records(hot_cache)
    {
    }

    std::size_t persisted_records;
    std::size_t hot_cache_records;
};

enum class MeshPeerDirectoryView : uint8_t
{
    All = 0,
    Contacts = 1,
    Nearby = 2,
    Ignored = 3,
};

inline bool meshPeerMatchesView(const MeshPeerRecord& record, MeshPeerDirectoryView view)
{
    if (view == MeshPeerDirectoryView::All) return true;
    if (record.flags.ignored) return view == MeshPeerDirectoryView::Ignored;
    const bool saved = meshPeerIsContact(record) ||
                       (meshPeerIsReticulumProtocol(record.identity.protocol) &&
                        (record.source == MeshPeerSource::Manual || record.source == MeshPeerSource::Import));
    return view == (saved ? MeshPeerDirectoryView::Contacts : MeshPeerDirectoryView::Nearby);
}

class IMeshPeerDirectoryVisitor
{
  public:
    virtual ~IMeshPeerDirectoryVisitor() = default;
    virtual bool visit(const MeshPeerRecord& record) = 0;
};

class IMeshPeerDirectory
{
  public:
    virtual ~IMeshPeerDirectory() = default;

    virtual MeshPeerDirectoryStatus begin() = 0;
    virtual MeshPeerDirectoryStatus record(const MeshPeerRecord& record) = 0;
    virtual MeshPeerDirectoryStatus find(const MeshPeerIdentity& identity,
                                         MeshPeerRecord& out_record) = 0;
    virtual MeshPeerDirectoryStatus findByNodeId(MeshProtocol protocol,
                                                 NodeId node_id,
                                                 MeshPeerRecord& out_record) = 0;
    virtual MeshPeerDirectoryStatus loadRecent(MeshProtocol protocol,
                                               MeshPeerRecord* out_records,
                                               std::size_t max_records,
                                               std::size_t* out_count) = 0;
    virtual MeshPeerDirectoryStatus search(MeshProtocol protocol,
                                           const char* query,
                                           MeshPeerRecord* out_records,
                                           std::size_t max_records,
                                           std::size_t* out_count) = 0;
    virtual MeshPeerDirectoryStatus visit(
        MeshProtocol protocol,
        MeshPeerDirectoryView view,
        IMeshPeerDirectoryVisitor& visitor) = 0;
    virtual MeshPeerDirectoryStatus setUserAlias(
        const MeshPeerIdentity& identity,
        const char* alias) = 0;
    virtual MeshPeerDirectoryStatus setUserFlags(
        const MeshPeerIdentity& identity,
        const MeshPeerUserFlags& flags) = 0;
    virtual MeshPeerDirectoryStatus setKeyManuallyVerified(
        const MeshPeerIdentity& identity,
        bool verified) = 0;
    // A verification prompt may outlive the key it displayed. Implementations
    // must compare and update under the same ownership boundary.
    virtual MeshPeerDirectoryStatus verifyKeyIfCurrent(const MeshPeerIdentity&, bool, const uint8_t*)
    {
        return MeshPeerDirectoryStatus::fail(MeshPeerDirectoryStatusCode::Unsupported);
    }
    // Radio hot caches must obey the same local pin as the contact directory.
    // Borrow each directory row so no large peer record lives on the task stack.
    bool acceptsMeshtasticKey(NodeId node, const uint8_t* candidate)
    {
        if (!node || node == UINT32_MAX || !meshPeerHasNonZeroBytes(candidate, kMeshPeerMeshtasticPublicKeyLen)) return false;
        struct PinCheck final : IMeshPeerDirectoryVisitor
        {
            NodeId node;
            const uint8_t* candidate;
            bool allowed = true;
            PinCheck(NodeId id, const uint8_t* bytes) : node(id), candidate(bytes) {}
            bool visit(const MeshPeerRecord& record) override
            {
                if (record.identity.kind != MeshPeerIdentityKind::NodeId || record.identity.node_id != node ||
                    !record.meshtastic.key_manually_verified) return true;
                const auto* pinned = meshPeerVerificationKey(record);
                allowed = pinned && std::memcmp(pinned, candidate, kMeshPeerMeshtasticPublicKeyLen) == 0;
                return false;
            }
        } check(node, candidate);
        return visit(MeshProtocol::Meshtastic, MeshPeerDirectoryView::All, check).succeeded() && check.allowed;
    }
    virtual MeshPeerDirectoryStatus remove(const MeshPeerIdentity& identity) = 0;
    virtual MeshPeerDirectoryStatus clearProtocol(MeshProtocol protocol) = 0;
    virtual MeshPeerDirectoryCapacity capacityFor(MeshProtocol protocol) const = 0;
    virtual MeshPeerDirectoryStatus flush() = 0;
};

} // namespace chat
