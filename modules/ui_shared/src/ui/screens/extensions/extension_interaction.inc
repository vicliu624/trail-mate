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

const char* package_kind(const packs::PackageRecord& package)
{
    if (package.package_type == "locale-bundle") return "Lang";
    if (package.package_type == "input-bundle") return "Input";
    if (package.package_type == "content-bundle") return "Content";
    return "Local";
}

void package_task_label(DirectoryMode mode)
{
    auto* label = s_runtime.status_label;
    const auto count = static_cast<unsigned>(s_runtime.filtered_indices.size());
    const bool installed = s_runtime.filter == PackageFilter::Installed;
    if (mode == DirectoryMode::Preview)
    {
        unsigned ready = 0;
        for (auto i : s_runtime.filtered_indices)
            if (can_install_or_update(s_runtime.packages[i])) ++ready;
        lv_label_set_text_fmt(label, "[R]  Next %s    %u / %u", installed ? "update" : "ready", ready, count);
    }
    else
    {
        lv_label_set_text_fmt(label, "%s    %s  %u", mode == DirectoryMode::Tiles ? "[K]  Group by type" : "[S]  Compare size",
                              installed ? "Installed" : "Catalog", count);
    }
}

// The header survives a trip through details. Its token is valid only in the
// current catalog and is rebound by ID on every reload.
void package_pin(std::size_t index)
{
    if (s_runtime.header_card)
        lv_obj_set_user_data(s_runtime.header_card, index == kInvalidIndex ? nullptr : reinterpret_cast<void*>(index + 1));
}

bool package_eligible(std::size_t index)
{
    if (index >= s_runtime.packages.size()) return false;
    const auto& package = s_runtime.packages[index];
    const auto mode = directory_mode();
    if (package.id.empty() || !is_extension_package(package) ||
        package.installed != (s_runtime.filter == PackageFilter::Installed)) return false;
    if (mode != DirectoryMode::Tiles &&
        (mode != DirectoryMode::Ledger || !package.archive_size_bytes ||
         !package.compatible_memory_profile || !package.compatible_firmware)) return false;
    for (const auto& other : s_runtime.packages)
        if (&other != &package && other.id == package.id) return false;
    return true;
}

std::size_t package_anchor()
{
    if (!s_runtime.header_card) return kInvalidIndex;
    const auto token = reinterpret_cast<uintptr_t>(lv_obj_get_user_data(s_runtime.header_card));
    return token && package_eligible(token - 1) ? token - 1 : kInvalidIndex;
}

void package_apply(DirectoryMode mode, std::size_t index, bool reset)
{
    const auto& rows = s_runtime.list_buttons;
    const auto& indices = s_runtime.filtered_indices;
    const auto& base = s_runtime.packages[index];
    auto* panel = s_runtime.body_panel;
    package_pin(reset ? kInvalidIndex : index);
    if (reset) lv_obj_remove_state(panel, LV_STATE_USER_1);
    else lv_obj_add_state(panel, LV_STATE_USER_1);
    if (mode == DirectoryMode::Tiles)
    {
        unsigned count = 0;
        const char* type = package_kind(base);
        for (std::size_t i = 0; i < rows.size(); ++i)
        {
            if (!reset && std::strcmp(package_kind(s_runtime.packages[indices[i]]), type))
                lv_obj_add_flag(rows[i], LV_OBJ_FLAG_HIDDEN);
            else
            {
                lv_obj_remove_flag(rows[i], LV_OBJ_FLAG_HIDDEN);
                ++count;
            }
        }
        if (!reset) lv_label_set_text_fmt(s_runtime.status_label, "[K]  All types    %s  %u", type, count);
    }
    else if (mode == DirectoryMode::Ledger)
    {
        const auto ref = base.archive_size_bytes;
        for (std::size_t i = 0; i < rows.size(); ++i)
        {
            auto* size = static_cast<lv_obj_t*>(lv_obj_get_user_data(rows[i]));
            const auto bytes = s_runtime.packages[indices[i]].archive_size_bytes;
            if (!bytes) lv_label_set_text(size, "--");
            else if (reset) lv_label_set_text(size, format_size(bytes).c_str());
            else if (indices[i] == index) lv_label_set_text(size, "= Base");
            else if (bytes == ref) lv_label_set_text(size, "0 KB");
            else lv_label_set_text_fmt(size, "%s%s", bytes > ref ? "+" : "-",
                                       format_size(bytes > ref ? bytes - ref : ref - bytes).c_str());
        }
        if (!reset) lv_label_set_text_fmt(s_runtime.status_label, "[S]  Reset    Base  %s", format_size(ref).c_str());
    }
    if (reset) package_task_label(mode);
}

