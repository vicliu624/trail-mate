// A release can be offered, invalid, or already installed. Only the last
// state has a next-boot choice. Leave install, removal and recovery on their
// original guarded callbacks. The staged panel owns the entire choice.
enum class ChoiceMode : uint8_t
{
    Original,
    Inspect,
    Pages,
    Numbered
};

bool theme_reviewing()
{
    return s_runtime.view == MainView::Theme && s_runtime.body_panel &&
           lv_obj_has_state(s_runtime.body_panel, LV_STATE_USER_1);
}

ChoiceMode theme_chooser_mode()
{
    using ::ui::skin::Route;
    const auto* item = ::ui::skin::preview();
    if (!item || !item->can_change_layout()) return ChoiceMode::Original;
    return ChoiceMode(::ui::skin::layout(theme_reviewing() ? Route::ThemeActivate
                                         : item->selected  ? Route::Restore
                                                           : Route::Preview)
                          .interaction());
}

// Draw only the dimensions reported by browse() for the verified dashboard.
// Switching layout slots does not load the other slot's dashboard into the
// review record. Never substitute the running menu or invent icons for it.
void theme_chooser_geometry(lv_event_t* event)
{
    const auto* item = ::ui::skin::preview();
    auto* label = lv_event_get_target_obj(event);
    auto* body = lv_obj_get_parent(label);
    if (body != s_runtime.body_panel || !item || !item->columns || !item->rows ||
        !lv_obj_has_state(body, LV_STATE_USER_4) || lv_obj_has_state(body, LV_STATE_USER_2))
        return;
    lv_area_t box{};
    lv_obj_get_coords(label, &box);
    const int height = lv_area_get_height(&box);
    const int pitch = std::min({9, 66 / item->columns, (height - 4) / item->rows});
    if (pitch < 3) return;
    const int left = box.x1 + (74 - pitch * item->columns) / 2;
    const int top = box.y1 + (height - pitch * item->rows) / 2;
    lv_draw_rect_dsc_t cell;
    lv_draw_rect_dsc_init(&cell);
    cell.bg_color = lv_obj_get_style_text_color(label, LV_PART_MAIN);
    for (int y = top; y < top + item->rows * pitch; y += pitch)
        for (int x = left; x < left + item->columns * pitch; x += pitch)
        {
            const lv_area_t slot{x, y, x + pitch - 3, y + pitch - 3};
            lv_draw_rect(lv_event_get_layer(event), &cell, &slot);
        }
}

void theme_chooser_layout(ChoiceMode mode, lv_obj_t* label)
{
    auto* body = s_runtime.body_panel;
    auto* primary = s_runtime.primary_action_btn;
    auto* back = s_runtime.detail_back_btn;
    const bool split = mode == ChoiceMode::Inspect;
    const bool commands = mode == ChoiceMode::Numbered;
#if defined(TRAIL_MATE_CARDPUTER_ZERO_LINUX)
    const bool stack = commands && ::ui::skin::layout(::ui::skin::Route::ThemeActivate).columns() != 2;
    constexpr int step = 21;
#else
    const bool stack = commands;
    const int step = ::ui::page_profile::resolve_control_button_height() + 3;
#endif
    const bool actions_first = lv_obj_get_index(back) < lv_obj_get_index(label);
    const bool swap = lv_obj_get_index(primary) < lv_obj_get_index(back);
    if (split) lv_obj_set_layout(body, LV_LAYOUT_NONE);
    else if (stack)
    {
        lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN);
        if (lv_display_get_vertical_resolution(lv_obj_get_display(body)) <= 240)
            lv_obj_set_style_pad_row(body, 0, 0);
    }
    else
    {
        lv_obj_set_flex_flow(body, LV_FLEX_FLOW_ROW_WRAP);
        lv_obj_set_flex_align(body, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);
    }
    const auto direction = actions_first ? 0 : LV_PCT(54);
    lv_obj_set_width(label, split ? LV_PCT(52) : LV_PCT(100));
    lv_obj_set_pos(label, split && actions_first ? LV_PCT(48) : 0, 0);
    lv_obj_set_style_pad_ver(label, commands ? 0 : split ? 4
                                                         : 6,
                             0);
    lv_obj_set_style_pad_hor(label, commands ? 0 : 4, 0);
    for (uint32_t i = 0; i < lv_obj_get_child_count(body); ++i)
    {
        auto* child = lv_obj_get_child(body, i);
        if (child == label) continue;
        const bool pair = child == primary || child == back;
        const int row = pair ? int((child == primary) != swap) : 2;
        lv_obj_set_pos(child, split ? direction : 0, split ? step * row : 0);
        lv_obj_set_width(child, split ? LV_PCT(46) : pair && !stack ? LV_PCT(47)
                                                                    : LV_PCT(100));
        if (pair || child == s_runtime.uninstall_btn)
            lv_obj_align(lv_obj_get_child_by_type(child, 0, &lv_label_class), commands ? LV_ALIGN_LEFT_MID : LV_ALIGN_CENTER, commands ? 4 : 0, 0);
    }
}

