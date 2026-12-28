// Only device, map and chrome services are stubbed. Production code owns
// the conversation, message widgets, status updates, retry and playback.
#include "ui/assets/fonts/font_utils.h"
#include "ui/screens/chat/chat_conversation_components.h"
#include "ui/ui_common.h"
#include <cassert>

namespace sys
{
uint32_t epoch_seconds_now() { return 1768500000; }
} // namespace sys
namespace ui::fonts
{
LocalizedFontBinding* localized_font_binding_storage() { return nullptr; }
std::size_t localized_font_binding_storage_size() { return 0; }
} // namespace ui::fonts
namespace ui::i18n
{
const lv_font_t* active_ui_font_fallback() { return nullptr; }
const lv_font_t* active_content_font_fallback() { return nullptr; }
bool ensure_content_font_for_text(const char*) { return false; }
void set_label_text_raw(lv_obj_t* obj, const char* text) { lv_label_set_text(obj, text); }
} // namespace ui::i18n
namespace ui::feedback
{
bool show_notice(const char*, uint32_t) { return false; }
} // namespace ui::feedback
namespace ui::chat_voice
{
unsigned played = 0;
bool requestPlayback(uint64_t id, const SendRequest* expected)
{
    assert(id == 42);
    assert(expected && expected->target_id == UINT32_MAX && expected->presentation_channel == 1);
    assert(expected->presentation_protocol == static_cast<uint8_t>(::chat::MeshProtocol::Meshtastic));
    ++played;
    return true;
}
} // namespace ui::chat_voice
namespace ui::widgets::map
{
Runtime::~Runtime() = default;
void destroy(Runtime&) {}
void clear(Runtime&) {}
void set_size(Runtime&, lv_coord_t, lv_coord_t) {}
void apply_model(Runtime&, const Model&) {}
void apply_overlay(Runtime&, const ui::map::MapOverlaySnapshot&) {}
Widgets create(Runtime&, lv_obj_t*, uint32_t) { return {}; }
void set_gesture_enabled(Runtime&, bool) {}
bool preview_project_point(lv_obj_t*, const Model&, const GeoPoint&, lv_point_t&) { return false; }
LayerState current_layer_state() { return {}; }
bool set_layer_map_source(uint8_t, LayerNotice*) { return false; }
} // namespace ui::widgets::map
namespace ui::widgets
{
void top_bar_init(TopBar&, lv_obj_t*, const TopBarConfig&) {}
void top_bar_set_title(TopBar&, const char*) {}
void top_bar_set_back_callback(TopBar&, void (*)(void*), void*) {}
void top_bar_set_right_text(TopBar&, const char*) {}
} // namespace ui::widgets
namespace ui::components::shortcut_help_modal
{
void close(State&) {}
bool is_open(const State&) { return false; }
bool open(State&, lv_obj_t*, const Config&) { return false; }
} // namespace ui::components::shortcut_help_modal
namespace chat::ui::conversation::input
{
void init(ChatConversationScreen*, Binding*) {}
void cleanup(Binding*) {}
} // namespace chat::ui::conversation::input
void ui_update_top_bar_battery(ui::widgets::TopBar&) {}
