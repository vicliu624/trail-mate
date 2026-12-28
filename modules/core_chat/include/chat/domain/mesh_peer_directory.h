#pragma once

#include "chat/domain/chat_types.h"
#include "chat/domain/contact_types.h"
#include "chat/domain/reticulum_delivery_postage.h"
#include "chat/domain/reticulum_identity.h"

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace chat
{

constexpr std::size_t kMeshPeerDisplayNameMaxLen = 32;
constexpr std::size_t kMeshPeerShortNameMaxLen = 10;
constexpr std::size_t kMeshPeerPublicKeyMaxLen = 64;
constexpr std::size_t kMeshPeerMeshtasticPublicKeyLen = 32;
constexpr std::size_t kMeshPeerMeshCorePublicKeyLen = 32;
constexpr std::size_t kMeshPeerReticulumPublicKeyLen = 32;
constexpr std::size_t kMeshPeerReticulumRatchetLen = 32;
constexpr std::size_t kMeshPeerMacAddrLen = 6;
constexpr std::size_t kMeshPeerUserAliasMaxLen = 12;

enum class MeshPeerSource : uint8_t
{
    Unknown = 0,
    RuntimeRx = 1,
    DiscoveryResponse = 2,
    Manual = 3,
    Import = 4,
};

enum class MeshPeerIdentityKind : uint8_t
{
    None = 0,
    NodeId = 1,
    PublicKey = 2,
    ReticulumDestination = 3,
};

struct MeshPeerIdentity
{
    MeshProtocol protocol = MeshProtocol::Meshtastic;
    MeshPeerIdentityKind kind = MeshPeerIdentityKind::None;
    NodeId node_id = 0;
    ReticulumPeerIdentity reticulum{};
    uint8_t public_key[kMeshPeerPublicKeyMaxLen] = {};
    uint8_t public_key_len = 0;
};

struct MeshPeerUserFlags
{
    bool favorite = false;
    bool ignored = false;
    bool trusted = false;
};

struct MeshPeerNodeFacts
{
    char short_name[kMeshPeerShortNameMaxLen] = {};
    char long_name[kMeshPeerDisplayNameMaxLen] = {};
    uint8_t role = 0xFF;
    uint8_t hw_model = 0;
    uint8_t channel = 0xFF;
    uint8_t hops_away = 0xFF;
    bool has_macaddr = false;
    uint8_t macaddr[kMeshPeerMacAddrLen] = {};
    bool via_mqtt = false;
};

struct MeshtasticPeerFacts
{
    MeshPeerNodeFacts node{};
    bool has_next_hop = false;
    uint8_t next_hop = 0;
    bool has_public_key = false;
    uint8_t public_key[kMeshPeerMeshtasticPublicKeyLen] = {};
    bool key_manually_verified = false;
};

struct MeshCorePeerFacts
{
    MeshPeerNodeFacts node{};
    bool has_public_key = false;
    uint8_t public_key[kMeshPeerMeshCorePublicKeyLen] = {};
    bool public_key_verified = false;
    bool has_peer_hash = false;
    uint8_t peer_hash = 0;
    bool has_next_hop = false;
    uint8_t next_hop = 0;
    NodeId node_id_hint = 0;
};

struct ReticulumPeerFacts
{
    ReticulumPeerIdentity identity{};
    bool has_public_keys = false;
    uint8_t enc_pub[kMeshPeerReticulumPublicKeyLen] = {};
    uint8_t sig_pub[kMeshPeerReticulumPublicKeyLen] = {};
    bool has_ratchet = false;
    uint8_t ratchet_pub[kMeshPeerReticulumRatchetLen] = {};
    uint32_t ratchet_seen_s = 0;
    ReticulumDeliveryStampCost delivery_stamp_cost{};
    bool delivery = false;
    bool propagation = false;
};

struct MeshPeerObservations
{
    bool has_snr = false;
    float snr = 0.0f;
    bool has_rssi = false;
    float rssi = 0.0f;
    bool has_device_metrics = false;
    contacts::NodeDeviceMetrics device_metrics{};
    bool has_position = false;
    contacts::NodePosition position{};
};

struct MeshPeerRecord
{
    bool valid = false;
    MeshPeerIdentity identity{};
    MeshPeerSource source = MeshPeerSource::Unknown;
    uint32_t first_seen_s = 0;
    uint32_t last_seen_s = 0;
    char display_name[kMeshPeerDisplayNameMaxLen] = {};
    char user_alias[kMeshPeerUserAliasMaxLen + 1] = {};
    MeshPeerUserFlags flags{};
    MeshPeerObservations observations{};
    MeshtasticPeerFacts meshtastic{};
    MeshCorePeerFacts meshcore{};
    ReticulumPeerFacts reticulum{};
};

MeshPeerRecord mergeMeshPeerRecordFacts(const MeshPeerRecord& existing,
                                        const MeshPeerRecord& incoming);

inline bool meshPeerIsReticulumProtocol(MeshProtocol protocol)
{
    return protocol == MeshProtocol::Reticulum || protocol == MeshProtocol::RNode;
}

inline bool meshPeerSameProtocol(MeshProtocol lhs, MeshProtocol rhs)
{
    return lhs == rhs ||
           (meshPeerIsReticulumProtocol(lhs) && meshPeerIsReticulumProtocol(rhs));
}

inline bool meshPeerHasNonZeroBytes(const uint8_t* bytes, std::size_t len)
{
    return bytes && len > 0 && !isAllZeroKeyBytes(bytes, len);
}

inline bool meshPeerIdentityIsValid(const MeshPeerIdentity& identity)
{
    switch (identity.kind)
    {
    case MeshPeerIdentityKind::NodeId:
        return identity.node_id != 0;
    case MeshPeerIdentityKind::PublicKey:
        return identity.public_key_len > 0 &&
               identity.public_key_len <= kMeshPeerPublicKeyMaxLen &&
               meshPeerHasNonZeroBytes(identity.public_key, identity.public_key_len);
    case MeshPeerIdentityKind::ReticulumDestination:
        return identity.reticulum.valid &&
               meshPeerHasNonZeroBytes(identity.reticulum.destination_hash,
                                       kReticulumPeerHashSize);
    case MeshPeerIdentityKind::None:
    default:
        return false;
    }
}

inline bool sameMeshPeerIdentity(const MeshPeerIdentity& lhs,
                                 const MeshPeerIdentity& rhs)
{
    if (!meshPeerSameProtocol(lhs.protocol, rhs.protocol) ||
        lhs.kind != rhs.kind)
    {
        return false;
    }
    if (!meshPeerIdentityIsValid(lhs) || !meshPeerIdentityIsValid(rhs))
    {
        return false;
    }

    switch (lhs.kind)
    {
    case MeshPeerIdentityKind::NodeId:
        return lhs.node_id == rhs.node_id;
    case MeshPeerIdentityKind::PublicKey:
        return lhs.public_key_len == rhs.public_key_len &&
               std::memcmp(lhs.public_key,
                           rhs.public_key,
                           lhs.public_key_len) == 0;
    case MeshPeerIdentityKind::ReticulumDestination:
        return sameReticulumDestinationHash(lhs.reticulum, rhs.reticulum);
    case MeshPeerIdentityKind::None:
    default:
        return false;
    }
}

inline MeshPeerIdentity makeMeshPeerNodeIdentity(MeshProtocol protocol,
                                                 NodeId node_id)
{
    MeshPeerIdentity identity{};
    identity.protocol = protocol;
    identity.kind = MeshPeerIdentityKind::NodeId;
    identity.node_id = node_id;
    return identity;
}

inline MeshPeerIdentity makeMeshPeerReticulumIdentity(
    const ReticulumPeerIdentity& reticulum_identity)
{
    MeshPeerIdentity identity{};
    identity.protocol = MeshProtocol::Reticulum;
    identity.kind = MeshPeerIdentityKind::ReticulumDestination;
    identity.reticulum = reticulum_identity;
    return identity;
}

inline bool makeMeshPeerPublicKeyIdentity(MeshProtocol protocol,
                                          const uint8_t* public_key,
                                          std::size_t public_key_len,
                                          MeshPeerIdentity& out_identity)
{
    if (!public_key || public_key_len == 0 ||
        public_key_len > kMeshPeerPublicKeyMaxLen)
    {
        out_identity = MeshPeerIdentity{};
        return false;
    }
    out_identity = MeshPeerIdentity{};
    out_identity.protocol = protocol;
    out_identity.kind = MeshPeerIdentityKind::PublicKey;
    out_identity.public_key_len = static_cast<uint8_t>(public_key_len);
    std::memcpy(out_identity.public_key, public_key, public_key_len);
    return meshPeerIdentityIsValid(out_identity);
}

inline bool meshPeerRecordIsValid(const MeshPeerRecord& record)
{
    return record.valid && meshPeerIdentityIsValid(record.identity);
}

inline bool meshPeerIsStableContactIdentity(const MeshPeerIdentity& identity)
{
    if (!meshPeerIdentityIsValid(identity))
    {
        return false;
    }
    if (identity.protocol == MeshProtocol::Meshtastic)
    {
        return identity.kind == MeshPeerIdentityKind::NodeId && identity.node_id != UINT32_MAX;
    }
    if (identity.protocol == MeshProtocol::MeshCore)
    {
        return identity.kind == MeshPeerIdentityKind::PublicKey &&
               identity.public_key_len == kMeshPeerMeshCorePublicKeyLen;
    }
    return meshPeerIsReticulumProtocol(identity.protocol) &&
           identity.kind == MeshPeerIdentityKind::ReticulumDestination;
}

// Cryptographic peer material is independent of names, routing hints and
// the local user's decision to verify it. Never synthesize absent key bytes.
inline const uint8_t* meshPeerVerificationKey(const MeshPeerRecord& record)
{
    if (!record.valid || !meshPeerIsStableContactIdentity(record.identity)) return nullptr;
    if (record.identity.protocol == MeshProtocol::Meshtastic)
    {
        const auto& facts = record.meshtastic;
        return facts.has_public_key && meshPeerHasNonZeroBytes(facts.public_key, sizeof(facts.public_key))
                   ? facts.public_key
                   : nullptr;
    }
    if (record.identity.protocol != MeshProtocol::MeshCore) return nullptr;
    if (record.meshcore.has_public_key &&
        std::memcmp(record.meshcore.public_key, record.identity.public_key, kMeshPeerMeshCorePublicKeyLen) != 0) return nullptr;
    return record.identity.public_key;
}

inline bool meshPeerIsObservation(const MeshPeerRecord& record)
{
    if (!meshPeerRecordIsValid(record)) return false;
    const auto& id = record.identity;
    if (id.kind == MeshPeerIdentityKind::NodeId)
        return id.node_id != UINT32_MAX &&
               (id.protocol == MeshProtocol::Meshtastic || id.protocol == MeshProtocol::MeshCore ||
                meshPeerIsReticulumProtocol(id.protocol));
    if (id.protocol == MeshProtocol::MeshCore) return meshPeerVerificationKey(record) != nullptr;
    return meshPeerIsReticulumProtocol(id.protocol) && id.kind == MeshPeerIdentityKind::ReticulumDestination &&
           (!record.reticulum.identity.valid ||
            sameReticulumDestinationHash(id.reticulum, record.reticulum.identity));
}

inline bool meshPeerCanPromote(const MeshPeerRecord& provisional, const MeshPeerIdentity& stable)
{
    if (provisional.identity.kind != MeshPeerIdentityKind::NodeId ||
        !meshPeerSameProtocol(provisional.identity.protocol, stable.protocol) ||
        !meshPeerIsStableContactIdentity(stable)) return false;
    if (stable.protocol == MeshProtocol::MeshCore)
        return !provisional.meshcore.has_public_key ||
               std::memcmp(provisional.meshcore.public_key, stable.public_key, kMeshPeerMeshCorePublicKeyLen) == 0;
    return meshPeerIsReticulumProtocol(stable.protocol) &&
           (!provisional.reticulum.identity.valid ||
            sameReticulumDestinationHash(provisional.reticulum.identity, stable.reticulum));
}

inline NodeId meshPeerProjectedNodeId(const MeshPeerRecord& record)
{
    if (record.identity.kind == MeshPeerIdentityKind::NodeId)
    {
        return record.identity.node_id;
    }
    if (record.identity.protocol == MeshProtocol::MeshCore)
    {
        return record.meshcore.node_id_hint;
    }
    if (meshPeerIsReticulumProtocol(record.identity.protocol) &&
        record.identity.reticulum.valid)
    {
        const uint8_t* hash = record.identity.reticulum.destination_hash;
        return (static_cast<NodeId>(hash[12]) << 24) |
               (static_cast<NodeId>(hash[13]) << 16) |
               (static_cast<NodeId>(hash[14]) << 8) |
               static_cast<NodeId>(hash[15]);
    }
    return 0;
}

inline bool meshPeerIsContact(const MeshPeerRecord& record)
{
    return record.flags.favorite || record.user_alias[0] != '\0';
}

inline void copyMeshPeerText(char* out, std::size_t out_len, const char* text)
{
    if (!out || out_len == 0)
    {
        return;
    }

    const char* source = text ? text : "";
    std::size_t index = 0;
    for (; index + 1 < out_len && source[index] != '\0'; ++index)
    {
        out[index] = source[index];
    }
    out[index] = '\0';
}

} // namespace chat
