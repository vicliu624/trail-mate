#include "../../modules/core_sys/include/sys/feedback_runtime.h"
#include "ui/widgets/system_notification.h"
#include <cassert>
#include <cstring>
#include <string>
#include <vector>

extern "C" const lv_image_dsc_t alert = {};
namespace ui::i18n
{
const char* tr(const char* text)
{
    return std::strstr(text, "Back") ? "translated" : text;
}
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
    sys::runtime::DefaultFeedbackPolicy policy;
    sys::runtime::NoticeIntent incoming{};
    static_assert(sizeof(incoming) <= 212, "Activation must not enlarge the shared feedback queue");
    assert(!incoming.has_activation);
    assert(policy.duration(incoming) == 1400);
    incoming.category = sys::runtime::NoticeCategory::IncomingMessage;
    assert(policy.duration(incoming) == 0);
    const auto long_utf8 = std::string(187, 'A') + "\xe6\xb5\x8b\xe8\xaf\x95";
    sys::runtime::setNoticeMessage(incoming, long_utf8.c_str());
    assert(std::string(incoming.message) == std::string(187, 'A') + "...");
    lv_display_set_resolution(display, 320, 170);
    auto* group = lv_group_create();
    lv_group_set_default(group);
    auto* button = lv_button_create(lv_screen_active());
    lv_group_add_obj(group, button);
    lv_group_focus_obj(button);
    lv_group_set_editing(group, true);
    fail_timer = true;
    Notice::show("[APRS] N0CALL-7 (+2)\nBack", 0, true);
    for (int i = 0; i < 6; ++i) advance();
    assert(Notice::isIncomingVisible());
    auto* toast = lv_obj_get_child(lv_layer_top(), -1);
    auto* label = lv_obj_get_child(toast, 1);
    assert(std::strcmp(lv_label_get_text(label), "[APRS] N0CALL-7 (+2)\nBack") == 0);
    const auto long_message = std::string("[MC] Base\n") + std::string(80, 'W');
    Notice::show(long_message.c_str(), 0, true);
    advance();
    const auto rendered = std::string(lv_label_get_text(label));
    assert(rendered.find("[MC] Base\nW") == 0 && rendered.substr(rendered.size() - 3) == "...");
    lv_point_t size{};
    lv_text_get_size(&size, rendered.c_str(), lv_obj_get_style_text_font(label, LV_PART_MAIN),
                     lv_obj_get_style_text_letter_space(label, LV_PART_MAIN), lv_obj_get_style_text_line_space(label, LV_PART_MAIN),
                     LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    assert(size.x <= lv_obj_get_content_width(label) && size.y <= lv_obj_get_content_height(toast));
    lv_obj_send_event(toast, LV_EVENT_CLICKED, nullptr);
    assert(!Notice::isIncomingVisible());
    uint32_t opened = 0;
    Notice::setIncomingAction([](void* context, uint32_t id)
                              { *static_cast<uint32_t*>(context) = id; },
                              &opened);
    Notice::show("A", 0, true, 101);
    lv_obj_send_event(toast, LV_EVENT_PRESSED, nullptr);
    Notice::show("B", 0, true, 102);
    lv_obj_send_event(toast, LV_EVENT_CLICKED, nullptr);
    assert(!opened && Notice::isIncomingVisible());
    lv_obj_send_event(toast, LV_EVENT_PRESSED, nullptr);
    lv_obj_send_event(toast, LV_EVENT_CLICKED, nullptr);
    assert(opened == 102 && !Notice::isIncomingVisible());
    assert(!Notice::activateIncoming());
    Notice::show("C", 0, true, 103);
    assert(Notice::dismissIncoming() && opened == 102);
    Notice::show("D", 0, true, 104);
    assert(Notice::activateIncoming() && opened == 104);
    Notice::setIncomingAction(nullptr, nullptr);
    advance();
    assert(!Notice::isVisible());
    fail_timer = false;
    Notice::show("[MT] Base\nHello", 0, true);
    Notice::show("Back", 3000);
    assert(!Notice::isIncomingVisible() && !Notice::dismissIncoming());
    assert(Notice::isVisible() && std::strcmp(lv_label_get_text(label), "translated") == 0);
    Notice::show("[MT] Base\nHello", 500, true);
    advance();
    assert(Notice::isIncomingVisible());
    advance();
    assert(!Notice::isIncomingVisible());
    assert(lv_group_get_default() == group && lv_group_get_focused(group) == button && lv_group_get_editing(group));
    lv_group_set_default(nullptr);
    lv_group_delete(group);
    lv_obj_clean(lv_layer_top());
    lv_display_set_resolution(display, 320, 240);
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
