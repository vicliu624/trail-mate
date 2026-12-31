// Review advances by visible text segments. LVGL caret positions count code
// points, not bytes. A secret always behaves as one segment, even if revealed.
static bool field_jump(lv_obj_t* field, bool forward)
{
    const uint32_t cursor = lv_textarea_get_cursor_pos(field);
    if (g_state.editing_item && g_state.editing_item->mask_text)
    {
        lv_textarea_set_cursor_pos(field, forward ? LV_TEXTAREA_CURSOR_LAST : 0);
        return lv_textarea_get_cursor_pos(field) != cursor;
    }
    uint32_t pos = 0;
    uint32_t previous = 0;
    bool boundary = true;
    for (auto* p = lv_textarea_get_text(field); *p; ++p)
    {
        if ((static_cast<unsigned char>(*p) & 0xc0) == 0x80) continue;
        const bool separator = std::strchr(" -_./:", *p) != nullptr;
        if (boundary && !separator)
        {
            if (forward && pos > cursor) break;
            if (pos < cursor) previous = pos;
        }
        boundary = separator;
        ++pos;
    }
    const auto next = forward ? pos : previous;
    if (next == cursor) return false;
    lv_textarea_set_cursor_pos(field, next);
    return true;
}

static void field_review_click(lv_event_t* event)
{
    auto* indev = lv_indev_active();
    if (!indev || !g_state.modal_textarea) return;
    lv_area_t area{};
    lv_point_t point{};
    lv_obj_get_coords(lv_event_get_current_target_obj(event), &area);
    lv_indev_get_point(indev, &point);
    lv_group_focus_obj(g_state.modal_textarea);
    field_jump(g_state.modal_textarea, point.x > (area.x1 + area.x2) / 2);
}

struct FieldControls
{
    lv_obj_t* title;
    lv_obj_t* save_label;
    lv_obj_t* cancel_label;
};

// Bind navigation to the existing controls. The theme never receives the
// contents, changes the save callback, or turns a shortcut into a submission.
static void field_controls_key(lv_event_t* event)
{
    const auto code = lv_event_get_code(event);
    if (code != LV_EVENT_KEY && code != LV_EVENT_FOCUSED) return;
    auto* field = g_state.modal_textarea;
    auto* target = lv_event_get_current_target_obj(event);
    auto* controls = static_cast<const FieldControls*>(lv_event_get_user_data(event));
    if (!field || !controls || lv_obj_get_group(target) != g_state.modal_group) return;
    auto* save = lv_obj_get_parent(controls->save_label);
    auto* cancel = lv_obj_get_parent(controls->cancel_label);
    auto* actions = lv_obj_get_parent(save);
    const auto mode = reinterpret_cast<uintptr_t>(lv_obj_get_user_data(actions));
    if (code == LV_EVENT_FOCUSED)
    {
        // Numeric commands are unavailable while typing. Reuse the existing
        // labels and update them only when crossing the editing boundary.
        const bool numbered = target != field;
        if (mode != 3 || !g_state.editing_item || lv_obj_has_state(actions, LV_STATE_USER_1) == numbered) return;
        lv_obj_set_state(actions, LV_STATE_USER_1, numbered);
        auto* title = controls->title;
        lv_label_set_text_fmt(title, "%s%s", numbered ? "0   " : "", ::ui::i18n::tr(g_state.editing_item->label));
        lv_label_set_text_fmt(controls->save_label, "%s%s", numbered ? "1   " : "", ::ui::i18n::tr("Save"));
        lv_label_set_text_fmt(controls->cancel_label, "%s%s", numbered ? "2   " : "", ::ui::i18n::tr("Cancel"));
        return;
    }
    const auto key = lv_event_get_key(event);
    const bool up = key == LV_KEY_UP;
    const bool down = key == LV_KEY_DOWN;
    lv_obj_t* next = nullptr;
    if (target == field)
    {
        // Preserve normal left/right, Home/End, digits and IME candidate keys.
        if (!(up || down) || (s_text_modal_ime && s_text_modal_ime->mode() == ::ui::widgets::ImeWidget::Mode::SCRIPT)) return;
        if (mode == 2)
        {
            if (!field_jump(field, down) && down) next = cancel;
        }
        else next = (mode == 1 ? up : down) ? save : cancel;
    }
    else if (mode == 3 && key >= '0' && key <= '2')
    {
        if (key == '0') next = field;
        else next = key == '1' ? save : cancel;
    }
    else if (up || down)
    {
        if (mode == 2) next = field;
        else if (mode == 3 && target == (up ? save : cancel)) next = field;
        else next = target == save ? cancel : save;
    }
    else if (key == LV_KEY_LEFT || key == LV_KEY_RIGHT)
    {
        if (mode == 1 && key == LV_KEY_LEFT) next = field;
        else next = target == save ? cancel : save;
    }
    else return;
    lv_event_stop_processing(event);
    lv_event_stop_bubbling(event);
    if (next) lv_group_focus_obj(next);
}

