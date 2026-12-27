#include "host_fixture.h"
#include "ui/ui_boot.h"

static lv_image_dsc_t splash_tag()
{
    lv_image_dsc_t tag{};
    tag.header.magic = LV_IMAGE_HEADER_MAGIC;
    tag.header.reserved_2 = 0x5412;
    return tag;
}
extern "C" const lv_image_dsc_t logo = splash_tag();

namespace
{
void check(bool term, bool grid)
{
    assert(!rescue() && console() == term && alternate() == grid);
    const auto layout_plan = layout(Route::Boot);
    assert(layout_plan.native() == !term);
    assert(layout_plan.reverse() == (term && !grid));
    auto* root = lv_obj_get_child(lv_layer_top(), 0);
    auto* splash = lv_obj_get_child(root, 0);
    auto* log = lv_obj_get_child(root, 1);
    assert(lv_obj_check_type(splash, &lv_image_class) && lv_obj_check_type(log, &lv_label_class));
    assert(!std::strcmp(lv_label_get_text(log), "Starting"));
    assert(!std::strcmp(static_cast<const char*>(lv_image_get_src(splash)), "T:/18.bin"));
    const auto& pin = kAssets[term][17];
    assert(lv_image_get_src_width(splash) == pin.w && lv_image_get_src_height(splash) == pin.h);
    if (layout_plan.reverse())
        assert(lv_obj_get_y(log) + lv_obj_get_height(log) <= lv_obj_get_y(splash));
    else
        assert(lv_obj_get_y(splash) + lv_obj_get_height(splash) <= lv_obj_get_y(log));
}

// Compare a fully faded-in frame with an independent raw reference on the same widget.
void compare(bool term)
{
    auto* splash = lv_obj_get_child(lv_obj_get_child(lv_layer_top(), 0), 0);
    std::string path = "raw-factory/18.bin";
    if (term)
    {
        path = std::string("sd") + kPins.term.assets_index.path;
        path.resize(path.rfind('/'));
        path += "/assets/18.bin";
    }
    std::ifstream input(path, std::ios::binary);
    lv_image_dsc_t raw{};
    input.read(reinterpret_cast<char*>(&raw.header), sizeof(raw.header));
    std::vector<uint8_t> data(3 * raw.header.w * raw.header.h);
    input.read(reinterpret_cast<char*>(data.data()), data.size());
    assert(input);
    raw.data = data.data();
    raw.data_size = data.size();
    assert(lv_obj_get_style_image_opa(splash, LV_PART_MAIN) == LV_OPA_COVER);
    const auto original = pixels;
    lv_obj_add_flag(splash, LV_OBJ_FLAG_HIDDEN);
    refresh();
    assert(original != pixels);
    lv_obj_remove_flag(splash, LV_OBJ_FLAG_HIDDEN);
    lv_image_set_src(splash, &raw);
    refresh();
    assert(original == pixels);
    lv_image_set_src(splash, &logo);
    lv_image_cache_drop(&raw);
    refresh();
    assert(original == pixels);
}
} // namespace

int main(int argc, char** argv)
{
    assert(argc == 2);
    const std::string mode = argv[1];
    const bool grid = mode == "grid";
    const bool initial = mode == "term" || grid || mode == "restore";
    init_display();
    media::sd::inserted = mode != "late";
    ui::boot::show();
    ui::boot::set_log_line("Starting");
    refresh();
    check(initial, grid);
    lv_tick_inc(950);
    lv_timer_handler();
    refresh();
    compare(initial);
    if (mode == "late")
    {
        media::sd::inserted = true;
        ++media::sd::sid;
        initialize(true);
        refresh();
        check(true, false);
        compare(true);
        media::sd::inserted = false;
        ++media::sd::sid;
        refresh();
        check(false, false);
        compare(false);
    }
    else if (mode == "default" || mode == "restore") toggle();
    else if (mode == "term" || grid) toggle_layout();
    ui::boot::mark_ready();
    assert(lv_obj_get_child_count(lv_layer_top()) == 0);
    lv_deinit();
    std::printf("Boot page %s passed\n", mode.c_str());
}
