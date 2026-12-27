// Feed one local observation to the existing dialog. Never activate the profile.
#include "../../modules/ui_shared/src/ui/screens/energy_sweep/energy_sweep_page_runtime.cpp"
#include <cassert>

void check_apply_confirmation(bool reverse, int gap)
{
    s_state.observation_count = 1;
    s_state.observations[0].profile.frequency_mhz = 868.125f;
    open_confirmation();
    lv_obj_update_layout(s_ui.root);
    assert(s_state.confirmation_open && lv_group_get_focused(::app_g) == s_ui.confirm_cancel);
    auto* panel = lv_obj_get_parent(s_ui.confirm_cancel);
    auto* summary = lv_obj_get_child(panel, 1);
    auto* evidence = lv_obj_get_child(panel, 3);
    if (!::ui::skin::layout(::ui::skin::Route::Apply).native())
    {
        auto* first = reverse ? s_ui.confirm_cancel : evidence;
        auto* second = reverse ? summary : s_ui.confirm_cancel;
        assert(lv_obj_get_y(first) + lv_obj_get_height(first) + gap == lv_obj_get_y(second));
        assert(lv_obj_get_x(s_ui.confirm_apply) + lv_obj_get_width(s_ui.confirm_apply) <= lv_obj_get_content_width(panel));
        assert(lv_obj_get_y(second) + lv_obj_get_height(second) <= lv_obj_get_content_height(panel));
    }
    handle_confirmation_key(LV_KEY_RIGHT);
    assert(lv_group_get_focused(::app_g) == s_ui.confirm_apply);
    handle_confirmation_key(LV_KEY_ESC);
    assert(!s_state.confirmation_open && !s_ui.confirmation);
}
