#include "host_fixture.h"
#if TM_SIGNED_LIBRARY
#include "test_offers.h"
#endif

namespace
{

enum class Sizing
{
    Native,
    Contain,
    Transform,
    Scale
};

void compare_icon(unsigned id, Sizing sizing = Sizing::Native, unsigned scale = 256)
{
    const auto term = console();
    const auto& pin = kAssets[term][id - 1];
    std::string path = "raw-factory/";
    if (term)
    {
#if TM_SIGNED_LIBRARY
        path = std::string("sd") + library::provider.prefix;
#else
        path = std::string("sd") + kPins.term.assets_index.path;
        path.resize(path.rfind('/'));
#endif
        path += "/assets/";
    }
    path += std::to_string(id) + ".bin";
    std::ifstream input(path, std::ios::binary);
    lv_image_dsc_t reference{};
    input.read(reinterpret_cast<char*>(&reference.header), sizeof(reference.header));
    std::vector<uint8_t> rgb(3 * pin.w * pin.h);
    input.read(reinterpret_cast<char*>(rgb.data()), rgb.size());
    assert(input && reference.header.w == pin.w && reference.header.h == pin.h);
    reference.data = rgb.data();
    reference.data_size = rgb.size();

    refresh();
    const auto empty = pixels;
    const auto make = [&](const lv_image_dsc_t* source)
    {
        auto* obj = lv_image_create(lv_screen_active());
        lv_image_set_src(obj, source);
        assert(lv_image_get_src_width(obj) == pin.w && lv_image_get_src_height(obj) == pin.h);
        if (sizing == Sizing::Contain)
        {
            // CompactGrid fits the source into a smaller layout box.
            lv_obj_set_size(obj, pin.w * scale / 256, pin.h * scale / 256);
            lv_image_set_inner_align(obj, LV_IMAGE_ALIGN_CONTAIN);
        }
        else if (sizing == Sizing::Transform)
        {
            lv_obj_set_style_transform_pivot_x(obj, pin.w / 2, 0);
            lv_obj_set_style_transform_pivot_y(obj, pin.h / 2, 0);
            lv_obj_set_style_transform_scale(obj, scale, 0);
        }
        else if (sizing == Sizing::Scale)
            lv_image_set_scale(obj, scale);
        lv_obj_center(obj);
        return obj;
    };
    auto* original = make(&reference);
    refresh();
    const auto expected = pixels;
    assert(expected != empty);
    const auto width = lv_obj_get_width(original);
    const auto height = lv_obj_get_height(original);
    lv_obj_delete(original);

    // Force the tagged descriptor through the production --wrap hook and
    // T: drive. The original descriptor no longer has a pixel array.
    lv_image_dsc_t tag{};
    tag.header.magic = LV_IMAGE_HEADER_MAGIC;
    tag.header.reserved_2 = 0x5400u | id;
    auto* icon = make(&tag);
    for (int attempt = 0; attempt < 2; ++attempt)
    {
        if (attempt) lv_image_set_src(icon, &tag);
        const auto* file = static_cast<const char*>(lv_image_get_src(icon));
        assert(file && lv_image_src_get_type(file) == LV_IMAGE_SRC_FILE);
        assert(std::strncmp(file, "T:/", 3) == 0);
        refresh();
        if (lv_obj_get_width(icon) != width || lv_obj_get_height(icon) != height || pixels != expected)
        {
            std::fprintf(stderr, "Image %u Term=%d mode=%u scale=%u report %dx%d vs reference %dx%d. Frame equal=%d\n",
                         id, term, unsigned(sizing), scale, int(lv_obj_get_width(icon)), int(lv_obj_get_height(icon)), int(width), int(height), pixels == expected);
            std::abort();
        }
    }
    lv_obj_delete(icon);
    lv_image_cache_drop(&reference);
    lv_image_header_cache_drop(&reference);
}

void verify_files()
{
    // The driver must not accept arbitrary paths, writes or unknown IDs.
    lv_fs_file_t file{};
    for (const auto* invalid : {"T:/00.bin", "T:/41.bin", "T:/../01.bin", "T:/a1.bin"})
        assert(lv_fs_open(&file, invalid, LV_FS_MODE_RD) != LV_FS_RES_OK);
    assert(lv_fs_open(&file, "T:/01.bin", LV_FS_MODE_WR) != LV_FS_RES_OK);
    compare_icon(18);                   // logo changes dimensions between bundles
    compare_icon(40);                   // last ID, Wi-Fi indicator
    for (const unsigned id : {1, 4, 8}) // Agenda, non-square AreaCleared, Chat
        for (const unsigned scale : {128, 176})
            for (const auto mode : {Sizing::Contain, Sizing::Transform, Sizing::Scale})
                compare_icon(id, mode, scale);
}

// The splash can outlive SD mounting, as can the status icons if media
// disappears. Keep the same widgets and sources alive through the handoff.
struct LiveIcons
{
    lv_obj_t* icons[40]{};

