#include "../../../modules/ui_shared/src/ui/screens/extensions/extensions_page_runtime.cpp"
#include <cassert>

namespace ui::runtime::packs
{
void set_preview_packages(const std::vector<PackageRecord>&);
}

void populate_extensions(int route)
{
    std::string error;
    assert(load_catalog(error));
    assert(s_runtime.packages.size() == 2);
    s_runtime.filter = PackageFilter::Uninstalled;
    for (auto name : {"Spanish", "Korean", "Dutch", "Greek", "Italian", "French", "Portuguese", "Polish"})
    {
        auto p = s_runtime.packages[1];
        p.id = p.display_name = name;
        p.summary = p.display_name + " fonts and translations";
        p.compatible_firmware = s_runtime.packages.size() != 3;
        p.archive_size_bytes += s_runtime.packages.size() * 102400;
        s_runtime.packages.push_back(p);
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
        assert(lv_obj_has_state(s_runtime.primary_action_btn, LV_STATE_DISABLED) == (index == 3));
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
