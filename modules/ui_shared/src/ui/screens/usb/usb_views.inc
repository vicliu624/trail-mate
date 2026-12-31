// The service owns start, stop and device messages. These two targets only
// navigate the existing status and exit hint, even on a failed start.
void begin_exit();

void usb_select_view(lv_obj_t* guide, uint8_t mode)
{
    const bool expanded = lv_obj_has_state(guide, LV_STATE_FOCUSED);
    const bool active = lv_obj_has_state(s_content, LV_STATE_USER_1);
    if (mode == 2)
    {
        // Keep the live response visible while reading the full guide.
        lv_obj_align(s_status_label, expanded ? LV_ALIGN_TOP_MID : LV_ALIGN_CENTER, 0, expanded ? 6 : -20);
        lv_obj_align(guide, expanded ? LV_ALIGN_CENTER : LV_ALIGN_BOTTOM_MID, 0, expanded ? 22 : -6);
    }
    const char* shortcut = mode == 1 ? "(i)" : mode == 2 ? ">"
                                                         : "2";
    const char* hint = ::ui::i18n::tr("Press Back to exit USB mode");
    // Never hide safe removal behind a detent, shortcut or tap. Opening
    // details adds the preflight step without claiming a transfer is active.
    if (expanded && active)
        ::ui::i18n::set_label_text_fmt(guide, "%s  %s\n%s\n%s", shortcut, ::ui::i18n::tr("Finish any transfers"),
                                       ::ui::i18n::tr("Eject on computer first"), hint);
    else if (active)
        ::ui::i18n::set_label_text_fmt(guide, "%s  %s\n%s", shortcut, ::ui::i18n::tr("Eject on computer first"), hint);
    else if (expanded)
        ::ui::i18n::set_label_text_fmt(guide, "%s  %s\n%s", shortcut, ::ui::i18n::tr("USB Idle"), hint);
    else
        ::ui::i18n::set_label_text_fmt(guide, "%s  %s", shortcut, hint);
}

void usb_view(bool active, const char* message)
{
    const auto mode = ::ui::skin::layout(::ui::skin::Route::Usb).interaction();
    // No extra timer or copy of the platform's mutable message buffer.
    const char* prefix = mode == 1 ? "" : mode == 2 ? "<  "
                                                    : "1  ";
    const char* current = lv_label_get_text(s_status_label);
    const char* translated = ::ui::i18n::tr(message);
    const auto n = std::strlen(prefix);
    if (std::strncmp(current, prefix, n) || std::strcmp(current + n, translated))
        ::ui::i18n::set_label_text_fmt(s_status_label, "%s%s", prefix, translated);
    if (active != lv_obj_has_state(s_content, LV_STATE_USER_1))
    {
        lv_obj_set_state(s_content, LV_STATE_USER_1, active);
        usb_select_view(static_cast<lv_obj_t*>(lv_obj_get_user_data(s_content)), mode);
    }
}

void usb_view_event(lv_event_t* e)
{
    if (s_exit_started) return;
    auto* target = static_cast<lv_obj_t*>(lv_event_get_target(e));
    const auto code = lv_event_get_code(e);
    if (code == LV_EVENT_DEFOCUSED)
    {
        lv_obj_remove_flag(target, ::ui::skin::kCard);
        return;
    }
    if (code != LV_EVENT_FOCUSED && code != LV_EVENT_KEY) return;
    auto* guide = static_cast<lv_obj_t*>(lv_obj_get_user_data(s_content));
    const auto mode = ::ui::skin::layout(::ui::skin::Route::Usb).interaction();
    if (code == LV_EVENT_FOCUSED)
    {
        ::ui::skin::mark_card(target);
        usb_select_view(guide, mode);
        return;
    }

    const uint32_t key = lv_event_get_key(e);
    if (key == LV_KEY_BACKSPACE || key == LV_KEY_ESC)
        begin_exit();
    else if (mode == 1 && (key == 'i' || key == 'I'))
        lv_group_focus_obj(target == guide ? s_status_label : guide);
    else if (key == LV_KEY_LEFT || key == LV_KEY_UP || (mode == 2 && key == '[') || (mode == 3 && key == '1'))
        lv_group_focus_obj(s_status_label);
    else if (key == LV_KEY_RIGHT || key == LV_KEY_DOWN || (mode == 2 && key == ']') || (mode == 3 && key == '2'))
        lv_group_focus_obj(guide);
}

void usb_make_views(lv_obj_t* guide, uint8_t mode)
{
    if (mode == 1)
    {
        lv_obj_align(s_status_label, LV_ALIGN_LEFT_MID, 4, 0);
        lv_obj_align(guide, LV_ALIGN_RIGHT_MID, -4, 0);
    }
    else if (mode == 3)
    {
        lv_obj_set_flex_flow(s_content, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(s_content, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    }
    for (auto* label : {s_status_label, guide})
    {
        lv_obj_set_width(label, LV_PCT(mode == 1 ? 48 : 94));
        lv_obj_set_style_pad_all(label, 8, 0);
        lv_obj_set_style_text_line_space(label, 3, 0);
        lv_obj_set_style_text_opa(label, LV_OPA_COVER, 0);
        lv_obj_set_style_text_align(label, mode == 3 ? LV_TEXT_ALIGN_LEFT : LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_bg_opa(label, LV_OPA_COVER, LV_STATE_FOCUSED);
        lv_obj_set_style_outline_width(label, 2, LV_STATE_FOCUSED);
        lv_obj_set_style_outline_pad(label, 1, LV_STATE_FOCUSED);
        lv_obj_set_style_outline_color(label, lv_obj_get_style_text_color(label, LV_PART_MAIN), LV_STATE_FOCUSED);
        lv_obj_add_flag(label, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_CLICK_FOCUSABLE));
        lv_obj_add_event_cb(label, usb_view_event, LV_EVENT_ALL, nullptr);
        lv_group_add_obj(app_g, label);
    }
    lv_group_focus_obj(s_status_label);
}