    static lv_obj_t* create(unsigned id)
    {
        auto* obj = lv_image_create(lv_layer_top());
        lv_image_dsc_t tag{};
        tag.header.magic = LV_IMAGE_HEADER_MAGIC;
        tag.header.reserved_2 = 0x5400u | id;
        lv_image_set_src(obj, &tag);
        assert(lv_image_src_get_type(lv_image_get_src(obj)) == LV_IMAGE_SRC_FILE);
        lv_obj_center(obj);
        return obj;
    }

    void before()
    {
        for (unsigned i = 0; i < 40; ++i)
        {
            auto* obj = icons[i] = create(i + 1);
            refresh();
            lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
        }
        lv_obj_remove_flag(icons[17], LV_OBJ_FLAG_HIDDEN);
        refresh();
    }

    void after()
    {
        refresh();
        lv_obj_add_flag(icons[17], LV_OBJ_FLAG_HIDDEN);
        unsigned failures = 0;
        for (unsigned i = 0; i < 40; ++i)
        {
            auto* obj = icons[i];
            lv_obj_remove_flag(obj, LV_OBJ_FLAG_HIDDEN);
            refresh();
            const auto live = pixels;
            const auto width = lv_obj_get_width(obj);
            const auto height = lv_obj_get_height(obj);
            lv_obj_delete(obj);
            auto* next = create(i + 1);
            refresh();
            if (pixels != live || width != lv_obj_get_width(next) || height != lv_obj_get_height(next))
            {
                std::fprintf(stderr, "Live image %u Term=%d %dx%d vs fresh %dx%d. Frame equal=%d\n",
                             i + 1, console(), int(width), int(height),
                             int(lv_obj_get_width(next)), int(lv_obj_get_height(next)), pixels == live);
                ++failures;
            }
            lv_obj_delete(next);
        }
        assert(failures == 0);
    }
};

} // namespace

#include "../theme_parity/check_author.h"

