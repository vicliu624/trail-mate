#include "parity.h"
#include "screen_app_internal.h"
#include "ui/mono/screens/screen_240x320/runtime_feature_port.h"
#include <cassert>

lv_group_t* app_g = nullptr;
lv_group_t* menu_g = nullptr;
void ui_request_exit_to_menu() {}
void set_default_group(lv_group_t* group) { lv_group_set_default(group); }

using namespace ui::mono::screens::screen_240x320;
using detail::Action;
void preview_bind_app();
void settings_cases();
void extension_cases();

struct Devices final : RuntimeFeaturePort, ProtocolProbePort
{
    TrackerView track{true};
    WalkieView radio{true, false, false, false, 0, 433.0f};
    SstvView image{true};
    UsbStorageView usb{true};
    ProtocolProbeView probe{true, false, false, false, true, 0, 3, 1, 10, 9, 1, "Ready", "MT", "MeshCore"};
    void readTracker(TrackerView& out) const override { out = track; }
    bool startTracker() override { return track.recording = true; }
    void stopTracker() override { track.recording = false; }
    void readWalkie(WalkieView& out) const override { out = radio; }
    bool startWalkie() override { return radio.active = true; }
    void stopWalkie() override { radio.active = false; }
    bool setWalkieMonitorEnabled(bool on) override
    {
        radio.monitor_enabled = on;
        return true;
    }
    void readSstv(SstvView& out) const override { out = image; }
    bool startSstv() override
    {
        image.state = SstvViewState::Waiting;
        return true;
    }
    void stopSstv() override { image.state = SstvViewState::Idle; }
    void readUsbStorage(UsbStorageView& out) const override { out = usb; }
    bool startUsbStorage() override { return usb.active = true; }
    void stopUsbStorage() override { usb.stop_requested = true; }
    bool read(ProtocolProbeView& out) const override
    {
        out = probe;
        return true;
    }
    bool start() override { return probe.scanning = true; }
    void stop() override { probe.scanning = false; }
    bool selectObservationDelta(int) override { return false; }
    bool applySelected() override
    {
        assert(false);
        return false;
    }
};

static void show(const char* route, const char* state)
{
    detail::refresh_page();
    parity::frame(route, state);
}

static void act(Action action)
{
    assert(detail::run_page_action(action));
}

int main()
{
    parity::display(240, 320);
    sys::set_epoch_seconds_provider([]() -> uint32_t
                                    { return 1768500000; });
    sys::set_millis_provider([]() -> uint32_t
                             { return lv_tick_get(); });
    preview_bind_app();
    app_g = lv_group_create();
    Devices device;
    installRuntimeFeaturePort(&device);
    installProtocolProbePort(&device);
    const auto visit = [](PageKind kind, const char* id, const char* title, const char* route, auto inspect)
    {
        ScreenApp page(id, title, kind);
        page.enter(lv_screen_active());
        show(route, "initial");
        inspect();
        page.exit(lv_screen_active());
        assert(!detail::s_state.root);
    };
    visit(PageKind::Tracker, "tracker", "Tracker", "MonoTracker", [&]
          {
        device.track = {true, true, true, "/tracks/river.gpx"};
        show("MonoTracker", "recording"); });
    visit(PageKind::Walkie, "walkie_talkie", "Walkie", "MonoWalkie", [&]
          {
        device.radio.active = true;
        device.radio.monitor_enabled = true;
        show("MonoWalkie", "monitor");
        device.radio.tx = true;
        show("MonoWalkie", "transmit"); });
    visit(PageKind::Sstv, "sstv", "SSTV", "MonoSstv", [&]
          {
        device.image = {true, SstvViewState::Receiving, 20, 0.25f, false, "Scottie"};
        show("MonoSstv", "receiving");
        device.image.state = SstvViewState::Complete;
        show("MonoSstv", "complete");
        device.image.state = SstvViewState::Error;
        show("MonoSstv", "error"); });
    visit(PageKind::UsbStorage, "usb_mass_storage", "USB disk", "MonoUsbStorage", [&]
          {
        device.usb.active = true;
        show("MonoUsbStorage", "sharing");
        device.usb.stop_requested = true;
        show("MonoUsbStorage", "stopping"); });
    visit(PageKind::Network, "network", "Network", "MonoNetwork", [] {});
    visit(PageKind::SkyPlot, "sky_plot", "Sky", "MonoSkyPlot", [] {});
    auto& workspace = ui::presentation_sources::runtime_map_workspace_state();
    workspace.has_viewport = true;
    workspace.last_viewport = {31.2304, 121.4737, 12};
    visit(PageKind::Map, "map", "Map", "MonoMap", []
          {
        for (unsigned i = 0; i < 10; ++i)
        {
            lv_tick_inc(160);
            lv_timer_handler();
        }
        show("MonoMap", "cached");
        act(Action::ZoomIn);
        show("MonoMap", "zoomed"); });
    visit(PageKind::Contacts, "contacts", "Contacts", "MonoContacts", []
          {
        act(Action::ContactsDetails);
        show("MonoContacts", "detail");
        act(Action::Back);
        act(Action::ContactsToggleView);
        show("MonoContacts", "nearby"); });
    visit(PageKind::ProtocolProbe, "energy_sweep", "Scanner", "MonoProtocolProbe", []
          {
        act(Action::ProbeDetails);
        show("MonoProtocolProbe", "candidate");
        act(Action::ProbeApply);
        show("MonoProtocolProbe", "apply-confirm"); });
    visit(PageKind::Settings, "settings", "Settings", "MonoSettings", settings_cases);
    visit(PageKind::Extensions, "extensions", "Add-ons", "MonoExtensions", extension_cases);
    app::messagingFacade().getChatService().sendText(chat::ChannelId::PRIMARY, "River crossing", 0x12345678);
    visit(PageKind::Chat, "chat", "Mesh chat", "MonoChat", []
          {
        act(Action::ChatOpen);
        show("MonoChat", "conversation");
        assert(detail::direct_chat_flow().route == detail::ChatRoute::Conversation);
        act(Action::ChatType);
        show("MonoChat", "compose");
        assert(detail::direct_chat_flow().route == detail::ChatRoute::Compose); });
    visit(PageKind::Team, "team", "Team", "MonoTeam", []
          {
        team::ui::TeamUiSnapshot joined{};
        joined.in_team = joined.has_team_id = joined.self_is_leader = true;
        joined.team_id[0] = 1;
        joined.team_name = "Ridgeline";
        joined.members = {{0x12345678, "Alex", true, true}, {0x23456789, "Morgan", true, false}};
        team::ui::team_ui_snapshot_store().save(joined);
        show("MonoTeam", "joined");
        act(Action::TeamMembers);
        show("MonoTeam", "members");
        act(Action::TeamMemberOpen);
        show("MonoTeam", "detail");
        act(Action::Back);
        act(Action::Back);
        act(Action::TeamLeave);
        show("TeamConfirm", "leave"); });
    installRuntimeFeaturePort(nullptr);
    installProtocolProbePort(nullptr);
    lv_deinit();
}
