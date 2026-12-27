#include "../../../modules/ui_shared/src/ui/screens/tracker/tracker_page_components.cpp"

void track_fixture()
{
    using namespace tracker::ui;
    using namespace tracker::ui::components;
    s_record_names = {"mountain-lake.gpx"};
    g_tracker_state.selected_record_idx = 0;
    open_delete_confirm_modal();
}