void theme_chooser_paint()
{
    const auto mode = theme_chooser_mode();
    if (mode == ChoiceMode::Original) return;
    const auto* item = ::ui::skin::preview();
    auto* body = s_runtime.body_panel;
    auto* label = static_cast<lv_obj_t*>(lv_obj_get_user_data(body));
    const bool decision = theme_reviewing();
    const bool variant = lv_obj_has_state(body, LV_STATE_USER_2);
    const bool compare = lv_obj_has_state(body, LV_STATE_USER_3);
    std::string next = std::strcmp(item->next, "Default") ? item->next : ::ui::i18n::tr("Default");
    const char* action = ::ui::i18n::tr(variant ? ::ui::skin::layout_label() : ::ui::skin::selection_label());
    // The primary action on an installed, unselected release always selects
    // its first slot. 3.0 calls it List, authored layouts call it A.
    const char* target = action;
    if (!variant)
    {
        const bool authored = !std::strcmp(::ui::skin::layout_label(), "Layout B");
        target = ::ui::i18n::tr(item->selected ? "Default" : authored ? "Layout A"
                                                                      : "Use List");
    }
    theme_chooser_layout(mode, label);
    const auto caption = [mode](lv_obj_t* button, unsigned number, const char* key)
    {
        auto* text = lv_obj_get_child_by_type(button, 0, &lv_label_class);
        if (mode == ChoiceMode::Numbered)
            lv_label_set_text_fmt(text, "%u  %s", number, ::ui::i18n::tr(key));
        else if (mode == ChoiceMode::Inspect && number == 2)
            lv_label_set_text_fmt(text, "[A]  %s", ::ui::i18n::tr(key));
        else ::ui::i18n::set_label_text(text, key);
    };
    caption(s_runtime.detail_back_btn, 1, decision ? "Cancel" : "Back");
    caption(s_runtime.primary_action_btn, 2, decision ? "Confirm" : ::ui::skin::selection_label());
    if (s_runtime.uninstall_btn && !decision) caption(s_runtime.uninstall_btn, 3, "Uninstall");

    // Keep the requested action and the release visible on both sides of a
    // comparison. In particular, the current next-boot value is not a draft.
    if (decision)
    {
        std::string change(action);
        if (!variant && !item->selected) change.append("  |  ").append(target);
        set_status_text(change.append("  |  ").append(::ui::i18n::tr("Changes take effect on restart.")));
    }
    std::string release(item->release);
    const bool compact = mode == ChoiceMode::Inspect && lv_display_get_horizontal_resolution(lv_obj_get_display(body)) <= 320;
    // Omit the repeated release only when the selected, unabridged ID and
    // version match byte for byte. Read the actual pending slot, which may
    // differ from the running slot. Keep shortened identities intact.
    const auto id = release.find(' ');
    if (item->selected && id != std::string::npos && release.find('~') == std::string::npos)
    {
        const auto length = release.size() - id - 1;
        if (next.size() == length + 2 && next[length] == ' ' &&
            next.compare(0, length, release, id + 1, length) == 0)
        {
            if (next.back() == 'A') next = ::ui::i18n::tr("Layout A");
            else if (next.back() == 'B') next = ::ui::i18n::tr("Layout B");
        }
    }
    if (compact)
    {
        const auto version = release.rfind(' ');
        if (version != std::string::npos) release[version] = '\n';
        if (next.size() > 12 && next == item->next)
        {
            const auto split = next.find(' ');
            if (split != std::string::npos) next[split] = '\n';
            next.insert(0, "\n");
        }
    }
    const auto summary = ::ui::i18n::format("%s\nNext: %s", release.c_str(), next.c_str());
    const auto primary = lv_color_hex(::ui::theme::widgets::kTextPrimary);
    lv_obj_set_style_text_align(label, mode == ChoiceMode::Pages ? LV_TEXT_ALIGN_CENTER : LV_TEXT_ALIGN_LEFT, 0);
    lv_obj_set_style_text_color(label, primary, 0);
    lv_obj_set_style_bg_color(label, primary, 0);
    lv_obj_set_style_bg_opa(label, mode == ChoiceMode::Numbered ? LV_OPA_TRANSP : LV_OPA_10, 0);
    if (mode == ChoiceMode::Inspect)
    {
        if (compare != decision)
            lv_label_set_text_fmt(label, "[I]  %s\n%s\n>  %s", action, release.c_str(), target);
        else lv_label_set_text_fmt(label, "[I]  %s\n%s", target, summary.c_str());
    }
    else if (mode == ChoiceMode::Pages)
    {
        if (lv_obj_has_state(body, LV_STATE_USER_4))
        {
            if (variant)
            {
                lv_label_set_text_fmt(label, "<  3/3  >    %s\n%s", action, ::ui::i18n::tr("Changes take effect on restart."));
                return;
            }
            if (item->columns && item->rows)
                lv_obj_set_style_pad_left(label, 74, 0);
            const auto details = item->columns && item->rows
                                     ? ::ui::i18n::format("%s | %ux%u | %u routes", item->release,
                                                          unsigned(item->columns), unsigned(item->rows), unsigned(item->routes))
                                     : ::ui::i18n::format("%s | Native layout | %u routes", item->release, unsigned(item->routes));
            lv_label_set_text_fmt(label, "<  3/3  >\n%s", details.c_str());
        }
        else if (compare)
            lv_label_set_text_fmt(label, "<  2/3  >    %s", summary.c_str());
        else lv_label_set_text_fmt(label, "<  1/3  >    %s\n%s", target, item->release);
    }
    else lv_label_set_text_fmt(label, "> %s", summary.c_str());
}

