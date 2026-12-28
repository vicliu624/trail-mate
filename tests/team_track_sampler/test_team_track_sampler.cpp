#include "gps/domain/location_fix.h"
#include "platform/esp/arduino_common/hostlink/hostlink_team_scope.h"
#include "team/protocol/team_position.h"
#include "team/usecase/team_track_sampler.h"

#include <cassert>
#include <cmath>
#include <cstddef>

namespace
{
using namespace team;
constexpr uint32_t step = position::kTrackIntervalMs;
static_assert(step == 120000);
static_assert(offsetof(gps::GpsState, valid) == 41 && offsetof(gps::GpsState, age) == 48);
static_assert(sizeof(gps::GpsState) == (alignof(double) == 8 ? 56 : 52));
static_assert(sizeof(hostlink::PendingCommand) == 528);

// Observe the plaintext at the last handoff and decline transmission. No
// test key material, cryptography or radio output is needed for this test.
struct Fixture final : ITeamRuntime, ITeamTrackSource, ITeamCrypto, ITeamEventSink, chat::IMeshAdapter
{
    TeamService service{*this, *this, *this, *this};
    TeamController controller{service};
    TeamTrackSampler sampler{*this, *this};
    TeamKeys scope{};
    uint32_t now = 0;
    uint32_t elapsed = 0;
    int reads = 0;
    bool valid = true;
    bool rotate_on_read = false;
    std::vector<proto::TeamTrackMessage> attempts;
    chat::MeshCapabilities capabilities{};
    std::vector<chat::NodeId> targets;

