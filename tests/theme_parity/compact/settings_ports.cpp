#include "platform/ui/screen_runtime.h"
#include "ui/localization.h"
#include "ui/menu/menu_layout.h"
#include "ui/runtime/ui_feedback.h"
#include <cassert>
void ui_request_rebuild_active_app() { assert(false); }
void ui::menu_layout::refresh_localized_text() {}
bool ui::feedback::show_notice(const char*, uint32_t) { return false; }
namespace ui::i18n
{
int current_locale_index() { return 0; }
std::size_t locale_count() { return 1; }
const LocaleInfo* locale_at(std::size_t i)
{
    static const LocaleInfo english{"en", "English", "English"};
    return i == 0 ? &english : nullptr;
}
std::size_t enabled_ime_count() { return 0; }
const lv_font_t* locale_preview_font(const char*, const lv_font_t* font) { return font; }
bool request_locale_by_index(std::size_t, bool, LocaleChangeCompletion, void*) { return false; }
bool set_ime_enabled(const char*, bool, bool) { return false; }
void set_label_text_raw(lv_obj_t* obj, const char* text) { lv_label_set_text(obj, text); }
} // namespace ui::i18n
namespace platform::ui::screen
{
uint32_t timeout_ms() { return 60000; }
bool supports_app_timeout_setting() { return true; }
void set_timeout_ms(uint32_t) { assert(false); }
} // namespace platform::ui::screen
