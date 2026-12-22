#include "platform/ui/time_runtime.h"
#include "ui/localization.h"
#include "ui/page/page_profile.h"

namespace platform::ui::time
{
time_t apply_timezone_offset_for_utc(time_t seconds) { return seconds; }
} // namespace platform::ui::time

namespace ui::page_profile
{
const lv_font_t* resolve_body_font() { return LV_FONT_DEFAULT; }
} // namespace ui::page_profile

namespace ui::i18n
{
const char* tr(const char* english) { return english; }
void set_label_text(lv_obj_t* label, const char* text) { lv_label_set_text(label, text); }
} // namespace ui::i18n
