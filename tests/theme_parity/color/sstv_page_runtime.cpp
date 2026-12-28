#include "../../../modules/ui_shared/src/ui/screens/sstv/sstv_page_runtime.cpp"
#include "radio_fixture.h"
#include <cassert>

#if defined(ARDUINO_T_DECK) || defined(ARDUINO_T_LORA_PAGER)
RadioControls sstv_controls()
{
    const bool active = platform::ui::sstv::is_active();
    if (active)
    {
        assert(lv_obj_is_visible(s_ui.img) && !lv_obj_is_visible(s_ui.img_placeholder));
        assert(s_last_state == platform::ui::sstv::State::Receiving && s_last_meter_active == 5);
        assert(lv_bar_get_value(s_ui.progress) == 55 && s_last_line == 140);
        assert(!std::strcmp("Decoding: 55%", lv_label_get_text(s_ui.label_state_sub)));
    }
    else
    {
        assert(!lv_obj_is_visible(s_ui.img) && lv_obj_is_visible(s_ui.img_placeholder));
        assert(lv_bar_get_value(s_ui.progress) == 0 && s_last_meter_active == 0);
        assert(!std::strcmp(lv_label_get_text(s_ui.label_state_sub), "Press RX to start"));
    }
    return {s_ui.label_mode, s_ui.label_ready, s_ui.btn_rx, s_ui.meter_box, s_ui.img_box, active};
}
#endif
