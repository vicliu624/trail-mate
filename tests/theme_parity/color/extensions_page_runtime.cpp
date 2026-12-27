#include "../../../modules/ui_shared/src/ui/screens/extensions/extensions_page_runtime.cpp"
#include <cassert>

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
