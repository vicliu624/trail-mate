#include "lvgl.h"

// Inject allocation failures only at the dialog's acquisition sites.
bool fail_dialog_group = false;
bool fail_dialog_timer = false;
static lv_group_t* test_group_create()
{
    return fail_dialog_group ? nullptr : lv_group_create();
}
static lv_timer_t* test_timer_create(lv_timer_cb_t callback, uint32_t period, void* context)
{
    return fail_dialog_timer ? nullptr : lv_timer_create(callback, period, context);
}
#define lv_group_create test_group_create
#define lv_timer_create test_timer_create
#include "../../modules/ui_shared/src/ui/screens/tracker/tracker_navigation_dialog.cpp"
#undef lv_timer_create
#undef lv_group_create
