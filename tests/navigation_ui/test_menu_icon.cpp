#include "ui/menu/menu_profile.h"
#include "ui/theme/layout.h"
#include "ui/theme/selection.h"
#include "ui/ui_theme.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>
#include <vector>

namespace ui::i18n
{
void set_label_text(lv_obj_t* label, const char* text) { lv_label_set_text(label, text); }
} // namespace ui::i18n
namespace ui::skin
{
Layout preview_layout{};
Layout layout(Route route)
{
    assert(route == Route::Dashboard);
    return preview_layout;
}
} // namespace ui::skin
namespace menu
{
class AppScreen
{
  public:
    const lv_image_dsc_t* source;
    const char* name() { return "Map"; }
    const lv_image_dsc_t* icon() { return source; }
};
struct MenuAppUi
{
    AppScreen* app;
    const char* name;
    lv_obj_t* icon;
    lv_obj_t* button;
    lv_obj_t* label;
};
constexpr size_t kMaxMenuApps = 18;
MenuAppUi s_menu_apps[kMaxMenuApps]{};
lv_group_t* menu_g = nullptr;
lv_obj_t* s_menu_panel = nullptr;
lv_obj_t* s_grid_panel = nullptr;
#define MENU_LAYOUT_DIAG(...) ((void)0)
// Actual card, icon and label creation. Only catalog/callback wiring is omitted.
#include "menu_icon_actual.inc"

void check_grids(lv_group_t* group, AppScreen& app)
{
    using ui::skin::Layout;
    menu_g = group;
    s_menu_panel = lv_screen_active();
    lv_obj_set_style_pad_all(s_menu_panel, 0, 0);
    for (const auto plan : {Layout::grid(1, 2, 0), Layout::grid(2, 4, 4),
                            Layout::grid(3, 3, 5), Layout::grid(4, 4, 6)})
    {
        lv_obj_clean(s_menu_panel);
        ui::skin::preview_layout = plan;
        createAppGrid();
        const int count = plan.columns() * plan.rows();
        for (int index = 0; index <= count; ++index)
            createAppButton(s_grid_panel, &app, index);
        lv_obj_update_layout(s_grid_panel);
        auto* first = s_menu_apps[0].button;
        const int bar = ui::menu_profile::current().top_bar_height;
        const int viewport = 240 - 2 * bar;
        assert(lv_obj_get_y(s_grid_panel) == bar && lv_obj_get_height(s_grid_panel) == viewport);
        const int pitch_y = (viewport + plan.gap()) / plan.rows();
        const int pitch_x = lv_obj_get_width(first) + plan.gap();
        assert(lv_obj_get_height(first) == pitch_y - plan.gap());
        for (int index = 0; index <= count; ++index)
        {
            const auto& item = s_menu_apps[index];
            assert(lv_obj_get_child_count(item.button) == 2);
            assert(lv_obj_get_x(item.button) == lv_obj_get_x(first) + index % plan.columns() * pitch_x);
            assert(lv_obj_get_y(item.button) == lv_obj_get_y(first) + index / plan.columns() * pitch_y);
            lv_area_t icon{}, title{}, card{};
            lv_obj_get_coords(item.icon, &icon);
            lv_obj_get_coords(item.label, &title);
            lv_obj_get_coords(item.button, &card);
            assert(icon.x1 >= card.x1 && icon.y1 >= card.y1 && icon.x2 < card.x2 && icon.y2 < card.y2);
            assert(title.x1 >= card.x1 && title.y1 >= card.y1 && title.x2 < card.x2 && title.y2 < card.y2);
            assert(plan.columns() <= 2 ? icon.x2 < title.x1 : icon.y2 < title.y1);
            if (index < count) assert(card.y1 >= bar && card.y2 < 240 - bar);
        }
        for (auto* button : {s_menu_apps[count].button, first})
        {
            lv_group_focus_obj(button);
            lv_obj_scroll_to_view(button, LV_ANIM_OFF);
            lv_refr_now(nullptr);
            lv_area_t card{};
            lv_obj_get_coords(button, &card);
            assert(lv_group_get_focused(group) == button && card.y1 >= bar && card.y2 < 240 - bar);
        }
    }
    ui::skin::preview_layout = {};
}
} // namespace menu