void package_task()
{
    const auto& rows = s_runtime.list_buttons;
    const auto& indices = s_runtime.filtered_indices;
    if (!app_g || s_runtime.menu.is_open() || s_runtime.view != MainView::List ||
        rows.empty() || indices.size() != rows.size()) return;
    auto* focused = lv_group_get_focused(app_g);
    auto it = std::find(rows.begin(), rows.end(), focused);
    if (it == rows.end())
    {
        it = rows.begin();
        while (it != rows.end() && lv_obj_has_flag(*it, LV_OBJ_FLAG_HIDDEN)) ++it;
        if (it == rows.end()) return;
        focused = *it;
        lv_group_focus_obj(focused);
    }
    auto pos = static_cast<std::size_t>(it - rows.begin());
    const auto mode = directory_mode();
    if (mode == DirectoryMode::Preview)
    {
        for (std::size_t i = 0; i < rows.size(); ++i)
        {
            pos = (pos + 1) % rows.size();
            if (!can_install_or_update(s_runtime.packages[indices[pos]])) continue;
            lv_group_focus_obj(rows[pos]);
            return;
        }
        ::ui::feedback::show_notice(s_runtime.filter == PackageFilter::Installed ? "No updates" : "No compatible packages", 1200);
        return;
    }
    const bool reset = lv_obj_has_state(s_runtime.body_panel, LV_STATE_USER_1);
    if (!reset && !package_eligible(indices[pos]))
    {
        ::ui::feedback::show_notice(mode == DirectoryMode::Ledger ? "Comparison unavailable" : "Group unavailable", 1200);
        return;
    }
    package_apply(mode, indices[pos], reset);
    if (mode == DirectoryMode::Tiles) lv_obj_scroll_to_view_recursive(focused, LV_ANIM_OFF);
}

void package_task_cb(lv_event_t*)
{
    package_task();
}

// Reserve the expanded summary once per viewport. Distribute the remainder
// by row ordinal so the last, overlapping page also contains whole rows.
void package_tracks(lv_obj_t* focused)
{
    auto* host = s_runtime.body_host;
    auto* panel = s_runtime.body_panel;
    const auto& rows = s_runtime.list_buttons;
    if (lv_obj_get_parent(focused) != panel || rows.empty()) return;
    lv_obj_update_layout(host);
    const int gap = lv_obj_get_style_pad_row(panel, LV_PART_MAIN);
    auto* summary = static_cast<lv_obj_t*>(lv_obj_get_user_data(focused));
    const int extra = lv_obj_get_height(summary) + lv_obj_get_style_pad_row(focused, LV_PART_MAIN);
    int title = 0;
    for (uint32_t i = 0; i < lv_obj_get_child_count(focused); ++i)
    {
        auto* part = lv_obj_get_child(focused, i);
        if (part != summary) title = std::max<int>(title, lv_obj_get_height(part));
    }
    const int minimum = title + lv_obj_get_style_pad_top(focused, LV_PART_MAIN) + lv_obj_get_style_pad_bottom(focused, LV_PART_MAIN) +
                        2 * lv_obj_get_style_border_width(focused, LV_PART_MAIN);
    const int available = lv_obj_get_content_height(host) + gap - extra;
    if (available < minimum + gap)
    {
        lv_obj_scroll_to_view_recursive(focused, LV_ANIM_OFF);
        return;
    }
    const int tracks = available / (minimum + gap);
    const int count = static_cast<int>(rows.size());
    for (int i = 0; i < count; ++i)
    {
        const int height = available / tracks - gap + (i % tracks < available % tracks);
        lv_obj_set_height(rows[i], height + (rows[i] == focused ? extra : 0));
    }
    const int page = lv_obj_get_index(focused) / tracks;
    const int first = std::min(page * tracks, std::max(0, count - tracks));
    lv_obj_update_layout(host);
    lv_obj_scroll_to_y(host, lv_obj_get_y(rows[first]), LV_ANIM_OFF);
}

