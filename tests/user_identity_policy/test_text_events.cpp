#include "lvgl.h"
#include <cassert>
#include <cstdio>
#include <cstring>

static bool s_text_modal_edited = false;
#include "text-edit-methods.inc"

int main()
{
    lv_init();
    auto* display = lv_display_create(320, 240);
    assert(display);
    auto* textarea = lv_textarea_create(lv_screen_active());
    unsigned initial_events = 0;
    lv_obj_add_event_cb(
        textarea, [](lv_event_t* event)
        { ++*static_cast<unsigned*>(lv_event_get_user_data(event)); },
        LV_EVENT_VALUE_CHANGED, &initial_events);
    lv_textarea_set_text(textarea, "TM-BEEF");
    assert(initial_events > 0); // Real LVGL initialization does emit change events.
    begin_text_modal_edit_tracking(textarea);
    assert(!text_modal_has_changes("TM-BEEF", lv_textarea_get_text(textarea)));
    std::puts("PASS initialization events do not record user intent");

    lv_textarea_set_cursor_pos(textarea, 2);
    lv_obj_send_event(textarea, LV_EVENT_FOCUSED, nullptr);
    assert(!text_modal_has_changes("TM-BEEF", lv_textarea_get_text(textarea)));
    std::puts("PASS cursor/focus leaves the unchanged Save decision false");

    lv_textarea_set_cursor_pos(textarea, LV_TEXTAREA_CURSOR_LAST);
    lv_textarea_delete_char(textarea);
    lv_textarea_add_text(textarea, "F");
    assert(std::strcmp(lv_textarea_get_text(textarea), "TM-BEEF") == 0);
    assert(text_modal_has_changes("TM-BEEF", lv_textarea_get_text(textarea)));
    std::puts("PASS delete/retype identical generated name records explicit intent");

    lv_obj_delete(textarea);
    textarea = lv_textarea_create(lv_screen_active());
    lv_textarea_set_text(textarea, "TM-BEEF");
    begin_text_modal_edit_tracking(textarea);
    assert(!text_modal_has_changes("TM-BEEF", lv_textarea_get_text(textarea)));
    std::puts("PASS cancel/reopen does not inherit the previous edit intent");

    lv_textarea_set_text(textarea, "伙伴🙂");
    assert(text_modal_has_changes("TM-BEEF", lv_textarea_get_text(textarea)));
    assert(std::strcmp(lv_textarea_get_text(textarea), "伙伴🙂") == 0);
    std::puts("PASS custom UTF-8 text remains available to the save handler");

    lv_textarea_set_text(textarea, "");
    assert(text_modal_has_changes("TM-BEEF", lv_textarea_get_text(textarea)));
    std::puts("PASS clearing a name records explicit intent to restore defaults");
    lv_obj_delete(textarea);
    lv_display_delete(display);
    lv_deinit();
    std::puts("6 real LVGL edit-event scenarios passed");
}
