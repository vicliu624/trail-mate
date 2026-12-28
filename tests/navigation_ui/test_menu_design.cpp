#include "ui/menu/launcher_design.h"
#include "ui/theme/draw_bindings.h"
#include "ui/theme/layout_reader.h"
#include "ui/theme/selection.h"
#include "ui/ui_theme.h"
#include <cassert>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace
{
struct Image
{
    lv_image_dsc_t dsc{};
    std::vector<uint8_t> bytes;

    void load(std::istream& source)
    {
        source.read(reinterpret_cast<char*>(&dsc.header), sizeof(dsc.header));
        assert(source && dsc.header.magic == LV_IMAGE_HEADER_MAGIC && dsc.header.cf == LV_COLOR_FORMAT_RGB565A8);
        const size_t length = size_t(dsc.header.w) * dsc.header.h * 3;
        assert(length && length <= 16384 && dsc.header.stride == dsc.header.w * 2);
        bytes.resize(length);
        source.read(reinterpret_cast<char*>(bytes.data()), length);
        assert(source);
        dsc.data = bytes.data();
        dsc.data_size = bytes.size();
    }
};
Image assets[41], hero;
ui::skin::Record active{};
ui::skin::Design style{};
ui::skin::Layout plan{};
lv_display_t* display;
int width, height;
std::vector<uint16_t> pixels;

// The renderer accepts an extracted, independently verified package. Exercise
// the production reader including the complete byte count and optional hero.
// Signature and manifest verification live in the installer integration tests.
void load_theme(const std::string& root, const std::string& variant)
{
    struct Reader
    {
        std::ifstream stream;
        size_t read(void* p, size_t n)
        {
            stream.read(static_cast<char*>(p), n);
            return stream.gcount();
        }
    };
    struct Count
    {
        size_t count{};
        bool add(const void*, size_t n)
        {
            count += n;
            return true;
        }
        bool finish(size_t expected) const { return count == expected; }
    };
    assert(variant == "list" || variant == "grid");
    Reader reader{std::ifstream(root + "/theme.tmb", std::ios::binary | std::ios::ate)};
    assert(reader.stream);
    const unsigned length = reader.stream.tellg();
    assert(length <= 16384);
    ui::skin::Record header{};
    reader.stream.seekg(0);
    assert(reader.read(&header, sizeof(header)) == sizeof(header));
    reader.stream.seekg(0);
    ui::skin::LayoutDirectory directory{};
    directory.visual = &style;
    Count count;
    assert(ui::skin::wire::decode(reader, count, length, length, header.profile, true, active, &directory, variant == "grid"));
    assert((active.version == 3 || active.version == 4) && active.console);
    plan = directory.get(ui::skin::Route::Dashboard);
    for (unsigned i = 1; i < std::size(assets); ++i)
    {
        std::ifstream asset(root + "/assets/" + std::to_string(i) + ".bin", std::ios::binary);
        assets[i].load(asset);
    }
    if (style.hero)
    {
        reader.stream.seekg(length - ui::skin::kHeroBytes);
        hero.load(reader.stream);
    }
}

void save(const std::string& name)
{
    std::ofstream file(name, std::ios::binary);
    file << "P6\n"
         << width << " " << height << "\n255\n";
    for (const auto pixel : pixels)
    {
        file.put((pixel >> 11) * 255 / 31);
        file.put(((pixel >> 5) & 63) * 255 / 63);
        file.put((pixel & 31) * 255 / 31);
    }
    assert(file);
}
} // namespace

