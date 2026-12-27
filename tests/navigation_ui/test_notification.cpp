#include "ui/widgets/system_notification.h"
#include <cassert>
#include <cstring>
#include <vector>

extern "C" const lv_image_dsc_t alert = {};
namespace ui::i18n
{
const char* tr(const char* text) { return text; }
} // namespace ui::i18n
namespace ui::page_profile
{
struct Profile
{
    bool large_touch_hitbox = false;
};
Profile profile;
const Profile& current() { return profile; }
} // namespace ui::page_profile
namespace ui::fonts
{
bool utf8_has_non_ascii(const char* text)
{
    for (; *text; ++text)
        if (static_cast<unsigned char>(*text) >= 0x80) return true;
    return false;
}
const lv_font_t* ui_chrome_font() { return LV_FONT_DEFAULT; }
const lv_font_t* localized_font(const lv_font_t* f) { return f; }
void apply_content_font(lv_obj_t*, const char*, const lv_font_t*) {}
} // namespace ui::fonts
bool fail_timer;
lv_timer_t* make_timer(lv_timer_cb_t cb, uint32_t ms, void* data)
{
    return fail_timer ? nullptr : lv_timer_create(cb, ms, data);
}
#define lv_timer_create make_timer
#include "notice_actual.inc"
#undef lv_timer_create

int main()
{
    using Notice = ui::SystemNotification;
    lv_init();
    auto* display = lv_display_create(320, 240);
    std::vector<uint16_t> pixels(320 * 240);
    lv_display_set_buffers(display, pixels.data(), nullptr, pixels.size() * 2, LV_DISPLAY_RENDER_MODE_FULL);
    lv_display_set_flush_cb(display, [](lv_display_t* d, const lv_area_t*, uint8_t*)
                            { lv_display_flush_ready(d); });
    auto advance = []()
    { lv_tick_inc(400); lv_timer_handler(); };
    for (int i = 0; i < 100; ++i)
    {
        ui::page_profile::profile.large_touch_hitbox = i % 2;
        Notice::show("active", 600);
        assert(Notice::isVisible());
        fail_timer = true;
        Notice::show("no timer", 600);
        assert(!Notice::isVisible());
        fail_timer = false;
        Notice::show("old", 100);
        lv_obj_clean(lv_layer_top());
        advance();
        assert(!Notice::isVisible());
        Notice::show("new", 600);
        advance();
        assert(Notice::isVisible());
        Notice::hide();
        Notice::show("replacement", 600);
        advance();
        assert(Notice::isVisible());
        advance();
        advance();
        assert(!Notice::isVisible());
        lv_obj_clean(lv_layer_top());
    }
    lv_display_delete(display);
    lv_deinit();
}
