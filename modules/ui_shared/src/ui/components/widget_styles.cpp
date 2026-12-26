#include "ui/components/widget_styles.h"

#include "ui/page/page_profile.h"

#if defined(ESP_PLATFORM)
#include "esp_log.h"
#endif

namespace ui::components::widget_styles
{
using namespace ::ui::theme::widgets;
namespace
{

#if defined(ESP_PLATFORM)
constexpr const char* kLogTag = "widget-styles";
#endif

bool s_inited = false;

lv_style_t s_panel_main;
lv_style_t s_container_main;

lv_style_t s_btn_basic;
lv_style_t s_btn_filter_checked;

lv_style_t s_item_base;
lv_style_t s_item_focused;

lv_style_t s_label_primary;
lv_style_t s_label_muted;
lv_style_t s_label_accent;

lv_style_selector_t selector_for_state(lv_state_t state)
{
    return static_cast<lv_style_selector_t>(
        static_cast<unsigned>(LV_PART_MAIN) | static_cast<unsigned>(state));
}

} // namespace

void init_once()
{
    if (s_inited) return;
    s_inited = true;

#if defined(ESP_PLATFORM)
    ESP_LOGI(kLogTag, "init_once");
#endif

    lv_style_init(&s_panel_main);
    lv_style_set_bg_opa(&s_panel_main, LV_OPA_TRANSP);
    lv_style_set_border_width(&s_panel_main, 0);
    lv_style_set_pad_all(&s_panel_main, 3);
    lv_style_set_radius(&s_panel_main, 0);
    lv_style_set_shadow_width(&s_panel_main, 0);

    lv_style_init(&s_container_main);
    lv_style_set_bg_opa(&s_container_main, LV_OPA_COVER);
    lv_style_set_bg_color(&s_container_main, lv_color_hex(kMainPanelBg));
    lv_style_set_border_width(&s_container_main, 0);
    lv_style_set_pad_all(&s_container_main, 3);
    lv_style_set_radius(&s_container_main, 0);

    lv_style_init(&s_btn_basic);
    lv_style_set_bg_opa(&s_btn_basic, LV_OPA_COVER);
    lv_style_set_bg_color(&s_btn_basic, lv_color_hex(kMainPanelBg));
    lv_style_set_border_width(&s_btn_basic, 1);
    lv_style_set_border_color(&s_btn_basic, lv_color_hex(kBorder));
    lv_style_set_radius(&s_btn_basic, ::ui::page_profile::current().filter_button_height <= 24 ? 6 : 12);
    lv_style_set_text_color(&s_btn_basic, lv_color_hex(kTextPrimary));

    lv_style_init(&s_btn_filter_checked);
    lv_style_set_bg_opa(&s_btn_filter_checked, LV_OPA_COVER);
    lv_style_set_bg_color(&s_btn_filter_checked, lv_color_hex(kAccent));

    lv_style_init(&s_item_base);
    lv_style_set_bg_opa(&s_item_base, LV_OPA_COVER);
    lv_style_set_bg_color(&s_item_base, lv_color_hex(kMainPanelBg));
    lv_style_set_border_width(&s_item_base, 1);
    lv_style_set_border_color(&s_item_base, lv_color_hex(kBorder));
    lv_style_set_radius(&s_item_base, ::ui::page_profile::current().list_item_height <= 24 ? 4 : 6);

    lv_style_init(&s_item_focused);
    lv_style_set_bg_opa(&s_item_focused, LV_OPA_COVER);
    lv_style_set_bg_color(&s_item_focused, lv_color_hex(kAccent));
    lv_style_set_outline_width(&s_item_focused, 0);

    lv_style_init(&s_label_primary);
    lv_style_set_text_color(&s_label_primary, lv_color_hex(kTextPrimary));

    lv_style_init(&s_label_muted);
    lv_style_set_text_color(&s_label_muted, lv_color_hex(kTextMuted));

    lv_style_init(&s_label_accent);
    lv_style_set_text_color(&s_label_accent, lv_color_hex(kAccent));
}

void apply_menu_panel(lv_obj_t* obj)
{
    apply_panel_main(obj);
}

void apply_panel_main(lv_obj_t* obj)
{
    init_once();
    lv_obj_add_style(obj, &s_panel_main, 0);
}

void apply_container_main(lv_obj_t* obj)
{
    init_once();
    lv_obj_add_style(obj, &s_container_main, 0);
}

void apply_btn_basic(lv_obj_t* btn)
{
    init_once();
    lv_obj_add_style(btn, &s_btn_basic, LV_PART_MAIN);
}

void apply_btn_filter(lv_obj_t* btn)
{
    init_once();
    lv_obj_add_style(btn, &s_btn_basic, LV_PART_MAIN);
    lv_obj_add_style(btn, &s_btn_filter_checked, selector_for_state(LV_STATE_CHECKED));
    lv_obj_add_style(btn, &s_btn_filter_checked, selector_for_state(LV_STATE_FOCUSED));
    lv_obj_add_style(btn, &s_btn_filter_checked, selector_for_state(LV_STATE_FOCUS_KEY));
}

void apply_list_item(lv_obj_t* item)
{
    init_once();
    lv_obj_add_style(item, &s_item_base, LV_PART_MAIN);
    lv_obj_add_style(item, &s_item_focused, selector_for_state(LV_STATE_FOCUSED));
    lv_obj_add_style(item, &s_item_focused, selector_for_state(LV_STATE_FOCUS_KEY));
}

void apply_label_primary(lv_obj_t* label)
{
    init_once();
    lv_obj_add_style(label, &s_label_primary, 0);
}

void apply_label_muted(lv_obj_t* label)
{
    init_once();
    lv_obj_add_style(label, &s_label_muted, 0);
}

void apply_label_accent(lv_obj_t* label)
{
    init_once();
    lv_obj_add_style(label, &s_label_accent, 0);
}

} // namespace ui::components::widget_styles