namespace ui::skin
{
Layout layout(Route route)
{
    assert(route == Route::Dashboard);
    return plan;
}
const Record* active_console() { return active.console ? &active : nullptr; }
const Design* design() { return (active.version == 3 || active.version == 4) && active.console ? &style : nullptr; }
const void* launcher_logo() { return &assets[18].dsc; }
const void* launcher_art() { return &hero.dsc; }
} // namespace ui::skin
namespace ui::i18n
{
void set_label_text(lv_obj_t* label, const char* text) { lv_label_set_text(label, text); }
} // namespace ui::i18n
namespace ui::menu_layout
{
struct AppScreen
{
    const char* title;
    unsigned id;
    const char* name() const { return title; }
    const lv_image_dsc_t* icon() const { return &assets[id].dsc; }
};
AppScreen catalog[] = {
    {"Chat", 8}, {"Map", 15}, {"Sky Plot", 29}, {"Contacts", 9}, {"Protocol Probe", 24}, {"Team", 34}, {"Tracker", 36}, {"Geocaching", 13}, {"Calculator", 7}, {"SSTV", 33}, {"USB Disk", 17}, {"Setting", 30}, {"Network", 22}, {"Extensions", 10}, {"Walkie Talkie", 39}, {"Shutdown", 31}};
struct MenuAppUi
{
    AppScreen* app;
    const char* name;
    lv_obj_t *icon, *button, *label;
};
constexpr size_t kMaxMenuApps = std::size(catalog);
MenuAppUi s_menu_apps[kMaxMenuApps]{};
lv_group_t* menu_g = nullptr;
lv_obj_t *s_menu_panel = nullptr, *s_grid_panel = nullptr, *s_desc_label = nullptr;
uint32_t s_name_change_id = 0;
#define MENU_LAYOUT_DIAG(...) ((void)0)
#include "menu_focus_actual.inc"
#include "menu_icon_actual.inc"

void focus(unsigned id)
{
    auto* button = s_menu_apps[id].button;
    lv_group_focus_obj(button);
    if (!plan.pages()) lv_obj_scroll_to_view(button, LV_ANIM_OFF);
    lv_refr_now(display);
    assert(lv_group_get_focused(menu_g) == button);
    assert(std::strcmp(lv_label_get_text(s_desc_label), s_menu_apps[id].name) == 0);
}

void render(const std::string& output, bool fixture)
{
    lv_obj_clean(s_menu_panel);
    for (auto& item : s_menu_apps) item = {};
    s_desc_label = lv_label_create(s_menu_panel);
    lv_obj_add_flag(s_desc_label, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(s_desc_label, menuNameLabelEventCallback, static_cast<lv_event_code_t>(s_name_change_id), nullptr);
    createAppGrid();
    for (unsigned i = 0; i < kMaxMenuApps; ++i)
    {
        createAppButton(s_grid_panel, &catalog[i], i);
        auto& item = s_menu_apps[i];
        lv_obj_add_event_cb(item.button, menuButtonFocusCallback, LV_EVENT_FOCUSED, &item);
        lv_obj_add_event_cb(item.button, menuButtonDefocusCallback, LV_EVENT_DEFOCUSED, &item);
        lv_group_add_obj(menu_g, item.button);
    }
    lv_obj_update_layout(s_grid_panel);
    focus(0);
    assert(lv_obj_get_child_count(s_grid_panel) == kMaxMenuApps);
    lv_area_t panel{};
    const bool split = appearance::panel_area(s_grid_panel, style.launcher, panel);
    if (fixture)
    {
        assert(split == (style.launcher.panel == 1 || style.launcher.panel == 2));
        assert(lv_obj_get_width(s_grid_panel) == width);
    }
    for (const auto& item : s_menu_apps)
    {
        lv_area_t bounds{}, image{}, title{};
        lv_obj_get_coords(item.button, &bounds);
        lv_obj_get_coords(item.icon, &image);
        assert(image.x1 >= bounds.x1 && image.x2 <= bounds.x2 && image.y1 >= bounds.y1 && image.y2 <= bounds.y2);
        if (style.launcher.panel >= 3)
        {
            assert(!item.label && !split);
            continue;
        }
        lv_obj_get_coords(item.label, &title);
        assert(title.x1 >= bounds.x1 && title.x2 <= bounds.x2 && title.y1 >= bounds.y1 && title.y2 <= bounds.y2);
        if (split) assert(bounds.x1 > panel.x2 || bounds.x2 < panel.x1);
        if (fixture && style.launcher.orientation == 1) assert(image.x2 < title.x1);
        if (fixture && style.launcher.orientation == 2) assert(image.y2 < title.y1);
    }
    if (!output.empty()) save(output + "-first.ppm");
    if (fixture && (plan.rail() || plan.list() || plan.pages()))
    {
        auto* first = s_menu_apps[0].button;
        assert(lv_obj_get_scroll_dir(s_grid_panel) == (plan.rail() ? LV_DIR_HOR : LV_DIR_VER));
        assert(appearance::key_step(plan, first, LV_KEY_LEFT, kMaxMenuApps) == 0);
        assert(appearance::key_step(plan, first, LV_KEY_RIGHT, kMaxMenuApps) == (plan.list() ? plan.rows() : 1));
        assert(appearance::key_step(plan, first, LV_KEY_DOWN, kMaxMenuApps) == plan.columns());
        const int span = plan.columns() * plan.rows();
        focus(span - 1);
        assert(!lv_obj_get_scroll_x(s_grid_panel) && !lv_obj_get_scroll_y(s_grid_panel));
        focus(span);
        assert(plan.rail() ? lv_obj_get_scroll_x(s_grid_panel) > 0 : lv_obj_get_scroll_y(s_grid_panel) > 0);
        if (plan.pages())
        {
            assert(lv_obj_get_scroll_y(s_grid_panel) == plan.rows() * (lv_obj_get_height(first) + plan.gap()));
            for (int i = 0; i < int(kMaxMenuApps); ++i)
            {
                const int step = appearance::key_step(plan, s_menu_apps[i].button, LV_KEY_DOWN, kMaxMenuApps);
                const int j = i + step;
                assert(j >= 0 && j < int(kMaxMenuApps) && j % plan.columns() == i % plan.columns());
                assert(appearance::key_step(plan, s_menu_apps[j].button, LV_KEY_UP, kMaxMenuApps) == -step);
            }
        }
        focus(0);
    }
    const auto before = pixels;
    focus(1);
    if (split)
    {
        bool changed = false;
        for (int y = panel.y1; y <= panel.y2; ++y)
            for (int x = panel.x1; x <= panel.x2; ++x)
                if (before[y * width + x] != pixels[y * width + x]) changed = true;
        assert(changed);
    }
    focus(kMaxMenuApps - 1);
    if (!output.empty()) save(output + "-scroll.ppm");
    lv_area_t next{};
    if (split)
    {
        assert(appearance::panel_area(s_grid_panel, style.launcher, next));
        assert(std::memcmp(&panel, &next, sizeof(panel)) == 0);
    }
    if (fixture)
    {
        const auto& item = s_menu_apps[kMaxMenuApps - 1];
        lv_draw_rect_dsc_t rect;
        lv_draw_rect_dsc_init(&rect);
        lv_obj_init_draw_rect_dsc(s_menu_apps[0].button, LV_PART_MAIN, &rect);
        assert(rect.bg_opa == LV_OPA_COVER && lv_color_eq(rect.bg_color, skin::pigment(style.card.fill)));
        assert(rect.border_width == style.card.width);
        if (plan.native()) assert(lv_obj_get_height(s_menu_apps[0].icon) <= style.launcher.icon);
        lv_draw_rect_dsc_init(&rect);
        lv_obj_init_draw_rect_dsc(item.button, LV_PART_MAIN, &rect);
        assert(lv_color_eq(rect.bg_color, skin::pigment(style.focus.fill)) && rect.radius == style.focus.radius);
        assert(rect.border_width == style.focus.width);
        if (!style.focus.width) assert(!rect.outline_width && !rect.shadow_width);
        lv_obj_add_state(item.button, LV_STATE_PRESSED);
        lv_draw_rect_dsc_init(&rect);
        lv_obj_init_draw_rect_dsc(item.button, LV_PART_MAIN, &rect);
        assert(lv_color_eq(rect.bg_color, skin::pigment(style.pressed.fill)));
        assert(rect.border_width == style.pressed.width);
        if (!style.pressed.width) assert(!rect.outline_width && !rect.shadow_width);
        if (style.launcher.panel >= 3) return;
        lv_draw_label_dsc_t label;
        lv_draw_label_dsc_init(&label);
        lv_obj_init_draw_label_dsc(item.label, LV_PART_MAIN, &label);
        assert(lv_color_eq(label.color, skin::pigment(style.pressed.ink)));
    }
}
} // namespace ui::menu_layout

int main(int argc, char** argv)
{
    assert(argc == 3 || argc == 6);
    width = std::atoi(argv[1]);
    height = std::atoi(argv[2]);
    lv_init();
    display = lv_display_create(width, height);
    pixels.resize(width * height);
    lv_display_set_buffers(display, pixels.data(), nullptr, pixels.size() * 2, LV_DISPLAY_RENDER_MODE_FULL);
    lv_display_set_flush_cb(display, [](lv_display_t* screen, const lv_area_t*, uint8_t*)
                            { lv_display_flush_ready(screen); });
    using namespace ui::menu_layout;
    menu_g = lv_group_create();
    lv_group_set_default(menu_g);
    s_menu_panel = lv_screen_active();
    lv_obj_set_style_pad_all(s_menu_panel, 0, 0);
    s_name_change_id = lv_event_register_id();
    if (argc == 6)
    {
        load_theme(argv[3], argv[4]);
        render(argv[5], false);
        return 0;
    }
    active.version = 3;
    active.console = 1;
    active.colors = {{4, 8, 10}, {10, 25, 35}, {170, 220, 200}, {44, 108, 119}, {245, 255, 250}, {170, 187, 190}, {255, 193, 9}};
    style.panel = {1, 4, 3, 8, 1, 15};
    style.card = {1, 4, 3, 9, 1, 15};
    style.focus = {2, 0, 4, 12, 2, 15};
    style.pressed = {6, 1, 1, 11, 1, 15};
    static const std::vector<uint16_t> sample(64 * 64, 0x07e0);
    for (auto& asset : assets)
    {
        auto& dsc = asset.dsc;
        dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
        dsc.header.cf = LV_COLOR_FORMAT_RGB565;
        dsc.header.w = dsc.header.h = 64;
        dsc.header.stride = 128;
        dsc.data_size = sample.size() * 2;
        dsc.data = reinterpret_cast<const uint8_t*>(sample.data());
    }
    plan = ui::skin::Layout::grid(2, 3, 4);
    for (const ui::skin::Launcher settings : {ui::skin::Launcher{1, 32, 1, 2, 4, 1, 1, 1, 48},
                                              ui::skin::Launcher{2, 36, 1, 1, 3, 3, 1, 1, 32},
                                              ui::skin::Launcher{0, 36, 0, 1, 0, 2, 0, 1, 24}})
    {
        style.launcher = settings;
        render({}, true);
    }
    assert(!appearance::reserve({1, 48, 0, 0, 0, 0, 0, 0, 0}, 180, 4));
    plan = {};
    style.launcher = {0, 36, 0, 2, 2, 0, 0, 1, 24};
    render({}, true);
    active.version = 4;
    auto* viewport = lv_obj_create(s_menu_panel);
    ui::skin::mark_input_panel(viewport);
    lv_obj_add_state(viewport, LV_STATE_FOCUSED);
    auto* line = lv_label_create(lv_obj_create(viewport));
    auto* action = lv_button_create(viewport);
    lv_obj_add_state(action, LV_STATE_FOCUS_KEY);
    assert(ui::skin::role_surface(style, viewport) == &style.panel);
    assert(ui::skin::role_surface(style, line) == &style.panel);
    assert(ui::skin::role_surface(style, action) == &style.focus);
    lv_obj_delete(viewport);
    style.launcher.meter = 1;
    style.card.width = style.focus.width = style.pressed.width = 0;
    for (const auto mode : {ui::skin::Layout{3, 1, 6, 16}, ui::skin::Layout{1, 4, 0, 24}, ui::skin::Layout{3, 2, 4, 32}})
    {
        plan = mode;
        style.launcher.orientation = plan.list() ? 1 : 2;
        render({}, true);
    }
    plan = {uint8_t(width == 480 ? 8 : 4), 1, 0, 16};
    style.launcher = {3, 48, 0, 2, 1, 0, 0, 1, 48};
    render({}, true);
    style.launcher.panel = 4;
    render({}, true);
    lv_obj_clean(s_menu_panel);
    lv_group_delete(menu_g);
    lv_display_delete(display);
}