void theme_chooser_turn(int delta)
{
    auto* body = s_runtime.body_panel;
    const int count = theme_chooser_mode() == ChoiceMode::Pages ? 3 : 2;
    const int current = lv_obj_has_state(body, LV_STATE_USER_4) ? 2 : lv_obj_has_state(body, LV_STATE_USER_3);
    const int page = (current + delta + count) % count;
    lv_obj_set_state(body, LV_STATE_USER_3, page == 1);
    lv_obj_set_state(body, LV_STATE_USER_4, page == 2);
    theme_chooser_paint();
}

void theme_chooser_label(lv_event_t* event)
{
    if (s_runtime.view != MainView::Theme || s_runtime.menu.is_open() ||
        lv_event_get_target(event) != lv_obj_get_user_data(s_runtime.body_panel))
        return;
    const auto mode = theme_chooser_mode();
    if (mode != ChoiceMode::Inspect && mode != ChoiceMode::Pages) return;
    lv_point_t point{};
    lv_area_t bounds{};
    auto* device = lv_indev_active();
    if (device) lv_indev_get_point(device, &point);
    lv_obj_get_coords(lv_event_get_target_obj(event), &bounds);
    theme_chooser_turn(device && point.x < (bounds.x1 + bounds.x2) / 2 ? -1 : 1);
}

bool theme_chooser_key(uint32_t key)
{
    if (s_runtime.menu.is_open() || !app_g || lv_group_get_default() != app_g) return false;
    const auto mode = theme_chooser_mode();
    if (mode == ChoiceMode::Original) return false;
    const bool horizontal = key == LV_KEY_LEFT || key == LV_KEY_RIGHT;
    if ((mode == ChoiceMode::Inspect && (key == 'i' || key == 'I')) ||
        (mode == ChoiceMode::Pages && horizontal))
    {
        theme_chooser_turn(key == LV_KEY_LEFT ? -1 : 1);
        return true;
    }

    // Shortcuts choose a control, never invoke it. Confirmation always starts
    // on Cancel, including after opening a layout choice from the bottom menu.
    lv_obj_t* focus = nullptr;
    if (mode == ChoiceMode::Numbered)
    {
        if (key == '1') focus = s_runtime.detail_back_btn;
        if (key == '2') focus = s_runtime.primary_action_btn;
        if (key == '3' && !theme_reviewing()) focus = s_runtime.uninstall_btn;
    }
    if (mode == ChoiceMode::Inspect && (key == 'a' || key == 'A'))
        focus = s_runtime.primary_action_btn;
    if (focus) lv_group_focus_obj(focus);
    else if (horizontal || key == LV_KEY_UP || key == LV_KEY_DOWN)
    {
        if (key == LV_KEY_UP || key == LV_KEY_LEFT) lv_group_focus_prev(app_g);
        else lv_group_focus_next(app_g);
    }
    else return false;
    return true;
}

