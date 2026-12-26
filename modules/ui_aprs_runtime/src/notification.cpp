#include "ui/aprs/notification.h"
#include "ui/app_runtime.h"
#include "ui/assets/fonts/font_utils.h"
#include "ui/localization.h"
#include "ui/page/page_profile.h"
#include "ui/ui_theme.h"
#include <algorithm>
#include <cstdio>
#include <limits>
#include <string>

namespace ui::aprs
{
namespace
{
struct State
{
    ::aprs::MessageView latest;
    ::aprs::ReportReceived latest_report;
    bool report = false;
    lv_obj_t* caption = nullptr;
    lv_obj_t* root = nullptr;
    lv_obj_t* title = nullptr;
    lv_obj_t* body = nullptr;
    lv_group_t* group = nullptr;
    lv_group_t* previous = nullptr;
    std::uint32_t count = 0, opened = 0, updated = 0;
    std::uint16_t seconds = 0;
    bool pending = false, dismiss = false, previous_editing = false;
} state;
bool group_exists(lv_group_t* group)
{
    for (uint32_t i = 0; group && i < lv_group_get_count(); ++i)
        if (lv_group_by_index(i) == group) return true;
    return false;
}
void dismiss(lv_event_t* event)
{
    if (lv_event_get_code(event) == LV_EVENT_KEY)
    {
        const auto key = lv_event_get_key(event);
        if (key != LV_KEY_ESC && key != LV_KEY_BACKSPACE) return;
    }
    if (lv_tick_elaps(state.opened) >= 400) state.dismiss = true;
    lv_event_stop_bubbling(event);
    lv_event_stop_processing(event);
    if (auto* input = lv_indev_active()) lv_indev_stop_processing(input);
}
void refresh()
{
    const auto* sender = state.report ? &state.latest_report.station : std::get_if<communication::AprsStationId>(&state.latest.sender.value);
    const auto title = ::ui::i18n::format("APRS  %.*s-%u  (%u new)",
                                          sender ? static_cast<int>(sender->callsign.size) : 0,
                                          sender ? sender->callsign.bytes.data() : "", sender ? sender->ssid : 0, state.count);
    ::ui::i18n::set_label_text_raw(state.title, title.c_str());
    const std::string text = state.report ? ::aprs::reportCategoryName(state.latest_report.category) : std::string(state.latest.text.bytes.data(), state.latest.text.size);
    if (state.report) ::ui::i18n::set_label_text(state.body, text.c_str());
    else ::ui::i18n::set_content_label_text_raw(state.body, text.c_str());
    if (state.caption) ::ui::i18n::set_label_text_raw(state.caption, state.report ? ::ui::i18n::tr("Dismiss") : ::ui::i18n::tr("Dismiss (keeps unread)"));
}
} // namespace
void queue_message_notice(const ::aprs::MessageView& message, std::uint16_t seconds)
{
    const auto* sender = std::get_if<communication::AprsStationId>(&message.sender.value);
    if (!sender || sender->callsign.size > 6 || message.text.size > message.text.bytes.size()) return;
    state.latest = message;
    state.report = false;
    state.seconds = seconds;
    state.updated = lv_tick_get();
    state.pending = true;
    if (state.count != std::numeric_limits<std::uint32_t>::max()) ++state.count;
}
bool message_notice_visible() { return state.root != nullptr; }
void queue_report_notice(const ::aprs::ReportReceived& report, std::uint16_t seconds)
{
    if (report.station.callsign.size > 6 || report.category > 6) return;
    state.latest_report = report;
    state.report = true;
    state.seconds = seconds;
    state.updated = lv_tick_get();
    state.pending = true;
    if (state.count != std::numeric_limits<std::uint32_t>::max()) ++state.count;
}
void close_message_notice()
{
    const bool owns_input = state.group && lv_group_get_default() == state.group;
    if (state.root) lv_obj_delete(state.root);
    if (owns_input)
    {
        const bool restore = group_exists(state.previous);
        set_default_group(restore ? state.previous : nullptr);
        if (restore) lv_group_set_editing(state.previous, state.previous_editing);
        if (!ui_is_interruption_app_active()) ui_set_overlay_active(false);
    }
    if (state.group) lv_group_delete(state.group);
    state = {};
}
void tick_message_notice()
{
    if (state.group)
    {
        if (state.dismiss || (state.seconds && lv_tick_elaps(state.updated) >= std::uint32_t(state.seconds) * 1000))
        {
            close_message_notice();
            return;
        }
        if (!state.root || ui_is_interruption_app_active() || ui_is_transition_pending() || lv_group_get_default() != state.group)
        {
            const auto latest = state.latest;
            const auto seconds = state.seconds;
            const auto count = state.count;
            const bool report = state.report;
            const auto latest_report = state.latest_report;
            close_message_notice();
            if (report) queue_report_notice(latest_report, seconds);
            else queue_message_notice(latest, seconds);
            state.count = count;
            return;
        }
        if (state.pending)
        {
            refresh();
            state.pending = false;
        }
        return;
    }
    if (!state.pending || !lv_display_get_default() || ui_is_interruption_app_active() || ui_is_transition_pending() || ui_is_overlay_active()) return;
    state.previous = lv_group_get_default();
    state.previous_editing = state.previous && lv_group_get_editing(state.previous);
    state.group = lv_group_create();
    set_default_group(state.group);
    ui_set_overlay_active(true);
    for (auto* input = lv_indev_get_next(nullptr); input; input = lv_indev_get_next(input)) lv_indev_wait_release(input);
    state.root = lv_obj_create(lv_layer_top());
    lv_obj_add_event_cb(
        state.root, [](lv_event_t*)
        { state.root = nullptr; },
        LV_EVENT_DELETE, nullptr);
    lv_obj_remove_style_all(state.root);
    lv_obj_set_size(state.root, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(state.root, ::ui::theme::text(), 0);
    lv_obj_set_style_bg_opa(state.root, LV_OPA_40, 0);
    lv_obj_remove_flag(state.root, LV_OBJ_FLAG_SCROLLABLE);
    const int width = std::min(400, static_cast<int>(lv_display_get_horizontal_resolution(nullptr)) - 16);
    const int height = std::min(160, static_cast<int>(lv_display_get_vertical_resolution(nullptr)) - 16);
    auto* panel = lv_obj_create(state.root);
    lv_obj_set_size(panel, width, height);
    lv_obj_center(panel);
    lv_obj_remove_flag(panel, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(panel, ::ui::theme::page_bg(), 0);
    lv_obj_set_style_border_color(panel, ::ui::theme::accent(), 0);
    lv_obj_set_style_border_width(panel, 1, 0);
    lv_obj_set_style_pad_all(panel, 0, 0);
    state.title = lv_label_create(panel);
    lv_obj_set_pos(state.title, 10, 8);
    lv_obj_set_width(state.title, width - 20);
    lv_label_set_long_mode(state.title, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(state.title, ::ui::page_profile::resolve_caption_font(), 0);
    lv_obj_set_style_text_color(state.title, ::ui::theme::text_muted(), 0);
    state.body = lv_label_create(panel);
    lv_obj_set_pos(state.body, 10, 30);
    lv_obj_set_size(state.body, width - 20, height - 80);
    lv_label_set_long_mode(state.body, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_color(state.body, ::ui::theme::text(), 0);
    auto* button = lv_button_create(panel);
    lv_obj_set_pos(button, 10, height - 38);
    lv_obj_set_size(button, width - 20, 28);
    lv_obj_set_style_bg_color(button, ::ui::theme::surface(), 0);
    auto* caption = lv_label_create(button);
    state.caption = caption;
    lv_label_set_text(caption, "Dismiss (keeps unread)");
    lv_obj_set_style_text_color(caption, ::ui::theme::text(), 0);
    lv_obj_set_style_text_font(caption, ::ui::page_profile::resolve_caption_font(), 0);
    lv_obj_center(caption);
    lv_obj_add_event_cb(button, dismiss, LV_EVENT_CLICKED, nullptr);
    lv_obj_add_event_cb(button, dismiss, LV_EVENT_KEY, nullptr);
    lv_group_add_obj(state.group, button);
    lv_group_focus_obj(button);
    state.opened = state.updated = lv_tick_get();
    state.pending = false;
    refresh();
}
} // namespace ui::aprs
