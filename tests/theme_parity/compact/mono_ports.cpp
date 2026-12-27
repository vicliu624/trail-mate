// No radio, external cache, persistent settings or active navigation service.
#include "platform/ui/tracker_runtime.h"
#include "ui/localization.h"
#include "ui/menu/menu_layout.h"
#include "ui/runtime/ui_feedback.h"
#include "ui/screens/geocaching/geocaching_page_shell.h"
#include <cassert>
namespace geocaching::ui::shell
{
void beginMapOverlays() {}
void appendMapOverlays(::ui::map::MapOverlaySnapshot&, double, double, uint8_t) {}
void endMapOverlays() {}
} // namespace geocaching::ui::shell
namespace ui::menu_layout
{
bool launchAppByStableId(const char*) { return false; }
} // namespace ui::menu_layout
namespace ui::feedback
{
bool show_notice(const NoticeIntent&) { return false; }
} // namespace ui::feedback
namespace ui::i18n
{
const lv_font_t* active_ui_font_fallback() { return nullptr; }
const lv_font_t* active_content_font_fallback() { return nullptr; }
bool ensure_content_font_for_text(const char*) { return false; }
void log_direct_text_route(const char*, const void*, const char*) {}
void reload_language() {}
} // namespace ui::i18n
namespace platform::ui::tracker
{
void set_auto_recording(bool) { assert(false); }
void set_interval_seconds(uint32_t) { assert(false); }
void set_distance_only(bool) { assert(false); }
void set_format(Format) { assert(false); }
} // namespace platform::ui::tracker
