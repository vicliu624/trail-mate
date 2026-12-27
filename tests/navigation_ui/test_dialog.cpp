#include "platform/ui/gps_runtime.h"
#include "platform/ui/navigation_runtime.h"
#include "ui/app_runtime.h"
#include "ui/components/map_poi_search.h"
#include "ui/localization.h"
#include "ui/page/page_profile.h"
#include "ui/screens/tracker/tracker_navigation_dialog.h"
#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace nav = platform::ui::navigation;
namespace dialog = tracker::ui::navigation_dialog;
static nav::Request requested;
static nav::Snapshot response;
static gps::GpsState fix;
static unsigned submitted = 0, leases = 0;
extern bool fail_dialog_group, fail_dialog_timer;
static ui::components::map_poi_search::Selection selection = nullptr;
static void* selection_context = nullptr;
static std::string saved_path;

namespace platform::ui::navigation
{
bool supported() { return true; }
bool submit(const Request& request)
{
    requested = request;
    ++submitted;
    response = {};
    response.status = Status::Calculating;
    response.revision = 1;
    return true;
}
bool poll(Snapshot& snapshot)
{
    if (snapshot.revision == response.revision) return false;
    snapshot = response;
    return true;
}
bool save()
{
    assert(response.status == Status::Ready);
    response.status = Status::Saved;
    std::strcpy(response.path, "/routes/navigation/nav-origin-ridge-12345678.tmroute");
    ++response.revision;
    return true;
}
void cancel() { response = {}; }
} // namespace platform::ui::navigation
namespace platform::ui::gps
{
GpsState get_data() { return fix; }
void acquire_power_lease(const char*) { ++leases; }
void release_power_lease(const char*)
{
    assert(leases);
    --leases;
}
} // namespace platform::ui::gps
namespace ui::components::map_poi_search
{
bool open(lv_obj_t*, double, double, Selection callback, void* context)
{
    selection = callback;
    selection_context = context;
    return true;
}
void close() { selection = nullptr; }
} // namespace ui::components::map_poi_search
namespace ui::i18n
{
const char* tr(const char* key) { return key; }
void set_label_text(lv_obj_t* object, const char* text) { lv_label_set_text(object, text); }
void set_label_text_raw(lv_obj_t* object, const char* text) { lv_label_set_text(object, text); }
void set_content_label_text_raw(lv_obj_t* object, const char* text) { lv_label_set_text(object, text); }
std::string format(const char* key, ...)
{
    char text[200];
    va_list args;
    va_start(args, key);
    std::vsnprintf(text, sizeof(text), key, args);
    va_end(args);
    return text;
}
} // namespace ui::i18n
namespace ui::page_profile
{
const PageLayoutProfile& current()
{
    static const auto profile = []
    { PageLayoutProfile value; value.large_touch_hitbox = true; return value; }();
    return profile;
}
} // namespace ui::page_profile
void set_default_group(lv_group_t* group)
{
    lv_group_set_default(group);
    for (auto* input = lv_indev_get_next(nullptr); input; input = lv_indev_get_next(input))
        if (lv_indev_get_type(input) == LV_INDEV_TYPE_KEYPAD) lv_indev_set_group(input, group);
}

