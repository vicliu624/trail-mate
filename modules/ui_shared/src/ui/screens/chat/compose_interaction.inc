// The controls belong to this composer. No shared keyboard state, text
// history, callbacks or device actions are supplied by the theme.
void ChatComposeScreen::prepare_editor()
{
    const auto plan = compose::editor_layout(conv_);
    const auto mode = DraftMode(plan.interaction());
    if (mode == DraftMode::Standard) return;
    auto& w = impl_->w;
    const bool commands = mode == DraftMode::Commands;
    const int height = std::max(28, int(::ui::page_profile::current().filter_button_height));
    // Moving the existing counter into the toggle also gives us an
    // unambiguous handle without adding fields to every composer.
    auto* control = lv_btn_create(commands ? w.action_bar : w.container);
    lv_obj_set_size(control, LV_PCT(100), height);
    lv_obj_set_style_pad_all(control, 2, 0);
    lv_obj_set_style_shadow_width(control, 0, 0);
    lv_obj_set_parent(w.len_label, control);
    lv_obj_set_flex_grow(w.len_label, 0);
    lv_obj_set_size(w.len_label, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_text_align(w.len_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(w.len_label, LV_LABEL_LONG_DOT);
    lv_obj_center(w.len_label);
    lv_obj_add_event_cb(control, on_editor_control, LV_EVENT_CLICKED, this);
    lv_obj_add_event_cb(control, on_key, LV_EVENT_KEY, this);
    if (!commands)
    {
        lv_obj_add_flag(w.action_bar, LV_OBJ_FLAG_HIDDEN);
        if (mode == DraftMode::Review) lv_obj_move_to_index(control, 1);
        return;
    }

    auto* work = lv_obj_create(w.container);
    lv_obj_remove_style_all(work);
    lv_obj_set_width(work, LV_PCT(100));
    lv_obj_set_flex_grow(work, 1);
    lv_obj_set_flex_flow(work, plan.reverse() ? LV_FLEX_FLOW_ROW_REVERSE : LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(work, plan.gap(), 0);
    lv_obj_remove_flag(work, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_parent(w.content, work);
    lv_obj_set_parent(w.action_bar, work);
    lv_obj_set_size(w.content, 0, LV_PCT(100));
    lv_obj_set_flex_grow(w.content, 1);
    lv_obj_set_size(w.action_bar, ::ui::page_profile::current().large_touch_hitbox ? 164 : 104, LV_PCT(100));
    lv_obj_set_style_pad_all(w.action_bar, 2, 0);
    lv_obj_set_style_pad_row(w.action_bar, 4, 0);
    lv_obj_set_flex_flow(w.action_bar, LV_FLEX_FLOW_COLUMN);
    lv_obj_move_to_index(control, 0);
    // Button captions belong to the application and may change while held.
    // Keep the quick-select digit separate from each translated caption.
    for (auto* button : {w.send_btn, w.position_btn, w.cancel_btn})
    {
#if defined(TRAIL_MATE_CARDPUTER_ZERO_LINUX)
        // Keep the hardware shortcuts, but let the command column place
        // its buttons instead of the horizontal softkey strip.
        lv_obj_remove_flag(button, LV_OBJ_FLAG_IGNORE_LAYOUT);
#endif
        lv_obj_set_width(button, LV_PCT(100));
        lv_obj_set_style_min_width(button, LV_PCT(100), 0);
        lv_obj_set_style_max_width(button, LV_PCT(100), 0);
        lv_obj_set_style_pad_hor(button, 2, 0);
        auto* digit = lv_label_create(button);
        lv_obj_add_flag(digit, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text_static(digit, button == w.send_btn ? "1" : button == w.cancel_btn ? "0"
                                                                                            : "2");
        lv_obj_align(digit, LV_ALIGN_LEFT_MID, 0, 0);
        auto* label = static_cast<lv_obj_t*>(lv_obj_get_user_data(button));
        lv_obj_set_user_data(label, digit);
        lv_obj_set_width(label, LV_PCT(84));
        lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
        lv_obj_align(label, LV_ALIGN_RIGHT_MID, 0, 0);
    }
    for (auto* item : {control, w.send_btn, w.position_btn, w.cancel_btn})
    {
        lv_obj_add_event_cb(item, on_editor_control, LV_EVENT_FOCUSED, this);
        lv_obj_add_event_cb(item, on_editor_control, LV_EVENT_DEFOCUSED, this);
    }
}

void ChatComposeScreen::show_editor_tools(bool open)
{
    auto& w = impl_->w;
    const auto mode = DraftMode(compose::editor_layout(conv_).interaction());
    auto* control = lv_obj_get_parent(w.len_label);
    if (mode == DraftMode::Commands)
    {
        lv_group_focus_obj(open ? control : w.textarea);
        return;
    }
    if (mode == DraftMode::Standard || open == !lv_obj_has_flag(w.action_bar, LV_OBJ_FLAG_HIDDEN)) return;
    if (open) lv_obj_remove_flag(w.action_bar, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(w.action_bar, LV_OBJ_FLAG_HIDDEN);
    if (mode == DraftMode::Review)
    {
        if (open)
        {
            // The recipient stays in the real header. Review is a read-only
            // snapshot. Never re-create the original editor or reset its IME.
            auto* panel = lv_obj_create(w.container);
            lv_obj_move_to_index(panel, lv_obj_get_index(w.content));
            lv_obj_set_width(panel, LV_PCT(100));
            lv_obj_set_flex_grow(panel, 1);
            lv_obj_set_style_pad_all(panel, 8, 0);
            lv_obj_set_scroll_dir(panel, LV_DIR_VER);
            auto* text = lv_label_create(panel);
            lv_obj_set_width(text, LV_PCT(100));
            ::ui::i18n::set_content_label_text_raw(text, lv_textarea_get_text(w.textarea));
            lv_obj_set_user_data(control, panel);
            lv_obj_add_flag(w.content, LV_OBJ_FLAG_HIDDEN);
        }
        else
        {
            auto* panel = static_cast<lv_obj_t*>(lv_obj_get_user_data(control));
            lv_obj_set_user_data(control, nullptr);
            lv_obj_remove_flag(w.content, LV_OBJ_FLAG_HIDDEN);
            if (panel && lv_obj_is_valid(panel)) lv_obj_delete(panel);
        }
    }
    refresh_len();
    syncFocusOrder();
    lv_group_focus_obj(open ? control : w.textarea);
    lv_obj_update_layout(w.container);
    if (!open) lv_obj_readjust_scroll(w.textarea, LV_ANIM_OFF);
}

void ChatComposeScreen::on_editor_control(lv_event_t* event)
{
    auto* screen = static_cast<ChatComposeScreen*>(lv_event_get_user_data(event));
    if (!screen || !screen->impl_ || !screen->impl_->guard->alive) return;
    const auto& w = screen->impl_->w;
    if (lv_event_get_code(event) != LV_EVENT_CLICKED)
    {
        // Digits type into the field until focus enters the command column.
        for (auto* button : {w.send_btn, w.position_btn, w.cancel_btn})
        {
            auto* label = static_cast<lv_obj_t*>(lv_obj_get_user_data(button));
            auto* digit = static_cast<lv_obj_t*>(lv_obj_get_user_data(label));
            if (lv_event_get_code(event) == LV_EVENT_FOCUSED) lv_obj_remove_flag(digit, LV_OBJ_FLAG_HIDDEN);
            else lv_obj_add_flag(digit, LV_OBJ_FLAG_HIDDEN);
        }
        return;
    }
    screen->show_editor_tools(lv_obj_has_flag(w.action_bar, LV_OBJ_FLAG_HIDDEN));
}

bool ChatComposeScreen::editor_key(lv_obj_t* target, uint32_t key)
{
    const auto mode = DraftMode(compose::editor_layout(conv_).interaction());
    if (mode == DraftMode::Standard) return false;
    auto& w = impl_->w;
    auto* control = lv_obj_get_parent(w.len_label);
    const bool commands = mode == DraftMode::Commands;
    const bool in_actions = target == control || target == w.send_btn ||
                            target == w.cancel_btn || target == w.position_btn;
    const bool open = commands ? in_actions : !lv_obj_has_flag(w.action_bar, LV_OBJ_FLAG_HIDDEN);
    if (key == ::ui::input::kControlEnter)
    {
        show_editor_tools(!open);
        return true;
    }
    if (key == LV_KEY_ESC && open)
    {
        show_editor_tools(false);
        return true;
    }
    if (!in_actions || !open) return false;
    if (mode == DraftMode::Review && (key == LV_KEY_UP || key == LV_KEY_DOWN))
    {
        auto* panel = static_cast<lv_obj_t*>(lv_obj_get_user_data(control));
        if (!panel) return false;
        const int step = std::max(1, lv_obj_get_content_height(panel) * 2 / 3);
        lv_obj_scroll_to_y(panel, lv_obj_get_scroll_y(panel) + (key == LV_KEY_UP ? -step : step), LV_ANIM_OFF);
        return true;
    }
    if (commands && (key == '1' || key == '2' || key == '0'))
    {
        auto* item = key == '1' ? w.send_btn : key == '2' ? w.position_btn
                                                          : w.cancel_btn;
        if (lv_obj_is_visible(item) && !lv_obj_has_state(item, LV_STATE_DISABLED)) lv_group_focus_obj(item);
        return true;
    }
    const bool previous = key == (commands ? LV_KEY_UP : LV_KEY_LEFT);
    if (previous || key == (commands ? LV_KEY_DOWN : LV_KEY_RIGHT))
    {
        auto* group = lv_obj_get_group(control);
        if (!group) return false;
        if (previous) lv_group_focus_prev(group);
        else lv_group_focus_next(group);
        return true;
    }
    return false;
}
