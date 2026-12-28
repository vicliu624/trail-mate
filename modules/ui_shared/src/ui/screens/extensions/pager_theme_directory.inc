// Included by the Pager Extensions runtime. One LVGL panel owns one bounded
// directory. Row clicks can open a review but cannot install or select a theme.
void theme_row_clicked(lv_event_t* event)
{
    if (s_runtime.view != MainView::ThemeDirectory || s_runtime.menu.is_open()) return;
    const auto index = reinterpret_cast<uintptr_t>(lv_event_get_user_data(event));
    if (index >= s_runtime.list_buttons.size() || lv_event_get_target(event) != s_runtime.list_buttons[index]) return;
    const auto* list = static_cast<const ::ui::skin::PagerThemeDirectory*>(lv_obj_get_user_data(s_runtime.body_panel));
    if (list && ::ui::skin::review_theme_release(*list, index))
        show_theme(nullptr);
    else
        show_theme_directory(s_runtime.filter == PackageFilter::Installed, false);
}

bool show_theme_directory(bool installed, bool restore_focus)
{
    using ::ui::skin::PagerThemeDirectory;
    using ::ui::skin::ThemeScope;
    const auto scope = installed ? ThemeScope::Installed : ThemeScope::Uninstalled;
    auto* list = platform::memory::createPsram<PagerThemeDirectory>();
    if (list && !::ui::skin::read_theme_directory(scope, *list, restore_focus))
    {
        platform::memory::destroyPsram(list);
        return false; // Legacy firmware has a bundled switch instead of a library.
    }
    clear_body();
    auto* panel = s_runtime.body_panel;
    if (!panel || panel == s_runtime.visible_body_panel)
    {
        platform::memory::destroyPsram(list);
        return true;
    }
    s_runtime.view = MainView::ThemeDirectory;
    s_runtime.filter = installed ? PackageFilter::Installed : PackageFilter::Uninstalled;
    lv_obj_set_user_data(panel, list);
    lv_obj_add_event_cb(
        panel, [](lv_event_t* event)
        {
                            if (lv_event_get_target(event) != lv_event_get_current_target(event)) return;
                            platform::memory::destroyPsram(static_cast<PagerThemeDirectory*>(lv_event_get_user_data(event))); },
        LV_EVENT_DELETE, list);
    lv_obj_t* focus = nullptr;
    if (!list || !list->available || !list->count)
    {
        const char* reason = !list ? "Theme unavailable" : !list->available ? "SD unavailable"
                                                                            : "No compatible themes";
        create_wrapped_label(panel, ::ui::i18n::tr(reason), lv_color_hex(::ui::theme::widgets::kTextMuted));
    }
    else
    {
        for (unsigned i = 0; i < list->count; ++i)
        {
            const auto& row = list->rows[i];
            auto* button = create_action_button(panel, "", theme_row_clicked, reinterpret_cast<void*>(uintptr_t(i)), true);
            apply_list_item_style(button);
            auto* name = ::ui::support::item_caption(button);
            lv_label_set_text(name, row.id);
            lv_obj_set_width(name, LV_PCT(66));
            lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
            lv_obj_align(name, LV_ALIGN_LEFT_MID, 0, 0);
            auto* version = lv_label_create(button);
            lv_label_set_text_fmt(version, "%s  %s", row.version, row.selected ? LV_SYMBOL_OK : LV_SYMBOL_RIGHT);
            lv_obj_set_width(version, LV_PCT(33));
            lv_obj_set_style_text_align(version, LV_TEXT_ALIGN_RIGHT, 0);
            lv_label_set_long_mode(version, LV_LABEL_LONG_DOT);
            lv_obj_align(version, LV_ALIGN_RIGHT_MID, 0, 0);
            s_runtime.list_buttons.push_back(button);
            if (i == list->focus) focus = button;
        }
    }
    sync_focus_group(focus);
    lv_obj_scroll_to_y(s_runtime.body_host, 0, LV_ANIM_OFF);
    if (focus) lv_obj_scroll_to_view(focus, LV_ANIM_OFF);
    return true;
}
