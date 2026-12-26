#include "ui/screens/contacts/contacts_page_styles.h"
#include "ui/components/info_card.h"
#include "ui/components/widget_styles.h"

namespace contacts::ui::style
{

void init_once()
{
    ::ui::components::widget_styles::init_once();
}

void apply_menu_panel(lv_obj_t* obj)
{
    ::ui::components::widget_styles::apply_menu_panel(obj);
}

void apply_panel_main(lv_obj_t* obj)
{
    ::ui::components::widget_styles::apply_panel_main(obj);
}

void apply_container_white(lv_obj_t* obj)
{
    ::ui::components::widget_styles::apply_container_main(obj);
}

void apply_btn_basic(lv_obj_t* btn)
{
    ::ui::components::widget_styles::apply_btn_basic(btn);
}

void apply_btn_filter(lv_obj_t* btn)
{
    ::ui::components::widget_styles::apply_btn_filter(btn);
}

void apply_list_item(lv_obj_t* item)
{
    if (::ui::components::info_card::use_tdeck_layout())
    {
        ::ui::components::info_card::apply_item_style(item);
        return;
    }
    ::ui::components::widget_styles::apply_list_item(item);
}

void apply_label_primary(lv_obj_t* label)
{
    ::ui::components::widget_styles::apply_label_primary(label);
}

void apply_label_muted(lv_obj_t* label)
{
    ::ui::components::widget_styles::apply_label_muted(label);
}

} // namespace contacts::ui::style
