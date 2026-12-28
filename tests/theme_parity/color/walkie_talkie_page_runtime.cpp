#include "../../../modules/ui_shared/src/ui/screens/walkie_talkie/walkie_talkie_page_runtime.cpp"
#include "radio_fixture.h"
#include <cassert>

#if defined(ARDUINO_T_DECK) || defined(ARDUINO_T_LORA_PAGER)
RadioControls walkie_controls()
{
    const auto status = platform::ui::walkie::get_status();
    assert(status.active && !status.monitor_enabled);
    assert(!lv_obj_has_state(s_monitor_row, LV_STATE_CHECKED));
    assert(!lv_obj_has_state(s_monitor_switch, LV_STATE_CHECKED));
    assert(std::strstr(lv_label_get_text(s_mode_label), status.tx ? "TALK" : "LISTEN"));
    assert(std::strstr(lv_label_get_text(s_mod_label), status.tx ? "TX  65%" : "RX  0%"));
    assert((lv_obj_get_width(s_left_fill) > 0 && lv_obj_get_height(s_left_fill) > 0) == status.tx);
    auto* meter = lv_obj_get_parent(s_left_fill);
    return {s_freq_label, s_mod_label, s_monitor_row, meter, nullptr, status.tx};
}
#endif