void theme_chooser_stage(bool variant)
{
    auto* body = s_runtime.body_panel;
    lv_obj_add_state(body, LV_STATE_USER_1);
    lv_obj_remove_state(body, LV_STATE_USER_3);
    lv_obj_remove_state(body, LV_STATE_USER_4);
    if (variant) lv_obj_add_state(body, LV_STATE_USER_2);
    if (s_runtime.uninstall_btn) lv_obj_add_flag(s_runtime.uninstall_btn, LV_OBJ_FLAG_HIDDEN);
    // The uninstall hint applies to the library view, not this decision.
    for (uint32_t i = 0; i < lv_obj_get_child_count(body); ++i)
    {
        auto* child = lv_obj_get_child(body, i);
        if (child != lv_obj_get_user_data(body) && lv_obj_check_type(child, &lv_label_class))
            lv_obj_add_flag(child, LV_OBJ_FLAG_HIDDEN);
    }
    theme_chooser_paint();
    sync_focus_group(s_runtime.detail_back_btn);
}

void theme_chooser_press(lv_event_t* event)
{
    if (s_runtime.view != MainView::Theme || s_runtime.menu.is_open() ||
        lv_event_get_target(event) != s_runtime.primary_action_btn) return;
    const auto* item = ::ui::skin::preview();
    if (!item || !item->can_change_layout() || ::ui::skin::preview_stale())
    {
        ::ui::skin::browse(0);
        show_theme("Check theme files and SD");
        return;
    }
    if (!theme_reviewing()) theme_chooser_stage(false);
    else if (lv_obj_has_state(s_runtime.body_panel, LV_STATE_USER_2)) show_theme(::ui::skin::toggle_layout());
    else on_theme_apply(event);
}

void theme_chooser_back(lv_event_t* event)
{
    if (s_runtime.view != MainView::Theme || s_runtime.menu.is_open() ||
        lv_event_get_target(event) != s_runtime.detail_back_btn) return;
    on_back(nullptr);
}

void theme_chooser_menu(lv_event_t* event)
{
    const auto* item = ::ui::skin::preview();
    if (s_runtime.view == MainView::Theme && item && item->can_change_layout() &&
        ::ui::skin::layout(::ui::skin::Route::ThemeActivate).interaction())
    {
        if (lv_event_get_target(event) != s_runtime.theme_btn || !s_runtime.menu.is_open()) return;
        s_runtime.menu.close();
        theme_chooser_stage(true);
        return;
    }
    on_theme_open(event);
}

void theme_chooser_bind()
{
    auto* body = s_runtime.body_panel;
    // Store the summary before commit_body_transaction applies the author's
    // child ordering. No extra widgets, static pointers or global draft state.
    auto* label = lv_obj_get_child_by_type(body, 0, &lv_label_class);
    lv_obj_set_user_data(body, label);
    lv_obj_add_flag(label, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(label, theme_chooser_label, LV_EVENT_CLICKED, nullptr);
    lv_obj_add_event_cb(label, theme_chooser_geometry, LV_EVENT_DRAW_POST, nullptr);
    if (::ui::skin::layout(::ui::skin::Route::ThemeActivate).interaction())
    {
        lv_obj_remove_event_cb(s_runtime.primary_action_btn, on_theme_apply);
        lv_obj_add_event_cb(s_runtime.primary_action_btn, theme_chooser_press, LV_EVENT_CLICKED, nullptr);
        lv_obj_remove_event_cb(s_runtime.detail_back_btn, on_detail_back_clicked);
        lv_obj_add_event_cb(s_runtime.detail_back_btn, theme_chooser_back, LV_EVENT_CLICKED, nullptr);
    }
}
