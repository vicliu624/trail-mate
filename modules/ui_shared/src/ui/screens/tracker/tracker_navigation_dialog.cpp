#include "ui/screens/tracker/tracker_navigation_dialog.h"
#include "platform/memory/psram_ptr.h"
#include "platform/ui/gps_runtime.h"
#include "platform/ui/navigation_runtime.h"
#include "platform/ui/navigation_trace.h"
#include "ui/app_runtime.h"
#include "ui/components/dialog_frame.h"
#include "ui/components/map_poi_search.h"
#include "ui/components/overlay_focus.h"
#include "ui/components/widget_styles.h"
#include "ui/localization.h"
#include "ui/page/page_profile.h"
#include "ui_presentation/position/position_policy.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

namespace tracker::ui::navigation_dialog
{
namespace
{
namespace nav = platform::ui::navigation;
struct State
{
    nav::Request request{};
    nav::Snapshot snapshot{};
    lv_obj_t* root = nullptr;
    lv_obj_t* origin_label = nullptr;
    lv_obj_t* destination_label = nullptr;
    lv_obj_t* status = nullptr;
    lv_obj_t* calculate = nullptr;
    lv_obj_t* save = nullptr;
    lv_group_t* group = nullptr;
    ::ui::components::OverlayFocus previous_focus;
    lv_timer_t* timer = nullptr;
    Completed completed = nullptr;
    void* context = nullptr;
    bool current_origin = true;
    bool destination_set = false;
    bool calculating = false;
};
State* s_state = nullptr;
void key(lv_event_t* event);
bool activate(lv_event_t* event)
{
    if (lv_event_get_code(event) == LV_EVENT_KEY && lv_event_get_key(event) != LV_KEY_ENTER)
    {
        key(event);
        return false;
    }
    if (!s_state || s_state->calculating) return false;
    if (lv_event_get_code(event) == LV_EVENT_CLICKED) return true;
    if (lv_event_get_code(event) != LV_EVENT_KEY || lv_event_get_key(event) != LV_KEY_ENTER) return false;
    lv_event_stop_bubbling(event);
    lv_event_stop_processing(event);
    return true;
}
void message(const char* key)
{
    nav::trace("[Navigation][UI] event=message text=%s\n", key ? key : "");
    if (s_state) ::ui::i18n::set_label_text(s_state->status, key);
}
void selected(const platform::ui::map_search::Result& result, void* context)
{
    if (!s_state) return;
    auto& state = *s_state;
    auto* label = static_cast<lv_obj_t*>(context);
    if (label != state.origin_label && label != state.destination_label) return;
    const bool origin = label == state.origin_label;
    auto& endpoint = origin ? state.request.origin : state.request.destination;
    endpoint.latitude_e7 = result.latitude_e7;
    endpoint.longitude_e7 = result.longitude_e7;
    std::memcpy(endpoint.name, result.name, sizeof(endpoint.name));
    endpoint.name[sizeof(endpoint.name) - 1] = 0;
    ::ui::i18n::set_content_label_text_raw(label, endpoint.name);
    if (origin) state.current_origin = false;
    else state.destination_set = true;
    lv_obj_add_state(state.save, LV_STATE_DISABLED);
}
void search(lv_event_t* event)
{
    if (!activate(event)) return;
    auto& state = *s_state;
    auto* label = lv_event_get_user_data(event);
    const auto fix = platform::ui::gps::get_data();
    const bool measured = ::ui::position::currentDevice(fix);
    const double latitude = measured ? fix.lat : state.request.origin.latitude_e7 / 1e7;
    const double longitude = measured ? fix.lng : state.request.origin.longitude_e7 / 1e7;
    if (!::ui::components::map_poi_search::open(state.root, latitude, longitude, selected, label)) message("Search unavailable");
}
void current(lv_event_t* event)
{
    if (!activate(event)) return;
    s_state->current_origin = true;
    ::ui::i18n::set_label_text(s_state->origin_label, "Current location");
    lv_obj_add_state(s_state->save, LV_STATE_DISABLED);
}
void calculate(lv_event_t* event)
{
    if (!activate(event)) return;
    auto& state = *s_state;
    nav::trace("[Navigation][UI] event=calculate current_origin=%u destination_set=%u\n",
               unsigned(state.current_origin), unsigned(state.destination_set));
    if (!state.destination_set)
    {
        message("Choose destination");
        return;
    }
    if (state.current_origin)
    {
        const auto fix = platform::ui::gps::get_data();
        nav::trace("[Navigation][UI] event=origin_fix valid=%u age_ms=%lu coordinate_valid=%u\n",
                   unsigned(fix.valid), static_cast<unsigned long>(fix.age),
                   unsigned(std::isfinite(fix.lat) && std::isfinite(fix.lng) && std::abs(fix.lat) <= 90 && std::abs(fix.lng) <= 180));
        if (!::ui::position::currentDevice(fix))
        {
            message("No GPS fix");
            return;
        }
        state.request.origin.latitude_e7 = static_cast<int32_t>(std::llround(fix.lat * 1e7));
        state.request.origin.longitude_e7 = static_cast<int32_t>(std::llround(fix.lng * 1e7));
        std::snprintf(state.request.origin.name, sizeof(state.request.origin.name), "%s", ::ui::i18n::tr("Current location"));
    }
    nav::cancel();
    state.snapshot = {};
    if (!nav::submit(state.request))
    {
        message("Navigation unavailable");
        return;
    }
    state.calculating = true;
    lv_obj_add_state(state.calculate, LV_STATE_DISABLED);
    lv_obj_add_state(state.save, LV_STATE_DISABLED);
    message("Calculating route...");
}
void poll(lv_timer_t*)
{
    if (!s_state || !nav::poll(s_state->snapshot)) return;
    auto& state = *s_state;
    nav::trace("[Navigation][UI] event=snapshot status=%u revision=%lu points=%lu\n",
               unsigned(state.snapshot.status), static_cast<unsigned long>(state.snapshot.revision), static_cast<unsigned long>(state.snapshot.points));
    if (state.snapshot.status == nav::Status::Calculating) return;
    state.calculating = false;
    lv_obj_clear_state(state.calculate, LV_STATE_DISABLED);
    const char* key = "Navigation unavailable";
    switch (state.snapshot.status)
    {
    case nav::Status::Ready:
    {
        const auto text = ::ui::i18n::format("Route ready: %.1f km", state.snapshot.distance_m / 1000.0);
        ::ui::i18n::set_label_text_raw(state.status, text.c_str());
        lv_obj_clear_state(state.save, LV_STATE_DISABLED);
        return;
    }
    case nav::Status::NoRoutingData:
        key = "No TMAP routing data";
        break;
    case nav::Status::NoPath:
        key = "No path found";
        break;
    case nav::Status::OutsideCoverage:
        key = "Outside routing coverage";
        break;
    case nav::Status::MemoryUnavailable:
        key = "Navigation memory limit";
        break;
    case nav::Status::StorageUnavailable:
        key = "Route storage unavailable";
        break;
    case nav::Status::Cancelled:
        key = "Cancelled";
        break;
    default:
        break;
    }
    message(key);
}
void save(lv_event_t* event)
{
    if (!activate(event)) return;
    if (!nav::save())
    {
        message("Save failed");
        return;
    }
    nav::poll(s_state->snapshot);
    const std::string path = s_state->snapshot.path;
    const auto completed = s_state->completed;
    void* context = s_state->context;
    close();
    if (completed) completed(path.c_str(), context);
}
void key(lv_event_t* event)
{
    if (lv_event_get_code(event) == LV_EVENT_KEY && (lv_event_get_key(event) == LV_KEY_ESC || lv_event_get_key(event) == LV_KEY_BACKSPACE))
    {
        lv_event_stop_bubbling(event);
        lv_event_stop_processing(event);
        close();
    }
}
lv_obj_t* button(lv_obj_t* parent, const char* text, lv_event_cb_t callback, lv_obj_t** caption = nullptr)
{
    auto* object = lv_btn_create(parent);
    ::ui::components::widget_styles::apply_btn_basic(object);
    lv_obj_set_size(object, LV_PCT(100), ::ui::page_profile::current().large_touch_hitbox ? 44 : 32);
    auto* label = lv_label_create(object);
    lv_obj_set_width(label, LV_PCT(100));
    lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
    ::ui::i18n::set_label_text(label, text);
    lv_obj_center(label);
    if (caption) *caption = label;
    lv_obj_add_event_cb(object, callback, LV_EVENT_CLICKED, label);
    lv_obj_add_event_cb(object, callback, LV_EVENT_KEY, label);
    lv_group_add_obj(s_state->group, object);
    return object;
}
} // namespace
bool is_open() { return s_state != nullptr; }
bool open(lv_obj_t* parent, Completed completed, void* context)
{
    if (s_state || !parent || !nav::supported()) return false;
    auto* pending = ::platform::memory::createPsram<State>();
    if (!pending) return false;
    auto& state = *pending;
    state.completed = completed;
    state.context = context;
    state.previous_focus.capture();
    state.group = lv_group_create();
    if (state.group) state.timer = lv_timer_create(poll, 150, nullptr);
    if (!state.timer)
    {
        if (state.group) lv_group_del(state.group);
        ::platform::memory::destroyPsram(pending);
        return false;
    }
    s_state = pending;
    ::set_default_group(state.group);
    const auto frame = ::ui::components::dialog_frame::create(parent,
                                                              {"New navigation", lv_obj_get_width(parent), lv_obj_get_height(parent),
                                                               [](lv_event_t*)
                                                               { close(); },
                                                               key});
    state.root = frame.overlay;
    lv_obj_add_event_cb(
        state.root, [](lv_event_t* event)
        {
            if (!s_state || s_state->root != lv_event_get_current_target_obj(event)) return;
            s_state->root = nullptr;
            close(); },
        LV_EVENT_DELETE, nullptr);
    lv_group_add_obj(state.group, frame.close);
    auto* body = frame.body;
    auto* origin_title = lv_label_create(body);
    ::ui::i18n::set_label_text(origin_title, "Origin");
    button(body, "Current location", search, &state.origin_label);
    button(body, "Use current location", current);
    auto* origin_hint = lv_label_create(body);
    lv_obj_set_width(origin_hint, LV_PCT(100));
    lv_label_set_long_mode(origin_hint, LV_LABEL_LONG_WRAP);
    ::ui::i18n::set_label_text(origin_hint, "Tap the origin to search for a place");
    auto* destination_title = lv_label_create(body);
    ::ui::i18n::set_label_text(destination_title, "Destination");
    auto* destination = button(body, "Choose destination", search, &state.destination_label);
    state.status = lv_label_create(body);
    lv_obj_set_width(state.status, LV_PCT(100));
    lv_label_set_long_mode(state.status, LV_LABEL_LONG_WRAP);
    state.calculate = button(body, "Calculate route", calculate);
    state.save = button(body, "Save and preview", save);
    lv_obj_add_state(state.save, LV_STATE_DISABLED);
    platform::ui::gps::acquire_power_lease("navigation");
    ::ui::components::dialog_frame::bind_close_shortcuts(frame, state.group);
    lv_group_focus_obj(destination);
    return true;
}
void close()
{
    if (!s_state) return;
    auto* state = s_state;
    s_state = nullptr;
    if (state->timer) lv_timer_del(state->timer);
    ::ui::components::map_poi_search::close();
    nav::cancel();
    platform::ui::gps::release_power_lease("navigation");
    if (state->root && lv_obj_is_valid(state->root)) lv_obj_del(state->root);
    state->previous_focus.restore(state->group);
    if (state->group) lv_group_del(state->group);
    ::platform::memory::destroyPsram(state);
}
} // namespace tracker::ui::navigation_dialog
