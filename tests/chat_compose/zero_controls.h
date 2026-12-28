#pragma once

#include "ui/input/cardputer_softkeys.h"
#include "ui/presentation_sources/team_identity.h"
#include "ui_feedback_capture.h"
#include <cassert>
#include <cstring>
#include <vector>

bool ui_is_overlay_active() { return false; }

namespace ui::skin
{
extern Layout editor;
extern Route editor_route;
} // namespace ui::skin

namespace
{
lv_obj_t* findLabel(lv_obj_t* parent, const char* text)
{
    if (lv_obj_check_type(parent, &lv_label_class) && std::strstr(lv_label_get_text(parent), text)) return parent;
    for (uint32_t i = 0; i < lv_obj_get_child_count(parent); ++i)
        if (auto* found = findLabel(lv_obj_get_child(parent, i), text)) return found;
    return nullptr;
}

lv_area_t bounds(lv_obj_t* object)
{
    assert(object && lv_obj_is_visible(object));
    lv_area_t box{}, owner{};
    lv_obj_get_coords(object, &box);
    lv_obj_get_coords(lv_obj_get_parent(object), &owner);
    assert(box.x1 >= owner.x1 && box.x2 <= owner.x2 && box.y1 >= owner.y1 && box.y2 <= owner.y2);
    assert(box.x1 >= 0 && box.x2 < 320 && box.y1 >= 0 && box.y2 < 170);
    return box;
}

void checkSeparate(const lv_area_t& a, const lv_area_t& b)
{
    assert(a.x2 < b.x1 || b.x2 < a.x1 || a.y2 < b.y1 || b.y2 < a.y1);
}

template <typename Owner>
void checkZeroControls(lv_display_t* display, lv_group_t* group)
{
    using Intent = chat::ui::ChatComposeScreen::ActionIntent;
    using ::ui::input::cardputer::softkeys::activate;
    lv_display_set_resolution(display, 320, 170);
    const auto profile = ui::page_profile::make_cardputer_zero_profile();
    ui::page_profile::set_active_profile(&profile);
    auto* keypad = lv_indev_create();
    lv_indev_set_type(keypad, LV_INDEV_TYPE_KEYPAD);
    lv_indev_set_group(keypad, group);
    bool pressed = false;
    lv_indev_set_user_data(keypad, &pressed);
    lv_indev_set_read_cb(keypad, [](lv_indev_t* input, lv_indev_data_t* data)
                         {
                             data->key = LV_KEY_ENTER;
                             data->state = *static_cast<bool*>(lv_indev_get_user_data(input)) ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED; });
    const auto tick = []
    { lv_tick_inc(40); lv_timer_handler(); lv_refr_now(nullptr); };
    const auto key = [&](uint32_t value)
    { lv_obj_send_event(lv_group_get_focused(group), LV_EVENT_KEY, &value); tick(); };
    const auto enter = [&]
    {
        pressed = true;
        lv_indev_read(keypad);
        pressed = false;
        lv_indev_read(keypad);
        tick();
    };

    auto* previous = lv_button_create(lv_screen_active());
    lv_group_add_obj(group, previous);
    for (bool is_team : {false, true})
    {
        for (unsigned mode = 0; mode < 4; ++mode)
        {
            const bool swap = mode == 3;
            ui::skin::editor = ui::skin::Layout::flow(2, mode == 0, 1, swap);
            ui::skin::editor.height = static_cast<uint8_t>(mode);
            ui::skin::editor_route = is_team ? ui::skin::Route::TeamCompose : ui::skin::Route::ChatCompose;
            Owner owner;
            // The legacy projection stays PRIMARY. Team ownership must come
            // from the actual selected workspace in prepareComposeScreen.
            const team::TeamId team_id{1, 2, 3, 4, 5, 6, 7, 8};
            auto& selected = owner.chat_model_.selected;
            if (is_team) selected = ui::presentation_sources::teamConversationId(team_id);
            else
            {
                selected.kind = ui::chat::ConversationKind::DirectPeer;
                selected.protocol = ui::chat::ChatProtocolKind::Aprs;
                ui::chat::AprsIdentity id{};
                std::memcpy(id.local.callsign, "N0CALL", 6);
                std::memcpy(id.peer.callsign, "N0CALL", 6);
                id.local.ssid = 7;
                selected.aprs = id;
            }
            assert(selected.isValid());
            owner.prepareComposeScreen(false);
            auto& editor = *owner.compose_;
            std::vector<Intent> actions;
            editor.setActionCallback([](Intent action, void* context)
                                     { static_cast<std::vector<Intent>*>(context)->push_back(action); },
                                     &actions);
            editor.setPositionButton("Map", true);
            editor.setMaxInputBytes(6);
            auto* area = editor.getTextarea();
            auto* bar = editor.getActionBar();
            lv_group_focus_obj(area);
            for (int i = 0; i < 6; ++i) tick();
            assert(lv_obj_get_scroll_y(area) == 0);
            lv_textarea_add_char(area, 'm');
            for (int i = 0; i < 3; ++i) tick();
            assert(editor.getText() == "m" && lv_textarea_get_cursor_pos(area) == 1);
            lv_area_t viewport{}, letters{};
            lv_obj_get_content_coords(area, &viewport);
            lv_obj_get_coords(lv_textarea_get_label(area), &letters);
            assert(lv_obj_get_scroll_y(area) == 0 && letters.y1 >= viewport.y1 && letters.y2 <= viewport.y2);
            lv_textarea_set_text(area, u8"\u96ea\u96ea\u96ea");
            tick();
            const char* hint = !mode ? "Ctrl+Enter Send / Tab controls" : mode == 2 ? "Ctrl+Enter Review"
                                                                                    : "Ctrl+Enter Actions";
            bounds(findLabel(editor.getObj(), hint));
            lv_group_focus_obj(area);
            if (mode)
            {
                key(ui::input::kControlEnter);
                assert(lv_group_get_focused(group) != area);
                key(LV_KEY_ESC);
                assert(lv_group_get_focused(group) == area && !owner.backs);
                if (mode != 3) assert(!activate('4', group));
                key(ui::input::kControlEnter);
            }
            auto* counter = findLabel(editor.getObj(), mode == 3 ? LV_SYMBOL_KEYBOARD : "Remain:");
            const auto counter_box = bounds(counter);
            assert(lv_obj_get_width(counter) >= 50);
            assert(lv_obj_get_height(counter) <= lv_font_get_line_height(lv_obj_get_style_text_font(counter, LV_PART_MAIN)) + 2);
            auto* send = lv_obj_get_parent(findLabel(bar, "Send"));
            auto* position = lv_obj_get_parent(findLabel(bar, "Map"));
            auto* cancel = lv_obj_get_parent(findLabel(bar, "Cancel"));
            const auto send_box = bounds(send);
            const auto position_box = bounds(position);
            const auto cancel_box = bounds(cancel);
            checkSeparate(send_box, position_box);
            checkSeparate(position_box, cancel_box);
            checkSeparate(send_box, cancel_box);
            checkSeparate(counter_box, send_box);
            checkSeparate(counter_box, cancel_box);
            if (mode == 3)
            {
                assert(cancel_box.y2 < position_box.y1 && position_box.y2 < send_box.y1);
                for (const auto& shortcut : {std::make_pair('1', send), std::make_pair('2', position), std::make_pair('0', cancel)})
                {
                    key(shortcut.first);
                    assert(lv_group_get_focused(group) == shortcut.second);
                    const char digit[] = {shortcut.first, 0};
                    assert(lv_obj_is_visible(findLabel(shortcut.second, digit)));
                }
            }
            else
            {
                assert(send_box.x2 < position_box.x1 && position_box.x2 < cancel_box.x1);
                if (!mode)
                {
                    lv_group_focus_next(group);
                    assert(lv_group_get_focused(group) == send);
                }
            }
            test::feedback::notices().clear();
            lv_group_focus_obj(send);
            enter();
            assert(actions.empty() && editor.getText() == u8"\u96ea\u96ea\u96ea");
            assert(test::feedback::notices().size() == 1);
            lv_textarea_set_text(area, u8"\u96ea\u96ea");
            lv_group_focus_obj(send);
            enter();
            assert(actions.size() == 1 && actions.back() == Intent::Send);
            assert(activate('4', group));
            tick();
            assert(actions.size() == 2 && actions.back() == Intent::Send);
            assert(activate('5', group));
            tick();
            assert(actions.size() == 3 && actions.back() == Intent::Position);
            assert(activate('8', group));
            tick();
            assert(actions.size() == 4 && actions.back() == Intent::Cancel);
            owner.cleanupComposeIme();
            owner.compose_.reset();
            tick();
            assert(lv_group_get_default() == group && lv_group_get_focused(group) == previous);
            assert(lv_group_get_obj_count(group) == 1 && !activate('4', group));
        }
    }
    lv_obj_delete(previous);
    lv_indev_delete(keypad);
}
} // namespace
