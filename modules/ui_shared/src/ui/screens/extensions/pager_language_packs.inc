// Native Pager views share a full-width, fixed footer. The root column owns
// its position. The staged body owns its lifetime, even on a nested refresh.
lv_obj_t* pager_review_bar()
{
    auto* bar = ::ui::components::bottom_bar::create(s_runtime.root);
    lv_obj_set_flex_align(bar, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    const auto release = [](lv_event_t* event)
    {
        if (lv_event_get_target(event) == lv_event_get_current_target(event))
            lv_obj_delete(static_cast<lv_obj_t*>(lv_event_get_user_data(event)));
    };
    lv_obj_add_event_cb(s_runtime.body_panel, release, LV_EVENT_DELETE, bar);
    return bar;
}

bool pager_language_list()
{
    return ::ui::skin::layout(::ui::skin::Route::ExtensionsList).native();
}

bool pager_language_detail()
{
    return ::ui::skin::layout(::ui::skin::Route::ExtensionsDetail).native();
}

void pager_pack_row(lv_obj_t* item, const packs::PackageRecord& pack)
{
    lv_obj_set_height(item, ::ui::page_profile::resolve_control_button_height());
    page_layout::make_non_scrollable(item);
    const auto field = [item](const std::string& text, int width, lv_align_t align)
    {
        auto* label = lv_label_create(item);
        ::ui::i18n::set_content_label_text_raw(label, text.c_str());
        widget_styles::apply_label_primary(label);
        lv_obj_set_width(label, LV_PCT(width));
        lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_align(label, align == LV_ALIGN_LEFT_MID ? LV_TEXT_ALIGN_LEFT : LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_align(label, align, 0, 0);
    };
    field(pack.display_name, 58, LV_ALIGN_LEFT_MID);
    field((pack.installed && !pack.update_available && !pack.installed_record.version.empty() ? pack.installed_record.version : pack.version) +
              "   " + state_badge_text(pack) + "  " LV_SYMBOL_RIGHT,
          41, LV_ALIGN_RIGHT_MID);
}

lv_obj_t* pager_pack_bar(const char* count = nullptr)
{
    auto* bar = pager_review_bar();
    s_runtime.detail_back_btn = ::ui::components::bottom_bar::add_button(bar, "Back", on_detail_back_clicked);
    if (count)
    {
        auto* total = lv_label_create(bar);
        ::ui::i18n::set_content_label_text_raw(total, count);
        lv_obj_set_flex_grow(total, 1);
        lv_obj_set_style_text_align(total, LV_TEXT_ALIGN_RIGHT, 0);
        lv_label_set_long_mode(total, LV_LABEL_LONG_DOT);
    }
    return bar;
}

void pager_pack_scroll(bool forward)
{
    auto* host = s_runtime.body_host;
    const int step = std::max(1, lv_obj_get_content_height(host) - 24);
    lv_obj_scroll_by(host, 0, forward ? -step : step, LV_ANIM_OFF);
}

bool pager_pack_key(uint32_t key)
{
    if (!pager_language_detail() || !app_g || lv_group_get_default() != app_g || s_runtime.menu.is_open()) return false;
    const bool down = key == LV_KEY_DOWN || key == 's' || key == 'S';
    if (!down && key != LV_KEY_UP && key != 'w' && key != 'W') return false;
    pager_pack_scroll(down);
    return true;
}

lv_obj_t* pager_pack_actions()
{
    namespace bar = ::ui::components::bottom_bar;
    auto* actions = pager_review_bar();
    s_runtime.detail_back_btn = bar::add_button(actions, "Back to list", on_detail_back_clicked);
    const auto scroll = [](lv_event_t* event)
    {
        if (s_runtime.view == MainView::Detail) pager_pack_scroll(lv_event_get_user_data(event) != nullptr);
    };
    s_runtime.list_buttons.push_back(bar::add_button(actions, LV_SYMBOL_UP " W", scroll));
    s_runtime.list_buttons.push_back(bar::add_button(actions, LV_SYMBOL_DOWN " S", scroll, actions));
    return actions;
}
