// Included inside the Extensions runtime. Keep focus on real, permission-checked
// buttons and use the existing staged panel as the lifetime of the reader.
enum class DirectoryMode : uint8_t
{
    Original,
    Preview,
    Tiles,
    Ledger
};

enum class DetailMode : uint8_t
{
    Original,
    Inspect,
    Pages,
    Commands
};

DirectoryMode directory_mode()
{
    return DirectoryMode(::ui::skin::layout(::ui::skin::Route::ExtensionsList).interaction());
}

DetailMode detail_mode()
{
    return DetailMode(::ui::skin::layout(::ui::skin::Route::ExtensionsDetail).interaction());
}

void package_row_focus(lv_event_t* event)
{
    auto* row = lv_event_get_target_obj(event);
    const bool active = lv_event_get_code(event) == LV_EVENT_FOCUSED;
    if (directory_mode() == DirectoryMode::Preview)
    {
        auto* summary = lv_obj_get_child(row, -1);
        if (active) lv_obj_remove_flag(summary, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(summary, LV_OBJ_FLAG_HIDDEN);
    }
    if (active)
    {
        lv_obj_update_layout(row);
        lv_obj_scroll_to_view(row, LV_ANIM_OFF);
    }
}

void directory_item(lv_obj_t* item, const packs::PackageRecord& package, DirectoryMode mode)
{
    const bool tiles = mode == DirectoryMode::Tiles;
    const bool ledger = mode == DirectoryMode::Ledger;
    ::ui::skin::mark_card(item);
    lv_obj_set_style_shadow_width(item, 0, 0);
    lv_obj_set_style_outline_width(item, 0, LV_STATE_FOCUS_KEY);
    lv_obj_remove_event_cb(item, on_focus_scroll);
    lv_obj_add_event_cb(item, package_row_focus, LV_EVENT_FOCUSED, nullptr);
    lv_obj_add_event_cb(item, package_row_focus, LV_EVENT_DEFOCUSED, nullptr);
    lv_obj_set_size(item, tiles ? LV_PCT(48) : LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_pad_all(item, ledger ? 3 : 6, 0);
    lv_obj_set_style_pad_row(item, 3, 0);
    lv_obj_set_style_pad_column(item, 4, 0);
    lv_obj_set_flex_flow(item, tiles ? LV_FLEX_FLOW_COLUMN : LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_remove_flag(item, LV_OBJ_FLAG_SCROLLABLE);
    auto text = [&](const std::string& value, lv_color_t color, int width)
    {
        auto* label = lv_label_create(item);
        lv_obj_set_width(label, LV_PCT(width));
        ::ui::i18n::set_content_label_text_raw(label, value.c_str());
        lv_obj_set_height(label, lv_obj_get_style_text_font(label, LV_PART_MAIN)->line_height);
        lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_color(label, color, 0);
        return label;
    };
    const auto ink = lv_color_hex(::ui::theme::widgets::kTextPrimary);
    const auto muted = lv_color_hex(::ui::theme::widgets::kTextMuted);
    if (ledger) text(format_size(package.archive_size_bytes), muted, 23);
    text(package.display_name, ink, tiles ? 100 : ledger ? 44
                                                         : 65);
    auto* badge = text(state_badge_text(package), state_color(package), tiles ? 100 : 28);
    if (!tiles) lv_obj_set_style_text_align(badge, LV_TEXT_ALIGN_RIGHT, 0);
    if (tiles) text(package.version + "   " + format_size(package.archive_size_bytes), muted, 100);
    else if (!ledger) lv_obj_add_flag(text(package.summary, muted, 100), LV_OBJ_FLAG_HIDDEN);
}

// In Pages the first child is a permanent touch target. The remaining
// sections retain their own wrapping and may be scrolled on small displays.
void select_section(lv_obj_t* reader, int delta)
{
    const int count = static_cast<int>(lv_obj_get_child_count(reader)) - 1;
    if (count < 1) return;
    int current = 0;
    for (int i = 0; i < count; ++i)
    {
        auto* section = lv_obj_get_child(reader, i + 1);
        if (!lv_obj_has_flag(section, LV_OBJ_FLAG_HIDDEN)) current = i;
        lv_obj_add_flag(section, LV_OBJ_FLAG_HIDDEN);
    }
    const int selected = delta ? (current + delta + count) % count : 0;
    auto* section = lv_obj_get_child(reader, selected + 1);
    lv_obj_remove_flag(section, LV_OBJ_FLAG_HIDDEN);
    auto* title = lv_obj_get_child(section, 0);
    auto* caption = lv_obj_get_child(lv_obj_get_child(reader, 0), 0);
    lv_label_set_text_fmt(caption, LV_SYMBOL_LEFT "  %d/%d   %s  " LV_SYMBOL_RIGHT,
                          selected + 1, count, lv_label_get_text(title));
    lv_obj_add_flag(title, LV_OBJ_FLAG_HIDDEN);
    lv_obj_update_layout(reader);
    lv_obj_scroll_to_y(reader, 0, LV_ANIM_OFF);
}

void reader_geometry(lv_obj_t* reader, lv_obj_t* actions, DetailMode mode)
{
    const bool commands = mode == DetailMode::Commands;
    auto* body = s_runtime.body_panel;
    lv_obj_set_height(body, LV_PCT(100));
    lv_obj_set_flex_flow(body, commands ? LV_FLEX_FLOW_ROW : LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_column(body, 3, 0);
    lv_obj_set_size(reader, commands ? 0 : LV_PCT(100), commands ? LV_PCT(100) : 0);
    lv_obj_set_flex_grow(reader, 1);
    lv_obj_add_flag(reader, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(reader, LV_DIR_VER);
    lv_obj_set_size(actions, commands ? LV_PCT(38) : LV_PCT(100), commands ? LV_PCT(100) : LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(actions, commands ? LV_FLEX_FLOW_COLUMN : LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(actions, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(actions, 3, 0);
    for (auto* part : {actions, reader})
    {
        lv_obj_set_style_pad_all(part, 0, 0);
        lv_obj_set_style_border_width(part, 0, 0);
    }
    for (auto* button : {s_runtime.detail_back_btn, s_runtime.primary_action_btn, s_runtime.uninstall_btn})
    {
        if (!button) continue;
        if (!commands)
        {
            lv_obj_set_width(button, 0);
            lv_obj_set_flex_grow(button, 1);
        }
        lv_obj_set_style_pad_hor(button, 2, 0);
        auto* label = lv_obj_get_child(button, 0);
        lv_obj_set_width(label, LV_PCT(100));
        lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    }
    const int count = int(lv_obj_get_child_count(reader));
    if (mode != DetailMode::Pages) lv_obj_set_style_pad_row(reader, 2, 0);
    for (int i = 0; i < count; ++i)
    {
        auto* card = lv_obj_get_child(reader, i);
        lv_obj_set_style_border_width(card, 0, 0);
        lv_obj_set_style_pad_all(card, commands ? 1 : 4, 0);
        if (mode != DetailMode::Pages)
        {
            lv_obj_set_style_pad_ver(card, 0, 0);
            lv_obj_set_style_text_line_space(card, 2, 0);
        }
        lv_obj_set_style_pad_row(card, 2, 0);
    }
    if (mode == DetailMode::Pages)
    {
        auto* turn = lv_btn_create(reader);
        widget_styles::apply_btn_basic(turn);
        lv_obj_set_size(turn, LV_PCT(100), ::ui::page_profile::resolve_control_button_height());
        auto* caption = lv_label_create(turn);
        lv_obj_center(caption);
        lv_obj_move_to_index(turn, 0);
        const auto flip = [](lv_event_t* event)
        {
            auto* obj = lv_event_get_target_obj(event);
            auto* device = lv_indev_active();
            lv_point_t point{};
            if (device) lv_indev_get_point(device, &point);
            lv_area_t box{};
            lv_obj_get_coords(obj, &box);
            select_section(lv_obj_get_parent(obj), device && point.x < (box.x1 + box.x2) / 2 ? -1 : 1);
        };
        lv_obj_add_event_cb(turn, flip, LV_EVENT_CLICKED, nullptr);
        select_section(reader, 0);
    }
}

bool package_key(lv_obj_t* target, uint32_t key)
{
    const bool horizontal = key == LV_KEY_LEFT || key == LV_KEY_RIGHT;
    if (s_runtime.menu.is_open() || (!horizontal && key != LV_KEY_UP && key != LV_KEY_DOWN)) return false;
    const int delta = key == LV_KEY_LEFT || key == LV_KEY_UP ? -1 : 1;
    if (s_runtime.view == MainView::List && directory_mode() != DirectoryMode::Original)
    {
        auto& rows = s_runtime.list_buttons;
        auto it = std::find(rows.begin(), rows.end(), target);
        if (it == rows.end()) return false;
        const auto mode = directory_mode();
        int stride = mode == DirectoryMode::Tiles && !horizontal ? 2 : 1;
        if (horizontal && mode != DirectoryMode::Tiles)
        {
            const int pitch = lv_obj_get_height(target) + lv_obj_get_style_pad_row(s_runtime.body_panel, LV_PART_MAIN);
            stride = std::max(1, lv_obj_get_content_height(s_runtime.body_host) / std::max(1, pitch));
        }
        const int index = int(it - rows.begin());
        const int next = std::clamp(index + delta * stride, 0, int(rows.size()) - 1);
        if (index == next && !horizontal) return false;
        lv_group_focus_obj(rows[next]);
        return true;
    }
    if (s_runtime.view != MainView::Detail || detail_mode() == DetailMode::Original ||
        !s_runtime.detail_back_btn || (target != s_runtime.detail_back_btn && target != s_runtime.primary_action_btn && target != s_runtime.uninstall_btn)) return false;
    const auto mode = detail_mode();
    auto* reader = lv_obj_get_child(s_runtime.body_panel, 0);
    if (mode == DetailMode::Pages && horizontal)
        select_section(reader, delta);
    else if ((mode == DetailMode::Commands && horizontal) ||
             (mode == DetailMode::Inspect && !horizontal) ||
             (mode == DetailMode::Pages && !horizontal &&
              (delta > 0 ? lv_obj_get_scroll_bottom(reader) > 0 : lv_obj_get_scroll_top(reader) > 0)))
    {
        const int line = lv_obj_get_style_text_font(reader, LV_PART_MAIN)->line_height + 2;
        const int rows = lv_obj_get_content_height(reader) / line;
        const int step = mode == DetailMode::Commands ? line : std::max(1, rows * 2 / 3) * line;
        lv_obj_scroll_to_y(reader, lv_obj_get_scroll_y(reader) + step * delta, LV_ANIM_OFF);
    }
    else
    {
        if (delta > 0) lv_group_focus_next(app_g);
        else lv_group_focus_prev(app_g);
    }
    return true;
}
