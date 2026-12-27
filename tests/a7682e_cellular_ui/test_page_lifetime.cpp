#include "chat_compose_page.cpp"
#include "map_page.cpp"
#include "settings_page.cpp"
#include <cassert>

lv_group_t* app_g = nullptr;
static int launches, refreshes;
namespace ui::menu_layout
{
bool launchAppByStableId(const char* id)
{
    assert(std::strcmp(id, "cellular") == 0);
    ++launches;
    return true;
}
} // namespace ui::menu_layout
namespace ui::widgets::map
{
Runtime::~Runtime() = default;
void destroy(Runtime&) {}
} // namespace ui::widgets::map
namespace geocaching::ui::shell
{
void endMapOverlays() {}
} // namespace geocaching::ui::shell
namespace ui::mono::screens::screen_240x320::detail
{
ScreenState s_state;
bool valid(const lv_obj_t* obj) { return obj && lv_obj_is_valid(obj); }
void set_notice(const char*) {}
void refresh_page() { ++refreshes; }
} // namespace ui::mono::screens::screen_240x320::detail

static int timers()
{
    int n = 0;
    for (auto* t = lv_timer_get_next(nullptr); t; t = lv_timer_get_next(t)) ++n;
    return n;
}

int main()
{
    using namespace ui::mono::screens::screen_240x320::detail;
    lv_init();
    const int baseline = timers();
    static ChatFlowState flow;
    for (int i = 0; i < 100; ++i)
    {
        assert(ensure_map_page_state());
        request_map_refresh();
        request_map_refresh();
        assert(timers() == baseline + 1);
        reset_map_page_state();
        assert(timers() == baseline);
        s_compose_page.flow = &flow;
        s_compose_page.back_scheduled = true;
        assert(lv_async_call(compose_back_async, nullptr) == LV_RESULT_OK);
        leave_chat_compose_page(flow, false);
        s_compose_page.flow = &flow;
        assert(timers() == baseline);
        assert(ensure_settings_page_state());
        assert(s_settings_page_state.cellular_launch.request());
        assert(s_settings_page_state.cellular_launch.request());
        assert(timers() == baseline + 1);
        if (i % 2 == 0) reset_settings_page_state();
        lv_tick_inc(20);
        lv_timer_handler();
        assert(!refreshes && launches == (i + 1) / 2);
        reset_settings_page_state();
        leave_chat_compose_page(flow, false);
        assert(timers() == baseline);
    }
    lv_deinit();
}