int main()
{
    lv_init();
    auto* display = lv_display_create(320, 240);
    std::vector<uint16_t> pixels(320 * 240);
    lv_display_set_buffers(display, pixels.data(), nullptr, pixels.size() * 2, LV_DISPLAY_RENDER_MODE_FULL);
    lv_display_set_flush_cb(display, [](lv_display_t* value, const lv_area_t*, uint8_t*)
                            { lv_display_flush_ready(value); });
    auto* group = lv_group_create();
    lv_group_set_default(group);
    for (unsigned side : {48U, 64U, 80U})
    {
        lv_obj_clean(lv_screen_active());
        std::vector<uint16_t> data(side * side, 0x07e0);
        for (unsigned y = 0; y < side; ++y)
            for (unsigned x = 0; x < side; ++x)
                if (y < 6) data[y * side + x] = 0xf800;
                else if (y >= side - 6) data[y * side + x] = 0x001f;
        lv_image_dsc_t source{};
        source.header.magic = LV_IMAGE_HEADER_MAGIC;
        source.header.cf = LV_COLOR_FORMAT_RGB565;
        source.header.w = source.header.h = side;
        source.header.stride = side * 2;
        source.data_size = data.size() * 2;
        source.data = reinterpret_cast<uint8_t*>(data.data());
        auto* parent = lv_obj_create(lv_screen_active());
        lv_obj_set_size(parent, 320, 100);
        lv_obj_set_pos(parent, 0, 30);
        lv_obj_set_style_bg_opa(parent, LV_OPA_TRANSP, 0);
        lv_obj_set_style_pad_all(parent, 0, 0);
        lv_obj_set_style_border_width(parent, 0, 0);
        lv_obj_remove_flag(parent, LV_OBJ_FLAG_SCROLLABLE);
        auto* decoration = lv_label_create(parent);
        lv_obj_add_flag(decoration, LV_OBJ_FLAG_HIDDEN);
        menu::AppScreen app{&source};
        menu::createAppButton(parent, &app, 0);
        auto* card = menu::s_menu_apps[0].button;
        assert(card && card != decoration && lv_obj_check_type(card, &lv_button_class));
        auto* icon = menu::s_menu_apps[0].icon;
        auto* reference = lv_image_create(lv_screen_active());
        lv_image_set_src(reference, &source);
        lv_obj_set_pos(reference, 180, 40);
        // Independently draw the complete source at the icon's chosen scale,
        // with its natural object dimensions and no clipping parent.
        lv_image_set_pivot(reference, 0, 0);
        const auto count = [&pixels](unsigned x1, unsigned x2)
        {
            std::array<unsigned, 3> result{};
            for (unsigned y = 0; y < 170; ++y)
                for (unsigned x = x1; x < x2; ++x)
                {
                    const auto color = pixels[y * 320 + x];
                    if (color == 0xf800) ++result[0];
                    if (color == 0x07e0) ++result[1];
                    if (color == 0x001f) ++result[2];
                }
            return result;
        };
        for (const auto state : {LV_STATE_DEFAULT, LV_STATE_FOCUSED, LV_STATE_FOCUS_KEY})
        {
            lv_obj_remove_state(card, static_cast<lv_state_t>(LV_STATE_FOCUSED | LV_STATE_FOCUS_KEY));
            lv_obj_add_state(card, state);
            lv_obj_update_layout(parent);
            lv_image_set_scale(reference, lv_image_get_scale(icon));
            lv_refr_now(display);
            const auto actual = count(0, 90), expected = count(170, 300);
            std::printf("source=%u state=%u icon=%ldx%ld card=%ldx%ld edge/body pixels actual=%u,%u,%u reference=%u,%u,%u\n", side, unsigned(state), long(lv_obj_get_width(icon)), long(lv_obj_get_height(icon)), long(lv_obj_get_width(card)), long(lv_obj_get_height(card)), actual[0], actual[1], actual[2], expected[0], expected[1], expected[2]);
            assert(actual == expected && actual[0] > 0 && actual[2] > 0);
        }
        if (side == 64) menu::check_grids(group, app);
        lv_obj_clean(lv_screen_active());
    }
    lv_obj_clean(lv_screen_active());
    lv_group_delete(group);
    lv_display_delete(display);
}