int main(int argc, char** argv)
{
    assert(argc == 2);
    const std::string mode = argv[1];
#if TM_SIGNED_LIBRARY
    if (mode.rfind("offer-", 0) == 0) return test_offers(mode);
#endif
    init_display();
    media::sd::inserted = mode != "late-card";
    media::sd::busy_layout_once = mode == "busy-layout";
    initialize(false);
#if TM_SIGNED_LIBRARY
    if (mode.rfind("author-", 0) == 0)
    {
        check_author(mode);
        lv_deinit();
        return 0;
    }
#endif
    if (mode == "busy-layout")
    {
        initialize(true);
        assert(!media::sd::busy_layout_once && !console() && !rescue());
        assert(layout(Route::Dashboard).native() && layout(Route::Map).native());
        verify_files();
    }
    else if (mode == "bad-factory")
    {
        assert(rescue() && !console());
        assert(layout(Route::Dashboard).native());
        assert(lv_obj_get_child_count(lv_layer_sys()) > 0);
        lv_fs_file_t file{};
        assert(lv_fs_open(&file, "T:/01.bin", LV_FS_MODE_RD) != LV_FS_RES_OK);
        refresh();
    }
    else if (mode == "flush-first" || mode == "flush-restore")
    {
        initialize(true);
        const bool term = mode == "flush-restore";
        assert(console() == term && !rescue());
        media::sd::fail_flush = true;
        assert(!std::strcmp(toggle(), "Check theme files and SD"));
        assert(!media::sd::fail_flush && next_console() == term);
    }
    else if (mode == "target-select" || mode == "target-restart")
    {
        initialize(true);
        const bool active = mode == "target-restart";
        assert(console() == active && !rescue());
        browse(0);
        assert(preview() && preview()->valid && !preview()->multiple && preview()->selected == active);
        assert(!std::strncmp(preview()->release, "1/1 trailmate.term ", 19));
        assert(!std::strcmp(layout_label(), "Use Grid"));
        if (!active)
        {
            assert(!std::strcmp(toggle(), "Theme saved for restart"));
            assert(next_console() && !console());
        }
        else
        {
            assert(!layout(Route::Dashboard).native());
            assert(std::strstr(preview()->active, " List"));
        }
        assert(std::strstr(preview()->next, " List"));
        verify_files();
    }
    else if (mode == "one-visible" || mode == "none-visible")
    {
        initialize(true);
        const bool any = mode == "one-visible";
        for (int direction : {0, -1, 1})
        {
            browse(direction);
            assert(preview() && preview()->valid == any && !preview()->multiple);
            if (any)
                assert(!std::strncmp(preview()->release, "1/1 trailmate.term ", 19));
            else
                assert(!std::strcmp(preview()->release, "No compatible themes"));
        }
        assert(!console() && !next_console());
    }
    else if (mode == "browse" || mode == "browse-apply")
    {
        initialize(true);
        browse(0);
        assert(preview() && preview()->multiple && preview()->selected && preview()->valid);
        assert(std::strstr(preview()->active, "trailmate.term"));
        browse(-1);
        assert(!std::strncmp(preview()->release, "2/2 ", 4));
        assert(!preview()->selected && preview()->valid && std::strstr(preview()->release, "ridge.night"));
        browse(1);
        assert(preview()->selected && !std::strcmp(selection_label(), "Use Default"));
        browse(1);
        assert(!std::strcmp(selection_label(), "Use theme"));
        assert(preview()->columns == 1 && preview()->rows == 4);
        if (mode == "browse-apply")
        {
            assert(!std::strcmp(toggle(), "Theme saved for restart"));
            assert(preview()->selected && std::strstr(preview()->next, "ridge.night"));
        }
        assert(layout(Route::Dashboard).columns() == 2);
    }
#if TM_SIGNED_LIBRARY
    else if (mode == "choose-older-release")
    {
        initialize(true);
        browse(0);
        assert(preview()->selected && std::strstr(preview()->active, "ridge.night 1.1.0"));
        for (unsigned i = 0; i < 3 && !std::strstr(preview()->release, "ridge.night 1.0.0"); ++i)
            browse(1);
        assert(preview()->valid && std::strstr(preview()->release, "ridge.night 1.0.0"));
        assert(!std::strcmp(toggle(), "Theme saved for restart"));
        assert(std::strstr(preview()->active, "ridge.night 1.1.0"));
        assert(std::strstr(preview()->next, "ridge.night 1.0.0"));
        assert(layout(Route::Dashboard).columns() == 4);
    }
    else if (mode == "missing-receipts")
    {
        initialize(true);
        assert(console() && next_console());
        // Simulate loss of the installed releases after startup while the
        // selection journal and the SD session are still present.
        const std::string releases = std::string("sd") + library::root;
        const auto path = releases.substr(0, releases.size() - 1);
        assert(std::rename(path.c_str(), "missing-releases") == 0);
        browse(0);
        assert(!preview()->valid && !preview()->multiple && !std::strcmp(selection_label(), "Use Default"));
        assert(!std::strcmp(toggle(), "Default on restart") && !next_console());
        assert(std::rename("missing-releases", path.c_str()) == 0);
    }
#endif
    else if (mode == "custom" || mode == "updated" || mode == "official")
    {
        initialize(true);
        assert(!rescue() && console() && !alternate());
        const unsigned columns = mode == "custom" ? 1 : mode == "updated" ? 4
                                                                          : 2;
        assert(layout(Route::Dashboard).columns() == columns);
        browse(0);
        if (mode != "official")
        {
            const char* version = mode == "custom" ? "1.0.0" : "1.1.0";
            assert(std::strstr(preview()->active, version) && std::strstr(preview()->next, version));
        }
        verify_files();
    }
    else
    {
        assert(!rescue());
        LiveIcons live;
        if (mode == "late-card")
        {
            assert(!console() && !next_console());
            verify_files();
            assert(!std::strcmp(toggle(), "SD unavailable"));
            live.before();
            media::sd::inserted = true;
            ++media::sd::sid;
        }
        initialize(true);
        initialize(true);
        const bool grid = mode == "grid" || mode == "restore-list";
        const bool term = grid || mode == "choose-grid" || mode == "late-card" || mode == "remove" || mode == "restore";
        assert(console() == term && next_console() == term);
        assert(alternate() == grid && next_alternate() == grid);
        assert(layout(Route::Dashboard).columns() == (grid ? 3 : term ? 2
                                                                      : 0));
        assert(layout(Route::Map).reverse() == (term && !grid));
        assert(layout(Route::ChatCompose).rank(2) == (term && !grid ? 3 : 2));
        assert(layout(Route::ThemeActivate).columns() == (grid ? 1 : term ? 2
                                                                          : 0));
        if (mode == "late-card")
            live.after();
        verify_files();
        if (mode == "remove")
        {
            browse(0);
            assert(!preview_stale());
            live.before();
            media::sd::inserted = false;
            ++media::sd::sid;
            refresh();
            assert(!console() && !rescue());
            if (preview())
            {
                assert(preview_stale());
                browse(0);
                assert(!preview_stale() && !preview()->valid && !preview()->multiple);
                assert(!std::strcmp(preview()->active, "Default") && !std::strcmp(preview()->release, "SD unavailable"));
            }
            assert(layout(Route::Dashboard).native() && layout(Route::Map).native());
            assert(!std::strcmp(toggle_layout(), "SD unavailable"));
            live.after();
            verify_files();
        }
        else if (mode == "choose-grid" || mode == "restore-list")
        {
            assert(!std::strcmp(toggle_layout(), grid ? "Term List on restart" : "Term Grid on restart"));
            assert(next_console() && console() && next_alternate() != grid && alternate() == grid);
            assert(layout(Route::Dashboard).columns() == (grid ? 3 : 2));
            verify_files();
        }
        else if (mode == "select" || mode == "restore")
        {
            assert(!std::strcmp(toggle(), term ? "Default on restart" : "Term on restart"));
            assert(next_console() != term && console() == term);
            verify_files();
        }
        else if (mode == "bad-term")
        {
            assert(!std::strcmp(toggle(), "Check theme files and SD"));
            assert(!std::strcmp(toggle_layout(), "Check theme files and SD"));
            assert(layout(Route::Dashboard).native() && !next_alternate());
            assert(!next_console());
        }
    }
    lv_deinit();
    std::printf("theme integration %s passed\n", mode.c_str());
}
