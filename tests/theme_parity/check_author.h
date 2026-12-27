#pragma once
#if TM_SIGNED_LIBRARY
#include "src/draw/lv_image_decoder_private.h"
namespace
{
void check_directory_packing()
{
    LayoutDirectory directory{};
    const auto round_trip = [&directory](Route route, Layout value)
    {
        directory.put(route, value);
        directory.put(Route::Invalid, Layout::flow(2, true));
        assert(directory.get(Route::Invalid).native());
        const auto out = directory.get(route);
        assert(!std::memcmp(&out, &value, sizeof(out)));
    };
    for (uint8_t columns = 1; columns <= 8; ++columns)
        for (uint8_t gap = 0; gap <= 6; ++gap)
            round_trip(Route::Dashboard, {columns, 1, gap, 16});
    for (uint8_t columns = 1; columns <= 6; ++columns)
        for (uint8_t gap = 0; gap <= 6; ++gap)
            for (uint8_t rows = 2; rows <= 6; ++rows)
            {
                round_trip(Route::Dashboard, Layout::grid(columns, rows, gap));
                round_trip(Route::Dashboard, {columns, rows, gap, 32});
                if (columns == 1) round_trip(Route::Dashboard, {1, rows, gap, 24});
            }
    for (unsigned columns = 1; columns <= 2; ++columns)
        for (unsigned flags = 0; flags < 4; ++flags)
            for (unsigned gap = 0; gap <= 8; ++gap)
                round_trip(Route::ThemeActivate, Layout::flow(gap, flags & 1, columns, flags & 2));
    round_trip(Route::ThemeActivate, {});
    round_trip(Route::Dashboard, {});
}

void check_dashboard(const ThemePreview& view, bool second)
{
    std::ifstream source(std::string("sd") + library::provider.prefix + "/theme.tmb", std::ios::binary);
    Record header{};
    wire::Entry entry{};
    source.read(reinterpret_cast<char*>(&header), sizeof(header));
    source.read(reinterpret_cast<char*>(&entry), sizeof(entry));
    assert(source && header.console == 1 && entry.id == unsigned(Route::Dashboard));
    const auto extended = [](Layout l)
    { return l.rail() || l.list() || l.pages(); };
    assert(header.version == (extended(entry.primary) || extended(entry.alternate) ? 4 : 3));
    const auto expected = second ? entry.alternate : entry.primary;
    const auto active = layout(Route::Dashboard);
    assert(!std::memcmp(&active, &expected, sizeof(active)));
    assert(view.routes == header.count && view.columns == active.columns() && view.rows == active.rows());

    source.seekg(sizeof(header) + sizeof(entry) * header.count + 4);
    Design visual{};
    source.read(reinterpret_cast<char*>(&visual), sizeof(visual));
    if (second) source.read(reinterpret_cast<char*>(&visual.launcher), sizeof(visual.launcher));
    assert(source && !std::memcmp(design(), &visual, sizeof(visual)));
}

void check_author(const std::string& mode)
{
    initialize(true);
    browse(0);
    const auto* view = preview();
    assert(view && !rescue() && !console());
    const auto suffix = [](const char* text, const char* expected)
    {
        const auto* last = std::strrchr(text, ' ');
        return last && !std::strcmp(last + 1, expected);
    };
    if (mode == "author-broken")
    {
        assert(!next_console() && !design() && !std::strcmp(view->active, "Default"));
        compare_icon(18);
        return;
    }
    if (mode == "author-install" || mode == "author-remove")
    {
        const bool install = mode == "author-install";
        assert(view->valid && !view->multiple && !view->locked && !view->selected);
        assert(!next_console() && view->offered == install && view->removable() != install);
        assert(!std::strcmp(view->active, "Default"));
        if (install)
        {
            assert(!std::strcmp(selection_label(), "Install"));
            assert(!std::strcmp(toggle_layout(), "Check theme files and SD"));
            assert(!std::strcmp(toggle(), "Check theme files and SD"));
        }
        manage();
        assert(view->confirming && !std::strcmp(selection_label(), "Confirm"));
        ++media::sd::sid;
        assert(!std::strcmp(manage(), "Check theme files and SD"));
        assert(view->offered == install && !view->confirming);
        manage();
        assert(view->confirming && view->offered == install);
        assert(!std::strcmp(manage(), install ? "Installed" : "Available to install"));
        assert(!next_console() && !view->confirming && view->offered != install);
        if (install)
        {
            assert(!std::strcmp(selection_label(), "Use theme"));
            assert(!std::strcmp(layout_label(), "Layout B"));
            assert(!std::strcmp(toggle(), "Theme saved for restart") && next_console());
            assert(suffix(view->next, "A"));
        }
        return;
    }
    assert(next_console() && view->valid && view->selected && view->locked && !view->offered);
    const auto* expected = mode == "author-grid" ? "B" : "A";
    assert(suffix(view->active, expected) && suffix(view->next, expected));
    assert(!std::strcmp(layout_label(), mode == "author-grid" ? "Layout A" : "Layout B"));
    assert(!view->removable() && !std::strcmp(manage(), "Check theme files and SD"));
    assert(std::strlen(library::provider.prefix) > std::strlen(library::root));
    if (mode == "author-palette")
    {
        assert(!design() && library::provider.native);
        auto* panel = lv_obj_create(lv_screen_active());
        lv_obj_set_size(panel, 80, 80);
        lv_obj_center(panel);
        lv_obj_set_style_bg_color(panel, lv_color_hex(0xFFF7E9), 0);
        lv_obj_set_style_bg_opa(panel, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(panel, 11, 0);
        refresh();
        assert(pixels[120 * 320 + 160] == lv_color_to_u16(lv_color_hex(0xD2F8E4)));
        assert(lv_obj_get_style_radius(panel, LV_PART_MAIN) == 11);
        lv_obj_delete(panel);
        return;
    }
    if (mode == "author-native")
    {
        check_directory_packing();
        assert(!design() && library::provider.native && std::strstr(library::provider.prefix, "/author.mirror/"));
        assert(std::strstr(view->active, "author.mirror") && view->multiple);
        unsigned routes = 0;
        for (unsigned i = 1; i < unsigned(Route::Count); ++i)
        {
            if (!(wire::rules[i].profiles & (1u << (kPins.profile - 1)))) continue;
            ++routes;
            assert(layout(Route(i)).native());
        }
        assert(routes && routes == view->routes);
        for (unsigned i = 1; i <= 40; ++i) compare_icon(i);
        verify_files();
        // Re-open the SD logo after the reference comparisons. Loss of the
        // medium must retire the external choice even when both look alike.
        media::sd::inserted = false;
        ++media::sd::sid;
        refresh();
        assert(!next_console() && !rescue() && !design());
        compare_icon(18);
        std::printf("active SD native, %u routes, 40 images, media loss passed\n", routes);
        return;
    }
    assert(!view->multiple);
    if (mode == "author-custom" || mode == "author-grid")
    {
        const bool grid = mode == "author-grid";
        assert(!library::provider.native && design() && alternate() == grid);
        check_dashboard(*view, grid);
        const auto* img = launcher_art();
        if (design()->hero)
        {
            assert(!std::strcmp(static_cast<const char*>(img), "T:/41.bin"));
            auto* hero = lv_image_create(lv_screen_active());
            lv_image_set_src(hero, img);
            assert(lv_image_get_src_width(hero) == 64 && lv_image_get_src_height(hero) == 64);
            refresh();
            lv_image_decoder_dsc_t decoded{};
            assert(lv_image_decoder_open(&decoded, img, nullptr) == LV_RESULT_OK);
            assert(decoded.decoded && decoded.decoded->data_size >= 64 * 64 * 3);
            std::ifstream layout_file(std::string("sd") + library::provider.prefix + "/theme.tmb", std::ios::binary);
            std::vector<char> original(64 * 64 * 3);
            layout_file.seekg(-std::streamoff(original.size()), std::ios::end);
            layout_file.read(original.data(), original.size());
            assert(layout_file && !std::memcmp(decoded.decoded->data, original.data(), original.size()));
            lv_image_decoder_close(&decoded);
            lv_obj_delete(hero);
        }
        if (!grid)
        {
            assert(!std::strcmp(toggle_layout(), "Theme saved for restart"));
            assert(next_alternate() && !alternate());
            assert(suffix(view->active, "A") && suffix(view->next, "B"));
            assert(!std::strcmp(layout_label(), "Layout A"));
            return;
        }
    }
    else
        assert(mode == "author-active" && library::provider.native && !design());
    assert(!std::strcmp(toggle(), "Default on restart"));
    assert(!next_console() && view->locked && !view->removable());
}
} // namespace
#endif
