#include "lvgl.h"
#include <cassert>
#include <vector>
namespace settings::ui::input
{
unsigned focus_count = 0;
void focus_to_list() { ++focus_count; }
} // namespace settings::ui::input
namespace
{
struct
{
    lv_obj_t* filter_buttons[2]{};
    lv_obj_t* list_panel = nullptr;
    size_t filter_count = 2;
    int current_category = -1;
} g_state;
bool s_building_list = false, reject = false;
lv_obj_t* s_pending_category = nullptr;
unsigned builds = 0;
void build_item_list() { ++builds; }
void update_filter_styles() {}
static void apply_pending_category_cb(void*);
lv_result_t enqueue(lv_async_cb_t callback, void* data)
{
    if (reject) return LV_RESULT_INVALID;
    return lv_async_call(callback, data);
}
#define lv_async_call enqueue
#include "filter_actual.inc"
#undef lv_async_call
lv_obj_t* make_filter()
{
    auto* button = lv_button_create(lv_screen_active());
    lv_obj_add_event_cb(button, on_filter_focused, LV_EVENT_FOCUSED, nullptr);
    lv_obj_add_event_cb(button, on_filter_clicked, LV_EVENT_CLICKED, nullptr);
    return button;
}
void focus(lv_obj_t* button) { lv_obj_send_event(button, LV_EVENT_FOCUSED, nullptr); }
void pump()
{
    lv_tick_inc(20);
    lv_timer_handler();
}
} // namespace
int main()
{
    lv_init();
    auto* display = lv_display_create(320, 240);
    std::vector<uint16_t> pixels(320 * 240);
    lv_display_set_buffers(display, pixels.data(), nullptr, pixels.size() * 2, LV_DISPLAY_RENDER_MODE_FULL);
    lv_display_set_flush_cb(display, [](lv_display_t* d, const lv_area_t*, uint8_t*)
                            { lv_display_flush_ready(d); });
    g_state.list_panel = lv_obj_create(lv_screen_active());
    auto* first = g_state.filter_buttons[0] = make_filter();
    auto* second = g_state.filter_buttons[1] = make_filter();
    lv_obj_move_to_index(second, 0);
    reject = true;
    focus(first);
    assert(!s_pending_category);
    reject = false;
    focus(first);
    focus(second);
    pump();
    assert(builds == 1 && g_state.current_category == 1);
    focus(second);
    lv_obj_send_event(first, LV_EVENT_CLICKED, nullptr);
    pump();
    assert(builds == 2 && g_state.current_category == 0 && settings::ui::input::focus_count == 1);
    focus(first);
    cancel_pending_category();
    g_state.filter_buttons[0] = make_filter();
    focus(first);
    lv_obj_send_event(first, LV_EVENT_CLICKED, nullptr);
    pump();
    assert(builds == 2 && !s_pending_category);
    focus(second);
    lv_obj_delete(second);
    pump();
    assert(builds == 2 && !s_pending_category);
    lv_display_delete(display);
    lv_deinit();
}
