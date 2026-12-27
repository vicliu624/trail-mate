#include "cellular_page_internal.h"

#include "ui/app_runtime.h"
#include "ui/mono/screens/screen_240x320/cellular_page.h"

#include <cstring>

namespace ui::mono::screens::screen_240x320::cellular_page
{
namespace
{

// A native one-bit handset and two signal arcs for the full call screen.
// The first eight bytes form LVGL's opaque white and black palette.
struct Handset
{
    alignas(4) uint8_t pixels[8 + 48 * 6]{255, 255, 255, 255, 0, 0, 0, 255};

    constexpr Handset()
    {
        constexpr uint16_t rows[] = {
            0x0000, 0x3800, 0x7CE0, 0x7C10, 0x7EC8, 0x7E24, 0x3814, 0x3814,
            0x1C00, 0x0E38, 0x077E, 0x03FE, 0x01FE, 0x00FE, 0x003C, 0x0000};
        for (unsigned y = 0; y < 48; ++y)
            for (unsigned x = 0; x < 48; ++x)
                if (rows[y / 3] & (0x8000U >> (x / 3)))
                    pixels[8 + y * 6 + x / 8] |= 0x80U >> (x % 8);
    }
};
constexpr Handset handset;

constexpr lv_image_dsc_t handsetImage()
{
    lv_image_dsc_t image{};
    image.header.magic = LV_IMAGE_HEADER_MAGIC;
    image.header.cf = LV_COLOR_FORMAT_I1;
    image.header.w = image.header.h = 48;
    image.header.stride = 6;
    image.data_size = sizeof(handset.pixels);
    image.data = handset.pixels;
    return image;
}
constexpr auto handset_icon = handsetImage();

enum class Prompt : uint8_t
{
    None,
    Block,
};

struct CallPopup
{
    lv_obj_t* root = nullptr;
    lv_obj_t* bar = nullptr;
    lv_obj_t* title = nullptr;
    lv_obj_t* caller = nullptr;
    lv_obj_t* result = nullptr;
    lv_obj_t* indicators = nullptr;
    lv_obj_t* question = nullptr;
    lv_obj_t* explanation = nullptr;
    lv_obj_t* scope = nullptr;
    lv_obj_t* answer = nullptr;
    lv_obj_t* action = nullptr;
    lv_obj_t* end = nullptr;
    lv_group_t* previous = nullptr;
    lv_group_t* group = nullptr;
    bool previous_editing = false;
    uint32_t armed_at = 0;
    CellularCallState shown = CellularCallState::Idle;
    Prompt prompt = Prompt::None;
    char target[40]{};
    bool taking_message = false;
};

CallPopup popup;
// A snapshot must also be available when the Cellular app has no widgets.
// Keep its SMS payload off the UI task stack.
CellularStatus snapshot;
bool changed = false;
bool pending_sms = false;
lv_obj_t* banner = nullptr;
uint32_t banner_started = 0;

bool groupExists(lv_group_t* group)
{
    if (!group) return false;
    for (uint32_t index = 0; index < lv_group_get_count(); ++index)
    {
        if (lv_group_by_index(index) == group) return true;
    }
    return false;
}

void closeCall()
{
    const auto* group = lv_group_get_default();
    const bool owns_input = group == popup.group;
    lv_group_remove_all_objs(popup.group);
    if (detail::valid(popup.root)) lv_obj_delete(popup.root);
    if (owns_input)
    {
        const bool restore = groupExists(popup.previous);
        set_default_group(restore ? popup.previous : nullptr);
        if (restore) lv_group_set_editing(popup.previous, popup.previous_editing);
    }
    // The shell can restore focus itself during a transition. Release our
    // overlay marker in that case, but leave a competing modal in control.
    if ((owns_input || group == popup.previous || group == menu_g || group == app_g) &&
        !ui_is_interruption_app_active())
    {
        ui_set_overlay_active(false);
    }
    lv_group_delete(popup.group);
    popup = {};
}

void updateCall();

void confirm(Prompt prompt)
{
    popup.prompt = prompt;
    detail::copyText(popup.target, sizeof(popup.target), snapshot.incoming_number);
    updateCall();
    lv_group_focus_obj(popup.answer); // Cancel is always first in a confirmation.
}

void handleControl(lv_obj_t* button)
{
    auto* port = cellularPort();
    if (!port || snapshot.call_state != popup.shown || snapshot.taking_message != popup.taking_message) return;
    const bool incoming = popup.shown == CellularCallState::Incoming;
    const bool active = popup.shown == CellularCallState::Active;
    const char* result = nullptr;
    if (popup.taking_message)
    {
        if (button == popup.end) result = port->hangUp() ? "Finishing..." : "Busy, please try again";
    }
    else if (popup.prompt != Prompt::None)
    {
        if (button == popup.action)
        {
            if (incoming && !std::strcmp(popup.target, snapshot.incoming_number))
            {
                if (!port->setBlocked(popup.target, true)) result = "Could not block number";
                else result = port->hangUp() ? "Blocked. Rejecting..." : "Blocked. Tap Reject";
            }
        }
        else if (button == popup.end)
            result = port->hangUp() ? "Ending call..." : "Busy, please try again";
        confirm(Prompt::None);
    }
    else if (incoming && button == popup.end)
    {
        if (!snapshot.incoming_number[0]) result = "No number to block";
        else confirm(Prompt::Block);
    }
    else if (incoming && button == popup.answer)
        result = port->answer() ? "Answering..." : "Busy, please try again";
    else if (active && button == popup.answer)
        result = port->setMuted(!snapshot.muted) ? "Updating microphone..." : "Microphone unavailable";
    else if (button == popup.end || (incoming && button == popup.action))
        result = port->hangUp() ? "Ending call..." : "Busy, please try again";
    if (result) detail::setText(popup.result, result);
}

void callInput(lv_event_t* event)
{
    const auto code = lv_event_get_code(event);
    auto* button = lv_event_get_target_obj(event);
    if (code == LV_EVENT_FOCUSED || code == LV_EVENT_DEFOCUSED)
    {
        const bool focus = code == LV_EVENT_FOCUSED;
        lv_obj_set_style_bg_color(button, focus ? lv_color_black() : lv_color_white(), LV_PART_MAIN);
        lv_obj_set_style_text_color(static_cast<lv_obj_t*>(lv_obj_get_user_data(button)), focus ? lv_color_white() : lv_color_black(), LV_PART_MAIN);
        return;
    }
    if (code == LV_EVENT_KEY)
    {
        const uint32_t key = lv_event_get_key(event);
        if (key == 'w' || key == 'W' || key == LV_KEY_UP) lv_group_focus_prev(popup.group);
        else if (key == 's' || key == 'S' || key == LV_KEY_DOWN) lv_group_focus_next(popup.group);
        else if (popup.prompt != Prompt::None && (key == LV_KEY_BACKSPACE || key == LV_KEY_ESC)) confirm(Prompt::None);
        else return; // Enter emits a single CLICKED on release.
        lv_event_stop_processing(event);
        return;
    }
    if (code != LV_EVENT_CLICKED || lv_tick_elaps(popup.armed_at) < 400) return;

    handleControl(button);
}

lv_obj_t* callButton(const char* text, int x)
{
    lv_obj_t* button = lv_button_create(popup.bar);
    detail::stylePaper(button);
    lv_obj_set_pos(button, x, 8);
    lv_obj_set_size(button, 72, 44);
    lv_obj_set_style_border_width(button, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(button, lv_color_black(), LV_PART_MAIN);
    lv_obj_set_style_radius(button, 9, LV_PART_MAIN);
    lv_obj_set_style_outline_width(button, 0, LV_STATE_FOCUS_KEY);
    lv_obj_t* label = detail::createText(button, 68, LV_TEXT_ALIGN_CENTER);
    lv_obj_set_user_data(button, label);
    detail::setText(label, text);
    lv_obj_center(label);
    lv_obj_add_event_cb(button, callInput, LV_EVENT_ALL, nullptr);
    lv_group_add_obj(popup.group, button);
    return button;
}

lv_obj_t* callLine(int y)
{
    lv_obj_t* label = detail::createText(popup.root, detail::kContentWidth, LV_TEXT_ALIGN_CENTER);
    lv_obj_set_pos(label, detail::kMargin, y);
    return label;
}

void openCall()
{
    popup.previous = lv_group_get_default();
    popup.previous_editing = popup.previous && lv_group_get_editing(popup.previous);
    popup.group = lv_group_create();
    set_default_group(popup.group);
    ui_set_overlay_active(true);
    for (auto* input = lv_indev_get_next(nullptr); input; input = lv_indev_get_next(input))
    {
        lv_indev_wait_release(input);
    }

    // Leave the underlying app and its drafts intact, including a focused editor.
    popup.root = lv_obj_create(lv_layer_top());
    detail::stylePaper(popup.root);
    lv_obj_set_size(popup.root, LV_PCT(100), LV_PCT(100));
    lv_obj_add_flag(popup.root, LV_OBJ_FLAG_CLICKABLE);
    detail::titleTab(popup.root, "Phone", false);
    popup.indicators = detail::createText(popup.root, 158, LV_TEXT_ALIGN_RIGHT);
    lv_obj_set_pos(popup.indicators, 74, 6);
    auto* icon = lv_image_create(popup.root);
    lv_image_set_src(icon, &handset_icon);
    lv_obj_align(icon, LV_ALIGN_TOP_MID, 0, 38);
    popup.title = callLine(92);
    popup.caller = callLine(115);
    lv_label_set_long_mode(popup.caller, LV_LABEL_LONG_WRAP);
    lv_obj_set_height(popup.caller, 32);
    popup.question = callLine(155);
    popup.explanation = callLine(176);
    popup.scope = callLine(197);
    popup.result = callLine(224);
    popup.bar = bottom_controls::create(popup.root);
    popup.answer = callButton("Answer", 6);
    popup.action = callButton("Reject", 84);
    popup.end = callButton("Block", 162);
}

void updateCall()
{
    const bool taking = snapshot.taking_message;
    const bool incoming = !taking && snapshot.call_state == CellularCallState::Incoming;
    const bool active = !taking && snapshot.call_state == CellularCallState::Active;
    if (popup.shown != snapshot.call_state || taking != popup.taking_message)
    {
        popup.shown = snapshot.call_state;
        popup.taking_message = taking;
        popup.armed_at = lv_tick_get();
        popup.prompt = Prompt::None;
        const char* title = taking ? "Taking message..." : incoming ? "Incoming call"
                                                       : active     ? "On a call"
                                                                    : "Calling";
        detail::setText(popup.title, title);
        if (incoming || active) lv_obj_remove_flag(popup.answer, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(popup.answer, LV_OBJ_FLAG_HIDDEN);
        if (incoming) lv_obj_remove_flag(popup.action, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(popup.action, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_width(popup.answer, active ? 108 : 72);
        lv_obj_set_width(popup.end, active ? 108 : 72);
        lv_obj_set_x(popup.end, incoming ? 162 : active ? 126
                                                        : 84);
        lv_group_focus_obj(incoming ? popup.answer : popup.end);
    }
    if (popup.prompt != Prompt::None && std::strcmp(popup.target, snapshot.incoming_number))
    {
        popup.prompt = Prompt::None;
        lv_group_focus_obj(popup.answer);
    }
    const bool block = popup.prompt == Prompt::Block;
    detail::setText(static_cast<lv_obj_t*>(lv_obj_get_user_data(popup.answer)), block ? "Cancel" : incoming     ? "Answer"
                                                                                               : snapshot.muted ? "Unmute"
                                                                                                                : "Mute");
    detail::setText(static_cast<lv_obj_t*>(lv_obj_get_user_data(popup.action)), block ? "Block" : "Reject");
    detail::setText(static_cast<lv_obj_t*>(lv_obj_get_user_data(popup.end)), taking ? "End" : incoming ? (block ? "Reject" : "Block")
                                                                                                       : "Hang up");
    detail::setText(popup.indicators, taking ? "Voicemail" : snapshot.muted ? "Muted"
                                                                            : "");
    detail::setText(popup.caller, snapshot.incoming_number[0] ? snapshot.incoming_number : "Private number");
    detail::setText(popup.question, block ? "Block this caller?" : "");
    detail::setText(popup.explanation, block ? "Reject this call and block" : "");
    detail::setText(popup.scope, block ? "future calls from them." : "");
    const char* feedback = snapshot.last_event;
    if (taking || !feedback[0] || !std::strcmp(feedback, "Dialing") || !std::strcmp(feedback, "Call active") ||
        !std::strcmp(feedback, "Incoming call") || !std::strncmp(feedback, "SMS ", 4))
    {
        feedback = snapshot.operator_name[0] ? snapshot.operator_name : snapshot.ims_registered ? "VoLTE"
                                                                                                : "Mobile network";
    }
    detail::setText(popup.result, block ? "" : feedback);
}

void clearBanner()
{
    if (detail::valid(banner)) lv_obj_delete(banner);
    banner = nullptr;
}

void showSms()
{
    if (!detail::valid(banner))
    {
        banner = detail::createText(lv_layer_top(), detail::kScreenWidth, LV_TEXT_ALIGN_CENTER);
        lv_obj_set_height(banner, 28);
        lv_obj_set_style_pad_top(banner, 6, LV_PART_MAIN);
        lv_obj_set_style_bg_color(banner, lv_color_black(), LV_PART_MAIN);
        lv_obj_set_style_bg_opa(banner, LV_OPA_COVER, LV_PART_MAIN);
        lv_obj_set_style_text_color(banner, lv_color_white(), LV_PART_MAIN);
        lv_obj_add_flag(banner, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(
            banner, [](lv_event_t*)
            { clearBanner(); },
            LV_EVENT_CLICKED, nullptr);
    }
    detail::setText(banner, "New text in Messages");
    banner_started = lv_tick_get();
    pending_sms = false;
}

} // namespace

void refresh()
{
    auto* port = cellularPort();
    if (!port) return;
    const uint32_t previous = snapshot.received_sms_count;
    port->readStatus(snapshot);
    if (snapshot.received_sms_count != previous) pending_sms = snapshot.received_sms_count != 0;
    changed = true;
    detail::refreshOpenPage();
}

void serviceAlerts()
{
    const bool call = snapshot.taking_message || snapshot.call_state != CellularCallState::Idle;
    if (!popup.group && !pending_sms && !banner && !call) return;
    if (!lv_display_get_default()) return;

    const bool blocked = ui_is_interruption_app_active() || ui_is_transition_pending() ||
                         detail::pageTransitionPending() || (ui_is_overlay_active() && !popup.group);
    if (popup.group && (blocked || !detail::valid(popup.root) || lv_group_get_default() != popup.group ||
                        !call))
    {
        closeCall();
        return;
    }
    if (banner && (blocked || call || lv_tick_elaps(banner_started) >= 4500))
    {
        if (blocked || call) pending_sms = true;
        clearBanner();
    }
    if (blocked) return;
    if (call)
    {
        if (!popup.group)
        {
            openCall();
            changed = true;
        }
        if (changed) updateCall();
        changed = false;
        return;
    }
    if (pending_sms) showSms();
}

} // namespace ui::mono::screens::screen_240x320::cellular_page
