#include "ui_aprs_runtime/pages.h"
#include "aprs_runtime/conversation_projection.h"
#include "aprs_runtime/settings_editor.h"
#include "platform/ui/aprs_runtime.h"
#include "src/misc/cache/instance/lv_image_cache.h"
#include "src/misc/cache/instance/lv_image_header_cache.h"
#include "ui/app_runtime.h"
#include "ui/assets/fonts/font_utils.h"
#include "ui/components/bottom_bar.h"
#include "ui/components/overlay_focus.h"
#include "ui/components/widget_styles.h"
#include "ui/localization.h"
#include "ui/page/page_profile.h"
#include "ui/runtime/ui_feedback.h"
#include "ui/screens/chat/chat_page_runtime.h"
#include "ui/support/deferred_ui_call.h"
#include "ui/ui_theme.h"
#include "ui/widgets/top_bar.h"
#include "ui_aprs_runtime/chat_adapter.h"
#include "ui_aprs_runtime/contact_adapter.h"
#include "ui_aprs_runtime/position_query.h"
#include "ui_aprs_runtime/received_summary.h"
#include "ui_aprs_runtime/station_view.h"
#include "weave/symbol_art.hpp"
#include "weave/symbols.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace ui::aprs_runtime
{
namespace
{
namespace api = ::platform::ui::aprs;
namespace styles
{
using ::ui::components::widget_styles::apply_btn_basic;
using ::ui::theme::widgets::kAccent;
using ::ui::theme::widgets::kMainPanelBg;
using ::ui::theme::widgets::kTextPrimary;
} // namespace styles
using ::aprs::runtime::SettingField;
std::uint64_t request_sequence = 100000;
void openSelectedChat();
struct Route
{
    std::string page;
    int focus = 0;
};
struct State
{
    lv_obj_t* root = nullptr;
    lv_obj_t* body = nullptr;
    lv_obj_t* footer = nullptr;
    ::ui::components::bottom_bar::Menu symbol_menu;
    lv_obj_t* input = nullptr;
    lv_obj_t* editor = nullptr;
    lv_obj_t* editor_error = nullptr;
    lv_obj_t* unit = nullptr;
    station::Setup setup;
    lv_obj_t *next_beacon = nullptr, *link_state = nullptr, *last_beacon = nullptr;
    lv_obj_t *beacon_age = nullptr, *rx_count = nullptr, *tx_count = nullptr;
    uint32_t station_updated = 0;
    lv_obj_t* received_age = nullptr;
    std::uint32_t rendered_age_second = UINT32_MAX;
    int rendered_age_locale = -1;
    lv_obj_t* radio_status = nullptr;
    lv_obj_t* radio_firmware = nullptr;
    lv_obj_t* radio_counters = nullptr;
    radio_link::Snapshot rendered_radio;
    bool rendered_radio_valid = false;
    int rendered_radio_locale = -1;
    communication::Provenance received_source;
    lv_group_t* group = nullptr;
    ::ui::components::OverlayFocus previous_focus;
    lv_timer_t* timer = nullptr;
    ::ui::widgets::TopBar top;
    ::aprs::Settings settings;
    radio_link::RadioLinkSettings radio;
    std::uint64_t revision = 0, radio_revision = 0, pending = 0;
    std::uint64_t& request = request_sequence;
    radio_link::RequestId beacon_request = 0;
    bool previous_overlay = false;
    std::string page = "aprs", notice;
    std::vector<Route> history;
    int route_focus = -1;
    std::vector<lv_obj_t*> controls;
    const SettingField* editing = nullptr;
    const SettingField* focus_field = nullptr;
    std::vector<lv_obj_t*> checks;
    std::array<radio_link::PeerObservation, 32> peers{};
    std::size_t peer_count = 0;
    radio_link::RequestId scan_request = 0;
    std::string scan_message;
    int scan_focus_index = -1;
    std::array<lv_image_dsc_t, 8> descriptors{};
    unsigned descriptor_count = 0;
    weave::protocol::SymbolTable symbol_table = weave::protocol::SymbolTable::Primary;
    std::uint16_t symbol_first = 0;
    std::uint16_t symbol_next = 0;
    bool assigned_symbols_only = false;
    std::vector<std::uint16_t> symbol_cursors;
    char symbol_code = '[', overlay = 0;
    const SettingField* symbol_field = nullptr;
    communication::AprsStationId selected;
    communication::ContactView selected_contact;
    ContactEdit edit;
    ::ui::chat::ConversationId selected_thread;
    ::ui::support::DeferredUiCall<openSelectedChat> enter_chat;
    bool has_selected_position = false;
    communication::PositionView selected_position;
};
std::unique_ptr<State> state;
bool canOpenStationChat()
{
    if (state->edit.pending()) return false;
    if (state->selected_thread.isValid()) return true; // Return to the original read-only history.
    auto* service = api::service();
    const communication::Address owner{communication::Protocol::Aprs, state->selected};
    const bool pinned = state->selected_contact.address.protocol == communication::Protocol::Aprs;
    return service && (!pinned || stationKey(state->selected_contact.address) == stationKey(owner)) &&
           canMessageStation(*service, owner, pinned);
}

void openSelectedChat()
{
    if (!state || (state->page != "contact-actions" && state->page != "node-info")) return;
    if (!canOpenStationChat())
    {
        ::ui::feedback::show_notice(::ui::i18n::tr("Chat unavailable"));
        return;
    }
    // Info opened from a historical thread retains both original SSIDs.
    // Contacts and map nodes use the current local identity.
    const auto id = state->selected_thread.isValid()
                        ? state->selected_thread
                        : chatId({{communication::Protocol::Aprs, state->settings.local_station},
                                  {communication::Protocol::Aprs, state->selected}});
    if (!id.isValid())
    {
        ::ui::feedback::show_notice(::ui::i18n::tr("Check callsign and SSID"));
        return;
    }
    ::ui::chat::ConversationRequest request{id};
    if (!state->selected_thread.isValid() && state->selected_contact.address.protocol == communication::Protocol::Aprs)
        request.peer = stationKey(state->selected_contact.address);
    close();
    if (!::chat::ui::runtime::openChat(request))
        ::ui::feedback::show_notice(::ui::i18n::tr("Chat unavailable"));
}
void requestSelectedChat(lv_event_t*)
{
    if (state && !state->enter_chat.request())
        ::ui::feedback::show_notice(::ui::i18n::tr("Not enough memory"));
}
void draw();
void back();
void activate(const SettingField*);
void go(std::string page);
void pageMenu();
void later(void (*callback)(void*), void* value = nullptr) { lv_async_call(callback, value); }
void redraw(void*)
{
    if (state) draw();
}
std::string bytes(const communication::Text<6>& value) { return {value.bytes.data(), std::min<std::size_t>(value.size, 6)}; }
std::string stationName(const communication::AprsStationId& value)
{
    auto text = bytes(value.callsign);
    if (value.ssid) text += "-" + std::to_string(value.ssid);
    return text;
}
std::string localizedReceivedSummary(const communication::Provenance& source, std::uint32_t now, bool show_age)
{
    return receivedSummary(source, now, show_age, ::ui::i18n::tr,
                           [](const char* pattern, auto... args)
                           { return ::ui::i18n::format(pattern, args...); });
}
void key(lv_event_t* e)
{
    if (!state || lv_event_get_code(e) != LV_EVENT_KEY) return;
    const auto code = lv_event_get_key(e);
    auto* target = lv_event_get_target_obj(e);
    if (lv_obj_check_type(target, &lv_dropdown_class) && lv_dropdown_is_open(target))
    {
        if (code == LV_KEY_BACKSPACE)
        {
            lv_dropdown_close(target);
            lv_event_stop_processing(e);
        }
        return;
    }
    if (code == LV_KEY_ESC || code == LV_KEY_BACKSPACE)
    {
        if (target == state->input && code == LV_KEY_BACKSPACE && lv_obj_check_type(target, &lv_textarea_class)) return;
        lv_event_stop_processing(e);
        later([](void*)
              {if(state)back(); });
    }
    else if (code == LV_KEY_UP || code == LV_KEY_DOWN)
    {
        lv_event_stop_processing(e);
        if (code == LV_KEY_UP) lv_group_focus_prev(state->group);
        else lv_group_focus_next(state->group);
        if (auto* focused = lv_group_get_focused(state->group)) lv_obj_scroll_to_view(focused, LV_ANIM_OFF);
    }
    else if ((code == 'm' || code == 'M') && !state->editor && (!state->input || lv_event_get_target_obj(e) != state->input))
    {
        lv_event_stop_processing(e);
        later([](void*)
              { if (state) pageMenu(); });
    }
}
void focusable(lv_obj_t* object)
{
    lv_group_add_obj(state->group, object);
    lv_obj_add_event_cb(object, key, static_cast<lv_event_code_t>(LV_EVENT_KEY | LV_EVENT_PREPROCESS), nullptr);
    state->controls.push_back(object);
}
lv_obj_t* createTextLabel(lv_obj_t* parent, bool tiny)
{
    auto* object = lv_label_create(parent);
    lv_label_set_long_mode(object, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_color(object, lv_color_hex(styles::kTextPrimary), 0);
    lv_obj_set_style_text_font(object, tiny ? ::ui::page_profile::resolve_caption_font() : ::ui::page_profile::resolve_body_font(), 0);
    return object;
}
lv_obj_t* label(lv_obj_t* parent, const char* english, bool tiny = false)
{
    auto* object = createTextLabel(parent, tiny);
    ::ui::i18n::set_label_text(object, english);
    return object;
}
lv_obj_t* contentLabel(lv_obj_t* parent, const char* content, bool tiny = false)
{
    auto* object = createTextLabel(parent, tiny);
    ::ui::i18n::set_content_label_text_raw(object, content);
    return object;
}
lv_obj_t* formattedLabel(lv_obj_t* parent, const char* text, bool tiny = false)
{
    auto* object = createTextLabel(parent, tiny);
    ::ui::i18n::set_label_text_raw(object, text);
    return object;
}
std::string localizedOptions(const char* options)
{
    std::string result;
    const std::string_view source(options ? options : "");
    std::size_t at = 0;
    while (at < source.size())
    {
        const auto end = source.find('\n', at);
        const auto part = source.substr(at, end == std::string_view::npos ? end : end - at);
        if (!result.empty()) result += '\n';
        const std::string key(part);
        result += ::ui::i18n::tr(key.c_str());
        if (end == std::string_view::npos) break;
        at = end + 1;
    }
    return result;
}
lv_obj_t* button(lv_obj_t* parent, const char* title, lv_event_cb_t action, void* data = nullptr, bool content = false)
{
    auto* object = lv_button_create(parent);
    lv_obj_set_width(object, LV_PCT(100));
    lv_obj_set_height(object, ::ui::page_profile::current().control_button_height);
    styles::apply_btn_basic(object);
    lv_obj_set_style_bg_color(object, lv_color_hex(styles::kAccent), LV_STATE_FOCUSED);
    lv_obj_set_style_pad_all(object, 3, 0);
    auto* text = content ? contentLabel(object, title) : label(object, title);
    lv_obj_set_width(text, LV_PCT(100));
    lv_obj_center(text);
    lv_obj_add_event_cb(object, action, LV_EVENT_CLICKED, data);
    focusable(object);
    return object;
}
void image(lv_obj_t* parent, const weave::protocol::AprsSymbol& symbol)
{
    const auto* art = weave::protocol::symbol_art(symbol);
    if (!art || state->descriptor_count == state->descriptors.size()) return;
    auto& dsc = state->descriptors[state->descriptor_count++];
    lv_image_cache_drop(&dsc);
    lv_image_header_cache_drop(&dsc);
    dsc = {};
    dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    dsc.header.cf = LV_COLOR_FORMAT_A8;
    dsc.header.w = dsc.header.h = dsc.header.stride = 24;
    dsc.data_size = 576;
    dsc.data = art->alpha;
    auto* object = lv_image_create(parent);
    lv_image_set_src(object, &dsc);
    lv_obj_set_style_image_recolor(object, lv_color_hex(0x245B50), 0);
    lv_obj_set_style_image_recolor_opa(object, LV_OPA_COVER, 0);
    if (symbol.overlay)
    {
        auto* badge = contentLabel(object, std::string(1, symbol.overlay).c_str(), true);
        lv_obj_align(badge, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
        lv_obj_set_style_bg_color(badge, lv_color_hex(0x245B50), 0);
        lv_obj_set_style_bg_opa(badge, LV_OPA_COVER, 0);
        lv_obj_set_style_text_color(badge, lv_color_white(), 0);
    }
}
void refresh()
{
    if (state->setup.active) return;
    if (auto* service = api::service()) service->settings(state->settings, state->revision);
    if (auto* radio = api::radio()) radio->settings(state->radio, state->radio_revision);
}
void submit(const ::aprs::Settings& candidate)
{
    auto* service = api::service();
    if (!service) return;
    ::aprs::SettingsIssue issue;
    const auto error = service->validateSettings(candidate, issue);
    if (error != radio_link::Error::None)
    {
        const std::string field(issue.field.bytes.data(), issue.field.size);
        if (field == "local_station")
            state->notice = candidate.local_station.ssid > 15 ? "SSID must be 0-15" : "Callsign: 1-6 uppercase letters or digits";
        else state->notice = ::ui::i18n::format("Invalid %s", ::ui::i18n::tr(state->editing ? state->editing->label : "APRS settings"));
        return;
    }
    const auto request = ++state->request;
    const auto result = service->requestSettingsReplace(request, state->revision, candidate);
    if (result.admission == radio_link::Admission::Rejected) state->notice = "Settings request rejected";
    else
    {
        state->pending = request;
        state->notice = "Saving...";
    }
}
void submitRadio()
{
    auto* radio = api::radio();
    if (!radio) return;
    const auto request = ++state->request;
    const auto result = radio->replaceSettings(request, state->radio_revision, state->radio);
    if (result.admission == radio_link::Admission::Rejected) state->notice = "Radio settings rejected";
    else
    {
        state->pending = request;
        state->notice = "Saving radio settings...";
    }
}
void go(std::string page)
{
    if (page == state->page) return;
    int focused = 0;
    for (std::size_t i = 0; i < state->controls.size(); ++i)
        if (lv_group_get_focused(state->group) == state->controls[i]) focused = static_cast<int>(i);
    const auto ancestor = std::find_if(state->history.begin(), state->history.end(),
                                       [&](const Route& route)
                                       { return route.page == page; });
    if (ancestor == state->history.end())
        state->history.push_back({state->page, focused});
    else
    {
        // Returning to an existing page unwinds its descendants. Menu cycles
        // must not retain another copy of every visited page and focus state.
        state->route_focus = ancestor->focus;
        state->history.erase(ancestor, state->history.end());
    }
    state->page = std::move(page);
    state->focus_field = nullptr;
    state->notice.clear();
    later(redraw);
}
void back()
{
    if (state->setup.active && state->pending) return;
    if (state->editor)
    {
        state->editing = nullptr;
        state->editor = nullptr;
        state->input = nullptr;
        state->notice.clear();
        draw();
        return;
    }
    if (state->page == "fixed")
    {
        if (state->setup.step != station::Setup::Step::Identity)
        {
            state->setup.step = static_cast<station::Setup::Step>(static_cast<int>(state->setup.step) - 1);
            state->notice.clear();
            state->focus_field = nullptr;
            draw();
            return;
        }
        state->setup = {};
    }
    if (state->history.empty())
    {
        close();
        return;
    }
    const auto last = state->history.back();
    state->notice.clear();
    state->history.pop_back();
    state->page = last.page;
    state->focus_field = nullptr;
    draw();
    if (last.focus < static_cast<int>(state->controls.size())) lv_group_focus_obj(state->controls[last.focus]);
}
void editorSave(lv_event_t*)
{
    const auto* field = state->editing;
    if (!field) return;
    std::string value;
    if (std::string_view(field->kind) == "choice") value = std::to_string(lv_dropdown_get_selected(state->input));
    else if (std::string_view(field->kind).substr(0, 4) == "mask")
    {
        unsigned mask = 0;
        for (std::size_t i = 0; i < state->checks.size(); ++i)
            if (lv_obj_has_state(state->checks[i], LV_STATE_CHECKED)) mask |= 1u << i;
        value = std::to_string(mask);
    }
    else value = lv_textarea_get_text(state->input);
    auto candidate = state->settings;
    auto show_error = []
    {
        if (!state->editor_error) return;
        ::ui::i18n::set_label_text(state->editor_error, state->notice.c_str());
        lv_obj_remove_flag(state->editor_error, LV_OBJ_FLAG_HIDDEN);
        lv_obj_scroll_to_view(state->editor_error, LV_ANIM_OFF);
    };
    const std::string_view key(field->key);
    if (state->unit)
    {
        const bool age = key == "position.maximum_fix_age_ms";
        std::uint32_t milliseconds = 0;
        if (!parseDuration(value, static_cast<DurationUnit>(lv_dropdown_get_selected(state->unit)), milliseconds,
                           age ? 1u : 30000u, age ? 0x7fffffffu : 3600000u))
        {
            state->notice = age ? "Invalid value" : "Interval: 30 s to 1 h";
            show_error();
            return;
        }
        value = std::to_string(milliseconds);
    }
    if (!field->write || !field->write(candidate, value))
    {
        state->notice = "Invalid value";
        show_error();
        return;
    }
    if ((key == "position.manual.latitude" && std::abs(candidate.position.manual.latitude) > 90) ||
        (key == "position.manual.longitude" && std::abs(candidate.position.manual.longitude) > 180))
    {
        state->notice = "Invalid value";
        show_error();
        return;
    }
    if (state->setup.active)
    {
        if (key == "position.manual.latitude") state->setup.latitude = true;
        if (key == "position.manual.longitude") state->setup.longitude = true;
        candidate.position.manual.configured = state->setup.latitude && state->setup.longitude;
        state->settings = candidate;
        state->notice.clear();
    }
    else submit(candidate);
    if (state->pending || state->setup.active)
    {
        state->editor = nullptr;
        state->editing = nullptr;
        state->input = nullptr;
        state->unit = nullptr;
        later(redraw);
    }
    else show_error();
}
lv_obj_t* optionPicker(lv_obj_t* parent, const std::string& options, uint32_t index)
{
    auto* picker = lv_dropdown_create(parent);
    lv_dropdown_set_options(picker, options.c_str());
    lv_dropdown_set_selected(picker, index);
    ::ui::fonts::apply_localized_font(picker, options.c_str(), ::ui::page_profile::resolve_body_font());
    lv_obj_set_style_pad_all(picker, 3, 0);
    lv_obj_set_style_bg_color(picker, ::ui::theme::surface(), 0);
    lv_obj_set_style_text_color(picker, ::ui::theme::text(), 0);
    lv_obj_set_style_border_color(picker, ::ui::theme::border(), 0);
    lv_obj_add_event_cb(
        picker, [](lv_event_t* event)
        {
            auto* box = lv_event_get_target_obj(event);
            auto* list = lv_dropdown_get_list(box);
            if (!list) return;
            ::ui::fonts::apply_localized_font(list, lv_dropdown_get_options(box), ::ui::page_profile::resolve_body_font());
            lv_obj_set_style_text_font(list, lv_obj_get_style_text_font(box, LV_PART_MAIN), LV_PART_SELECTED);
            lv_obj_set_style_bg_color(list, ::ui::theme::surface(), 0);
            lv_obj_set_style_text_color(list, ::ui::theme::text(), 0);
            lv_obj_set_style_border_color(list, ::ui::theme::border(), 0);
            lv_obj_set_style_bg_color(list, ::ui::theme::accent(), LV_PART_SELECTED);
            const auto selected = lv_style_selector_t(LV_PART_SELECTED) | lv_style_selector_t(LV_STATE_CHECKED);
            lv_obj_set_style_bg_color(list, ::ui::theme::accent(), selected);
            lv_obj_set_style_text_color(list, ::ui::theme::text(), selected);
            lv_obj_set_style_text_color(list, ::ui::theme::text(), LV_PART_SELECTED); },
        LV_EVENT_READY, nullptr);
    focusable(picker);
    return picker;
}
void edit(const SettingField* field)
{
    state->editing = field;
    state->focus_field = field;
    lv_group_remove_all_objs(state->group);
    state->controls.clear();
    state->editor = lv_obj_create(state->root);
    // Don't leave partially visible footer actions behind a modal editor.
    lv_obj_add_flag(state->footer, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(state->body, LV_OBJ_FLAG_HIDDEN);
    const auto top = ::ui::page_profile::current().top_bar_height;
    lv_obj_set_size(state->editor, LV_PCT(96), lv_obj_get_height(state->root) - top - 4);
    lv_obj_align(state->editor, LV_ALIGN_TOP_MID, 0, top + 2);
    lv_obj_set_style_bg_color(state->editor, lv_color_hex(styles::kMainPanelBg), 0);
    lv_obj_set_style_pad_all(state->editor, 5, 0);
    lv_obj_set_flex_flow(state->editor, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(state->editor, 3, 0);
    const auto* duration = station::durationTitle(field->key);
    const bool privacy = std::string_view(field->key) == "beacon.ambiguity";
    label(state->editor, duration ? duration : field->label);
    auto value = field->read ? field->read(state->settings) : std::string();
    if (state->setup.active && ((!state->setup.latitude && std::string_view(field->key) == "position.manual.latitude") ||
                                (!state->setup.longitude && std::string_view(field->key) == "position.manual.longitude"))) value.clear();
    if (std::string_view(field->kind) == "choice")
    {
        const auto options = privacy ? station::privacyOptions() : localizedOptions(field->options);
        state->input = optionPicker(state->editor, options, static_cast<std::uint32_t>(std::strtoul(value.c_str(), nullptr, 10)));
        lv_obj_set_size(state->input, LV_PCT(100), 26);
        if (privacy)
        {
            auto* hint = label(state->editor, "Area height, not a privacy guarantee.", true);
            lv_obj_set_width(hint, LV_PCT(100));
            lv_label_set_long_mode(hint, LV_LABEL_LONG_WRAP);
        }
    }
    else if (std::string_view(field->kind).substr(0, 4) == "mask")
    {
        auto* list = lv_obj_create(state->editor);
        lv_obj_set_width(list, LV_PCT(100));
        lv_obj_set_height(list, 45);
        lv_obj_set_flex_grow(list, 1);
        lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_pad_all(list, 1, 0);
        state->checks.clear();
        std::string options(field->options);
        std::size_t at = 0;
        const auto mask = std::strtoul(value.c_str(), nullptr, 10);
        while (at < options.size())
        {
            const auto end = options.find('\n', at);
            const auto name = options.substr(at, end == std::string::npos ? end : end - at);
            auto* check = lv_checkbox_create(list);
            const char* translated = ::ui::i18n::tr(name.c_str());
            lv_checkbox_set_text(check, translated);
            ::ui::fonts::apply_localized_font(check, translated, ::ui::page_profile::resolve_body_font());
            if (mask & (1u << state->checks.size())) lv_obj_add_state(check, LV_STATE_CHECKED);
            focusable(check);
            state->checks.push_back(check);
            if (end == std::string::npos) break;
            at = end + 1;
        }
    }
    else
    {
        auto* parent = state->editor;
        if (duration)
        {
            parent = lv_obj_create(state->editor);
            lv_obj_remove_style_all(parent);
            lv_obj_set_size(parent, LV_PCT(100), 28);
            lv_obj_set_flex_flow(parent, LV_FLEX_FLOW_ROW);
            lv_obj_set_style_pad_column(parent, 4, 0);
            lv_obj_remove_flag(parent, LV_OBJ_FLAG_SCROLLABLE);
        }
        state->input = lv_textarea_create(parent);
        lv_obj_set_size(state->input, duration ? LV_PCT(49) : LV_PCT(100), 26);
        lv_textarea_set_one_line(state->input, true);
        lv_obj_set_style_pad_ver(state->input, 3, 0);
        focusable(state->input);
        if (duration)
        {
            const auto parts = durationEdit(static_cast<std::uint32_t>(std::strtoul(value.c_str(), nullptr, 10)));
            lv_textarea_set_max_length(state->input, 11);
            lv_textarea_set_accepted_chars(state->input, "0123456789.");
            lv_textarea_set_text(state->input, parts.value.c_str());
            state->unit = optionPicker(parent, localizedOptions("Seconds\nMinutes\nHours"), static_cast<uint32_t>(parts.unit));
            lv_obj_set_size(state->unit, 0, 26);
            lv_obj_set_flex_grow(state->unit, 1);
        }
        else lv_textarea_set_text(state->input, value.c_str());
    }
    state->editor_error = label(state->editor, "", true);
    lv_obj_set_width(state->editor_error, LV_PCT(100));
    lv_label_set_long_mode(state->editor_error, LV_LABEL_LONG_WRAP);
    lv_obj_add_flag(state->editor_error, LV_OBJ_FLAG_HIDDEN);
    button(state->editor, "Save", editorSave);
    button(state->editor, "Cancel", [](lv_event_t*)
           { later([](void*)
                   {if(state)back(); }); });
    if (!state->controls.empty()) lv_group_focus_obj(state->controls.front());
}
const char* phaseName(radio_link::Phase phase)
{
    switch (phase)
    {
    case radio_link::Phase::Disabled:
        return ::ui::i18n::tr("Disabled");
    case radio_link::Phase::Scanning:
        return ::ui::i18n::tr("Scanning");
    case radio_link::Phase::Suspended:
        return ::ui::i18n::tr("Paused");
    case radio_link::Phase::Connecting:
        return ::ui::i18n::tr("Connecting");
    case radio_link::Phase::Discovering:
        return ::ui::i18n::tr("Discovering");
    case radio_link::Phase::AwaitingTime:
        return ::ui::i18n::tr("Accepted UTC required");
    case radio_link::Phase::Handshaking:
        return ::ui::i18n::tr("Handshaking");
    case radio_link::Phase::ForwardingRequested:
        return ::ui::i18n::tr("Forwarding requested");
    case radio_link::Phase::Receiving:
        return ::ui::i18n::tr("Receiving");
    case radio_link::Phase::Fault:
        return ::ui::i18n::tr("Connection error");
    case radio_link::Phase::Stopping:
        return ::ui::i18n::tr("Stopping");
    case radio_link::Phase::Idle:
        return ::ui::i18n::tr("Disconnected");
    default:
        return ::ui::i18n::tr("Backend unavailable");
    }
}
std::string radioValue(std::string_view key)
{
    if (key == "radio.enabled") return state->radio.enabled ? "ON" : "OFF";
    if (key == "radio.peer.adapter_id") return "UV-K10 Pro";
    if (key == "radio.reconnect_selected_peer") return state->radio.reconnect_selected_peer ? "ON" : "OFF";
    if (key == "radio.peer")
    {
        if (!state->radio.peer.selected) return std::string(::ui::i18n::tr("Not configured")) + " >";
        char mac[18];
        const auto& p = state->radio.peer;
        std::snprintf(mac, sizeof(mac), "%02X:%02X:%02X:%02X:%02X:%02X", p.address[0], p.address[1], p.address[2], p.address[3], p.address[4], p.address[5]);
        return mac;
    }
    if (key == "radio.connect")
    {
        radio_link::Snapshot snapshot;
        api::radio()->snapshot(snapshot);
        state->rendered_radio = snapshot;
        state->rendered_radio_valid = true;
        state->rendered_radio_locale = ::ui::i18n::current_locale_index();
        return phaseName(snapshot.phase);
    }
    return key == "radio.clock_policy" ? ::ui::i18n::tr("Auto") : ">";
}
const char* scanMessage(const radio_link::DiscoverySnapshot& discovery)
{
    if (!state->scan_request) return ::ui::i18n::tr("Scan request rejected; try again");
    if (discovery.operation != state->scan_request) return ::ui::i18n::tr("Starting scan...");
    if (discovery.active) return ::ui::i18n::tr("Scanning... select your K10 Pro");
    if (discovery.error == radio_link::Error::BackendUnavailable) return ::ui::i18n::tr("Bluetooth unavailable");
    if (discovery.error == radio_link::Error::Busy) return ::ui::i18n::tr("Radio busy; try again");
    if (discovery.error != radio_link::Error::None) return ::ui::i18n::tr("Bluetooth scan failed");
    return discovery.complete ? ::ui::i18n::tr("No radios found") : ::ui::i18n::tr("Starting scan...");
}
void startScan()
{
    auto* control = api::radio();
    const auto request = ++state->request;
    const auto result = control ? control->scan(request, 10000) : radio_link::SubmitResult{};
    state->scan_request = result.admission == radio_link::Admission::Rejected ? 0 : request;
    state->peer_count = 0;
    state->scan_focus_index = -1;
    if (state->page != "scan") go("scan");
    else later(redraw);
}
void activate(const SettingField* field)
{
    state->focus_field = field;
    if (state->pending)
    {
        state->notice = "Wait for the settings commit";
        return;
    }
    if (field->target[0])
    {
        go(field->target);
        return;
    }
    const std::string_view key(field->key), kind(field->kind);
    if (key.substr(0, 6) == "radio.")
    {
        auto* radio = api::radio();
        if (!radio) return;
        if (key == "radio.enabled")
        {
            state->radio.enabled = !state->radio.enabled;
            submitRadio();
        }
        else if (key == "radio.reconnect_selected_peer")
        {
            state->radio.reconnect_selected_peer = !state->radio.reconnect_selected_peer;
            if (!state->setup.active) submitRadio();
        }
        else if (key == "radio.peer")
        {
            startScan();
            return;
        }
        else if (key == "radio.connect")
        {
            radio_link::Snapshot snapshot;
            radio->snapshot(snapshot);
            if (snapshot.phase == radio_link::Phase::Receiving || snapshot.phase == radio_link::Phase::ForwardingRequested || snapshot.phase == radio_link::Phase::Connecting) radio->disconnect(++state->request);
            else if (!state->radio.enabled) state->notice = "Enable the radio adapter first";
            else radio->connect(++state->request);
        }
        else if (key == "radio.diagnostics")
        {
            go("diagnostics");
            return;
        }
        later(redraw);
        return;
    }
    if (field->read_only)
    {
        state->notice = "Unavailable in radio-only delivery";
        return;
    }
    if (kind == "toggle" || kind == "tx" || kind == "auto")
    {
        auto candidate = state->settings;
        field->write(candidate, field->read(candidate) == "ON" ? "OFF" : "ON");
        if (state->setup.active) state->settings = candidate;
        else submit(candidate);
        later(redraw);
        return;
    }
    if (kind == "symbol")
    {
        state->symbol_field = field;
        state->symbol_first = 0;
        state->symbol_table = weave::protocol::SymbolTable::Primary;
        go("symbols-browser");
        return;
    }
    edit(field);
}
static void orderRadioPeers(radio_link::PeerObservation* peers, std::size_t count)
{
    const auto rank = [](const auto& row)
    {
        const auto& selected = state->radio.peer;
        if (selected.selected && row.peer.address == selected.address && row.peer.address_type == selected.address_type) return 0;
        const std::string_view name(row.advertised_name.bytes.data(), row.advertised_name.size);
        if (name.starts_with("UV-K10") || name.starts_with("K10Pro")) return 1;
        return name.empty() ? 3 : 2;
    };
    for (std::size_t i = 1; i < count; ++i)
    {
        const auto row = peers[i];
        const int priority = rank(row);
        auto j = i;
        while (j && rank(peers[j - 1]) > priority)
        {
            peers[j] = peers[j - 1];
            --j;
        }
        peers[j] = row;
    }
}

void pageMenuChanged(void*, bool open)
{
    if (!state) return;
    lv_group_remove_all_objs(state->group);
    if (open)
    {
        auto* panel = state->symbol_menu.content();
        for (uint32_t i = 0; i < lv_obj_get_child_count(panel); ++i)
        {
            auto* item = lv_obj_get_child(panel, i);
            if (!lv_obj_has_state(item, LV_STATE_DISABLED)) lv_group_add_obj(state->group, item);
        }
        if (auto* first = lv_group_get_obj_by_index(state->group, 0)) lv_group_focus_obj(first);
    }
    else
    {
        for (auto* control : state->controls) lv_group_add_obj(state->group, control);
        lv_group_focus_obj(state->symbol_menu.button());
    }
}
void drawField(const SettingField& field, lv_obj_t*& restore_focus)
{

    const std::string_view key(field.key);
    const std::string_view kind(field.kind);
    bool formatted_value = key == "radio.connect" || key == "radio.clock_policy" ||
                           (key == "radio.peer" && !state->radio.peer.selected);
    auto value = field.target[0] ? std::string("> ") : key.substr(0, 6) == "radio." ? radioValue(key)
                                                   : field.read                     ? field.read(state->settings)
                                                                                    : std::string();
    const char* duration = station::durationTitle(key);
    if (duration)
    {
        value = formatDuration(static_cast<std::uint32_t>(std::strtoul(value.c_str(), nullptr, 10)), ::ui::i18n::format);
        formatted_value = true;
    }
    else if (key == "beacon.ambiguity")
    {
        value = station::privacy(state->settings.beacon.ambiguity);
        formatted_value = true;
    }
    else if (state->setup.active && ((key == "position.manual.latitude" && !state->setup.latitude) ||
                                     (key == "position.manual.longitude" && !state->setup.longitude)))
        value.clear();
    else if (std::string_view(field.kind) == "choice" && !value.empty())
    {
        const auto selected = std::strtoul(value.c_str(), nullptr, 10);
        std::string options(field.options);
        std::size_t at = 0;
        for (unsigned n = 0; n < selected && at != std::string::npos; ++n)
        {
            at = options.find('\n', at);
            if (at != std::string::npos) ++at;
        }
        if (at != std::string::npos) value = options.substr(at, options.find('\n', at) - at);
    }
    if (std::string_view(field.kind).substr(0, 4) == "mask")
    {
        const std::string options(field.options);
        const auto total = options.empty() ? 0u : 1u + static_cast<unsigned>(std::count(options.begin(), options.end(), '\n'));
        const auto mask = std::strtoul(value.c_str(), nullptr, 10);
        unsigned selected = 0;
        for (unsigned bit = 0; bit < total && bit < 32; ++bit)
            if (mask & (1ul << bit)) ++selected;
        value = selected == 0 ? ::ui::i18n::tr("None") : selected == total ? ::ui::i18n::tr("All")
                                                                           : ::ui::i18n::format("%u selected", selected);
        formatted_value = true;
    }
    const auto* caption = duration ? duration : state->setup.active && kind == "symbol" ? "Edit symbol"
                                                                                        : field.label;
    auto* row = button(
        state->body, caption, [](lv_event_t* e)
        { activate(static_cast<const SettingField*>(lv_event_get_user_data(e))); },
        const_cast<SettingField*>(&field));
    if (state->focus_field == &field) restore_focus = row;
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(row, 3, 0);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    auto* name = lv_obj_get_child(row, 0);
    lv_obj_set_width(name, LV_PCT(53));
    const bool ui_value = field.target[0] || kind == "choice" || kind == "toggle" || kind == "tx" || kind == "auto" ||
                          (key.substr(0, 6) == "radio." && key != "radio.peer.adapter_id" && !(key == "radio.peer" && state->radio.peer.selected)) ||
                          key == "internet.enabled" || key == "internet.gateway_rx" || key == "internet.gateway_tx";
    auto* current = value.empty()     ? label(row, "Not configured", true)
                    : formatted_value ? formattedLabel(row, value.c_str(), true)
                    : ui_value        ? label(row, value.c_str(), true)
                                      : contentLabel(row, value.c_str(), true);
    if (key == "radio.connect") state->radio_status = current;
    lv_obj_set_width(current, 0);
    lv_obj_set_flex_grow(current, 1);
    lv_obj_set_style_text_align(current, LV_TEXT_ALIGN_RIGHT, 0);
    if (std::string_view(field.kind) == "symbol")
    {
        weave::protocol::AprsSymbol symbol;
        const auto code = field.read(state->settings);
        if (code.size() == 2) weave::protocol::decode_symbol(code[0], code[1], symbol);
        lv_obj_set_height(row, 28);
        lv_obj_set_style_pad_all(row, 1, 0);
        lv_obj_set_width(name, LV_PCT(55));
        lv_obj_set_flex_grow(current, 0);
        lv_obj_set_width(current, LV_PCT(28));
        if (state->setup.active)
        {
            lv_obj_set_width(name, LV_PCT(42));
            lv_obj_set_width(current, LV_PCT(44));
            ::ui::i18n::set_label_text(current, std::string(weave::protocol::symbol_name(symbol)).c_str());
        }
        image(row, symbol);
        if (lv_obj_get_child_count(row) > 2) lv_obj_move_to_index(lv_obj_get_child(row, 2), 0);
    }
}
using SetupStep = station::Setup::Step;

void pageMenu()
{
    if (state->editor || state->pending) return;
    if (state->symbol_menu.content()) state->symbol_menu.toggle();
    else if (state->setup.active && state->page == "symbol-confirm") go("symbols-browser");
    else if (!state->setup.active) go("aprs");
}

void setupStart(lv_event_t*)
{
    if (state->pending || state->setup.active) return;
    refresh();
    state->setup.start(state->settings, state->radio.reconnect_selected_peer);
    go("fixed");
}

void setupCancel(lv_event_t*)
{
    if (state->pending || !state->setup.active) return;
    state->setup = {};
    later([](void*)
          { if (state && state->page == "fixed") back(); });
}

bool setupValid()
{
    const auto& config = state->settings;
    if (!config.local_station.callsign.size || config.local_station.ssid > 15)
    {
        state->notice = "Check callsign and SSID";
        return false;
    }
    if (state->setup.step != SetupStep::Identity && !config.position.manual.configured)
    {
        state->notice = "Enter both coordinates.";
        return false;
    }
    ::aprs::SettingsIssue issue;
    auto* service = api::service();
    if (!service || service->validateSettings(config, issue) != radio_link::Error::None)
    {
        const std::string_view field(issue.field.bytes.data(), issue.field.size);
        if (field == "local_station") state->notice = "Check callsign and SSID";
        else state->notice = "Invalid value";
        return false;
    }
    return true;
}

void advanceSetup(lv_event_t*)
{
    if (state->pending || !state->setup.active) return;
    state->notice.clear();
    state->focus_field = nullptr;
    if (setupValid())
    {
        auto& wizard = state->setup;
        if (wizard.step != SetupStep::Review)
            wizard.step = static_cast<SetupStep>(static_cast<unsigned>(wizard.step) + 1);
        else if (wizard.original_reconnect != state->radio.reconnect_selected_peer)
        {
            // These stores have independent revisions. Never enable RF after
            // a rejected radio change, and report a partial save explicitly.
            if (!api::radio()) state->notice = "Radio unavailable";
            else
            {
                submitRadio();
                wizard.saving_radio = state->pending != 0;
            }
        }
        else submit(state->settings);
    }
    later(redraw);
}

void stationMenu(lv_obj_t* anchor)
{
    auto* menu = lv_obj_create(state->root);
    lv_obj_set_width(menu, LV_SIZE_CONTENT);
    using ::ui::components::bottom_bar::add_button;
    if (state->setup.active)
    {
        if (state->setup.step != SetupStep::Identity)
            add_button(menu, "Previous", [](lv_event_t*)
                       { later([](void*)
                               { if (state) back(); }); });
        add_button(menu, "Cancel", setupCancel);
    }
    else
    {
        if (state->page != "station")
            add_button(menu, "Station status", [](lv_event_t*)
                       { go("station"); });
        add_button(menu, "Fixed station setup", setupStart);
        if (state->page != "beacon")
            add_button(menu, "Beacon", [](lv_event_t*)
                       { go("beacon"); });
        add_button(menu, "Radio connection", [](lv_event_t*)
                   { go("radio"); });
        if (state->page != "aprs")
            add_button(menu, "APRS settings", [](lv_event_t*)
                       { go("aprs"); });
    }
    state->symbol_menu.init(state->root, anchor, menu, pageMenuChanged, nullptr, {false, true});
}

lv_obj_t* stationRow(const char* name, const std::string& value, lv_event_cb_t action = nullptr)
{
    auto* row = action ? button(state->body, name, action) : lv_obj_create(state->body);
    if (!action)
    {
        lv_obj_remove_style_all(row);
        lv_obj_set_size(row, LV_PCT(100), lv_font_get_line_height(::ui::page_profile::resolve_body_font()) + 6);
        lv_obj_set_style_pad_hor(row, 4, 0);
        lv_obj_set_style_bg_color(row, lv_color_hex(styles::kAccent), LV_STATE_FOCUSED);
        lv_obj_set_style_bg_opa(row, LV_OPA_COVER, LV_STATE_FOCUSED);
        lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);
        label(row, name, true);
        focusable(row);
    }
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(row, 3, 0);
    lv_obj_set_width(lv_obj_get_child(row, 0), LV_PCT(42));
    auto* text = formattedLabel(row, value.c_str(), true);
    lv_obj_set_width(text, 0);
    lv_obj_set_flex_grow(text, 1);
    lv_obj_set_style_text_align(text, LV_TEXT_ALIGN_RIGHT, 0);
    return text;
}

void stationHint(const char* key)
{
    auto* hint = label(state->body, key, true);
    lv_obj_set_width(hint, LV_PCT(100));
    lv_label_set_long_mode(hint, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_pad_all(hint, 3, 0);
    lv_obj_set_style_text_color(hint, ::ui::theme::text(), 0);
}

void updateStation()
{
    using namespace ::ui::i18n;
    ::aprs::Snapshot current;
    api::service()->snapshot(current);
    state->station_updated = lv_tick_get();
    auto update = [](lv_obj_t* target, const std::string& text)
    {
        if (target && text != lv_label_get_text(target)) ::ui::i18n::set_label_text_raw(target, text.c_str());
    };
    const auto& b = current.beacon;
    if (b.state == ::aprs::BeaconState::Manual && state->settings.beacon.automatic_enabled)
        update(state->next_beacon, tr("Manual"));
    else update(state->next_beacon, station::next(b));
    if (state->page != "station") return;
    radio_link::Snapshot radio;
    if (auto* control = api::radio()) control->snapshot(radio);
    update(state->link_state, phaseName(radio.phase));
    update(state->last_beacon, station::last(b));
    update(state->beacon_age, b.has_last_tx ? receivedAge(b.last_tx_age_ms / 1000, true, tr, format) : "-");
    update(state->rx_count, std::to_string(current.received_packets));
    update(state->tx_count, std::to_string(b.accepted_count));
}

void drawStation()
{
    const auto& c = state->settings;
    const auto name = stationName(c.local_station);
    stationRow("Callsign", name.empty() ? ::ui::i18n::tr("Not configured") : name, [](lv_event_t*)
               { go("identity"); });
    state->link_state = stationRow("Radio", "", [](lv_event_t*)
                                   { go("radio"); });
    state->next_beacon = stationRow("Next beacon", "", [](lv_event_t*)
                                    {
        ::aprs::Snapshot snapshot;
        api::service()->snapshot(snapshot);
        switch (snapshot.beacon.state)
        {
        case ::aprs::BeaconState::Disabled:
        case ::aprs::BeaconState::TxDisabled: go("identity"); break;
        case ::aprs::BeaconState::RadioUnavailable: go("radio"); break;
        case ::aprs::BeaconState::WaitingPosition: go("position"); break;
        default: go("beacon"); break;
        } });
    state->last_beacon = stationRow("Last beacon", "");
    state->beacon_age = stationRow("Time", "");
    stationRow("Position source", station::source(c.position), [](lv_event_t*)
               { go("position"); });
    stationRow("Mode", ::ui::i18n::tr(c.beacon.mode == ::aprs::BeaconMode::Timed ? "Timed" : c.beacon.mode == ::aprs::BeaconMode::Smart ? "Smart"
                                                                                                                                        : "Manual"),
               [](lv_event_t*)
               { go("beacon"); });
    if (c.beacon.mode == ::aprs::BeaconMode::Timed)
        stationRow("Timed interval", formatDuration(c.beacon.interval_ms, ::ui::i18n::format), [](lv_event_t*)
                   { go("beacon"); });
    stationRow("Position ambiguity", station::privacy(c.beacon.ambiguity), [](lv_event_t*)
               { go("beacon"); });
    stationRow("RF transmit", ::ui::i18n::tr(c.radio_tx_permitted ? "ON" : "OFF"), [](lv_event_t*)
               { go("identity"); });
    stationRow("Auto reconnect", state->radio.reconnect_selected_peer ? ::ui::i18n::tr("ON") : ::ui::i18n::tr("OFF"), [](lv_event_t*)
               { go("radio"); });
    state->rx_count = stationRow("Packets received", "");
    state->tx_count = stationRow("Beacons accepted", "");
    updateStation();
}

const SettingField* fieldByKey(std::string_view key)
{
    std::size_t count = 0;
    const auto* fields = ::aprs::runtime::settingsFields(count);
    for (std::size_t i = 0; i < count; ++i)
        if (key == fields[i].key) return &fields[i];
    return nullptr;
}

void drawSetup(std::string& title, lv_obj_t*& restore_focus)
{
    auto row = [&](std::string_view key)
    {
        if (auto* field = fieldByKey(key)) drawField(*field, restore_focus);
    };
    const auto& c = state->settings;
    switch (state->setup.step)
    {
    case SetupStep::Identity:
        title = "1/4 Identity";
        row("enabled");
        row("local_station.callsign");
        row("local_station.ssid");
        row("symbols[" + std::to_string(c.selected_symbol) + "]");
        break;
    case SetupStep::Location:
        title = "2/4 Fixed position";
        row("position.manual.latitude");
        row("position.manual.longitude");
        row("beacon.ambiguity");
        stationHint("Anyone in range can receive this position.");
        stationHint("Area height, not a privacy guarantee.");
        break;
    case SetupStep::Radio:
        title = "3/4 Beacon & radio";
        row("beacon.interval_ms");
        row("beacon.automatic_enabled");
        row("radio_tx_permitted");
        row("radio.reconnect_selected_peer");
        stationRow("Selected device", state->radio.peer.selected ? radioValue("radio.peer") : ::ui::i18n::tr("Not configured"));
        if (!state->radio.enabled) stationHint("Enable the radio adapter first");
        stationHint("Timed beacons use the manual position.");
        break;
    case SetupStep::Review:
    {
        title = "4/4 Review";
        const auto flag = [](bool enabled)
        { return enabled ? ::ui::i18n::tr("ON") : ::ui::i18n::tr("OFF"); };
        const auto& location = c.position.manual;
        char coordinates[48];
        std::snprintf(coordinates, sizeof(coordinates), "%.6f, %.6f", location.latitude, location.longitude);
        stationRow("Callsign", stationName(c.local_station));
        stationRow("Manual position", coordinates);
        stationRow("Position ambiguity", station::privacy(c.beacon.ambiguity));
        stationHint("Anyone in range can receive this position.");
        weave::protocol::AprsSymbol symbol;
        const auto code = c.symbols[c.selected_symbol];
        if (weave::protocol::decode_symbol(code[0], code[1], symbol))
            stationRow("Active symbol", ::ui::i18n::tr(std::string(weave::protocol::symbol_name(symbol)).c_str()));
        stationRow("APRS", flag(c.enabled));
        stationRow("Timed interval", formatDuration(c.beacon.interval_ms, ::ui::i18n::format));
        stationRow("Automatic beacon", flag(c.beacon.automatic_enabled));
        stationRow("RF transmit", flag(c.radio_tx_permitted));
        stationRow("Auto reconnect", flag(state->radio.reconnect_selected_peer));
        stationRow("Selected device", state->radio.peer.selected ? radioValue("radio.peer") : ::ui::i18n::tr("Not configured"));
        if (!c.enabled) stationHint("APRS off");
        else if (!c.radio_tx_permitted) stationHint("RF transmit off");
        else if (!c.beacon.automatic_enabled) stationHint("Automatic beacon off");
        else if (!state->radio.enabled || !state->radio.peer.selected) stationHint("Waiting for radio");
        button(state->body, "Apply settings", advanceSetup);
        return;
    }
    }
}

void editContact(ContactEdit::Field field)
{
    if (!state || state->page != "contact-actions" || state->edit.pending()) return;
    auto* service = api::service();
    state->notice = service && state->edit.begin(*service, state->selected_contact, field, ++state->request)
                        ? "Updating contact..."
                        : "Contact save failed";
    later(redraw);
}

void draw()
{
    if (!state) return;
    refresh();
    state->symbol_menu.reset();
    lv_group_remove_all_objs(state->group);
    state->controls.clear();
    state->editor = nullptr;
    state->input = nullptr;
    state->unit = nullptr;
    state->editor_error = nullptr;
    state->received_age = nullptr;
    state->rendered_age_second = UINT32_MAX;
    state->radio_status = state->radio_firmware = state->radio_counters = nullptr;
    state->next_beacon = state->link_state = state->last_beacon = nullptr;
    state->beacon_age = state->rx_count = state->tx_count = nullptr;
    state->rendered_radio_valid = false;
    state->descriptor_count = 0;
    lv_obj_clean(state->root);
    const auto& profile = ::ui::page_profile::current();
    const auto width = lv_obj_get_width(state->root), height = lv_obj_get_height(state->root);
    auto* header = lv_obj_create(state->root);
    lv_obj_set_pos(header, 0, 0);
    lv_obj_set_size(header, width, profile.top_bar_height);
    lv_obj_set_style_pad_all(header, 0, 0);
    lv_obj_set_style_border_width(header, 0, 0);
    state->top = {};
    ::ui::widgets::TopBarConfig top;
    top.height = profile.top_bar_height;
    top.page_help = false;
    ::ui::widgets::top_bar_init(state->top, header, top);
    ::ui::widgets::top_bar_set_back_callback(
        state->top, [](void*)
        { later([](void*)
                {if(state)back(); }); },
        nullptr);
    focusable(state->top.back_btn);
    state->body = lv_obj_create(state->root);
    lv_obj_set_pos(state->body, 0, profile.top_bar_height + 2);
    lv_obj_set_size(state->body, width, height - profile.top_bar_height - 28);
    lv_obj_set_style_pad_all(state->body, 2, 0);
    // The auto scrollbar is drawn over the right edge, so reserve its width
    // rather than letting right-aligned setting values sit underneath it.
    lv_obj_set_style_pad_right(state->body, 2 + std::max<int>(0, lv_obj_get_style_width(state->body, LV_PART_SCROLLBAR)), 0);
    lv_obj_set_style_pad_row(state->body, 2, 0);
    lv_obj_set_style_border_width(state->body, 0, 0);
    lv_obj_set_style_bg_opa(state->body, LV_OPA_TRANSP, 0);
    lv_obj_set_flex_flow(state->body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scrollbar_mode(state->body, LV_SCROLLBAR_MODE_AUTO);
    state->footer = ::ui::components::bottom_bar::create(state->root);
    lv_obj_set_pos(state->footer, 0, height - ::ui::components::bottom_bar::kHeight);
    auto* done = ::ui::components::bottom_bar::add_button(state->footer, "Back", [](lv_event_t*)
                                                          { later([](void*)
                                                                  {if(state)back(); }); });
    focusable(done);
    if (state->page == "fixed" && state->setup.step != SetupStep::Review)
    {
        auto* next = ::ui::components::bottom_bar::add_button(state->footer, state->setup.step == SetupStep::Radio ? "Review" : "Next", advanceSetup);
        focusable(next);
    }
    auto* categories = ::ui::components::bottom_bar::add_button(state->footer, "Menu", [](lv_event_t*)
                                                                { pageMenu(); });
    focusable(categories);
    std::string title = "APRS";
    lv_obj_t* restore_focus = nullptr;
    if (!state->notice.empty())
    {
        auto* notice = label(state->root, state->notice.c_str(), true);
        lv_obj_set_pos(notice, 3, profile.top_bar_height + 2);
        lv_obj_set_width(notice, width - 6);
        lv_label_set_long_mode(notice, LV_LABEL_LONG_WRAP);
        lv_obj_update_layout(notice);
        const int notice_height = lv_obj_get_height(notice) + 2;
        lv_obj_set_y(state->body, profile.top_bar_height + 2 + notice_height);
        lv_obj_set_height(state->body, std::max(1, static_cast<int>(height - profile.top_bar_height - 28) - notice_height));
    }
    if (state->page == "station")
    {
        title = "Station status";
        drawStation();
        stationMenu(categories);
    }
    else if (state->page == "fixed")
    {
        drawSetup(title, restore_focus);
        stationMenu(categories);
    }
    else if (state->page == "scan")
    {
        title = "Select radio";
        const int previous = state->scan_focus_index - static_cast<int>(state->controls.size());
        const bool keep_peer = previous >= 0 && static_cast<std::size_t>(previous) < state->peer_count;
        const auto focused_peer = keep_peer ? state->peers[previous].peer : radio_link::PeerBinding{};
        state->peer_count = api::radio()->peers(state->peers.data(), state->peers.size());
        orderRadioPeers(state->peers.data(), state->peer_count);
        if (keep_peer) state->scan_focus_index = 0;
        radio_link::DiscoverySnapshot discovery;
        api::radio()->discoverySnapshot(discovery);
        state->scan_message = scanMessage(discovery);
        if (!state->peer_count || discovery.error != radio_link::Error::None || !state->scan_request)
            formattedLabel(state->body, state->scan_message.c_str());
        for (std::size_t i = 0; i < state->peer_count; ++i)
        {
            const auto& peer = state->peers[i];
            std::string name(peer.advertised_name.bytes.data(), peer.advertised_name.size);
            if (keep_peer && peer.peer.address == focused_peer.address && peer.peer.address_type == focused_peer.address_type)
                state->scan_focus_index = static_cast<int>(state->controls.size());
            if (name.empty())
            {
                const auto& a = peer.peer.address;
                char address[18];
                std::snprintf(address, sizeof(address), "%02X:%02X:%02X:%02X:%02X:%02X", a[0], a[1], a[2], a[3], a[4], a[5]);
                name = address;
            }
            button(
                state->body, name.c_str(), [](lv_event_t* e)
                {const auto index=static_cast<std::size_t>(reinterpret_cast<std::uintptr_t>(lv_event_get_user_data(e)));state->radio.peer=state->peers[index].peer;state->radio.peer.selected=true;state->radio.peer.adapter_id.size=14;std::copy_n("radio.uvk10pro",14,state->radio.peer.adapter_id.bytes.data());submitRadio();later([](void*){if(state)back();}); },
                reinterpret_cast<void*>(i), true);
        }
        if (!state->scan_request || (discovery.operation == state->scan_request && discovery.complete))
            button(state->body, "Scan again", [](lv_event_t*)
                   { startScan(); });
        if (state->scan_focus_index >= 0 && state->scan_focus_index < static_cast<int>(state->controls.size()))
            restore_focus = state->controls[state->scan_focus_index];
        state->scan_focus_index = -1;
    }
    else if (state->page == "diagnostics")
    {
        title = "Radio diagnostics";
        radio_link::Snapshot snapshot;
        api::radio()->snapshot(snapshot);
        state->radio_status = formattedLabel(state->body, phaseName(snapshot.phase));
        const std::string firmware(snapshot.firmware.bytes.data(), snapshot.firmware.size);
        state->radio_firmware = formattedLabel(state->body, ::ui::i18n::format("Firmware: %s", firmware.c_str()).c_str(), true);
        state->radio_counters = formattedLabel(state->body, ::ui::i18n::format("RX %u / ingress loss %u / capture loss %u", snapshot.rx_frames, snapshot.ingress_drops, snapshot.capture_drops).c_str(), true);
        state->rendered_radio = snapshot;
        state->rendered_radio_valid = true;
        state->rendered_radio_locale = ::ui::i18n::current_locale_index();
        communication::Text<256> path;
        api::radio()->diagnosticPath(path);
        auto* output = contentLabel(state->body, std::string(path.bytes.data(), path.size).c_str(), true);
        lv_obj_set_width(output, LV_PCT(100));
        lv_label_set_long_mode(output, LV_LABEL_LONG_WRAP);
    }
    else if (state->page == "contact-actions")
    {
        stationMenu(categories);
        title = stationName(state->selected) + " / APRS";
        communication::ContactView current;
        auto* service = api::service();
        if (!service || !ContactAdapter{}.readContact(*service, state->selected_contact.address, current))
            label(state->body, "Unavailable");
        else
        {
            state->selected_contact = current;
            const auto peer = resolvePeer(current);
            const auto& actions = peer.capabilities;
            if (actions.message && !state->edit.pending()) button(state->body, "Message", requestSelectedChat);
            if (actions.details)
                button(state->body, "Info", [](lv_event_t*)
                       { go("node-info"); });
            if (!state->edit.pending())
            {
                if (actions.save || actions.remove)
                    button(state->body, actions.remove ? "Remove from Contacts" : "Add to Contacts",
                           [](lv_event_t*)
                           { editContact(ContactEdit::Field::Favorite); });
                if (actions.ignore)
                    button(state->body, peer.relationship.ignored ? "Unignore" : "Ignore",
                           [](lv_event_t*)
                           { editContact(ContactEdit::Field::Ignored); });
            }
        }
    }
    else if (state->page == "node-info")
    {
        stationMenu(categories);
        title = "Node info / APRS";
        auto* identity = contentLabel(state->body, stationName(state->selected).c_str());
        lv_obj_set_width(identity, LV_PCT(100));
        lv_obj_set_style_bg_color(identity, lv_color_hex(styles::kAccent), LV_STATE_FOCUSED);
        lv_obj_set_style_bg_opa(identity, LV_OPA_COVER, LV_STATE_FOCUSED);
        focusable(identity);
        auto reader = std::make_unique<PositionQuery>();
        communication::PositionView observation;
        const communication::Address owner{communication::Protocol::Aprs, state->selected};
        const auto* entity = state->has_selected_position ? &state->selected_position : nullptr;
        if (reader->resolve(*api::service(), owner, observation, entity) == position::Decision::Available)
        {
            if (observation.entity_kind != communication::AprsEntityKind::Station) contentLabel(state->body, std::string(observation.entity_name.bytes.data(), observation.entity_name.size).c_str());
            weave::protocol::AprsSymbol symbol;
            weave::protocol::decode_symbol(observation.symbol_table, observation.symbol_code, symbol);
            image(state->body, symbol);
            label(state->body, std::string(weave::protocol::symbol_name(symbol)).c_str());
            char position[80];
            std::snprintf(position, sizeof(position), "%.5f, %.5f", observation.latitude, observation.longitude);
            auto detail = [&](const char* text, bool content = false)
            {
                auto* row = content ? contentLabel(state->body, text, true) : formattedLabel(state->body, text, true);
                lv_obj_set_width(row, LV_PCT(100));
                lv_label_set_long_mode(row, LV_LABEL_LONG_WRAP);
                lv_obj_set_style_bg_color(row, lv_color_hex(styles::kAccent), LV_STATE_FOCUSED);
                lv_obj_set_style_bg_opa(row, LV_OPA_COVER, LV_STATE_FOCUSED);
                focusable(row);
                return row;
            };
            detail(position, true);
            const auto now = static_cast<std::uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
            state->received_source = observation.source;
            state->received_age = detail(localizedReceivedSummary(state->received_source, now, state->settings.presentation.show_age).c_str());
            if (state->settings.presentation.show_path)
            {
                const auto& path = observation.path;
                const std::string text = path.size ? ::ui::i18n::format("Path: %s", std::string(path.bytes.data(), std::min<std::size_t>(path.size, path.bytes.size())).c_str()) : ::ui::i18n::tr("Path: direct");
                detail(text.c_str());
            }
        }
        else label(state->body, "Position unknown");
        if (canOpenStationChat()) button(state->body, "Message", requestSelectedChat);
    }
    else if (state->page == "symbols-browser")
    {
        title = state->symbol_table == weave::protocol::SymbolTable::Primary ? "Symbols / Primary" : "Symbols / Alternate";
        weave::protocol::SymbolPage page;
        weave::protocol::symbol_page(state->symbol_table, state->symbol_first, state->assigned_symbols_only, page);
        state->symbol_next = page.next;
        for (unsigned i = 0; i < page.count; ++i)
        {
            const auto& entry = page.rows[i];
            auto* row = button(
                state->body, entry.name.data(), [](lv_event_t* e)
                {state->symbol_code=static_cast<char>(reinterpret_cast<std::uintptr_t>(lv_event_get_user_data(e)));go("symbol-confirm"); },
                reinterpret_cast<void*>(static_cast<std::uintptr_t>(static_cast<unsigned char>(entry.symbol.code))));
            lv_obj_set_height(row, 28);
            lv_obj_set_style_pad_all(row, 1, 0);
            lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
            lv_obj_set_style_pad_column(row, 5, 0);
            auto* old = lv_obj_get_child(row, 0);
            lv_obj_set_width(old, LV_PCT(85));
            image(row, entry.symbol);
            if (lv_obj_get_child_count(row) > 1) lv_obj_move_to_index(lv_obj_get_child(row, 1), 0);
            if (!entry.assigned) lv_obj_add_state(row, LV_STATE_DISABLED);
        }
        auto* menu = lv_obj_create(state->root);
        lv_obj_set_width(menu, LV_SIZE_CONTENT);
        auto add = [&](const char* name, lv_event_cb_t action)
        {
            auto* item = ::ui::components::bottom_bar::add_button(menu, name, action);
            return item;
        };
        auto* previous = add("Previous page", [](lv_event_t*)
                             {if(!state->symbol_cursors.empty()){state->symbol_first=state->symbol_cursors.back();state->symbol_cursors.pop_back();later(redraw);} });
        if (state->symbol_cursors.empty()) lv_obj_add_state(previous, LV_STATE_DISABLED);
        auto* next = add("Next page", [](lv_event_t*)
                         {if(state->symbol_next>state->symbol_first&&state->symbol_next<94){state->symbol_cursors.push_back(state->symbol_first);state->symbol_first=state->symbol_next;later(redraw);} });
        if (!page.more) lv_obj_add_state(next, LV_STATE_DISABLED);
        add("Switch symbol table", [](lv_event_t*)
            {state->symbol_table=state->symbol_table==weave::protocol::SymbolTable::Primary?weave::protocol::SymbolTable::Alternate:weave::protocol::SymbolTable::Primary;state->symbol_first=0;state->symbol_cursors.clear();later(redraw); });
        add(state->assigned_symbols_only ? "Show all symbols" : "Assigned symbols only", [](lv_event_t*)
            {state->assigned_symbols_only=!state->assigned_symbols_only;state->symbol_first=0;state->symbol_cursors.clear();later(redraw); });
        state->symbol_menu.init(state->root, categories, menu, pageMenuChanged, nullptr, {false, true});
    }
    else if (state->page == "symbol-confirm")
    {
        title = "APRS / Symbol";
        weave::protocol::AprsSymbol symbol;
        const char table = state->symbol_table == weave::protocol::SymbolTable::Primary ? '/' : state->overlay ? state->overlay
                                                                                                               : '\\';
        weave::protocol::decode_symbol(table, state->symbol_code, symbol);
        image(state->body, symbol);
        label(state->body, std::string(weave::protocol::symbol_name(symbol)).c_str());
        if (state->symbol_table == weave::protocol::SymbolTable::Alternate)
        {
            label(state->body, "Overlay (empty / 0-9 / A-Z)", true);
            state->input = lv_textarea_create(state->body);
            lv_obj_set_size(state->input, LV_PCT(100), 24);
            lv_textarea_set_one_line(state->input, true);
            lv_textarea_set_max_length(state->input, 1);
            lv_textarea_set_accepted_chars(state->input, "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ");
            if (state->overlay) lv_textarea_set_text(state->input, std::string(1, state->overlay).c_str());
            focusable(state->input);
        }
        button(state->body, state->setup.active ? "Save & continue" : "Save & use", [](lv_event_t*)
               {
                   char table = state->symbol_table == weave::protocol::SymbolTable::Primary ? '/' : '\\';
                   if (state->input && lv_textarea_get_text(state->input)[0]) table = lv_textarea_get_text(state->input)[0];
                   auto candidate = state->settings;
                   const char code[] = {table, state->symbol_code};
                   if (!state->symbol_field->write(candidate, {code, 2})) return;
                   const char* at = std::strchr(state->symbol_field->key, '[');
                   if (at) candidate.selected_symbol = static_cast<std::uint8_t>(std::atoi(at + 1));
                   if (state->setup.active)
                   {
                       state->settings = candidate;
                       go("fixed");
                       return;
                   }
                   submit(candidate);
                   later([](void*) { if (state) back(); }); });
    }
    else
    {
        std::size_t page_count = 0;
        const auto* pages = ::aprs::runtime::settingsPages(page_count);
        for (std::size_t i = 0; i < page_count; ++i)
            if (state->page == pages[i].id) title = pages[i].title;
        std::size_t count = 0;
        const auto* fields = ::aprs::runtime::settingsFields(count);
        if (state->page == "aprs" || state->page == "beacon") stationMenu(categories);
        if (state->page == "beacon")
        {
            state->next_beacon = stationRow("Next beacon", "", [](lv_event_t*)
                                            { go("station"); });
            updateStation();
        }
        for (std::size_t i = 0; i < count; ++i)
        {
            const auto& field = fields[i];
            if (state->page != field.page) continue;
            drawField(field, restore_focus);
            if (state->page == "aprs" && std::string_view(field.target) == "identity")
            {
                button(state->body, "Station status", [](lv_event_t*)
                       { go("station"); });
                button(state->body, "Fixed station setup", setupStart);
            }
            if (std::string_view(field.key) == "beacon.ambiguity") stationHint("Anyone in range can receive this position.");
        }
        if (state->page == "beacon")
            button(state->body, "Send beacon now", [](lv_event_t*)
                   {
                ::aprs::Snapshot snapshot;
                api::service()->snapshot(snapshot);
                if (!snapshot.enabled || !snapshot.tx_permitted) state->notice = "Beacon unavailable: check APRS and RF TX";
                else if (!snapshot.radio_ready) state->notice = "Waiting for radio";
                else
                {
                    const auto request = ++state->request;
                    const auto result = api::service()->requestBeacon(request);
                    const bool rejected = result.admission == radio_link::Admission::Rejected;
                    state->beacon_request = rejected ? 0 : request;
                    state->notice = rejected ? "Beacon failed" : "Beacon requested";
                }
                later(redraw); });
    }
    const bool content_title = state->page == "contact-actions";
    ::ui::widgets::top_bar_set_title(state->top, content_title ? title.c_str() : ::ui::i18n::tr(title.c_str()));
    if (state->route_focus >= 0 && state->route_focus < static_cast<int>(state->controls.size()))
        restore_focus = state->controls[state->route_focus];
    state->route_focus = -1;
    if (restore_focus) lv_group_focus_obj(restore_focus);
    else
    {
        const unsigned first = state->page == "fixed" && state->setup.step != SetupStep::Review ? 4 : 3;
        if (state->controls.size() > first) lv_group_focus_obj(state->controls[first]);
    }
}
void timer(lv_timer_t*)
{
    if (!state) return;
    auto* service = api::service();
    if (!service)
    {
        close();
        return;
    }
    ::aprs::Event event;
    while (service->pollEvent(event))
    {
        if (const auto* commit = std::get_if<::aprs::SettingsCommitted>(&event.value))
            if (state->pending && commit->request == state->pending)
            {
                state->pending = 0;
                auto& wizard = state->setup;
                if (wizard.active && wizard.saving_radio)
                {
                    wizard.saving_radio = false;
                    if (commit->error == radio_link::Error::None)
                    {
                        state->radio_revision = commit->revision;
                        wizard.original_reconnect = state->radio.reconnect_selected_peer;
                        wizard.radio_saved = true;
                        submit(state->settings);
                        if (!state->pending) state->notice = "Radio saved; APRS not saved.";
                    }
                    else state->notice = "Radio settings rejected";
                    later(redraw);
                    continue;
                }
                if (wizard.active && commit->error == radio_link::Error::None)
                {
                    wizard = {};
                    state->page = "station";
                    if (!state->history.empty() && state->history.back().page == "station") state->history.pop_back();
                    state->notice = "Radio and APRS settings saved";
                    later(redraw);
                    continue;
                }
                state->notice = commit->error == radio_link::Error::None ? "Saved" : "Save failed / settings unchanged";
                if (wizard.active && wizard.radio_saved) state->notice = "Radio saved; APRS not saved.";
                later(redraw);
            }
        const auto* message = std::get_if<::aprs::MessageStateChanged>(&event.value);
        if (message && state->beacon_request && message->request == state->beacon_request)
        {
            state->beacon_request = 0;
            if (state->page == "beacon" && message->error != radio_link::Error::None)
            {
                state->notice = "Beacon failed";
                later(redraw);
            }
        }
        if (!state->editor && ((state->page == "contact-actions" && message) ||
                               ((state->page == "contact-actions" || state->page == "node-info") &&
                                std::holds_alternative<::aprs::ReadModelChanged>(event.value))))
            later(redraw);
        if (const auto* contact = std::get_if<::aprs::ContactCommitted>(&event.value))
            if (state->edit.finish(*contact) && state->page == "contact-actions")
            {
                state->notice = contact->error == radio_link::Error::None ? "Saved" : "Contact save failed";
                later(redraw);
            }
    }
    if (state->next_beacon && !state->editor && lv_tick_elaps(state->station_updated) >= 1000) updateStation();
    if (state->page == "scan")
    {
        std::array<radio_link::PeerObservation, 32> peers{};
        const auto count = api::radio()->peers(peers.data(), peers.size());
        radio_link::DiscoverySnapshot discovery;
        api::radio()->discoverySnapshot(discovery);
        bool changed = count != state->peer_count || scanMessage(discovery) != state->scan_message;
        for (std::size_t i = 0; !changed && i < count; ++i)
        {
            const auto& incoming = peers[i];
            const auto last = state->peers.begin() + count;
            const auto old = std::find_if(state->peers.begin(), last, [&](const auto& row)
                                          { return row.peer.address == incoming.peer.address && row.peer.address_type == incoming.peer.address_type; });
            changed = old == last || old->advertised_name.size != incoming.advertised_name.size ||
                      std::memcmp(old->advertised_name.bytes.data(), incoming.advertised_name.bytes.data(), incoming.advertised_name.size) != 0;
        }
        if (changed)
        {
            for (auto* control : state->controls)
                if (lv_obj_has_state(control, LV_STATE_PRESSED)) return;
            const auto* focused = lv_group_get_focused(state->group);
            for (std::size_t i = 0; i < state->controls.size(); ++i)
                if (state->controls[i] == focused) state->scan_focus_index = static_cast<int>(i);
            later(redraw);
        }
    }
    if (state->page == "node-info" && state->received_age && !state->editor)
    {
        const auto now = static_cast<std::uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
        const auto second = static_cast<std::uint32_t>(now - state->received_source.observed_at_ms) / 1000;
        const auto locale = ::ui::i18n::current_locale_index();
        if (state->rendered_age_locale != locale || (state->settings.presentation.show_age && second != state->rendered_age_second))
        {
            state->rendered_age_second = second;
            state->rendered_age_locale = locale;
            const auto text = localizedReceivedSummary(state->received_source, now, state->settings.presentation.show_age);
            if (text != lv_label_get_text(state->received_age))
                ::ui::i18n::set_label_text_raw(state->received_age, text.c_str());
        }
    }
    if ((state->page == "radio" || state->page == "diagnostics") && !state->editor)
    {
        if (auto* control = api::radio())
        {
            radio_link::Snapshot snapshot;
            control->snapshot(snapshot);
            const auto locale = ::ui::i18n::current_locale_index();
            const bool initial = !state->rendered_radio_valid || state->rendered_radio_locale != locale;
            const auto& previous = state->rendered_radio;
            auto update = [](lv_obj_t* field, const std::string& text)
            {
                if (field && text != lv_label_get_text(field)) ::ui::i18n::set_label_text_raw(field, text.c_str());
            };
            if (initial || previous.phase != snapshot.phase) update(state->radio_status, phaseName(snapshot.phase));
            if (state->radio_firmware && (initial || previous.firmware.size != snapshot.firmware.size || previous.firmware.bytes != snapshot.firmware.bytes))
                update(state->radio_firmware, ::ui::i18n::format("Firmware: %s", std::string(snapshot.firmware.bytes.data(), snapshot.firmware.size).c_str()));
            if (state->radio_counters && (initial || previous.rx_frames != snapshot.rx_frames || previous.ingress_drops != snapshot.ingress_drops || previous.capture_drops != snapshot.capture_drops))
                update(state->radio_counters, ::ui::i18n::format("RX %u / ingress loss %u / capture loss %u", snapshot.rx_frames, snapshot.ingress_drops, snapshot.capture_drops));
            state->rendered_radio = snapshot;
            state->rendered_radio_valid = true;
            state->rendered_radio_locale = locale;
        }
    }
}
bool open(lv_obj_t* parent, const char* page)
{
    if (!parent || !api::available()) return false;
    if (state) close();
    state = std::make_unique<State>();
    state->previous_overlay = ui_is_overlay_active();
    ui_set_overlay_active(true);
    state->page = page;
    state->previous_focus.capture();
    state->group = lv_group_create();
    set_default_group(state->group);
    state->root = lv_obj_create(lv_screen_active());
    lv_obj_remove_style_all(state->root);
    lv_obj_set_size(state->root, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(state->root, lv_color_hex(0xFFF3DF), 0);
    lv_obj_set_style_bg_opa(state->root, LV_OPA_COVER, 0);
    lv_obj_remove_flag(state->root, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_update_layout(state->root);
    state->timer = lv_timer_create(timer, 100, nullptr);
    return true;
}
} // namespace
bool openSettings(lv_obj_t* parent)
{
    if (!open(parent, "aprs")) return false;
    draw();
    return true;
}
bool openRadio(lv_obj_t* parent)
{
    if (!open(parent, "radio")) return false;
    draw();
    return true;
}
bool openPositionInfo(lv_obj_t* parent, const communication::PositionView& position)
{
    const auto* owner = std::get_if<communication::AprsStationId>(&position.station.value);
    if (!owner || !open(parent, "node-info")) return false;
    state->selected = *owner;
    state->has_selected_position = true;
    state->selected_position = position;
    draw();
    return true;
}
bool openContactActions(lv_obj_t* parent, const communication::ContactView& contact)
{
    const auto* station = std::get_if<communication::AprsStationId>(&contact.address.value);
    if (!station || !stationKey(contact.address).isValid() || !open(parent, "contact-actions")) return false;
    state->selected = *station;
    state->selected_contact = contact;
    draw();
    return true;
}
bool openNodeInfo(lv_obj_t* parent, const communication::AprsStationId& station,
                  const communication::ConversationKey* conversation)
{
    const auto thread = conversation ? chatId(*conversation) : ::ui::chat::ConversationId{};
    if (conversation && (!thread.isValid() || !::aprs::runtime::sameAddress({communication::Protocol::Aprs, station}, conversation->peer))) return false;
    if (!open(parent, "node-info")) return false;
    state->selected = station;
    state->selected_thread = thread;
    draw();
    return true;
}
void close()
{
    if (!state) return;
    state->enter_chat.cancel();
    state->symbol_menu.reset();
    if (state->timer) lv_timer_delete(state->timer);
    lv_group_remove_all_objs(state->group);
    lv_obj_delete(state->root);
    if (state->previous_focus.restore(state->group)) ui_set_overlay_active(state->previous_overlay);
    lv_group_delete(state->group);
    state.reset();
}
} // namespace ui::aprs_runtime
