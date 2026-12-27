#include "platform/ui/tracker_runtime.h"
#include "tracker_fixture.h"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <utility>

#if defined(ARDUINO_T_DECK) || defined(ARDUINO_T_LORA_PAGER)
#include <unistd.h>
// Linux filenames contain an eight-digit hex PID. Keep the real exclusive
// create, sequence and GPX writer while comparing paired board screenshots.
static thread_local bool tracker_naming_recording = false;
extern "C" pid_t __real_getpid();
extern "C" pid_t __wrap_getpid()
{
    return tracker_naming_recording ? 4242 : __real_getpid();
}
#endif

namespace platform::ui::tracker
{
static std::pair<unsigned, unsigned>& tracker_service()
{
    static std::pair<unsigned, unsigned> calls{};
    return calls;
}
static bool tracker_start_recording()
{
    ++tracker_service().first;
#if defined(ARDUINO_T_DECK) || defined(ARDUINO_T_LORA_PAGER)
    namespace fs = std::filesystem;
    const auto expected = fs::path(track_dir()) / "track-1789110000-00001092-0000000000000001.gpx";
    assert(!fs::exists(expected));
    tracker_naming_recording = true;
    const bool started = start_recording();
    tracker_naming_recording = false;
    std::string path;
    assert(!started || (current_path(path) && fs::equivalent(path, expected)));
    return started;
#else
    return start_recording();
#endif
}
static void tracker_stop_recording()
{
    ++tracker_service().second;
    stop_recording();
}
} // namespace platform::ui::tracker

// Count page dispatches and forward them to the real Linux service. Nothing
// in the firmware, the simulator backend or the shared harness is replaced.
#define start_recording tracker_start_recording
#define stop_recording tracker_stop_recording
#include "../../../modules/ui_shared/src/ui/screens/tracker/tracker_page_components.cpp"
#undef stop_recording
#undef start_recording

void tracker_fixture()
{
    using namespace tracker::ui;
    using namespace tracker::ui::components;
    namespace fs = std::filesystem;
    assert(g_tracker_state.item_card && !platform::ui::tracker::is_recording());
    const fs::path dir(platform::ui::tracker::track_dir());
    assert(fs::canonical(dir) == fs::current_path() / "sd" / "tracks");
    assert(fs::is_empty(dir));
    for (const auto* file : {"Zulu.gpx", "Willow.gpx", "Summit.csv", "Juniper.csv", "Grove.gpx", "Canal.csv", "Brook.gpx", "Aster.csv"})
    {
        const auto path = dir / file;
        assert(!fs::exists(path));
        std::ofstream out(path);
        if (path.extension() == ".gpx")
            out << "<gpx><trk><trkseg><trkpt lat=\"31.232\" lon=\"121.474\"/></trkseg></trk></gpx>\n";
        else out << "lat,lon,alt\n31.250,121.480,12\n";
        assert(out.good());
    }
    refresh_page();
    assert(s_record_names.size() == 8 && g_tracker_state.selected_record == "Zulu.gpx");
}

int tracker_probe(int field)
{
    using namespace tracker::ui;
    using namespace tracker::ui::components;
    const auto& s = g_tracker_state;
    const auto& calls = platform::ui::tracker::tracker_service();
    switch (field)
    {
    case 0:
        return tracker_choice();
    case 1:
        return tracker_summary();
    case 2:
        return lv_group_get_focused(input::tracker_input_get_group()) == s.start_stop_btn;
    case 3:
        return s.action_menu_modal != nullptr;
    case 4:
        return lv_group_get_focused(input::tracker_input_get_group()) == s.item_card;
    case 5:
        return calls.first;
    case 6:
        return calls.second;
    case 7:
        return platform::ui::tracker::is_recording();
    case 8:
        return s.mode == TrackerPageState::Mode::Route;
    case 9:
        return static_cast<int>(s_record_names.size());
    default:
        return -1;
    }
}

std::string tracker_data()
{
    using namespace tracker::ui;
    using namespace tracker::ui::components;
    const auto& s = g_tracker_state;
    assert(s.selected_record_idx >= 0 && s.selected_record == s_record_names.at(s.selected_record_idx));
    return s.selected_record;
}

lv_point_t tracker_point(int control)
{
    using namespace tracker::ui;
    using namespace tracker::ui::components;
    auto& s = g_tracker_state;
    lv_area_t box;
    lv_obj_get_coords(control == 0 ? s.start_stop_btn : s.item_card, &box);
    if (control == 0) return {(box.x1 + box.x2) / 2, (box.y1 + box.y2) / 2};
    const auto top = tracker_row();
    if (control == 1) return {box.x1 + lv_area_get_width(&box) / 8, box.y1 + top / 2};
    if (control == 2) return {box.x2 - lv_area_get_width(&box) / 8, box.y1 + top / 2};
    const int room = lv_obj_get_y(lv_obj_get_parent(s.card_previous)) - top;
    return {(box.x1 + box.x2) / 2, box.y1 + top + room * 7 / 8};
}

void track_fixture()
{
    using namespace tracker::ui;
    using namespace tracker::ui::components;
    s_record_names = {"mountain-lake.gpx"};
    g_tracker_state.selected_record_idx = 0;
    open_delete_confirm_modal();
}
