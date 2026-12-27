#include "../../../modules/ui_shared/src/ui/screens/energy_sweep/energy_sweep_page_runtime.cpp"
#include <cassert>

void probe_fixture(int route)
{
    // Synthetic local observation for presentation only. Never transmit or apply.
    s_state.observation_count = 1;
    s_state.observations[0].profile.frequency_mhz = 868.125f;
    select_observation(0);
    if (route == 57)
    {
        open_confirmation();
        assert(s_state.confirmation_open && lv_group_get_focused(::app_g) == s_ui.confirm_cancel);
    }
}
