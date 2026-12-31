#include "../../../modules/ui_shared/src/ui/screens/extensions/extensions_page_runtime.cpp"
#include <cassert>

namespace ui::runtime::packs
{
void set_preview_packages(const std::vector<PackageRecord>&);
}

void populate_extensions(int route)
{
    s_runtime.view = MainView::List;
    std::string error;
    assert(load_catalog(error));
    assert(s_runtime.packages.size() == 2);
    s_runtime.filter = PackageFilter::Uninstalled;
    for (auto name : {"Kana", "Korean", "Field notes", "Hangul", "Italian", "Trail guide", "Pinyin", "Polish"})
    {
        auto p = s_runtime.packages[1];
        const auto index = s_runtime.packages.size();
        p.id = p.display_name = name;
        p.provided_locale_ids.clear();
        if (index % 3 == 2)
        {
            p.package_type = "input-bundle";
            p.provided_ime_ids = {name};
            p.summary = p.display_name + " input method";
        }
        else if (index % 3 == 1)
        {
            p.package_type = "content-bundle";
            p.summary = "Offline reference material";
        }
        else
        {
            p.provided_locale_ids = {name};
            p.summary = p.display_name + " fonts and translations";
        }
        p.compatible_firmware = index != 3;
        p.archive_size_bytes += index * 102400;
        s_runtime.packages.push_back(p);
    }
    if (route == 8)
    {
        // Distinguish the on-screen slot from both the source and filtered indices.
        auto other = s_runtime.packages.front();
        other.id = "hidden-theme";
        other.package_type = "theme-bundle";
        s_runtime.packages.insert(s_runtime.packages.begin() + 2, other);
        other.id = "hidden-installed";
        other.package_type = "locale-bundle";
        other.installed = true;
        s_runtime.packages.insert(s_runtime.packages.begin() + 3, other);
    }
    packs::set_preview_packages(s_runtime.packages);
    s_runtime.catalog_revision = packs::catalog_status().revision;
    if (route == 9)
    {
        s_runtime.view = MainView::Detail;
        s_runtime.selected_package_id = s_runtime.packages[0].id;
    }
    refresh_catalog_and_render();
}

int extension_probe(bool restored)
{
    assert(s_runtime.filtered_indices.size() == 10);
    auto* obj = lv_group_get_focused(app_g);
    if (s_runtime.view == MainView::Detail)
    {
        const auto index = find_package_index(s_runtime.selected_package_id);
        assert(index < s_runtime.packages.size());
        assert(s_runtime.primary_action_btn);
        assert(lv_obj_has_state(s_runtime.primary_action_btn, LV_STATE_DISABLED) == (s_runtime.packages[index].id == "Korean"));
        if (obj == s_runtime.detail_back_btn) return -2;
        if (obj == s_runtime.primary_action_btn) return -3;
        return -1;
    }
    auto& rows = s_runtime.list_buttons;
    assert(rows.size() == 10);
    auto it = std::find(rows.begin(), rows.end(), obj);
    if (restored && it != rows.end())
        assert(find_package_index(s_runtime.selected_package_id) == s_runtime.filtered_indices[it - rows.begin()]);
    return it == rows.end() ? -1 : int(it - rows.begin());
}

lv_obj_t* package_task_probe(int mode, int expected, bool active)
{
    assert(extension_probe(false) == expected);
    auto& rows = s_runtime.list_buttons;
    lv_area_t viewport{}, selected{};
    lv_obj_get_content_coords(s_runtime.body_host, &viewport);
    lv_obj_get_coords(rows[expected], &selected);
    assert(selected.y1 >= viewport.y1 && selected.y2 <= viewport.y2);
    assert(s_runtime.filtered_indices[expected] == unsigned(expected >= 2 ? expected + 2 : expected));
    assert(lv_obj_has_state(s_runtime.body_panel, LV_STATE_USER_1) == (active && mode != 1));
    for (unsigned i = 0; i < rows.size(); ++i)
    {
        const bool hidden = active && mode == 2 && (i < 2 || i % 3 != 2);
        assert(lv_obj_has_flag(rows[i], LV_OBJ_FLAG_HIDDEN) == hidden);
    }
    if (mode == 3 && active)
    {
        assert(!std::strcmp(lv_label_get_text(lv_obj_get_child(rows[1], 0)), "= Base"));
        assert(!std::strcmp(lv_label_get_text(lv_obj_get_child(rows[2], 0)), "+200 KB"));
    }
    if (mode == 1) assert(can_install_or_update(s_runtime.packages[s_runtime.filtered_indices[expected]]));
    assert(lv_obj_has_flag(s_runtime.status_label, LV_OBJ_FLAG_CLICKABLE));
    return s_runtime.status_label;
}

void extensions_fixture(int route)
{
    if (route == 9)
    {
        std::string error;
        assert(packs::fetch_catalog(s_runtime.packages, error));
        s_runtime.view = MainView::Detail;
        render_detail_view(0);
    }
    else
    {
        ::ui::skin::browse(0);
        show_theme(nullptr);
        const auto* item = ::ui::skin::preview();
        assert(item && item->valid && item->selected == (route == 68));
    }
}

void header_bounds()
{
    lv_area_t area{};
    lv_obj_get_coords(s_runtime.title_label, &area);
    std::printf("Active label: %d %d %d %d\n", area.x1, area.y1, area.x2, area.y2);
}

// Only called after saving the original frame. Bind the same identity in
// both processes to isolate the contribution of the user-visible name.
void set_control_title()
{
    set_header_title("Active: Trail Mate");
}

lv_obj_t* chooser_button(bool primary, bool decision)
{
    assert(s_runtime.view == MainView::Theme && !s_runtime.menu.is_open());
    assert(theme_reviewing() == decision);
    const auto* item = ::ui::skin::preview();
    assert(item && item->valid && !item->confirming && !item->offered);
    auto* control = primary ? s_runtime.primary_action_btn : s_runtime.detail_back_btn;
    assert(control && !lv_obj_has_state(control, LV_STATE_DISABLED));
    const auto* caption = lv_label_get_text(lv_obj_get_child(control, 0));
    if (decision) assert(std::strstr(caption, primary ? "Confirm" : "Cancel"));
    else assert(std::strstr(caption, primary ? ::ui::skin::selection_label() : "Back"));
    return control;
}

void chooser_activate()
{
    const auto* item = ::ui::skin::preview();
    assert(item && !item->selected);
    lv_obj_send_event(chooser_button(true, false), LV_EVENT_CLICKED, nullptr);
    assert(!item->selected && !std::strcmp(item->next, "Default"));
    assert(chooser_button(false, true) == lv_group_get_focused(app_g));
}

lv_obj_t* chooser_summary()
{
    auto* label = static_cast<lv_obj_t*>(lv_obj_get_user_data(s_runtime.body_panel));
    assert(label && lv_obj_check_type(label, &lv_label_class));
    return label;
}