    void advance(uint32_t ms = step)
    {
        now += ms;
        elapsed += ms;
        sampler.update(&controller, true);
    }
    uint32_t nowMillis() override { return now; }
    uint32_t nowUnixSeconds() override { return 1700000000 + elapsed / 1000; }
    void fillRandomBytes(uint8_t*, size_t) override {}
    bool readTrackPoint(proto::TeamTrackPoint* point) override
    {
        point->lat_e7 = ++reads;
        if (rotate_on_read)
        {
            ++scope.key_id;
            service.setKeys(scope);
        }
        return valid;
    }
    bool aeadEncrypt(const uint8_t*, size_t, const uint8_t*, size_t, const uint8_t*, size_t,
                     const uint8_t* plain, size_t size, std::vector<uint8_t>&) override
    {
        proto::TeamTrackMessage track;
        assert(proto::decodeTeamTrackMessage(plain, size, &track));
        attempts.push_back(track);
        return false;
    }
    bool aeadDecrypt(const uint8_t*, size_t, const uint8_t*, size_t, const uint8_t*, size_t,
                     const uint8_t*, size_t, std::vector<uint8_t>&) override { return false; }
    bool deriveKey(const uint8_t*, size_t, const char*, uint8_t*, size_t) override { return false; }
    void applyConfig(const chat::MeshConfig&) override {}
    bool isReady() const override { return false; }
    bool sendText(chat::ChannelId, const std::string&, chat::MessageId*, chat::NodeId) override { return false; }
    bool pollIncomingText(chat::MeshIncomingText*) override { return false; }
    bool pollIncomingData(chat::MeshIncomingData*) override { return false; }
    bool pollIncomingRawPacket(uint8_t*, size_t&, size_t) override { return false; }
    chat::MeshCapabilities getCapabilities() const override { return capabilities; }
    chat::NodeId getNodeId() const override { return 17; }
    bool sendAppData(chat::ChannelId, uint32_t port, const uint8_t*, size_t, chat::NodeId dest, bool, chat::MessageId, bool) override
    {
        assert(port == proto::TEAM_MGMT_APP);
        targets.push_back(dest);
        return true;
    }
    void onTeamKick(const TeamKickEvent&) override {}
    void onTeamTransferLeader(const TeamTransferLeaderEvent&) override {}
    void onTeamKeyDist(const TeamKeyDistEvent&) override {}
    void onTeamKeyRequest(const TeamKeyRequestEvent&) override {}
    void onTeamStatus(const TeamStatusEvent&) override {}
    void onTeamPosition(const TeamPositionEvent&) override {}
    void onTeamWaypoint(const TeamWaypointEvent&) override {}
    void onTeamTrack(const TeamTrackEvent&) override {}
    void onTeamChat(const TeamChatEvent&) override {}
    void onTeamError(const TeamErrorEvent&) override {}
};

void sampling()
{
    Fixture f;
    f.advance(0);
    assert(!f.reads);
    f.service.setKeys(f.scope);
    f.now = 0U - step;
    f.advance(0);
    f.advance(step - 1);
    assert(f.reads == 1);
    f.advance(1);
    f.advance(2 * step);
    f.valid = false;
    f.advance();
    assert(f.reads == 4 && f.attempts.size() == 1);
    const auto& track = f.attempts.front();
    assert(track.points.size() == 5 && track.valid_mask == 0b01011);
    assert(track.start_ts == 1700000000 && track.interval_s == 120);
    assert(!track.points[2].lat_e7 && track.points[3].lat_e7 == 3 && !track.points[4].lat_e7);
    f.valid = true;
    f.advance(51 * step);
    assert(f.reads == 5 && f.attempts.size() == 1);
    for (int i = 0; i < 4; ++i) f.advance();
    assert(f.attempts.size() == 2 && f.attempts.back().valid_mask == 31);
}

void teamSwitch()
{
    Fixture f;
    f.service.setKeys(f.scope);
    f.advance(0);
    f.scope.team_id.back() = 1;
    f.service.setKeys(f.scope);
    f.advance(0);
    ++f.scope.key_id;
    f.service.setKeys(f.scope);
    f.advance(0);
    f.service.clearKeys();
    f.service.setKeys(f.scope);
    f.advance(0);
    f.service.setKeys(f.scope);
    f.advance(0);
    assert(f.reads == 4);
    for (int i = 0; i < 4; ++i) f.advance();
    assert(f.attempts.size() == 1 && f.attempts.front().points.front().lat_e7 == 4);
    for (int i = 0; i < 4; ++i) f.advance();
    f.rotate_on_read = true;
    f.advance();
    assert(f.attempts.size() == 1);
}

void coordinates()
{
    gps::GpsState fix;
    fix.valid = true;
    proto::TeamTrackPoint point{1, 1};
    assert(position::trackPoint(fix, &point) && !point.lat_e7 && !point.lon_e7);
    fix.lat = -89.00000008;
    fix.lng = 180;
    fix.age = step - 1;
    assert(position::trackPoint(fix, &point) && point.lat_e7 == -890000001 && point.lon_e7 == 1800000000);
    fix.age = step;
    assert(!position::trackPoint(fix, &point) && !point.lat_e7);
    fix.age = 0;
    fix.simulated = true;
    assert(!position::trackPoint(fix, &point) && !gps::locationFixFromGpsState(fix, 0).valid);
    fix.simulated = false;
    fix.lat = NAN;
    assert(!position::trackPoint(fix, &point));
    std::vector<uint8_t> payload;
    proto::TeamPositionMessage report{};
    report.lat_e7 = INT32_MIN;
    assert(!proto::encodeTeamPositionMessage(report, payload));
    proto::TeamWaypointMessage waypoint{};
    waypoint.lon_e7 = INT32_MAX;
    assert(!proto::encodeTeamWaypointMessage(waypoint, payload));
    waypoint.flags = 0;
    assert(proto::encodeTeamWaypointMessage(waypoint, payload));
    assert(proto::decodeTeamWaypointMessage(payload.data(), payload.size(), &waypoint));
    proto::TeamTrackMessage track{};
    track.points = {{0, 0}, {INT32_MAX, 0}};
    assert(!proto::encodeTeamTrackMessage(track, payload));
    track.valid_mask = 1;
    assert(proto::encodeTeamTrackMessage(track, payload));
    payload[8] = 3;
    assert(!proto::decodeTeamTrackMessage(payload.data(), payload.size(), &track));
}

void recipientScope()
{
    Fixture f;
    proto::TeamStatus roster{};
    roster.has_members = true;
    auto send = [&](uint32_t to)
    { return f.service.sendStatusPlain(roster, chat::ChannelId::PRIMARY, to); };
    assert(!send(0) && !send(42) && f.targets.empty());
    f.capabilities.supports_unicast_appdata = true;
    assert(!send(0) && !send(UINT32_MAX) && f.targets.empty());
    assert(f.service.getLastSendError() == TeamService::SendError::UnsupportedByProtocol);
    assert(send(42) && f.targets == std::vector<chat::NodeId>{42});
    f.targets.clear();
    roster.members = {0, 17, UINT32_MAX};
    assert(!send(0) && f.targets.empty());
    roster.members = {0, 17, 31, 42, 31, UINT32_MAX};
    assert(send(0) && (f.targets == std::vector<chat::NodeId>{31, 42}));
    f.targets.clear();
    f.capabilities.supports_broadcast_appdata = true;
    assert(!send(UINT32_MAX) && f.targets.empty());
    assert(send(0) && f.targets == std::vector<chat::NodeId>{0});
    f.targets.clear();
    f.capabilities.supports_unicast_appdata = false;
    assert(!send(42) && f.targets.empty());
    assert(send(0) && f.targets == std::vector<chat::NodeId>{0});
}

void usb()
{
    Fixture f;
    std::vector<uint8_t> payload;
    proto::TeamChatLocation marker{};
    proto::TeamChatCommand action{};
    marker.lat_e7 = action.lat_e7 = -900000001;
    assert(!proto::encodeTeamChatLocation(marker, payload));
    assert(!proto::encodeTeamChatCommand(action, payload));
    marker.lat_e7 = action.lat_e7 = 0;
    assert(proto::encodeTeamChatLocation(marker, payload));
    payload[3] = 0x7f;
    assert(!proto::decodeTeamChatLocation(payload.data(), payload.size(), &marker));
    assert(proto::encodeTeamChatCommand(action, payload));
    payload[4] = 0x7f;
    assert(!proto::decodeTeamChatCommand(payload.data(), payload.size(), &action));
    namespace pos = hostlink::team_scope;
    hostlink::PendingCommand bootstrap;
    bootstrap.portnum = proto::TEAM_MGMT_APP;
    assert(pos::capture(bootstrap, {}, &f.service));
    assert(pos::matches(bootstrap, &f.service, true) && !pos::matches(bootstrap, &f.service));
    f.scope.team_id.back() = 5;
    f.scope.key_id = 8;
    f.service.setKeys(f.scope);
    assert(!pos::matches(bootstrap, &f.service, true));
    for (const auto port : {proto::TEAM_POSITION_APP, proto::TEAM_TRACK_APP, proto::TEAM_WAYPOINT_APP, proto::TEAM_CHAT_APP, proto::TEAM_MGMT_APP})
    {
        for (int format : {0, 1, 2})
        {
            hostlink::Frame frame;
            auto put = [&](uint32_t value, int n)
            {
                for (int i = 0; i < n; ++i) frame.payload.push_back(static_cast<uint8_t>(value >> (8 * i)));
            };
            put(port, 4);
            if (format) put(72, 4);
            put(0, 4);
            put(0, 2);
            if (format)
            {
                for (auto byte : f.scope.team_id) frame.payload.push_back(byte);
                put(f.scope.key_id, 4);
                if (format == 2) put(1700000000, 4);
                put(1, 4);
                put(0, 4);
            }
            put(1, 2);
            put(42, 1);
            hostlink::AppDataTarget target;
            hostlink::PendingCommand command;
            assert(hostlink::parse_tx_app_data_command(frame, 2, f.scope.team_id.size(), command, &target));
            assert(target.round == (format ? f.scope.key_id : 0));
            assert(pos::capture(command, target, &f.service) && pos::matches(command, &f.service));
            assert(command.payload_len == 1 && command.payload[0] == 42);
            ++f.scope.key_id;
            f.service.setKeys(f.scope);
            assert(!pos::matches(command, &f.service));
            if (format)
            {
                assert(pos::capture(command, target, &f.service));
                assert(!pos::matches(command, &f.service));
            }
            command.payload_len = sizeof(command.payload);
            assert(!pos::capture(command, target, &f.service));
            command.payload_len = sizeof(command.payload) - 12;
            command.payload[command.payload_len - 1] = 123;
            assert(pos::capture(command, {}, &f.service) && pos::matches(command, &f.service));
            assert(command.payload[command.payload_len - 1] == 123);
        }
    }
}
} // namespace

int main()
{
    sampling();
    teamSwitch();
    coordinates();
    recipientScope();
    usb();
}