static void install_field_controls(uint8_t mode, FieldControls buttons, lv_obj_t* entry,
                                   lv_coord_t height, lv_coord_t ime_height, const char* name)
{
    // Only one text modal is active. Callbacks must outlive this stack frame.
    static FieldControls s_controls{};
    s_controls = buttons;
    auto* title = buttons.title;
    auto* panel = lv_obj_get_parent(title);
    auto* field = g_state.modal_textarea;
    auto* save = lv_obj_get_parent(buttons.save_label);
    auto* cancel = lv_obj_get_parent(buttons.cancel_label);
    auto* actions = lv_obj_get_parent(save);
    // A one-line editor pans with the caret. Hide the redundant scrollbar
    // without disabling LVGL's horizontal scrolling.
    lv_obj_set_scrollbar_mode(field, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_user_data(actions, reinterpret_cast<void*>(static_cast<uintptr_t>(mode)));
    const auto keys = static_cast<lv_event_code_t>((mode == 3 ? LV_EVENT_ALL : LV_EVENT_KEY) | LV_EVENT_PREPROCESS);
    lv_obj_add_event_cb(field, field_controls_key, keys, &s_controls);
    lv_obj_add_event_cb(save, field_controls_key, keys, &s_controls);
    lv_obj_add_event_cb(cancel, field_controls_key, keys, &s_controls);

    const auto gap = lv_obj_get_style_pad_row(panel, LV_PART_MAIN);
    // The overlay already excludes the header. Size to content within it so
    // the original fixed modal cap cannot clip the last touch keyboard row.
    const auto limit = lv_obj_get_style_height(lv_obj_get_parent(panel), LV_PART_MAIN);
    const auto padding = lv_obj_get_style_pad_top(panel, LV_PART_MAIN);
    lv_obj_set_style_max_height(panel, limit, LV_PART_MAIN);
    lv_obj_set_height(panel, LV_SIZE_CONTENT);
    lv_obj_add_flag(panel, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(panel, LV_DIR_VER);
    lv_obj_set_style_pad_column(actions, gap, LV_PART_MAIN);
    lv_obj_set_style_pad_row(actions, gap, LV_PART_MAIN);

    if (mode == 1)
    {
        // Keep the IME at full width under the field and side actions.
        const auto row = std::max<lv_coord_t>(36, height);
        lv_obj_set_flex_align(panel, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
        lv_obj_set_size(title, LV_PCT(64), row);
        lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_LEFT, LV_PART_MAIN);
        lv_obj_set_style_pad_top(title, (row - 20) / 2, LV_PART_MAIN);
        lv_obj_set_size(entry, LV_PCT(64), row);
        lv_obj_add_flag(actions, LV_OBJ_FLAG_IGNORE_LAYOUT);
        lv_obj_set_align(actions, LV_ALIGN_TOP_RIGHT);
        lv_obj_set_size(actions, LV_PCT(33), row * 2 + gap);
        lv_obj_set_flex_flow(actions, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_size(save, LV_PCT(100), row);
        lv_obj_set_size(cancel, LV_PCT(100), row);
        return;
    }

    if (mode == 2)
    {
        lv_label_set_text_fmt(title, "<    %s    >", ::ui::i18n::tr(name));
        lv_obj_add_flag(title, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(title, field_review_click, LV_EVENT_CLICKED, nullptr);
    }
    else
    {
        lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_LEFT, LV_PART_MAIN);
        // Large touch keyboards may leave only one row for commands.
        if (2 * padding + 24 + 36 + ime_height + 2 * height + 4 * gap <= limit)
        {
            lv_obj_set_flex_flow(actions, LV_FLEX_FLOW_COLUMN);
            lv_obj_set_height(actions, 2 * height + gap);
            lv_obj_set_width(save, LV_PCT(100));
            lv_obj_set_width(cancel, LV_PCT(100));
            return;
        }
    }
    lv_obj_set_flex_grow(save, 1);
    lv_obj_set_flex_grow(cancel, 1);
}