static lv_obj_t* find(lv_obj_t* root, const char* text)
{
    if (lv_obj_check_type(root, &lv_label_class) && std::strcmp(lv_label_get_text(root), text) == 0) return root;
    for (uint32_t index = 0; index < lv_obj_get_child_count(root); ++index)
        if (auto* result = find(lv_obj_get_child(root, index), text)) return result;
    return nullptr;
}
static void click(const char* text)
{
    auto* label = find(lv_screen_active(), text);
    assert(label);
    auto* button = lv_obj_get_parent(label);
    assert(lv_obj_check_type(button, &lv_button_class) && !lv_obj_has_state(button, LV_STATE_DISABLED));
    lv_obj_send_event(button, LV_EVENT_CLICKED, nullptr);
}
static void choose(const char* label, const char* name, int32_t latitude, int32_t longitude)
{
    click(label);
    assert(selection);
    platform::ui::map_search::Result result{};
    result.latitude_e7 = latitude;
    result.longitude_e7 = longitude;
    std::snprintf(result.name, sizeof(result.name), "%s", name);
    selection(result, selection_context);
    ui::components::map_poi_search::close();
}
static void tick()
{
    lv_tick_inc(200);
    lv_timer_handler();
}
static void completed(const char* path, void*) { saved_path = path; }
int main()
{
    lv_init();
    auto* display = lv_display_create(320, 240);
    std::vector<uint16_t> pixels(320 * 240);
    lv_display_set_buffers(display, pixels.data(), nullptr, pixels.size() * 2, LV_DISPLAY_RENDER_MODE_FULL);
    lv_display_set_flush_cb(display, [](lv_display_t* d, const lv_area_t*, uint8_t*)
                            { lv_display_flush_ready(d); });
    auto* original_group = lv_group_create();
    lv_group_set_default(original_group);
    for (auto* failure : {&fail_dialog_group, &fail_dialog_timer})
    {
        *failure = true;
        assert(!dialog::open(lv_screen_active(), completed));
        assert(!dialog::is_open() && !leases && lv_group_get_default() == original_group);
        assert(!lv_obj_get_child_count(lv_screen_active()));
        *failure = false;
    }
    assert(dialog::open(lv_screen_active(), completed));
    for (auto* title : {"Current location", "Choose destination"})
    {
        auto* icon = lv_label_create(lv_obj_get_parent(find(lv_screen_active(), title)));
        lv_label_set_text(icon, "icon");
        lv_obj_move_to_index(icon, 0);
    }
    choose("Current location", "Start", 300000000, 1200000000);
    assert(find(lv_screen_active(), "Start"));
    click("Use current location");
    assert(find(lv_screen_active(), "Current location"));
    click("Calculate route");
    assert(submitted == 0);
    choose("Choose destination", "Ridge", 312010000, 1214100000);
    assert(find(lv_screen_active(), "Ridge"));
    click("Calculate route");
    assert(submitted == 0 && find(lv_screen_active(), "No GPS fix"));
    fix.valid = true;
    fix.lat = 31.2;
    fix.lng = 121.4;
    click("Calculate route");
    assert(submitted == 1 && requested.origin.latitude_e7 == 312000000 && requested.origin.longitude_e7 == 1214000000);
    assert(requested.destination.latitude_e7 == 312010000 && requested.destination.longitude_e7 == 1214100000);
    response.status = nav::Status::Ready;
    response.distance_m = 1200;
    ++response.revision;
    tick();
    assert(find(lv_screen_active(), "Route ready: 1.2 km"));
    click("Save and preview");
    assert(!dialog::is_open() && saved_path == "/routes/navigation/nav-origin-ridge-12345678.tmroute");
    assert(lv_group_get_default() == original_group && leases == 0);

    fix = {};
    assert(dialog::open(lv_screen_active(), completed));
    choose("Current location", "Park", 300000000, 1200000000);
    choose("Choose destination", "Summit", 301000000, 1201000000);
    click("Calculate route");
    assert(submitted == 2 && requested.origin.latitude_e7 == 300000000 && std::strcmp(requested.origin.name, "Park") == 0);
    auto* close_label = find(lv_screen_active(), LV_SYMBOL_CLOSE);
    assert(close_label);
    auto* cancel = lv_obj_get_parent(close_label);
    auto* overlay = lv_obj_get_parent(lv_obj_get_parent(cancel));
    auto* body = lv_obj_get_child(overlay, 1);
    lv_obj_update_layout(overlay);
    lv_area_t before{}, after{};
    lv_obj_get_coords(cancel, &before);
    lv_obj_scroll_to_y(body, 10000, LV_ANIM_OFF);
    lv_obj_update_layout(overlay);
    lv_obj_get_coords(cancel, &after);
    assert(std::memcmp(&before, &after, sizeof(before)) == 0 && before.y1 >= 0 && before.y2 < 240);
    click(LV_SYMBOL_CLOSE);
    assert(!dialog::is_open() && leases == 0 && lv_group_get_default() == original_group);
    const auto timer_count = []
    {
        unsigned count = 0;
        for (auto* timer = lv_timer_get_next(nullptr); timer; timer = lv_timer_get_next(timer)) ++count;
        return count;
    };
    tick();
    const auto timers = timer_count();
    for (unsigned i = 0; i < 100; ++i)
    {
        auto* parent = lv_obj_create(lv_screen_active());
        assert(dialog::open(parent, completed) && leases == 1);
        if (i % 2)
        {
            click("Choose destination");
            assert(selection);
            lv_obj_delete(parent);
        }
        else
        {
            choose("Current location", "Park", 300000000, 1200000000);
            choose("Choose destination", "Summit", 301000000, 1201000000);
            click("Calculate route");
            uint32_t escape = LV_KEY_ESC;
            lv_obj_send_event(lv_group_get_focused(lv_group_get_default()), LV_EVENT_KEY, &escape);
            assert(!dialog::is_open());
            lv_obj_delete(parent);
        }
        dialog::close();
        tick();
        assert(!selection && !dialog::is_open() && !leases && lv_group_get_default() == original_group);
        assert(timer_count() == timers);
    }
    auto* keypad = lv_indev_create();
    lv_indev_set_type(keypad, LV_INDEV_TYPE_KEYPAD);
    lv_indev_set_group(keypad, original_group);
    lv_group_set_default(nullptr);
    assert(dialog::open(lv_screen_active(), completed));
    assert(lv_indev_get_group(keypad) != original_group);
    dialog::close();
    assert(lv_indev_get_group(keypad) == original_group && !lv_group_get_default());
    lv_indev_delete(keypad);
    lv_group_delete(original_group);
    lv_display_delete(display);
    std::puts("Navigation dialog: current GPS, searched endpoints, ready/save/preview, fixed touch cancel PASS");
}