void package_row_focus(lv_event_t* event)
{
    auto* row = lv_event_get_target_obj(event);
    const bool active = lv_event_get_code(event) == LV_EVENT_FOCUSED;
    // Use the focused card's ink even for a blocked package. Preserve its
    // explicit warning text and restore the alert color when focus leaves.
    if (auto* warning = static_cast<lv_obj_t*>(lv_event_get_user_data(event)))
        lv_obj_set_style_text_color(warning, active ? lv_color_hex(::ui::theme::widgets::kTextPrimary) : ::ui::theme::error(), 0);
    if (directory_mode() == DirectoryMode::Preview)
    {
        auto* summary = static_cast<lv_obj_t*>(lv_obj_get_user_data(row));
        if (active) lv_obj_remove_flag(summary, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(summary, LV_OBJ_FLAG_HIDDEN);
        if (active) package_tracks(row);
        return;
    }
    if (active)
    {
        lv_obj_scroll_to_view_recursive(row, LV_ANIM_OFF);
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
    lv_obj_set_size(item, tiles ? LV_PCT(48) : LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_pad_all(item, ledger ? 3 : 6, 0);
    lv_obj_set_style_pad_row(item, 3, 0);
    lv_obj_set_style_pad_column(item, 4, 0);
    lv_obj_set_flex_flow(item, tiles ? LV_FLEX_FLOW_COLUMN : LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_remove_flag(item, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(item, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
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
    const auto size = package.archive_size_bytes ? format_size(package.archive_size_bytes) : "--";
    if (ledger) lv_obj_set_user_data(item, text(size, muted, 25));
    text(ledger ? package.version + "  " + package.display_name : package.display_name, ink,
         tiles ? 100 : ledger ? 45
                              : 65);
    const bool blocked = !package.compatible_firmware || !package.compatible_memory_profile;
    auto* badge = text(tiles ? state_badge_text(package) + " / " + package_kind(package) : state_badge_text(package),
                       blocked ? state_color(package) : ink, tiles ? 100 : ledger ? 25
                                                                                  : 28);
    lv_obj_add_event_cb(item, package_row_focus, LV_EVENT_FOCUSED, blocked ? badge : nullptr);
    lv_obj_add_event_cb(item, package_row_focus, LV_EVENT_DEFOCUSED, blocked ? badge : nullptr);
    if (!tiles) lv_obj_set_style_text_align(badge, LV_TEXT_ALIGN_RIGHT, 0);
    if (tiles) text(package.version + "   " + size, muted, 100);
    else if (!ledger)
    {
        auto* summary = text(package.version + "   " + size + "\n" + package.summary, muted, 100);
        lv_obj_set_user_data(item, summary);
        lv_obj_set_height(summary, 2 * lv_obj_get_style_text_font(summary, LV_PART_MAIN)->line_height + 3);
        lv_obj_add_flag(summary, LV_OBJ_FLAG_HIDDEN);
    }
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
    auto* title = lv_obj_get_child_by_type(section, 0, &lv_label_class);
    auto* caption = static_cast<lv_obj_t*>(lv_obj_get_user_data(reader));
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
        auto* label = lv_obj_get_child_by_type(button, 0, &lv_label_class);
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
        lv_obj_set_user_data(reader, caption);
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
    if (s_runtime.menu.is_open()) return false;
    const bool arrow = horizontal || key == LV_KEY_UP || key == LV_KEY_DOWN;
    const int delta = key == LV_KEY_LEFT || key == LV_KEY_UP ? -1 : 1;
    if (s_runtime.view == MainView::List && directory_mode() != DirectoryMode::Original)
    {
        auto& rows = s_runtime.list_buttons;
        auto it = std::find(rows.begin(), rows.end(), target);
        if (it == rows.end()) return false;
        const auto mode = directory_mode();
        if ((mode == DirectoryMode::Preview && (key == 'r' || key == 'R')) ||
            (mode == DirectoryMode::Tiles && (key == 'k' || key == 'K')) ||
            (mode == DirectoryMode::Ledger && (key == 's' || key == 'S')))
        {
            package_task();
            return true;
        }
        if (!arrow) return false;
        int stride = mode == DirectoryMode::Tiles && !horizontal ? 2 : 1;
        if (horizontal && mode != DirectoryMode::Tiles)
        {
            const int pitch = lv_obj_get_height(target) + lv_obj_get_style_pad_row(s_runtime.body_panel, LV_PART_MAIN);
            stride = std::max(2, lv_obj_get_content_height(s_runtime.body_host) / std::max(1, pitch));
        }
        const int index = int(it - rows.begin());
        int next = index;
        for (int i = index + delta; stride && i >= 0 && i < int(rows.size()); i += delta)
        {
            if (lv_obj_has_flag(rows[i], LV_OBJ_FLAG_HIDDEN)) continue;
            next = i;
            --stride;
        }
        if (index == next && !horizontal) return false;
        lv_group_focus_obj(rows[next]);
        return true;
    }
    if (!arrow || s_runtime.view != MainView::Detail || detail_mode() == DetailMode::Original ||
        !s_runtime.detail_back_btn || (target != s_runtime.detail_back_btn && target != s_runtime.primary_action_btn && target != s_runtime.uninstall_btn)) return false;
    const auto mode = detail_mode();
    auto* reader = static_cast<lv_obj_t*>(lv_obj_get_user_data(s_runtime.body_panel));
    if (!reader) return false;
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
