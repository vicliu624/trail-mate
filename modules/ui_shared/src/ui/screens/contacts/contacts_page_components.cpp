/**
 * @file contacts_page_components.cpp
 * @brief Contacts page behavior implementation on top of shared layout/styles
 */

#include "ui/screens/contacts/contacts_page_components.h"
#include "chat/domain/reticulum_group_name.h"
#include "chat/domain/reticulum_identity.h"
#include "chat/infra/mesh_protocol_utils.h"
#include "chat/infra/reticulum/reticulum_wire.h"
#include "chat/ports/i_mesh_adapter.h"
#include "chat/usecase/chat_service.h"
#include "chat/usecase/contact_service.h"
#include "chat/usecase/peer_actions.h"
#include "platform/ui/gps_runtime.h"
#include "platform/ui/reticulum_directory_runtime.h"
#include "platform/ui/team_ui_store_runtime.h"
#include "sys/clock.h"
#include "ui/app_runtime.h"
#include "ui/assets/fonts/font_utils.h"
#include "ui/components/bottom_bar.h"
#include "ui/components/floating_search_box.h"
#include "ui/components/info_card.h"
#include "ui/components/shortcut_help_modal.h"
#include "ui/input/cardputer_softkeys.h"
#include "ui/localization.h"
#include "ui/page/page_profile.h"
#include "ui/presentation_sources/contact_conversation.h"
#include "ui/presentation_sources/contacts_broadcast_source.h"
#include "ui/presentation_sources/contacts_directory.h"
#include "ui/presentation_sources/peer_commands.h"
#include "ui/presentation_sources/runtime_contacts_commands.h"
#include "ui/presentation_sources/runtime_peer_source.h"
#include "ui/presentation_sources/team_identity.h"
#include "ui/runtime/ui_feedback.h"
#include "ui/screens/chat/chat_page_runtime.h"
#include "ui/screens/chat/chat_protocol_support.h"
#include "ui/screens/contacts/contacts_filter_profile.h"
#include "ui/screens/contacts/contacts_node_card_view.h"
#include "ui/screens/contacts/contacts_page_input.h"
#include "ui/screens/contacts/contacts_page_layout.h"
#include "ui/screens/contacts/contacts_page_styles.h"
#include "ui/screens/contacts/contacts_state.h"
#include "ui/screens/contacts/contacts_team_snapshot_source.h"
#include "ui/screens/node_info/node_info_page_components.h"
#if defined(TRAIL_MATE_THEME_RUNTIME)
#include "ui/theme/design_style.h"
#endif
#include "ui/theme/layout.h"
#include "ui/ui_common.h"
#include "ui/widgets/busy_overlay.h"
#include "ui/widgets/top_bar.h"
#include "ui_presentation/position/position_policy.h"
#if defined(TRAIL_MATE_LINUX_APRS)
#include "platform/ui/aprs_runtime.h"
#include "src/misc/cache/instance/lv_image_cache.h"
#include "src/misc/cache/instance/lv_image_header_cache.h"
#include "ui_aprs_runtime/pages.h"
#include "ui_aprs_runtime/received_summary.h"
#include "weave/position.hpp"
#include "weave/symbol_art.hpp"
#endif
#include "ui_lvgl_ux_packs/common/touch_text_editor.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>

#define CONTACTS_DEBUG 0
#if CONTACTS_DEBUG
#define CONTACTS_LOG(...) std::printf(__VA_ARGS__)
#else
#define CONTACTS_LOG(...)
#endif

#define CONTACTS_NODE_INFO_LOG(...) std::printf("[Contacts][NodeInfo] " __VA_ARGS__)

using namespace contacts::ui;
namespace chat_support = chat::ui::support;
namespace rtdir = ::platform::ui::reticulum_directory;

static constexpr intptr_t kAddReticulumGroupUserData = -3;

// UI color tokens (must align with docs/skyplot.md)
static constexpr uint32_t kColorAmber = 0xEBA341;
static constexpr uint32_t kColorAmberDark = 0xC98118;
static constexpr uint32_t kColorPanelBg = 0xFAF0D8;
static constexpr uint32_t kColorLine = 0xE7C98F;
static constexpr uint32_t kColorText = 0x6B4A1E;
static constexpr uint32_t kColorWarn = 0xB94A2C;

static bool s_refreshing_ui = false;
static lv_coord_t page_button_height()
{
    return ::ui::page_profile::resolve_control_button_height();
}

static ::ui::components::shortcut_help_modal::State s_help_modal{};
static ::ui::widgets::TopBar s_reticulum_node_info_top_bar{};

static void format_reticulum_hash_text(const uint8_t* hash, char* out, size_t out_len)
{
    if (!out || out_len == 0)
    {
        return;
    }
    out[0] = '\0';
    if (!hash || out_len < (chat::kReticulumPeerHashSize * 2U + 1U))
    {
        std::snprintf(out, out_len, "--");
        return;
    }
    for (std::size_t index = 0; index < chat::kReticulumPeerHashSize; ++index)
    {
        out[index * 2U] =
            chat::reticulumHexDigit(static_cast<uint8_t>(hash[index] >> 4U));
        out[index * 2U + 1U] = chat::reticulumHexDigit(hash[index]);
    }
    out[chat::kReticulumPeerHashSize * 2U] = '\0';
}

static bool is_reticulum_node(const chat::contacts::PeerDirectoryItem& node)
{
    return node.protocol == chat::contacts::NodeProtocolType::Reticulum ||
           chat::hasReticulumDestinationIdentity(node.reticulum_identity);
}

static std::string node_display_name_for_contacts(const chat::contacts::PeerDirectoryItem& node)
{
    return contacts::ui::layout::preferred_node_display_name(node);
}

static bool show_second_column_back()
{
    return !::ui::components::info_card::use_tdeck_layout();
}

static bool filter_mode_for_button(lv_obj_t* target, ContactsMode* out_mode)
{
    if (!target || !out_mode || lv_obj_has_flag(target, LV_OBJ_FLAG_HIDDEN)) return false;
    for (const auto& entry : kFilters)
    {
        if (filterButton(entry) != target) continue;
        *out_mode = entry.mode;
        return true;
    }
    return false;
}

lv_style_selector_t selector_for_state(lv_state_t state)
{
    return static_cast<lv_style_selector_t>(static_cast<unsigned>(LV_PART_MAIN) | static_cast<unsigned>(state));
}

// --- Forward declarations (same behavior as original) ---
static std::string format_time_status(uint32_t last_seen);

static void on_filter_focused(lv_event_t* e);
static void on_list_item_clicked(lv_event_t* e);
static void on_list_item_focused(lv_event_t* e);
static void on_back_clicked(lv_event_t* e);
static void open_action_menu_modal();
static void on_action_menu_item_clicked(lv_event_t* e);
static void on_action_menu_key(lv_event_t* e);
static lv_obj_t* create_action_menu_button(lv_obj_t* parent, const char* text);
static void open_search_modal();
static void open_lxmf_address_modal();
static void open_contacts_help_modal();
static void on_search_apply(const char* text, void* user_data);
static void on_search_clear(void* user_data);
static void on_search_cancel(void* user_data);
static void on_lxmf_address_apply(const char* text, void* user_data);
static void on_lxmf_address_clear(void* user_data);
static void on_lxmf_address_cancel(void* user_data);
static void apply_filter_panel_visibility();
static void toggle_filter_panel_visibility();
static void contacts_handle_page_shortcut(lv_event_t* event);
static const chat::contacts::PeerDirectoryItem* get_selected_node();
static const chat::contacts::PeerDirectoryItem* get_selected_reticulum_group();
using ::ui::presentation_sources::BroadcastTargetSpec;
static bool get_selected_broadcast_target(BroadcastTargetSpec& out);
static void open_add_edit_modal(bool is_edit);
static void open_reticulum_group_config_modal();
static void open_delete_confirm_modal();
static void open_node_info_screen_for_node(const chat::contacts::PeerBrowseEntry& entry);
#if defined(TRAIL_MATE_THEME_RUNTIME)
namespace directory_ui
{
static bool enter_detail(const chat::contacts::PeerBrowseEntry* expected = nullptr);
}
#endif
static void open_reticulum_node_info_screen(const chat::contacts::PeerDirectoryItem& node,
                                            lv_obj_t* parent);
static void close_node_info_screen();
static void modal_close(lv_obj_t*& modal_obj);
static void modal_prepare_group();
static void modal_restore_group();
static lv_obj_t* create_modal_root(lv_obj_t*& backdrop, int width, int height);
static bool is_any_modal_open();
static void on_add_edit_save_clicked(lv_event_t* e);
static void on_add_edit_cancel_clicked(lv_event_t* e);
static void on_reticulum_group_save_clicked(lv_event_t* e);
static void on_reticulum_group_cancel_clicked(lv_event_t* e);
static void on_del_confirm_clicked(lv_event_t* e);
static void on_del_cancel_clicked(lv_event_t* e);
static void on_discovery_scan_done(lv_timer_t* timer);
static void execute_discovery_command(uint8_t command_index);
static void on_node_info_key(lv_event_t* e);
static void send_team_position();
static void refresh_filter_checked_state();

// Forward declaration - actual implementation moved to ui_contacts.cpp
// to avoid library compilation issues with Arduino framework dependencies
extern void refresh_contacts_data_impl();

static void apply_primary_text(lv_obj_t* label)
{
    if (!label) return;
    contacts::ui::style::apply_label_primary(label);
}

static void refresh_filter_checked_state()
{
    for (const auto& entry : kFilters)
    {
        auto* button = filterButton(entry);
        if (!button) continue;
        if (entry.mode == g_contacts_state.current_mode) lv_obj_add_state(button, LV_STATE_CHECKED);
        else lv_obj_clear_state(button, LV_STATE_CHECKED);
    }
}

static lv_obj_t* create_bottom_bar_button(lv_obj_t* parent,
                                          const char* text,
                                          uint32_t bg_color,
                                          lv_event_cb_t cb)
{
    (void)bg_color;
    auto* button = lv_btn_create(parent);
    auto* label = lv_label_create(button);
    ::ui::i18n::set_label_text(label, text);
    ::ui::components::bottom_bar::style_button(button);
    lv_obj_set_style_pad_hor(button, 6, LV_PART_MAIN);
    lv_obj_set_size(button, LV_SIZE_CONTENT, ::ui::components::bottom_bar::kButtonHeight);
    lv_obj_center(label);
    if (cb) lv_obj_add_event_cb(button, cb, LV_EVENT_CLICKED, nullptr);
    return button;
}

static void clear_footer_actions()
{
    auto& state = g_contacts_state;
    for (auto** handle : {&state.prev_btn, &state.next_btn, &state.back_btn, &state.card_details_btn})
    {
        if (*handle && lv_obj_is_valid(*handle)) lv_obj_del(*handle);
        *handle = nullptr;
    }
}

static void arrange_footer_actions()
{
    auto& state = g_contacts_state;
    int index = 0;
    const int slots[] = {0, 1, 2, 3};
    lv_obj_t* buttons[] = {state.prev_btn, state.next_btn, state.card_details_btn, state.back_btn};
    for (unsigned i = 0; i < 4; ++i)
    {
        if (!buttons[i]) continue;
        lv_obj_move_to_index(buttons[i], index++);
        ::ui::input::cardputer::softkeys::bind_button(state.bottom_container, buttons[i], slots[i]);
    }
}

void refresh_contacts_data()
{
    refresh_contacts_data_impl();
}

// ---------------- Formatting helpers ----------------

static std::string format_time_status(uint32_t last_seen)
{
    uint32_t now_secs = sys::epoch_seconds_now();
    if (now_secs < last_seen)
    {
        return ::ui::i18n::tr("Offline");
    }

    uint32_t age_secs = now_secs - last_seen;

    // Online: 闂?2 minutes
    if (age_secs <= 120)
    {
        return ::ui::i18n::tr("Online");
    }

    // Minutes: 3-59 minutes
    if (age_secs < 3600)
    {
        uint32_t minutes = age_secs / 60;
        return ::ui::i18n::format("Seen %um", static_cast<unsigned>(minutes));
    }

    // Hours: 1-23 hours
    if (age_secs < 86400)
    {
        uint32_t hours = age_secs / 3600;
        return ::ui::i18n::format("Seen %uh", static_cast<unsigned>(hours));
    }

    // Days: 1-6 days
    if (age_secs < 6 * 86400)
    {
        uint32_t days = age_secs / 86400;
        return ::ui::i18n::format("Seen %ud", static_cast<unsigned>(days));
    }

    // > 6 days: should be filtered out
    return ::ui::i18n::tr("Offline");
}

enum class DiscoveryActionCommand : uint8_t
{
    ScanLocal = 0,
    SendIdLocal = 1,
    SendIdBroadcast = 2,
    Cancel = 3,
};

struct DiscoveryActionSpec
{
    const char* label;
    const char* status;
    DiscoveryActionCommand command;
};

static constexpr DiscoveryActionSpec kDiscoveryActionSpecs[] = {
    {"Scan Local", "5s", DiscoveryActionCommand::ScanLocal},
    {"Send ID Local", "Local", DiscoveryActionCommand::SendIdLocal},
    {"Send ID Broadcast", "Bcast", DiscoveryActionCommand::SendIdBroadcast},
    {"Cancel", "Back", DiscoveryActionCommand::Cancel},
};

static bool get_discovery_action_spec(int index, DiscoveryActionSpec* out)
{
    if (!out)
    {
        return false;
    }
    if (index < 0 || index >= static_cast<int>(sizeof(kDiscoveryActionSpecs) / sizeof(kDiscoveryActionSpecs[0])))
    {
        return false;
    }
    *out = kDiscoveryActionSpecs[index];
    return true;
}

static bool local_discovery_available()
{
    using Intent = chat::peer_discovery::DiscoveryIntent;
    const auto caps = ::ui::presentation_sources::discoveryCapabilities();
    // Only expose "Scan Local" on a bearer with local advertisement support.
    // A broadcast query must not be mislabeled as a local scan.
    return caps.supports(Intent::ScanNeighbors) && caps.supports(Intent::AdvertiseLocal) &&
           caps.supports(Intent::AdvertiseFlood);
}

static bool load_contacts_team_snapshot(contacts::ui::ContactsTeamSnapshot& snapshot)
{
    contacts::ui::ContactsTeamSnapshotSource source(team::ui::team_ui_snapshot_store());
    return source.load(snapshot);
}

static bool is_team_available()
{
    contacts::ui::ContactsTeamSnapshot snapshot;
    return load_contacts_team_snapshot(snapshot);
}

static uint32_t current_timestamp_seconds()
{
    uint32_t ts = sys::epoch_seconds_now();
    if (ts < 1577836800U)
    {
        ts = sys::millis_now() / 1000U;
    }
    return ts;
}

static bool is_searchable_contacts_mode(ContactsMode mode)
{
    return mode == ContactsMode::Contacts ||
           mode == ContactsMode::Nearby ||
           mode == ContactsMode::Groups ||
           mode == ContactsMode::Ignored;
}

static bool search_active()
{
    return g_contacts_state.search_query[0] != '\0';
}

static void clear_search_query()
{
    g_contacts_state.search_query[0] = '\0';
}

static constexpr const char* kLxmfAddressAcceptedChars =
    "0123456789abcdefABCDEFlxmfLXMF@:-_ \t\r\n";

static const char* trim_left(const char* text)
{
    if (!text)
    {
        return "";
    }
    while (*text == ' ' || *text == '\t' || *text == '\r' || *text == '\n')
    {
        ++text;
    }
    return text;
}

static const char* skip_lxmf_prefix(const char* text)
{
    const char* cursor = trim_left(text);
    if ((cursor[0] == 'l' || cursor[0] == 'L') &&
        (cursor[1] == 'x' || cursor[1] == 'X') &&
        (cursor[2] == 'm' || cursor[2] == 'M') &&
        (cursor[3] == 'f' || cursor[3] == 'F') &&
        cursor[4] == '@')
    {
        return cursor + 5;
    }
    return cursor;
}

static void make_lxmf_contact_nickname(const chat::ReticulumPeerIdentity& identity,
                                       char* out,
                                       size_t out_len)
{
    if (!out || out_len == 0)
    {
        return;
    }
    out[0] = '\0';
    if (!chat::hasReticulumDestinationIdentity(identity) || out_len < 12)
    {
        std::snprintf(out, out_len, "RT-UNKNOWN");
        return;
    }
    std::snprintf(out,
                  out_len,
                  "RT-%02X%02X%02X%02X",
                  static_cast<unsigned>(identity.destination_hash[0]),
                  static_cast<unsigned>(identity.destination_hash[1]),
                  static_cast<unsigned>(identity.destination_hash[2]),
                  static_cast<unsigned>(identity.destination_hash[3]));
}

static void make_lxmf_short_name(const chat::ReticulumPeerIdentity& identity,
                                 uint32_t node_id,
                                 char* out,
                                 size_t out_len)
{
    if (!out || out_len == 0)
    {
        return;
    }
    if (chat::hasReticulumDestinationIdentity(identity) && out_len >= 9)
    {
        std::snprintf(out,
                      out_len,
                      "%02X%02X%02X%02X",
                      static_cast<unsigned>(identity.destination_hash[0]),
                      static_cast<unsigned>(identity.destination_hash[1]),
                      static_cast<unsigned>(identity.destination_hash[2]),
                      static_cast<unsigned>(identity.destination_hash[3]));
        return;
    }
    std::snprintf(out, out_len, "%04X", static_cast<unsigned>(node_id & 0xFFFF));
}

static bool contains_ci(const char* text, const char* query)
{
    if (!query || query[0] == '\0')
    {
        return true;
    }
    if (!text)
    {
        return false;
    }
    const std::size_t query_len = std::strlen(query);
    const std::size_t text_len = std::strlen(text);
    if (query_len == 0)
    {
        return true;
    }
    if (query_len > text_len)
    {
        return false;
    }
    for (std::size_t start = 0; start + query_len <= text_len; ++start)
    {
        bool match = true;
        for (std::size_t offset = 0; offset < query_len; ++offset)
        {
            const auto lhs = static_cast<unsigned char>(text[start + offset]);
            const auto rhs = static_cast<unsigned char>(query[offset]);
            if (std::tolower(lhs) != std::tolower(rhs))
            {
                match = false;
                break;
            }
        }
        if (match)
        {
            return true;
        }
    }
    return false;
}

static bool node_matches_search(const chat::contacts::PeerDirectoryItem& node)
{
    if (!search_active())
    {
        return true;
    }

    const char* query = g_contacts_state.search_query;
    const std::string display_name = node_display_name_for_contacts(node);
    char destination_hash[chat::kReticulumPeerHashSize * 2U + 1U] = {};
    char identity_hash[chat::kReticulumPeerHashSize * 2U + 1U] = {};
    if (chat::hasReticulumDestinationIdentity(node.reticulum_identity))
    {
        format_reticulum_hash_text(node.reticulum_identity.destination_hash,
                                   destination_hash,
                                   sizeof(destination_hash));
        format_reticulum_hash_text(node.reticulum_identity.identity_hash,
                                   identity_hash,
                                   sizeof(identity_hash));
    }
    return contains_ci(node.long_name, query) ||
           contains_ci(node.display_name.c_str(), query) ||
           contains_ci(display_name.c_str(), query) ||
           contains_ci(node.short_name, query) ||
           contains_ci(destination_hash, query) ||
           contains_ci(identity_hash, query);
}

static void build_display_list(const std::vector<chat::contacts::PeerDirectoryItem>& source)
{
    g_contacts_state.display_list.clear();
    g_contacts_state.display_list.reserve(source.size());
    for (const auto& node : source)
    {
        if (node_matches_search(node))
        {
            g_contacts_state.display_list.push_back(node);
        }
    }
}

static bool use_search_display_list_for_mode(ContactsMode mode)
{
    return search_active() && is_searchable_contacts_mode(mode);
}

static const std::vector<chat::contacts::PeerDirectoryItem>* raw_list_for_mode(ContactsMode mode)
{
    return mode == ContactsMode::Groups ? &g_contacts_state.reticulum_group_list : nullptr;
}

static const std::vector<chat::contacts::PeerDirectoryItem>* selectable_list_for_mode(
    ContactsMode mode)
{
    if (use_search_display_list_for_mode(mode))
    {
        return &g_contacts_state.display_list;
    }
    return raw_list_for_mode(mode);
}

static const char* reticulum_address_save_failure_message(
    chat::MeshOperationFailure failure)
{
    switch (failure)
    {
    case chat::MeshOperationFailure::PeerKeyMissing:
        return "Address pending";
    case chat::MeshOperationFailure::NotReady:
        return "SD unavailable";
    case chat::MeshOperationFailure::InvalidInput:
        return "Invalid peer";
    case chat::MeshOperationFailure::Unsupported:
        return "Address save unsupported";
    default:
        break;
    }
    return "Address save failed";
}

static chat::MeshActionResult persist_reticulum_contact_peer(
    const chat::ReticulumPeerIdentity& identity,
    bool favorite)
{
    if (!g_contacts_state.chat_service ||
        !chat::hasReticulumDestinationIdentity(identity))
    {
        return chat::MeshActionResult::fail(chat::MeshOperationFailure::InvalidInput);
    }
    return g_contacts_state.chat_service->persistReticulumPeer(identity, favorite);
}

class ScopedReticulumContactSaveOverlay
{
  public:
    explicit ScopedReticulumContactSaveOverlay(bool active,
                                               const char* detail = nullptr)
        : active_(active)
    {
        if (!active_)
        {
            return;
        }
        ::ui::widgets::busy_overlay::show(::ui::i18n::tr("Saving contact..."), detail ? ::ui::i18n::tr(detail) : nullptr);
    }

    ~ScopedReticulumContactSaveOverlay()
    {
        if (!active_)
        {
            return;
        }
        ::ui::widgets::busy_overlay::hide();
    }

    ScopedReticulumContactSaveOverlay(const ScopedReticulumContactSaveOverlay&) =
        delete;
    ScopedReticulumContactSaveOverlay& operator=(
        const ScopedReticulumContactSaveOverlay&) = delete;

  private:
    bool active_ = false;
};

static bool is_search_shortcut_key(uint32_t key)
{
    return key == '/' || key == 's' || key == 'S';
}

static bool is_add_lxmf_shortcut_key(uint32_t key)
{
    return key == 'a' || key == 'A';
}

static bool is_filter_toggle_shortcut_key(uint32_t key)
{
    return key == 'f' || key == 'F';
}

static bool is_help_shortcut_key(uint32_t key)
{
    return key == 'h' || key == 'H';
}

static void bind_page_shortcuts(lv_obj_t* obj)
{
    if (obj)
    {
        lv_obj_add_event_cb(obj, contacts_handle_page_shortcut, LV_EVENT_KEY, nullptr);
    }
}

static void apply_filter_panel_visibility()
{
    if (!g_contacts_state.filter_panel)
    {
        return;
    }
    if (lv_obj_has_flag(g_contacts_state.filter_panel, LV_OBJ_FLAG_IGNORE_LAYOUT))
    {
        contacts_input_on_ui_refreshed();
        return;
    }
    if (g_contacts_state.filter_panel_visible)
    {
        lv_obj_clear_flag(g_contacts_state.filter_panel, LV_OBJ_FLAG_HIDDEN);
    }
    else
    {
        lv_obj_add_flag(g_contacts_state.filter_panel, LV_OBJ_FLAG_HIDDEN);
    }
    contacts_input_on_ui_refreshed();
}

static void toggle_filter_panel_visibility()
{
    if (g_contacts_state.filter_panel && lv_obj_has_flag(g_contacts_state.filter_panel, LV_OBJ_FLAG_HIDDEN))
        contacts_focus_to_filter();
    else contacts_focus_to_list();
}

// ---------------- Panel creation (public API) ----------------

void create_filter_panel(lv_obj_t* parent)
{
    // Structure + styles handled in layout/styles
    contacts::ui::layout::create_filter_panel(parent);
    g_contacts_state.filter_panel_visible = true;

    for (const auto& entry : kFilters)
    {
        auto* button = filterButton(entry);
        lv_obj_add_event_cb(button, on_filter_focused, LV_EVENT_FOCUSED, nullptr);
        bind_page_shortcuts(button);
    }
    bind_page_shortcuts(g_contacts_state.root);
    bind_page_shortcuts(g_contacts_state.top_bar.back_btn);

    // Keep highlight consistent with mode using CHECKED state
    // (visual-only; does not change behavior)
    refresh_filter_checked_state();
    apply_filter_panel_visibility();
}

// ---------------- Filter handlers (unchanged behavior) ----------------

static void on_filter_focused(lv_event_t* e)
{
    lv_obj_t* tgt = (lv_obj_t*)lv_event_get_target(e);
    ContactsMode new_mode = g_contacts_state.current_mode;
    if (!filter_mode_for_button(tgt, &new_mode))
    {
        return;
    }

    g_contacts_state.focused_filter_mode = new_mode;
    g_contacts_state.focused_filter_mode_valid = true;
    refresh_filter_checked_state();
}

bool activate_contacts_filter(lv_obj_t* filter_button)
{
    ContactsMode new_mode = g_contacts_state.current_mode;
    if (!filter_mode_for_button(filter_button, &new_mode))
    {
        return false;
    }

    g_contacts_state.focused_filter_mode = new_mode;
    g_contacts_state.focused_filter_mode_valid = true;
    if (new_mode != g_contacts_state.current_mode)
    {
        if (new_mode == ContactsMode::Discover)
        {
            g_contacts_state.last_action_mode = g_contacts_state.current_mode;
        }
        g_contacts_state.current_mode = new_mode;
        g_contacts_state.selected_index = -1;
        clear_search_query();
        if (!g_contacts_state.node_card && !uses_node_card()) refresh_contacts_data();
        refresh_ui();
        if (g_contacts_state.refresh_timer)
        {
            lv_timer_reset(g_contacts_state.refresh_timer);
        }
    }
    return true;
}

static void on_list_item_clicked(lv_event_t* e)
{
    lv_obj_t* item = (lv_obj_t*)lv_event_get_target(e);
    g_contacts_state.selected_index = (int)(intptr_t)lv_obj_get_user_data(item);
    if (g_contacts_state.current_mode == ContactsMode::Groups &&
        g_contacts_state.selected_index == static_cast<int>(kAddReticulumGroupUserData))
    {
        open_reticulum_group_config_modal();
        return;
    }
    if (g_contacts_state.current_mode == ContactsMode::Discover)
    {
        execute_discovery_command(static_cast<uint8_t>(g_contacts_state.selected_index));
        return;
    }
    if (g_contacts_state.current_mode == ContactsMode::Broadcast)
    {
        BroadcastTargetSpec spec{};
        if (!get_selected_broadcast_target(spec))
        {
            ::ui::feedback::show_notice("Contacts unavailable", 1800);
            refresh_ui();
            return;
        }
        if (!spec.chat_supported)
        {
            ::ui::feedback::show_notice(::ui::presentation_sources::broadcastTargetFailure(spec), 2200);
            return;
        }
    }
    open_action_menu_modal();
}

static void on_list_item_focused(lv_event_t* e)
{
    if (!e)
    {
        return;
    }
    lv_obj_t* item = (lv_obj_t*)lv_event_get_target(e);
    if (!item || !lv_obj_is_valid(item))
    {
        return;
    }
    const intptr_t user_data = reinterpret_cast<intptr_t>(lv_obj_get_user_data(item));
    if (user_data >= 0)
    {
        g_contacts_state.selected_index = static_cast<int>(user_data);
    }
    lv_obj_scroll_to_view(item, LV_ANIM_OFF);
}

static void on_back_clicked(lv_event_t* /*e*/)
{
    contacts_focus_to_filter();
}

static const chat::contacts::PeerDirectoryItem* get_selected_node()
{
    return uses_node_card() && g_contacts_state.card_peer_valid ? &g_contacts_state.card_peer : nullptr;
}

static const chat::contacts::PeerDirectoryItem* get_selected_reticulum_group()
{
    if (g_contacts_state.current_mode != ContactsMode::Groups ||
        g_contacts_state.selected_index < 0)
    {
        return nullptr;
    }
    const auto* list = selectable_list_for_mode(g_contacts_state.current_mode);
    if (!list ||
        g_contacts_state.selected_index >= static_cast<int>(list->size()))
    {
        return nullptr;
    }
    return &(*list)[g_contacts_state.selected_index];
}

static const chat::contacts::PeerBrowseEntry* selected_mesh_entry()
{
    const auto& state = g_contacts_state;
    if (!uses_node_card() || !state.card_context_valid || state.card_mode != state.current_mode ||
        state.card_protocol != chat::infra::canonicalMeshProtocol(chat_support::active_mesh_protocol()) ||
        std::strcmp(state.card_query, state.search_query) || state.card_index >= state.card_entries.size())
        return nullptr;
    return &state.card_entries[state.card_index];
}

// The displayed number is only a hint. Always hydrate the selected key again
// before opening details or applying an action, even while a modal is open.
static bool resolve_card(const chat::contacts::PeerBrowseEntry& entry, ::communication::business::Peer& peer)
{
    auto& state = g_contacts_state;
    const auto* selected = selected_mesh_entry();
    if (!state.contact_service || !selected || !entry.samePeer(*selected)) return false;
    state.card_peer_valid = chat::contacts::resolvePeer(*state.contact_service, entry, state.card_peer, peer);
    return state.card_peer_valid;
}

static bool get_selected_broadcast_target(BroadcastTargetSpec& out)
{
    const auto& state = g_contacts_state;
    return state.current_mode == ContactsMode::Broadcast &&
           ::ui::presentation_sources::readBroadcastTarget(state.selected_index, out) &&
           out.protocol == state.list_protocol && out.channel_index == state.selected_index;
}

static void modal_prepare_group()
{
    if (!g_contacts_state.modal_group)
    {
        g_contacts_state.modal_group = lv_group_create();
    }
    lv_group_remove_all_objs(g_contacts_state.modal_group);
    g_contacts_state.prev_group = lv_group_get_default();
    lv_group_t* contacts_group = contacts_input_get_group();
    if (contacts_group && g_contacts_state.prev_group != contacts_group)
    {
        g_contacts_state.prev_group = contacts_group;
    }
    set_default_group(g_contacts_state.modal_group);
}

static void modal_restore_group()
{
    lv_group_t* restore = g_contacts_state.prev_group;
    if (!restore)
    {
        restore = contacts_input_get_group();
    }
    if (restore)
    {
        set_default_group(restore);
    }
    g_contacts_state.prev_group = nullptr;
    contacts_input_on_ui_refreshed();
}

static lv_obj_t* create_modal_root(lv_obj_t*& backdrop, int width, int height)
{
    lv_obj_t* screen = lv_screen_active();
    lv_coord_t screen_w = lv_obj_get_width(screen);
    lv_coord_t screen_h = lv_obj_get_height(screen);

    lv_obj_t* bg = lv_obj_create(screen);
    lv_obj_set_size(bg, screen_w, screen_h);
    lv_obj_set_pos(bg, 0, 0);
    lv_obj_set_style_bg_color(bg, lv_color_hex(kColorText), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(bg, LV_OPA_50, LV_PART_MAIN);
    lv_obj_set_style_border_width(bg, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(bg, 0, LV_PART_MAIN);
    lv_obj_clear_flag(bg, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(bg, LV_OBJ_FLAG_CLICKABLE);

    lv_obj_t* win = lv_obj_create(bg);
    if (screen_h > screen_w && width > screen_w)
    {
        width = ::ui::page_profile::resolve_modal_size(width, height, screen).width;
    }
    lv_obj_set_size(win, width, height);
    lv_obj_center(win);
    lv_obj_set_style_bg_color(win, lv_color_hex(kColorPanelBg), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(win, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(win, 2, LV_PART_MAIN);
    lv_obj_set_style_border_color(win, lv_color_hex(kColorLine), LV_PART_MAIN);
    lv_obj_set_style_radius(win, 8, LV_PART_MAIN);
    lv_obj_set_style_pad_all(win, 8, LV_PART_MAIN);
    lv_obj_clear_flag(win, LV_OBJ_FLAG_SCROLLABLE);

    backdrop = bg;
    return win;
}

static void modal_close(lv_obj_t*& modal_obj)
{
    if (modal_obj)
    {
        auto* closing = modal_obj;
        modal_obj = nullptr;
        lv_obj_del(closing);
    }
    modal_restore_group();
}

static lv_obj_t* detail_parent(lv_obj_t* parent, lv_obj_t* list)
{
    // Card activation passes the list itself. The detail must be its
    // sibling because the list is hidden for the lifetime of this view.
    return parent && parent == list ? lv_obj_get_parent(parent) : parent;
}

static bool is_any_modal_open()
{
    return ::ui::components::floating_search_box::is_open(g_contacts_state.search_box) ||
           ::ui::components::floating_search_box::is_open(g_contacts_state.lxmf_address_box) ||
           g_contacts_state.add_edit_modal != nullptr ||
           g_contacts_state.reticulum_group_modal != nullptr ||
           g_contacts_state.del_confirm_modal != nullptr ||
           g_contacts_state.action_menu_modal != nullptr ||
           g_contacts_state.discover_modal != nullptr ||
           ::ui::components::shortcut_help_modal::is_open(s_help_modal);
}

static void on_search_apply(const char* text, void* /*user_data*/)
{
    std::snprintf(g_contacts_state.search_query,
                  sizeof(g_contacts_state.search_query),
                  "%s",
                  text ? text : "");
    g_contacts_state.selected_index = -1;
    refresh_ui();
    contacts_focus_to_list();
}

static void on_search_clear(void* /*user_data*/)
{
    g_contacts_state.search_query[0] = '\0';
    g_contacts_state.selected_index = -1;
    refresh_ui();
    contacts_focus_to_list();
}

static void on_search_cancel(void* /*user_data*/)
{
    contacts_focus_to_list();
}

static void open_search_modal()
{
    if (::ui::components::floating_search_box::is_open(g_contacts_state.search_box))
    {
        ::ui::components::floating_search_box::focus(g_contacts_state.search_box);
        return;
    }
    if (!is_searchable_contacts_mode(g_contacts_state.current_mode))
    {
        ::ui::feedback::show_notice("Search current contacts list", 1600);
        return;
    }
    if (is_any_modal_open())
    {
        return;
    }

    ::ui::components::floating_search_box::Config config{};
    config.title = "Search contacts";
    config.initial_text = g_contacts_state.search_query;
    config.max_length = sizeof(g_contacts_state.search_query) - 1U;
    config.restore_group = contacts_input_get_group();
    config.callbacks.apply = on_search_apply;
    config.callbacks.clear = on_search_clear;
    config.callbacks.cancel = on_search_cancel;
    (void)::ui::components::floating_search_box::open(
        g_contacts_state.search_box,
        g_contacts_state.root ? g_contacts_state.root : lv_screen_active(),
        config);
}

static void on_lxmf_address_apply(const char* text, void* /*user_data*/)
{
    if (!g_contacts_state.contact_service || !chat::infra::isReticulumMeshProtocol(chat_support::active_mesh_protocol()))
    {
        ::ui::feedback::show_notice("Contacts unavailable", 1800);
        contacts_focus_to_list();
        return;
    }

    chat::ReticulumPeerIdentity identity{};
    char error[64] = {};
    const char* address_text = skip_lxmf_prefix(text);
    if (!chat::parseReticulumDestinationHashText(address_text,
                                                 &identity,
                                                 error,
                                                 sizeof(error)))
    {
        ::ui::feedback::show_notice(error[0] != '\0' ? error : "Invalid LXMF address",
                                    2200);
        contacts_focus_to_list();
        return;
    }

    rtdir::LxmfAddressRecord address_record{};
    const auto address_lookup =
        rtdir::find_lxmf_address_by_destination(identity.destination_hash,
                                                &address_record);
    const bool has_full_address =
        address_lookup.loaded && address_record.valid;
    if (has_full_address)
    {
        identity = chat::makeReticulumPeerIdentity(address_record.destination_hash,
                                                   address_record.identity_hash);
    }

    uint32_t node_id = 0;
    if (!g_contacts_state.contact_service->findNodeIdByReticulumDestinationHash(
            identity.destination_hash,
            &node_id))
    {
        node_id = chat::reticulum::nodeIdFromDestinationHash(identity.destination_hash);
    }

    chat::contacts::PeerBrowseEntry entry{};
    entry.protocol = chat::MeshProtocol::Reticulum;
    entry.kind = chat::MeshPeerIdentityKind::ReticulumDestination;
    entry.node_id = node_id;
    entry.identity_size = chat::kReticulumPeerHashSize;
    std::memcpy(entry.identity_bytes.data(), identity.destination_hash, entry.identity_size);
    chat::contacts::PeerDirectoryItem existing{};
    const auto* existing_node = g_contacts_state.contact_service->readPeer(entry, existing).succeeded() ? &existing : nullptr;
    char short_name[10] = {};
    char nickname[13] = {};
    char generated_nickname[13] = {};
    make_lxmf_short_name(identity, node_id, short_name, sizeof(short_name));
    make_lxmf_contact_nickname(identity, generated_nickname, sizeof(generated_nickname));
    lv_strlcpy(nickname, generated_nickname, sizeof(nickname));
    const char* address_display_name =
        has_full_address && address_record.display_name[0] != '\0'
            ? address_record.display_name
            : nullptr;
    if (address_display_name && std::strlen(address_display_name) <= 12U)
    {
        lv_strlcpy(nickname, address_display_name, sizeof(nickname));
    }
    else if (existing_node)
    {
        const std::string existing_name = node_display_name_for_contacts(*existing_node);
        if (!existing_name.empty() && existing_name.size() <= 12U)
        {
            lv_strlcpy(nickname, existing_name.c_str(), sizeof(nickname));
        }
    }

    chat::contacts::NodeUpdate update{};
    update.short_name = short_name;
    char fallback_long_name[32] = {};
    if (address_display_name)
    {
        std::snprintf(fallback_long_name,
                      sizeof(fallback_long_name),
                      "%s",
                      address_display_name);
        update.long_name = fallback_long_name;
    }
    else if (!existing_node || existing_node->long_name[0] == '\0')
    {
        std::snprintf(fallback_long_name, sizeof(fallback_long_name), "%s", nickname);
        update.long_name = fallback_long_name;
    }
    update.has_last_seen = true;
    update.last_seen = current_timestamp_seconds();
    update.has_protocol = true;
    update.protocol = static_cast<uint8_t>(chat::contacts::NodeProtocolType::Reticulum);
    update.has_role = true;
    update.role = static_cast<uint8_t>(chat::contacts::NodeRoleType::Client);
    update.reticulum_identity = identity;

    ScopedReticulumContactSaveOverlay save_overlay(
        true,
        has_full_address ? "Updating SD address book" : "Saving local contact");
    g_contacts_state.contact_service->applyNodeUpdate(node_id, update);

    const bool was_contact = existing_node && existing_node->is_contact;
    bool added = was_contact || g_contacts_state.contact_service->editContact(entry, nickname);
    if (!added && std::strcmp(nickname, generated_nickname) != 0)
    {
        added = g_contacts_state.contact_service->editContact(entry, generated_nickname);
    }
    if (!added)
    {
        ::ui::feedback::show_notice("Contact save failed", 2200);
        contacts_focus_to_list();
        return;
    }

    bool favorite_saved = false;
    if (has_full_address)
    {
        const auto favorite_status =
            rtdir::set_lxmf_address_favorite_now(identity.destination_hash, true);
        favorite_saved = favorite_status.saved;
        if (!favorite_saved)
        {
            std::printf("[Contacts][RT] favorite_save failed message=%s detail=%s\n",
                        favorite_status.message,
                        favorite_status.detail);
        }
    }

    clear_search_query();
    g_contacts_state.current_mode = ContactsMode::Contacts;
    g_contacts_state.selected_index = -1;
    refresh_contacts_data();
    refresh_ui();
    ::ui::feedback::show_notice(
        has_full_address
            ? (favorite_saved ? "Contact saved" : "Contact added; SD pending")
            : "Contact added; wait announce",
        1800);
    contacts_focus_to_list();
}

static void on_lxmf_address_clear(void* /*user_data*/)
{
    contacts_focus_to_list();
}

static void on_lxmf_address_cancel(void* /*user_data*/)
{
    contacts_focus_to_list();
}

static void open_lxmf_address_modal()
{
    if (::ui::components::floating_search_box::is_open(g_contacts_state.lxmf_address_box))
    {
        ::ui::components::floating_search_box::focus(g_contacts_state.lxmf_address_box);
        return;
    }
    if (!g_contacts_state.sections.import_address)
    {
        ::ui::feedback::show_notice("LXMF address is Reticulum only", 1800);
        return;
    }
    if (is_any_modal_open())
    {
        return;
    }

    ::ui::components::floating_search_box::Config config{};
    config.title = "Add LXMF Address";
    config.initial_text = "";
    config.accepted_chars = kLxmfAddressAcceptedChars;
    config.max_length = chat::kReticulumPeerHashSize * 2U + 5U;
    config.restore_group = contacts_input_get_group();
    config.callbacks.apply = on_lxmf_address_apply;
    config.callbacks.clear = on_lxmf_address_clear;
    config.callbacks.cancel = on_lxmf_address_cancel;
    (void)::ui::components::floating_search_box::open(
        g_contacts_state.lxmf_address_box,
        g_contacts_state.root ? g_contacts_state.root : lv_screen_active(),
        config);
}

static void contacts_handle_page_shortcut(lv_event_t* event)
{
    if (!event || lv_event_get_code(event) != LV_EVENT_KEY)
    {
        return;
    }
    const uint32_t key = lv_event_get_key(event);
    if (is_search_shortcut_key(key))
    {
        open_search_modal();
        lv_event_stop_processing(event);
        return;
    }
    if (is_add_lxmf_shortcut_key(key))
    {
        open_lxmf_address_modal();
        lv_event_stop_processing(event);
        return;
    }
    if (is_filter_toggle_shortcut_key(key))
    {
        toggle_filter_panel_visibility();
        lv_event_stop_processing(event);
        return;
    }
    if (is_help_shortcut_key(key))
    {
        open_contacts_help_modal();
        lv_event_stop_processing(event);
        return;
    }
}

static void close_contacts_help_modal()
{
    ::ui::components::shortcut_help_modal::close(s_help_modal);
}

static void open_contacts_help_modal()
{
    if (::ui::components::shortcut_help_modal::is_open(s_help_modal))
    {
        close_contacts_help_modal();
        return;
    }
    if (is_any_modal_open())
    {
        return;
    }

    ::ui::components::shortcut_help_modal::Row rows[7] = {};
    std::size_t row_count = 0;
    rows[row_count++] = {"S", "/", "Search names"};
    if (g_contacts_state.sections.import_address)
    {
        rows[row_count++] = {"A", nullptr, "Add LXMF address"};
    }
    rows[row_count++] = {"F", nullptr, "Show or hide filters"};
    rows[row_count++] = {"Enter", nullptr, "Open selected item"};
    rows[row_count++] = {"Back", nullptr, "Return or close"};
    rows[row_count++] = {"H", nullptr, "Close help"};
    if (g_contacts_state.sections.groups)
    {
        rows[row_count++] = {"Groups", nullptr, "Add opens group config"};
    }

    ::ui::components::shortcut_help_modal::Config config{};
    config.title = "Contacts Help";
    config.rows = rows;
    config.row_count = row_count;
    config.width = 304;
    config.height = 176;
    config.restore_group = contacts_input_get_group();
    (void)::ui::components::shortcut_help_modal::open(
        s_help_modal,
        g_contacts_state.root ? g_contacts_state.root : lv_screen_active(),
        config);
}

static void open_add_edit_modal(bool is_edit)
{
    if (g_contacts_state.add_edit_modal)
    {
        return;
    }
    const auto* node = get_selected_node();
    if (!node)
    {
        return;
    }

    g_contacts_state.modal_is_edit = is_edit;

    modal_prepare_group();
    lv_obj_t* win = create_modal_root(g_contacts_state.add_edit_modal, 280, 160);

    lv_obj_t* title = lv_label_create(win);
    apply_primary_text(title);
    ::ui::i18n::set_label_text(title, is_edit ? "Edit nickname" : "Enter nickname");
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 0);

    g_contacts_state.add_edit_textarea = lv_textarea_create(win);
    ::ui::widgets::attach_touch_text_editor(g_contacts_state.add_edit_textarea);
    lv_textarea_set_one_line(g_contacts_state.add_edit_textarea, true);
    lv_textarea_set_max_length(g_contacts_state.add_edit_textarea, 12);
    lv_obj_set_width(g_contacts_state.add_edit_textarea, LV_PCT(100));
    lv_obj_align(g_contacts_state.add_edit_textarea, LV_ALIGN_TOP_MID, 0, ::ui::page_profile::current().large_touch_hitbox ? 40 : 26);

    if (is_edit)
    {
        lv_textarea_set_text(g_contacts_state.add_edit_textarea, node->display_name.c_str());
        lv_textarea_set_cursor_pos(g_contacts_state.add_edit_textarea, LV_TEXTAREA_CURSOR_LAST);
    }

    g_contacts_state.add_edit_error_label = lv_label_create(win);
    lv_label_set_text(g_contacts_state.add_edit_error_label, "");
    lv_obj_set_style_text_color(g_contacts_state.add_edit_error_label, lv_color_hex(kColorWarn), 0);
    lv_obj_align(g_contacts_state.add_edit_error_label, LV_ALIGN_TOP_MID, 0, 52);
    lv_obj_add_flag(g_contacts_state.add_edit_error_label, LV_OBJ_FLAG_HIDDEN);

    lv_obj_t* btn_row = lv_obj_create(win);
    lv_obj_set_size(btn_row, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_align(btn_row, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_flex_flow(btn_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(btn_row, LV_FLEX_ALIGN_SPACE_EVENLY,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(btn_row, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(btn_row, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_width(btn_row, 0, LV_PART_MAIN);
    lv_obj_clear_flag(btn_row, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t* save_btn = lv_btn_create(btn_row);
    lv_obj_set_size(save_btn, ::ui::page_profile::resolve_control_button_min_width(), ::ui::page_profile::resolve_control_button_height());
    contacts::ui::style::apply_btn_basic(save_btn);
    lv_obj_t* save_label = lv_label_create(save_btn);
    apply_primary_text(save_label);
    ::ui::i18n::set_label_text(save_label, "Save");
    lv_obj_center(save_label);
    lv_obj_add_event_cb(save_btn, on_add_edit_save_clicked, LV_EVENT_CLICKED, nullptr);

    lv_obj_t* cancel_btn = lv_btn_create(btn_row);
    lv_obj_set_size(cancel_btn, ::ui::page_profile::resolve_control_button_min_width(), ::ui::page_profile::resolve_control_button_height());
    contacts::ui::style::apply_btn_basic(cancel_btn);
    lv_obj_t* cancel_label = lv_label_create(cancel_btn);
    apply_primary_text(cancel_label);
    ::ui::i18n::set_label_text(cancel_label, "Cancel");
    lv_obj_center(cancel_label);
    lv_obj_add_event_cb(cancel_btn, on_add_edit_cancel_clicked, LV_EVENT_CLICKED, nullptr);

    lv_group_add_obj(g_contacts_state.modal_group, g_contacts_state.add_edit_textarea);
    lv_group_add_obj(g_contacts_state.modal_group, save_btn);
    lv_group_add_obj(g_contacts_state.modal_group, cancel_btn);
    lv_group_focus_obj(g_contacts_state.add_edit_textarea);
}

static void show_reticulum_group_error(const char* message)
{
    if (!g_contacts_state.reticulum_group_error_label)
    {
        return;
    }
    ::ui::i18n::set_label_text(g_contacts_state.reticulum_group_error_label,
                               message ? message : "Save failed");
    lv_obj_set_style_text_color(g_contacts_state.reticulum_group_error_label, lv_color_hex(kColorWarn), 0);
}

static bool reticulum_group_storage_ready_for_edit()
{
    const chat::MeshProtocol protocol = chat::infra::normalizeMeshProtocol(
        chat_support::active_mesh_protocol());
    const bool available = chat::infra::isReticulumMeshProtocol(protocol);
    g_contacts_state.reticulum_group_storage_supported = available;
    g_contacts_state.reticulum_group_storage_ready = available;
    g_contacts_state.reticulum_group_storage_loaded = available;
    std::snprintf(g_contacts_state.reticulum_group_storage_message,
                  sizeof(g_contacts_state.reticulum_group_storage_message),
                  "%s",
                  available ? "" : "Reticulum required");
    std::snprintf(g_contacts_state.reticulum_group_storage_detail,
                  sizeof(g_contacts_state.reticulum_group_storage_detail),
                  "%s",
                  available ? "" : "Stored in working configuration");
    return available;
}

static void open_reticulum_group_config_modal()
{
    if (g_contacts_state.reticulum_group_modal)
    {
        return;
    }
    if (!reticulum_group_storage_ready_for_edit())
    {
        const char* message = g_contacts_state.reticulum_group_storage_message[0] != '\0'
                                  ? g_contacts_state.reticulum_group_storage_message
                                  : "Reticulum required";
        ::ui::feedback::show_notice(message, 2200);
        contacts_focus_to_list();
        return;
    }

    const bool creating = g_contacts_state.selected_index == static_cast<int>(kAddReticulumGroupUserData);
    const auto* selected = get_selected_reticulum_group();
    if (g_contacts_state.current_mode != ContactsMode::Groups ||
        (!creating && (!selected || !chat::hasReticulumDestinationIdentity(selected->reticulum_identity))))
    {
        ::ui::feedback::show_notice("Group not found", 1800);
        contacts_focus_to_list();
        return;
    }
    g_contacts_state.modal_reticulum_group = creating ? chat::ReticulumPeerIdentity{} : selected->reticulum_identity;
    modal_prepare_group();
    const auto bounds = ::ui::page_profile::resolve_modal_size(320, 244, lv_screen_active());
    lv_obj_t* win = create_modal_root(g_contacts_state.reticulum_group_modal, bounds.width, bounds.height);
    if (!win)
    {
        modal_close(g_contacts_state.reticulum_group_modal);
        return;
    }

    const bool compact = bounds.height < 210;
    lv_obj_set_flex_flow(win, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(win, compact ? 2 : 8, 0);
    lv_obj_set_style_pad_row(win, compact ? 1 : 4, 0);

    // Validation replaces the title in place. Even at 320x170 a failed
    // save leaves the fields and both actions reachable in the same order.
    auto* title = lv_label_create(win);
    apply_primary_text(title);
    ::ui::i18n::set_label_text(title, "Reticulum Group");
    lv_obj_set_width(title, LV_PCT(100));
    lv_label_set_long_mode(title, LV_LABEL_LONG_SCROLL_CIRCULAR);
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
    g_contacts_state.reticulum_group_error_label = title;

    auto* form = lv_obj_create(win);
    lv_obj_set_size(form, LV_PCT(100), 0);
    lv_obj_set_flex_grow(form, 1);
    lv_obj_set_scroll_dir(form, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(form, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_style_bg_opa(form, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(form, 0, 0);
    lv_obj_set_style_pad_all(form, 0, 0);
    lv_obj_set_flex_flow(form, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(form, compact ? 0 : 3, 0);

    const auto field = [form, compact](const char* caption, uint32_t limit, bool editable)
    {
        auto* label = lv_label_create(form);
        apply_primary_text(label);
        lv_obj_set_width(label, LV_PCT(100));
        lv_label_set_long_mode(label, LV_LABEL_LONG_SCROLL_CIRCULAR);
        if (compact) lv_obj_set_style_text_font(label, ::ui::page_profile::resolve_body_font(), 0);
        ::ui::i18n::set_label_text(label, caption);
        auto* input = lv_textarea_create(form);
        if (editable) ::ui::widgets::attach_touch_text_editor(input);
        lv_textarea_set_one_line(input, true);
        lv_obj_set_scrollbar_mode(input, LV_SCROLLBAR_MODE_OFF);
        lv_textarea_set_max_length(input, limit);
        lv_obj_set_size(input, LV_PCT(100), compact ? 19 : 28);
        lv_obj_add_flag(input, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
        if (compact)
        {
            lv_obj_set_style_pad_ver(input, 1, 0);
            lv_obj_set_style_pad_hor(input, 4, 0);
            lv_obj_set_style_text_font(input, ::ui::page_profile::resolve_body_font(), 0);
        }
        return input;
    };
    g_contacts_state.reticulum_group_name_textarea = field("Name", chat::kReticulumGroupNameMaxLen - 1, true);
    ::ui::fonts::apply_localized_font(g_contacts_state.reticulum_group_name_textarea, ::ui::i18n::tr("Name"),
                                      ::ui::page_profile::resolve_body_font());
    g_contacts_state.reticulum_group_destination_textarea = field("Destination hash", 48, creating);
    g_contacts_state.reticulum_group_key_textarea = field("Shared key: 64 or 128 hex digits", 128, true);
    lv_textarea_set_password_mode(g_contacts_state.reticulum_group_key_textarea, true);
    if (!creating)
    {
        const auto* hint = ::ui::i18n::tr("Blank keeps an existing key");
        lv_textarea_set_placeholder_text(g_contacts_state.reticulum_group_key_textarea, hint);
        lv_obj_set_style_text_font(g_contacts_state.reticulum_group_key_textarea,
                                   ::ui::fonts::localized_font(hint, ::ui::page_profile::resolve_body_font()),
                                   LV_PART_TEXTAREA_PLACEHOLDER);
        lv_textarea_set_text(g_contacts_state.reticulum_group_name_textarea, selected->long_name);
        char destination[33]{};
        chat::formatReticulumDestinationHashText(selected->reticulum_identity,
                                                 destination, sizeof(destination));
        lv_textarea_set_text(g_contacts_state.reticulum_group_destination_textarea, destination);
        // LVGL adds editable widgets to the default group on creation.
        // Lock the original address for touch and keyboard users alike.
        lv_group_remove_obj(g_contacts_state.reticulum_group_destination_textarea);
        lv_obj_add_state(g_contacts_state.reticulum_group_destination_textarea, LV_STATE_DISABLED);
        lv_obj_clear_flag(g_contacts_state.reticulum_group_destination_textarea, LV_OBJ_FLAG_CLICKABLE);
    }

    lv_obj_t* btn_row = lv_obj_create(win);
    lv_obj_set_size(btn_row, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(btn_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(btn_row, LV_FLEX_ALIGN_SPACE_EVENLY,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(btn_row, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(btn_row, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_width(btn_row, 0, LV_PART_MAIN);
    lv_obj_clear_flag(btn_row, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t* save_btn = lv_btn_create(btn_row);
    lv_obj_set_size(save_btn,
                    ::ui::page_profile::resolve_control_button_min_width(),
                    ::ui::page_profile::resolve_control_button_height());
    contacts::ui::style::apply_btn_basic(save_btn);
    lv_obj_t* save_label = lv_label_create(save_btn);
    apply_primary_text(save_label);
    ::ui::i18n::set_label_text(save_label, "Save");
    lv_obj_center(save_label);
    lv_obj_add_event_cb(save_btn, on_reticulum_group_save_clicked, LV_EVENT_CLICKED, nullptr);

    lv_obj_t* cancel_btn = lv_btn_create(btn_row);
    lv_obj_set_size(cancel_btn,
                    ::ui::page_profile::resolve_control_button_min_width(),
                    ::ui::page_profile::resolve_control_button_height());
    contacts::ui::style::apply_btn_basic(cancel_btn);
    lv_obj_t* cancel_label = lv_label_create(cancel_btn);
    apply_primary_text(cancel_label);
    ::ui::i18n::set_label_text(cancel_label, "Cancel");
    lv_obj_center(cancel_label);
    lv_obj_add_event_cb(cancel_btn, on_reticulum_group_cancel_clicked, LV_EVENT_CLICKED, nullptr);

    lv_group_add_obj(g_contacts_state.modal_group, g_contacts_state.reticulum_group_name_textarea);
    if (creating) lv_group_add_obj(g_contacts_state.modal_group, g_contacts_state.reticulum_group_destination_textarea);
    lv_group_add_obj(g_contacts_state.modal_group, g_contacts_state.reticulum_group_key_textarea);
    lv_group_add_obj(g_contacts_state.modal_group, save_btn);
    lv_group_add_obj(g_contacts_state.modal_group, cancel_btn);
    lv_group_focus_obj(g_contacts_state.reticulum_group_name_textarea);
}

static void open_delete_confirm_modal()
{
    if (g_contacts_state.del_confirm_modal)
    {
        return;
    }
    const auto* node = get_selected_node();
    const auto* group = get_selected_reticulum_group();
    if (!node && !group)
    {
        return;
    }

    g_contacts_state.modal_reticulum_group = group ? group->reticulum_identity : chat::ReticulumPeerIdentity{};
    modal_prepare_group();
    lv_obj_t* win = create_modal_root(g_contacts_state.del_confirm_modal, 280, 140);

    const std::string delete_name = group ? std::string(group->long_name) : node_display_name_for_contacts(*node);
    const std::string msg = group
                                ? ::ui::i18n::format("Delete group and shared key %s?", delete_name.c_str())
                                : ::ui::i18n::format("Delete contact %s?", delete_name.c_str());
    lv_obj_t* label = lv_label_create(win);
    apply_primary_text(label);
    ::ui::i18n::set_label_text_raw(label, msg.c_str());
    lv_obj_set_width(label, LV_PCT(100));
    lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
    lv_obj_align(label, LV_ALIGN_TOP_MID, 0, 10);

    lv_obj_t* btn_row = lv_obj_create(win);
    lv_obj_set_size(btn_row, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_align(btn_row, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_flex_flow(btn_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(btn_row, LV_FLEX_ALIGN_SPACE_EVENLY,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(btn_row, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(btn_row, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_width(btn_row, 0, LV_PART_MAIN);
    lv_obj_clear_flag(btn_row, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t* confirm_btn = lv_btn_create(btn_row);
    lv_obj_set_size(confirm_btn, ::ui::page_profile::resolve_control_button_min_width(), ::ui::page_profile::resolve_control_button_height());
    contacts::ui::style::apply_btn_basic(confirm_btn);
    lv_obj_t* confirm_label = lv_label_create(confirm_btn);
    apply_primary_text(confirm_label);
    ::ui::i18n::set_label_text(confirm_label, "Confirm");
    lv_obj_center(confirm_label);
    lv_obj_add_event_cb(confirm_btn, on_del_confirm_clicked, LV_EVENT_CLICKED, nullptr);

    lv_obj_t* cancel_btn = lv_btn_create(btn_row);
    lv_obj_set_size(cancel_btn, ::ui::page_profile::resolve_control_button_min_width(), ::ui::page_profile::resolve_control_button_height());
    contacts::ui::style::apply_btn_basic(cancel_btn);
    lv_obj_t* cancel_label = lv_label_create(cancel_btn);
    apply_primary_text(cancel_label);
    ::ui::i18n::set_label_text(cancel_label, "Cancel");
    lv_obj_center(cancel_label);
    lv_obj_add_event_cb(cancel_btn, on_del_cancel_clicked, LV_EVENT_CLICKED, nullptr);

    lv_group_add_obj(g_contacts_state.modal_group, confirm_btn);
    lv_group_add_obj(g_contacts_state.modal_group, cancel_btn);
    lv_group_focus_obj(cancel_btn);
}

static void add_reticulum_detail_row(lv_obj_t* parent,
                                     const char* label_text,
                                     const char* value_text)
{
    if (!parent)
    {
        return;
    }
    lv_obj_t* row = lv_obj_create(parent);
    lv_obj_set_width(row, LV_PCT(100));
    lv_obj_set_height(row, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(row, 5, LV_PART_MAIN);
    lv_obj_set_style_pad_row(row, 2, LV_PART_MAIN);
    lv_obj_set_style_radius(row, 6, LV_PART_MAIN);
    lv_obj_set_style_bg_color(row, lv_color_hex(kColorPanelBg), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(row, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(row, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(row, lv_color_hex(kColorLine), LV_PART_MAIN);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t* label = lv_label_create(row);
    contacts::ui::style::apply_label_muted(label);
    lv_obj_set_width(label, LV_PCT(100));
    lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(label, ::ui::page_profile::resolve_caption_font(), 0);
    ::ui::i18n::set_label_text(label, label_text);

    lv_obj_t* value = lv_label_create(row);
    ::ui::i18n::set_content_label_text_raw(value,
                                           value_text && value_text[0] != '\0' ? value_text : "--");
    contacts::ui::style::apply_label_primary(value);
    lv_obj_set_width(value, LV_PCT(100));
    lv_label_set_long_mode(value, LV_LABEL_LONG_WRAP);
}

static const char* reticulum_node_status_text(const chat::contacts::PeerDirectoryItem& node,
                                              char* out,
                                              size_t out_len)
{
    if (!out || out_len == 0)
    {
        return "";
    }
    const std::string seen = format_time_status(node.last_seen);
    std::snprintf(out,
                  out_len,
                  "%s%s%s",
                  ::ui::i18n::tr(node.is_contact ? "Contact" : "Nearby"),
                  seen.empty() ? "" : " / ",
                  seen.empty() ? "" : seen.c_str());
    return out;
}

static const char* reticulum_link_text(const chat::contacts::PeerDirectoryItem& node,
                                       char* out,
                                       size_t out_len)
{
    if (!out || out_len == 0)
    {
        return "";
    }
    std::string text;
    if (node.hops_away != 0xFF)
    {
        text = ::ui::i18n::format("%u hops", static_cast<unsigned>(node.hops_away));
    }
    else
    {
        text = "--";
    }
    if (!std::isnan(node.snr))
    {
        text += " / SNR ";
        text += std::to_string(static_cast<int>(std::round(node.snr)));
    }
    if (!std::isnan(node.rssi))
    {
        text += " / RSSI ";
        text += std::to_string(static_cast<int>(std::round(node.rssi)));
        text += " dBm";
    }
    std::snprintf(out, out_len, "%s", text.c_str());
    return out;
}

static void reticulum_node_info_back_requested(void*)
{
    close_node_info_screen();
}

static void open_reticulum_node_info_screen(const chat::contacts::PeerDirectoryItem& node,
                                            lv_obj_t* parent)
{
    parent = detail_parent(parent, g_contacts_state.root);
    if (!parent)
    {
        return;
    }

    g_contacts_state.reticulum_node_info_active = true;
    s_reticulum_node_info_top_bar = ::ui::widgets::TopBar{};

    lv_obj_t* root = lv_obj_create(parent);
    g_contacts_state.node_info_root = root;
    lv_obj_set_size(root, LV_PCT(100), LV_PCT(100));
    lv_obj_set_pos(root, 0, 0);
    lv_obj_add_flag(root, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_set_flex_flow(root, LV_FLEX_FLOW_COLUMN);
    const auto plan = ::ui::skin::layout(::ui::skin::Route::Contact);
    if (!plan.native())
    {
        if (plan.reverse()) lv_obj_set_flex_flow(root, LV_FLEX_FLOW_COLUMN_REVERSE);
        lv_obj_set_style_pad_row(root, plan.gap(), 0);
    }
    lv_obj_set_style_bg_color(root, lv_color_hex(0xF6E6C6), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(root, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(root, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(root, 0, LV_PART_MAIN);
    lv_obj_clear_flag(root, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_move_foreground(root);

    lv_obj_t* header = lv_obj_create(root);
    lv_obj_set_size(header, LV_PCT(100), ::ui::page_profile::current().top_bar_height);
    lv_obj_set_style_border_width(header, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(header, 0, LV_PART_MAIN);
    lv_obj_clear_flag(header, LV_OBJ_FLAG_SCROLLABLE);

    ::ui::widgets::TopBarConfig cfg{};
    cfg.height = ::ui::page_profile::current().top_bar_height;
    ::ui::widgets::top_bar_init(s_reticulum_node_info_top_bar, header, cfg);
    ::ui::widgets::top_bar_set_title(s_reticulum_node_info_top_bar, ::ui::i18n::tr("Reticulum Peer"));
    ::ui::widgets::top_bar_set_back_callback(s_reticulum_node_info_top_bar,
                                             reticulum_node_info_back_requested,
                                             nullptr);
    ui_update_top_bar_battery(s_reticulum_node_info_top_bar);

    lv_obj_t* content = lv_obj_create(root);
    lv_obj_set_width(content, LV_PCT(100));
    lv_obj_set_height(content, 0);
    lv_obj_set_flex_grow(content, 1);
    lv_obj_set_flex_flow(content, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(content, 5, LV_PART_MAIN);
    lv_obj_set_style_pad_row(content, 4, LV_PART_MAIN);
    lv_obj_set_style_bg_color(content, lv_color_hex(0xFAF0D8), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(content, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(content, 0, LV_PART_MAIN);
    lv_obj_set_scroll_dir(content, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(content, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_add_flag(content, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(content, on_node_info_key, LV_EVENT_KEY, nullptr);

    const std::string display_name = node_display_name_for_contacts(node);
    lv_obj_t* title = lv_label_create(content);
    ::ui::i18n::set_content_label_text_raw(title, display_name.c_str());
    contacts::ui::style::apply_label_primary(title);
    lv_obj_set_width(title, LV_PCT(100));
    lv_label_set_long_mode(title, LV_LABEL_LONG_DOT);

    const ::ui::presentation_sources::peer_commands::AddressLabels address(node.reticulum_identity);

    char node_id[16] = {};
    char status[64] = {};
    char link[80] = {};
    std::snprintf(node_id, sizeof(node_id), "%08lX", static_cast<unsigned long>(node.node_id));

    add_reticulum_detail_row(content, "Display Name", display_name.c_str());
    add_reticulum_detail_row(content, "LXMF Address", address.destination);
    add_reticulum_detail_row(content, "Identity Hash", address.identity);
    add_reticulum_detail_row(content, "Node ID", node_id);
    add_reticulum_detail_row(content, "Status", reticulum_node_status_text(node, status, sizeof(status)));
    add_reticulum_detail_row(content, "Link", reticulum_link_text(node, link, sizeof(link)));
    add_reticulum_detail_row(content, "Protocol", "Reticulum / LXMF");

    if (!g_contacts_state.node_info_group)
    {
        g_contacts_state.node_info_group = lv_group_create();
    }
    g_contacts_state.node_info_prev_group = lv_group_get_default();
    set_default_group(g_contacts_state.node_info_group);
    if (s_reticulum_node_info_top_bar.back_btn)
    {
        lv_group_add_obj(g_contacts_state.node_info_group, s_reticulum_node_info_top_bar.back_btn);
        lv_obj_add_event_cb(s_reticulum_node_info_top_bar.back_btn,
                            on_node_info_key,
                            LV_EVENT_KEY,
                            nullptr);
        lv_group_focus_obj(s_reticulum_node_info_top_bar.back_btn);
    }
    lv_group_add_obj(g_contacts_state.node_info_group, content);

    if (g_contacts_state.root)
    {
        lv_obj_add_flag(g_contacts_state.root, LV_OBJ_FLAG_HIDDEN);
    }
    if (g_contacts_state.refresh_timer)
    {
        lv_timer_pause(g_contacts_state.refresh_timer);
    }
}

static void open_node_info_screen_for_node(const chat::contacts::PeerBrowseEntry& entry)
{
    CONTACTS_NODE_INFO_LOG("open request node=%08lX existing_root=%p contacts_root=%p active=%p\n",
                           static_cast<unsigned long>(entry.node_id),
                           g_contacts_state.node_info_root,
                           g_contacts_state.root,
                           lv_screen_active());
    if (g_contacts_state.node_info_root)
    {
        CONTACTS_NODE_INFO_LOG("open ignored: node_info_root already exists\n");
        return;
    }

    ::communication::business::Peer peer{};
    if (!resolve_card(entry, peer) || !peer.capabilities.details)
    {
        ::ui::feedback::show_notice("Contacts unavailable", 1800);
        return;
    }
    const auto* node = &g_contacts_state.card_peer;

    CONTACTS_NODE_INFO_LOG("resolved node=%08lX display='%s' long='%s' short='%s' pos_valid=%d\n",
                           static_cast<unsigned long>(node->node_id),
                           node->display_name.c_str(),
                           node->long_name,
                           node->short_name,
                           node->position.valid ? 1 : 0);

    lv_obj_t* parent = g_contacts_state.root
                           ? lv_obj_get_parent(g_contacts_state.root)
                           : lv_screen_active();
    if (!parent)
    {
        CONTACTS_NODE_INFO_LOG("open aborted: parent missing\n");
        return;
    }
    lv_obj_update_layout(parent);
    CONTACTS_NODE_INFO_LOG("parent=%p size=%dx%d hidden=%d\n",
                           parent,
                           static_cast<int>(lv_obj_get_width(parent)),
                           static_cast<int>(lv_obj_get_height(parent)),
                           lv_obj_has_flag(parent, LV_OBJ_FLAG_HIDDEN) ? 1 : 0);

    const auto& detail_info = *node;
    if (is_reticulum_node(detail_info))
    {
        open_reticulum_node_info_screen(detail_info, parent);
        CONTACTS_NODE_INFO_LOG("reticulum node_info opened\n");
        return;
    }

    node_info::ui::NodeInfoWidgets widgets = node_info::ui::create(parent);
    g_contacts_state.node_info_root = widgets.root;
    const auto plan = ::ui::skin::layout(::ui::skin::Route::Contact);
    if (!plan.native() && widgets.header && widgets.content)
    {
        // The map viewport owns the inside of the detail view. Only move
        // its host and the identity bar before the node data is projected.
        lv_obj_update_layout(widgets.root);
        const auto height = lv_obj_get_height(widgets.root);
        const auto bar = lv_obj_get_height(widgets.header);
        lv_obj_set_y(widgets.header, plan.reverse() ? height - bar : 0);
        lv_obj_set_y(widgets.content, plan.reverse() ? 0 : bar + plan.gap());
        lv_obj_set_height(widgets.content, height - bar - plan.gap());
        lv_obj_update_layout(widgets.root);
    }
    CONTACTS_NODE_INFO_LOG("node_info created root=%p header=%p content=%p back_btn=%p\n",
                           widgets.root,
                           widgets.header,
                           widgets.content,
                           widgets.back_btn);

    node_info::ui::set_node_info(detail_info);
#if defined(TRAIL_MATE_THEME_RUNTIME)
    if (plan.interaction())
    {
        // Map tiles can be lighter or darker than the theme's foreground.
        // Keep the existing overlay dimensions and give each line its own paper.
        if (widgets.info_panel) lv_obj_set_style_bg_opa(widgets.info_panel, LV_OPA_COVER, 0);
        for (auto* label : {widgets.id_label, widgets.lon_label, widgets.lat_label})
        {
            if (!label) continue;
            ::ui::skin::mark_data_color(label);
            lv_obj_set_style_bg_color(label, ::ui::skin::pigment(0), 0);
            lv_obj_set_style_bg_opa(label, LV_OPA_COVER, 0);
            lv_obj_set_style_text_color(label, ::ui::skin::pigment(4), 0);
        }
    }
#endif
    CONTACTS_NODE_INFO_LOG("set_node_info done root=%p hidden=%d size=%dx%d\n",
                           widgets.root,
                           widgets.root ? (lv_obj_has_flag(widgets.root, LV_OBJ_FLAG_HIDDEN) ? 1 : 0) : -1,
                           widgets.root ? static_cast<int>(lv_obj_get_width(widgets.root)) : -1,
                           widgets.root ? static_cast<int>(lv_obj_get_height(widgets.root)) : -1);

    if (!g_contacts_state.node_info_group)
    {
        g_contacts_state.node_info_group = lv_group_create();
        CONTACTS_NODE_INFO_LOG("created node_info_group=%p\n", g_contacts_state.node_info_group);
    }
    lv_group_remove_all_objs(g_contacts_state.node_info_group);
    g_contacts_state.node_info_prev_group = lv_group_get_default();
    set_default_group(g_contacts_state.node_info_group);
    CONTACTS_NODE_INFO_LOG("focus group switched prev=%p current=%p\n",
                           g_contacts_state.node_info_prev_group,
                           g_contacts_state.node_info_group);

    node_info::ui::InputCallbacks input_callbacks{};
    input_callbacks.back_requested = reticulum_node_info_back_requested;
    node_info::ui::bind_input_group(g_contacts_state.node_info_group,
                                    input_callbacks);
    CONTACTS_NODE_INFO_LOG("node_info input bound back_btn=%p\n", widgets.back_btn);

    if (g_contacts_state.root)
    {
        lv_obj_add_flag(g_contacts_state.root, LV_OBJ_FLAG_HIDDEN);
        CONTACTS_NODE_INFO_LOG("contacts root hidden root=%p hidden=%d\n",
                               g_contacts_state.root,
                               lv_obj_has_flag(g_contacts_state.root, LV_OBJ_FLAG_HIDDEN) ? 1 : 0);
    }
    if (g_contacts_state.refresh_timer)
    {
        lv_timer_pause(g_contacts_state.refresh_timer);
        CONTACTS_NODE_INFO_LOG("refresh timer paused timer=%p\n", g_contacts_state.refresh_timer);
    }
    CONTACTS_NODE_INFO_LOG("open complete\n");
}

static void close_node_info_screen()
{
    CONTACTS_NODE_INFO_LOG("close request root=%p group=%p prev_group=%p\n",
                           g_contacts_state.node_info_root,
                           g_contacts_state.node_info_group,
                           g_contacts_state.node_info_prev_group);
    if (!g_contacts_state.node_info_root)
    {
        CONTACTS_NODE_INFO_LOG("close ignored: no node_info_root\n");
        return;
    }

    if (g_contacts_state.reticulum_node_info_active)
    {
        if (g_contacts_state.node_info_root && lv_obj_is_valid(g_contacts_state.node_info_root))
        {
            lv_obj_del(g_contacts_state.node_info_root);
        }
        s_reticulum_node_info_top_bar = ::ui::widgets::TopBar{};
        g_contacts_state.reticulum_node_info_active = false;
    }
    else
    {
        node_info::ui::destroy();
    }
    g_contacts_state.node_info_root = nullptr;
    CONTACTS_NODE_INFO_LOG("node_info destroyed\n");

    if (g_contacts_state.node_info_group)
    {
        lv_group_remove_all_objs(g_contacts_state.node_info_group);
        CONTACTS_NODE_INFO_LOG("node_info_group cleared group=%p\n", g_contacts_state.node_info_group);
    }

    lv_group_t* restore = contacts_input_get_group();
    if (restore)
    {
        set_default_group(restore);
        CONTACTS_NODE_INFO_LOG("restored default group=%p\n", restore);
    }
    g_contacts_state.node_info_prev_group = nullptr;

    if (g_contacts_state.root)
    {
        lv_obj_clear_flag(g_contacts_state.root, LV_OBJ_FLAG_HIDDEN);
        CONTACTS_NODE_INFO_LOG("contacts root shown root=%p hidden=%d\n",
                               g_contacts_state.root,
                               lv_obj_has_flag(g_contacts_state.root, LV_OBJ_FLAG_HIDDEN) ? 1 : 0);
    }
    if (g_contacts_state.refresh_timer)
    {
        lv_timer_resume(g_contacts_state.refresh_timer);
        CONTACTS_NODE_INFO_LOG("refresh timer resumed timer=%p\n", g_contacts_state.refresh_timer);
    }

    CONTACTS_NODE_INFO_LOG("close refresh_ui\n");
    refresh_ui();
    CONTACTS_NODE_INFO_LOG("close contacts_focus_to_list\n");
    contacts_focus_to_list();
    CONTACTS_NODE_INFO_LOG("close complete\n");
}

static void send_team_position()
{
    using ::ui::presentation_sources::PositionSendResult;
    const auto result = ::ui::presentation_sources::shareTeamPosition(g_contacts_state.modal_team, current_timestamp_seconds);
    const auto* notice = result == PositionSendResult::Sent              ? "Sent"
                         : result == PositionSendResult::NoFix           ? "No GPS fix"
                         : result == PositionSendResult::Unavailable     ? "Team chat unavailable"
                         : result == PositionSendResult::SentNotRecorded ? "Sent, but history was not saved"
                                                                         : "Send failed";
    ::ui::feedback::show_notice(notice, 2200);
}

static void on_add_edit_save_clicked(lv_event_t* /*e*/)
{
    if (!g_contacts_state.add_edit_textarea || !g_contacts_state.add_edit_error_label)
    {
        return;
    }

    const char* nickname = lv_textarea_get_text(g_contacts_state.add_edit_textarea);
    if (!nickname || strlen(nickname) == 0)
    {
        ::ui::i18n::set_label_text(g_contacts_state.add_edit_error_label, "Name required");
        lv_obj_clear_flag(g_contacts_state.add_edit_error_label, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    if (strlen(nickname) > 12)
    {
        ::ui::i18n::set_label_text(g_contacts_state.add_edit_error_label, "Name too long");
        lv_obj_clear_flag(g_contacts_state.add_edit_error_label, LV_OBJ_FLAG_HIDDEN);
        return;
    }

    if (!g_contacts_state.contact_service)
    {
        return;
    }
    ::communication::business::Peer peer;
    if (!resolve_card(g_contacts_state.modal_peer, peer) ||
        !(g_contacts_state.modal_is_edit ? peer.capabilities.rename : peer.capabilities.save))
    {
        ::ui::i18n::set_label_text(g_contacts_state.add_edit_error_label, "Contacts unavailable");
        lv_obj_clear_flag(g_contacts_state.add_edit_error_label, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    const auto& reticulum_identity = g_contacts_state.card_peer.reticulum_identity;
    const bool add_reticulum_contact = !g_contacts_state.modal_is_edit &&
                                       g_contacts_state.modal_peer.kind == chat::MeshPeerIdentityKind::ReticulumDestination;

    std::vector<chat::contacts::PeerBrowseEntry> matches;
    if (!g_contacts_state.contact_service->browsePeers(chat::MeshPeerDirectoryView::Contacts, nickname, matches).succeeded())
    {
        ::ui::i18n::set_label_text(g_contacts_state.add_edit_error_label, "Contacts unavailable");
        lv_obj_clear_flag(g_contacts_state.add_edit_error_label, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    chat::contacts::PeerDirectoryItem candidate{};
    for (const auto& entry : matches)
    {
        if (entry.samePeer(g_contacts_state.modal_peer))
        {
            continue;
        }
        if (g_contacts_state.contact_service->readPeer(entry, candidate).succeeded() && candidate.display_name == nickname)
        {
            ::ui::i18n::set_label_text(g_contacts_state.add_edit_error_label, "Duplicate name not allowed");
            lv_obj_clear_flag(g_contacts_state.add_edit_error_label, LV_OBJ_FLAG_HIDDEN);
            return;
        }
    }

    ScopedReticulumContactSaveOverlay save_overlay(
        !g_contacts_state.modal_is_edit && add_reticulum_contact,
        "Updating SD address book");
    const bool ok = g_contacts_state.contact_service->editContact(g_contacts_state.modal_peer, nickname);

    chat::MeshActionResult reticulum_persist_result{};
    bool reticulum_persist_attempted = false;
    if (ok && add_reticulum_contact)
    {
        reticulum_persist_attempted = true;
        reticulum_persist_result =
            persist_reticulum_contact_peer(reticulum_identity, true);
    }

    if (!ok)
    {
        ::ui::i18n::set_label_text(g_contacts_state.add_edit_error_label, "Save failed");
        lv_obj_clear_flag(g_contacts_state.add_edit_error_label, LV_OBJ_FLAG_HIDDEN);
        return;
    }

    g_contacts_state.add_edit_textarea = nullptr;
    g_contacts_state.add_edit_error_label = nullptr;
    modal_close(g_contacts_state.add_edit_modal);

    if (!g_contacts_state.modal_is_edit)
    {
        g_contacts_state.current_mode = ContactsMode::Contacts;
    }
    g_contacts_state.selected_index = -1;
    refresh_contacts_data();
    refresh_ui();
    if (reticulum_persist_attempted && !reticulum_persist_result.ok)
    {
        ::ui::feedback::show_notice(
            reticulum_address_save_failure_message(reticulum_persist_result.failure),
            1800);
    }
    else if (reticulum_persist_attempted)
    {
        ::ui::feedback::show_notice("Contact saved", 1400);
    }
    contacts_focus_to_list();
}

static void on_add_edit_cancel_clicked(lv_event_t* /*e*/)
{
    g_contacts_state.add_edit_textarea = nullptr;
    g_contacts_state.add_edit_error_label = nullptr;
    modal_close(g_contacts_state.add_edit_modal);
    contacts_focus_to_list();
}

static void on_reticulum_group_save_clicked(lv_event_t* /*e*/)
{
    if (!g_contacts_state.reticulum_group_name_textarea ||
        !g_contacts_state.reticulum_group_destination_textarea ||
        !g_contacts_state.reticulum_group_key_textarea)
    {
        return;
    }

    const char* name = lv_textarea_get_text(g_contacts_state.reticulum_group_name_textarea);
    const char* destination =
        lv_textarea_get_text(g_contacts_state.reticulum_group_destination_textarea);
    if (!name || name[0] == '\0')
    {
        show_reticulum_group_error("Name required");
        return;
    }

    if (!chat::validReticulumGroupName(name))
    {
        show_reticulum_group_error("Name needs valid UTF-8, max 31 bytes");
        return;
    }

    chat::ReticulumPeerIdentity identity{};
    if (!chat::parseReticulumDestinationHashText(destination, &identity, nullptr, 0))
    {
        show_reticulum_group_error("Invalid destination");
        return;
    }

    if (g_contacts_state.current_mode != ContactsMode::Groups || !reticulum_group_storage_ready_for_edit())
    {
        show_reticulum_group_error(
            g_contacts_state.reticulum_group_storage_message[0] != '\0'
                ? g_contacts_state.reticulum_group_storage_message
                : "Reticulum required");
        return;
    }

    using ::ui::presentation_sources::GroupCommandResult;
    const auto result = ::ui::presentation_sources::saveContactGroup(
        identity, name, lv_textarea_get_text(g_contacts_state.reticulum_group_key_textarea),
        g_contacts_state.modal_reticulum_group);
    switch (result)
    {
    case GroupCommandResult::Busy:
        return show_reticulum_group_error("Configuration busy");
    case GroupCommandResult::RecoveryPending:
        return show_reticulum_group_error("Group recovery pending; check storage");
    case GroupCommandResult::Full:
        return show_reticulum_group_error("Group list full");
    case GroupCommandResult::InvalidKey:
        return show_reticulum_group_error("Key needs 64 or 128 hex digits");
    case GroupCommandResult::MissingKey:
        return show_reticulum_group_error("Shared key required");
    case GroupCommandResult::AlreadyExists:
        return show_reticulum_group_error("Group address already in use");
    case GroupCommandResult::NotFound:
        return show_reticulum_group_error("Group not found");
    case GroupCommandResult::InvalidDestination:
        return show_reticulum_group_error("Invalid destination");
    case GroupCommandResult::InvalidName:
        return show_reticulum_group_error("Name needs valid UTF-8, max 31 bytes");
    case GroupCommandResult::StorageError:
        return show_reticulum_group_error("Cannot save Reticulum group");
    case GroupCommandResult::Saved:
        break;
    }

    g_contacts_state.modal_reticulum_group = {};
    g_contacts_state.reticulum_group_name_textarea = nullptr;
    g_contacts_state.reticulum_group_destination_textarea = nullptr;
    lv_textarea_set_text(g_contacts_state.reticulum_group_key_textarea, "");
    g_contacts_state.reticulum_group_key_textarea = nullptr;
    g_contacts_state.reticulum_group_error_label = nullptr;
    modal_close(g_contacts_state.reticulum_group_modal);

    g_contacts_state.current_mode = ContactsMode::Groups;
    g_contacts_state.selected_index = -1;
    refresh_contacts_data();
    refresh_ui();
    contacts_focus_to_list();
    ::ui::feedback::show_notice("Reticulum group saved", 1600);
}

static void on_reticulum_group_cancel_clicked(lv_event_t* /*e*/)
{
    g_contacts_state.modal_reticulum_group = {};
    g_contacts_state.reticulum_group_name_textarea = nullptr;
    g_contacts_state.reticulum_group_destination_textarea = nullptr;
    if (g_contacts_state.reticulum_group_key_textarea)
        lv_textarea_set_text(g_contacts_state.reticulum_group_key_textarea, "");
    g_contacts_state.reticulum_group_key_textarea = nullptr;
    g_contacts_state.reticulum_group_error_label = nullptr;
    modal_close(g_contacts_state.reticulum_group_modal);
    contacts_focus_to_list();
}

static void on_del_confirm_clicked(lv_event_t* /*e*/)
{
    if (chat::hasReticulumDestinationIdentity(g_contacts_state.modal_reticulum_group))
    {
        if (g_contacts_state.current_mode != ContactsMode::Groups || !reticulum_group_storage_ready_for_edit())
        {
            modal_close(g_contacts_state.del_confirm_modal);
            ::ui::feedback::show_notice("Contacts unavailable", 1800);
            contacts_focus_to_list();
            return;
        }
        using ::ui::presentation_sources::GroupCommandResult;
        const auto result = ::ui::presentation_sources::removeContactGroup(
            g_contacts_state.modal_reticulum_group);
        if (result != GroupCommandResult::Saved)
        {
            const char* reason = result == GroupCommandResult::Busy              ? "Configuration busy"
                                 : result == GroupCommandResult::RecoveryPending ? "Group recovery pending; check storage"
                                 : result == GroupCommandResult::NotFound        ? "Group not found"
                                 : result == GroupCommandResult::AlreadyExists   ? "Group address already in use"
                                                                                 : "Cannot remove Reticulum group";
            ::ui::feedback::show_notice(reason, 1800);
            return;
        }
        g_contacts_state.modal_reticulum_group = {};
        modal_close(g_contacts_state.del_confirm_modal);
        g_contacts_state.selected_index = -1;
        refresh_contacts_data();
        refresh_ui();
        contacts_focus_to_list();
        return;
    }
    uint8_t removed_address[rtdir::kReticulumHashSize]{};
    const auto& entry = g_contacts_state.modal_peer;
    ::communication::business::Peer peer;
    if (g_contacts_state.modal_mode != g_contacts_state.current_mode ||
        g_contacts_state.modal_protocol != chat_support::active_mesh_protocol() ||
        !resolve_card(entry, peer) || !peer.capabilities.remove)
    {
        modal_close(g_contacts_state.del_confirm_modal);
        ::ui::feedback::show_notice("Contacts unavailable", 1800);
        contacts_focus_to_list();
        return;
    }
    const bool reticulum_contact = entry.kind == chat::MeshPeerIdentityKind::ReticulumDestination;
    if (reticulum_contact) std::memcpy(removed_address, entry.identity_bytes.data(), sizeof(removed_address));
    ScopedReticulumContactSaveOverlay save_overlay(reticulum_contact, "Updating SD address book");
    if (!g_contacts_state.contact_service->removeContact(entry))
    {
        ::ui::feedback::show_notice("Save failed", 1800);
        return;
    }
    if (reticulum_contact)
    {
        const auto favorite_status =
            rtdir::set_lxmf_address_favorite_now(removed_address, false);
        if (favorite_status.sd_present && !favorite_status.saved)
        {
            std::printf("[Contacts][RT] favorite_clear failed message=%s detail=%s\n",
                        favorite_status.message,
                        favorite_status.detail);
        }
    }

    modal_close(g_contacts_state.del_confirm_modal);
    g_contacts_state.selected_index = -1;
    refresh_contacts_data();
    refresh_ui();
    contacts_focus_to_list();
}

static void on_del_cancel_clicked(lv_event_t* /*e*/)
{
    modal_close(g_contacts_state.del_confirm_modal);
    contacts_focus_to_list();
}

static void on_node_info_key(lv_event_t* e)
{
    if (lv_event_get_code(e) != LV_EVENT_KEY)
    {
        return;
    }

    const uint32_t key = lv_event_get_key(e);
    if (key == LV_KEY_ESC || key == LV_KEY_BACKSPACE)
    {
        CONTACTS_NODE_INFO_LOG("back key received key=%lu\n", static_cast<unsigned long>(key));
        close_node_info_screen();
    }
}

static const char* discovery_failure_message(chat::MeshOperationFailure failure,
                                             const char* fallback)
{
    switch (failure)
    {
    case chat::MeshOperationFailure::NotReady:
        return "Mesh not ready";
    case chat::MeshOperationFailure::TxDisabled:
        return "TX disabled";
    case chat::MeshOperationFailure::RadioOffline:
        return "Radio offline";
    case chat::MeshOperationFailure::DutyCycleLimited:
        return "TX rate limited";
    case chat::MeshOperationFailure::LocalIdentityMissing:
        return "Identity missing";
    case chat::MeshOperationFailure::Busy:
        return "Radio busy";
    case chat::MeshOperationFailure::RadioTxFailed:
        return "Radio TX failed";
    case chat::MeshOperationFailure::EncodeFailed:
        return "Packet build failed";
    case chat::MeshOperationFailure::CryptoFailed:
        return "Signature failed";
    case chat::MeshOperationFailure::Unsupported:
        return "Unsupported";
    case chat::MeshOperationFailure::InvalidInput:
        return "Invalid action";
    case chat::MeshOperationFailure::PeerKeyMissing:
        return "Peer key missing";
    case chat::MeshOperationFailure::ChannelKeyMissing:
        return "Channel key missing";
    case chat::MeshOperationFailure::None:
    case chat::MeshOperationFailure::Unknown:
        break;
    }
    return fallback;
}

static size_t nearby_peer_count()
{
    return ::ui::presentation_sources::nearbyPeerCount();
}

static void execute_discovery_command(uint8_t command_index)
{
    DiscoveryActionSpec spec{};
    if (!get_discovery_action_spec(static_cast<int>(command_index), &spec))
    {
        return;
    }

    if (spec.command == DiscoveryActionCommand::Cancel)
    {
        ContactsMode fallback = g_contacts_state.last_action_mode;
        if (fallback == ContactsMode::Discover)
        {
            fallback = ContactsMode::Contacts;
        }
        g_contacts_state.current_mode = fallback;
        g_contacts_state.selected_index = -1;
        refresh_ui();
        contacts_focus_to_filter();
        return;
    }

    if (!local_discovery_available() ||
        g_contacts_state.list_protocol != chat::infra::canonicalMeshProtocol(chat_support::active_mesh_protocol()))
    {
        ::ui::feedback::show_notice("Radio not ready", 2000);
        return;
    }

    using Intent = chat::peer_discovery::DiscoveryIntent;
    const auto submit = [](Intent intent)
    {
        return ::ui::presentation_sources::submitDiscovery(g_contacts_state.list_protocol, intent);
    };
    if (spec.command == DiscoveryActionCommand::ScanLocal)
    {
        refresh_contacts_data();
        g_contacts_state.discover_scan_start_nearby = nearby_peer_count();
        if (g_contacts_state.discover_scan_timer)
        {
            lv_timer_del(g_contacts_state.discover_scan_timer);
            g_contacts_state.discover_scan_timer = nullptr;
        }
        const auto result = submit(Intent::ScanNeighbors);
        if (!result.ok)
        {
            ::ui::feedback::show_notice(
                discovery_failure_message(result.failure, "Scan failed"),
                2000);
            return;
        }
        ::ui::feedback::show_notice("Scanning 5s...", 1800);
        g_contacts_state.discover_scan_timer = lv_timer_create(on_discovery_scan_done, 5000, nullptr);
        lv_timer_set_repeat_count(g_contacts_state.discover_scan_timer, 1);
        return;
    }

    const auto result = submit(spec.command == DiscoveryActionCommand::SendIdLocal
                                   ? Intent::AdvertiseLocal
                                   : Intent::AdvertiseFlood);
    if (result.ok)
    {
        ::ui::feedback::show_notice(
            (spec.command == DiscoveryActionCommand::SendIdLocal) ? "ID local sent" : "ID bcast sent",
            2000);
    }
    else
    {
        ::ui::feedback::show_notice(
            discovery_failure_message(
                result.failure,
                (spec.command == DiscoveryActionCommand::SendIdLocal) ? "ID local fail" : "ID bcast fail"),
            2000);
    }
}

static void on_discovery_scan_done(lv_timer_t* timer)
{
    const size_t start_count = g_contacts_state.discover_scan_start_nearby;
    refresh_contacts_data();
    refresh_ui();
    const size_t total = nearby_peer_count();
    const size_t gained = (total > start_count) ? (total - start_count) : 0;

    const std::string msg =
        ::ui::i18n::format("Scan +%u/%u",
                           static_cast<unsigned>(gained),
                           static_cast<unsigned>(total));
    ::ui::feedback::show_notice(msg.c_str(), 2200);

    if (timer)
    {
        lv_timer_del(timer);
    }
    if (timer == g_contacts_state.discover_scan_timer)
    {
        g_contacts_state.discover_scan_timer = nullptr;
    }
}

enum class ActionMenuCommand : uint8_t
{
    Chat = 1,
    Position = 2,
    Info = 3,
    Edit = 4,
    Add = 5,
    Delete = 6,
    ToggleIgnore = 7,
    Ping = 8,
    Call = 9,
    Cancel = 10,
};

static void execute_peer_command(::ui::presentation_sources::peer_commands::Command command)
{
    namespace commands = ::ui::presentation_sources::peer_commands;
    const auto* node = get_selected_node();
    const auto name = node ? node_display_name_for_contacts(*node) : std::string{};
    if (!node || !commands::execute({g_contacts_state.modal_peer}, command, name.c_str()))
        ::ui::feedback::show_notice(command == commands::Command::Ping ? "Ping unavailable" : "Call unavailable", 1800);
    contacts_focus_to_list();
}

static void toggle_selected_node_ignore()
{
    const auto* node = get_selected_node();
    if (!node || !g_contacts_state.contact_service)
    {
        ::ui::feedback::show_notice("Ignore unavailable", 1800);
        contacts_focus_to_list();
        return;
    }

    const bool ignored = !g_contacts_state.modal_ignored;
    const bool node_is_contact = node->is_contact;
    if (!g_contacts_state.contact_service->setNodeIgnored(g_contacts_state.modal_peer, ignored))
    {
        ::ui::feedback::show_notice("Ignore update failed", 1800);
        contacts_focus_to_list();
        return;
    }

    refresh_contacts_data();
    refresh_ui();
    if (ignored && g_contacts_state.current_mode == ContactsMode::Nearby && !node_is_contact)
    {
        ::ui::feedback::show_notice("Node ignored and hidden", 2000);
    }
    else
    {
        ::ui::feedback::show_notice(ignored ? "Node ignored" : "Node unignored", 1800);
    }
    contacts_focus_to_list();
}

static lv_obj_t* create_action_menu_button(lv_obj_t* parent, const char* text)
{
    lv_obj_t* btn = lv_btn_create(parent);
    lv_obj_set_size(btn, LV_PCT(100), page_button_height());
    contacts::ui::style::apply_btn_basic(btn);
    // Keep default neutral background and highlight strictly by focus state.
    lv_obj_set_style_bg_color(btn, lv_color_hex(kColorPanelBg), selector_for_state(LV_STATE_DEFAULT));
    lv_obj_set_style_bg_color(btn, lv_color_hex(kColorAmber), selector_for_state(LV_STATE_FOCUSED));
    lv_obj_set_style_bg_color(btn, lv_color_hex(kColorAmber), selector_for_state(LV_STATE_FOCUS_KEY));
    lv_obj_set_style_bg_color(btn, lv_color_hex(kColorAmberDark), selector_for_state(LV_STATE_PRESSED));

    lv_obj_t* label = lv_label_create(btn);
    apply_primary_text(label);
    ::ui::i18n::set_label_text(label, text);
    lv_obj_center(label);
    return btn;
}

static void on_action_menu_key(lv_event_t* e)
{
    uint32_t key = lv_event_get_key(e);
    if (key == LV_KEY_ESC || key == LV_KEY_BACKSPACE)
    {
        modal_close(g_contacts_state.action_menu_modal);
        contacts_focus_to_list();
    }
}

struct ContactActions
{
    struct Item
    {
        ActionMenuCommand command;
        const char* label;
    };
    Item items[10]{};
    size_t count = 0;
    ::ui::chat::ConversationRequest conversation{};

    void offerChat(const ::ui::chat::ConversationRequest& request)
    {
        if (!request.isValid()) return;
        conversation = request;
        add(ActionMenuCommand::Chat, "Chat");
    }

    void add(ActionMenuCommand command, const char* label)
    {
        if (count < sizeof(items) / sizeof(items[0])) items[count++] = {command, label};
    }
    bool contains(ActionMenuCommand command) const
    {
        for (size_t i = 0; i < count; ++i)
            if (items[i].command == command) return true;
        return false;
    }
};

// Re-evaluate the same action set on activation. A stale menu can close, but
// cannot operate on a replacement at the same list offset or short address.
static bool contact_actions(ContactActions& actions, bool opening)
{
    auto& state = g_contacts_state;
    const auto active = chat_support::active_mesh_protocol();
    if (opening)
    {
        state.modal_mode = state.current_mode;
        state.modal_protocol = active;
    }
    if (state.current_mode != state.modal_mode || active != state.modal_protocol) return false;
    if (uses_node_card())
    {
        const auto* selected = selected_mesh_entry();
        if (!selected) return false;
        if (opening) state.modal_peer = *selected;
        ::communication::business::Peer peer;
        if (!resolve_card(state.modal_peer, peer)) return false;
        if (opening) state.modal_ignored = peer.relationship.ignored;
        if (state.modal_ignored != peer.relationship.ignored) return false;
        const auto& caps = peer.capabilities;
        const auto* node = get_selected_node();
        if (node) actions.offerChat(::ui::presentation_sources::contactConversation(peer, *node, active));
        const auto commands = ::ui::presentation_sources::peer_commands::available({state.modal_peer});
        if (commands.ping) actions.add(ActionMenuCommand::Ping, "Ping");
        if (commands.call) actions.add(ActionMenuCommand::Call, "Call");
        if (caps.rename) actions.add(ActionMenuCommand::Edit, "Edit");
        if (caps.remove) actions.add(ActionMenuCommand::Delete, "Delete");
        if (caps.save) actions.add(ActionMenuCommand::Add, "Add");
        if (caps.details) actions.add(ActionMenuCommand::Info, "Info");
        if (caps.ignore) actions.add(ActionMenuCommand::ToggleIgnore, state.modal_ignored ? "Unignore" : "Ignore");
    }
    else if (state.current_mode == ContactsMode::Team)
    {
        ContactsTeamSnapshot team;
        if (opening) state.modal_team = state.displayed_team;
        if (!load_contacts_team_snapshot(team) || state.modal_team != team.team_id) return false;
        actions.offerChat(::ui::presentation_sources::teamConversation(team.team_id, team.can_send));
        if (actions.conversation.mode == ::ui::chat::ConversationMode::Compose)
            actions.add(ActionMenuCommand::Position, "Position");
    }
    else if (state.current_mode == ContactsMode::Groups)
    {
        const auto* group = get_selected_reticulum_group();
        if (!group || !chat::infra::isReticulumMeshProtocol(active)) return false;
        if (opening) state.modal_reticulum_group = group->reticulum_identity;
        if (!chat::sameReticulumDestinationHash(group->reticulum_identity, state.modal_reticulum_group)) return false;
        actions.offerChat(::ui::presentation_sources::groupConversation(group->reticulum_identity, active));
        actions.add(ActionMenuCommand::Edit, "Settings");
        actions.add(ActionMenuCommand::Delete, "Delete");
    }
    else if (state.current_mode == ContactsMode::Broadcast)
    {
        BroadcastTargetSpec target{};
        if (!get_selected_broadcast_target(target) || !target.chat_supported || target.protocol != active) return false;
        if (opening) state.modal_channel = target.channel;
        if (target.channel != state.modal_channel) return false;
        actions.offerChat(::ui::presentation_sources::channelConversation(target.protocol, target.channel));
    }
    else return false;
    actions.add(ActionMenuCommand::Cancel, "Cancel");
    return true;
}

static void on_action_menu_item_clicked(lv_event_t* e)
{
    ActionMenuCommand cmd = static_cast<ActionMenuCommand>(
        reinterpret_cast<uintptr_t>(lv_event_get_user_data(e)));

    ContactActions actions;
    const bool allowed = cmd == ActionMenuCommand::Cancel ||
                         (contact_actions(actions, false) && actions.contains(cmd));
    modal_close(g_contacts_state.action_menu_modal);
    if (!allowed)
    {
        ::ui::feedback::show_notice("Contacts unavailable", 1800);
        refresh_contacts_data();
        refresh_ui();
        contacts_focus_to_list();
        return;
    }

    switch (cmd)
    {
    case ActionMenuCommand::Chat:
        if (!chat::ui::runtime::openChat(actions.conversation))
            ::ui::feedback::show_notice("Chat unavailable", 1800);
        break;
    case ActionMenuCommand::Position:
        send_team_position();
        break;
    case ActionMenuCommand::Info:
#if defined(TRAIL_MATE_THEME_RUNTIME)
        if (directory_ui::enter_detail(&g_contacts_state.modal_peer)) break;
#endif
        open_node_info_screen_for_node(g_contacts_state.modal_peer);
        break;
    case ActionMenuCommand::Edit:
        if (g_contacts_state.current_mode == ContactsMode::Groups)
            open_reticulum_group_config_modal();
        else
            open_add_edit_modal(true);
        break;
    case ActionMenuCommand::Add:
        open_add_edit_modal(false);
        break;
    case ActionMenuCommand::Delete:
        open_delete_confirm_modal();
        break;
    case ActionMenuCommand::ToggleIgnore:
        toggle_selected_node_ignore();
        break;
    case ActionMenuCommand::Ping:
        execute_peer_command(::ui::presentation_sources::peer_commands::Command::Ping);
        break;
    case ActionMenuCommand::Call:
        execute_peer_command(::ui::presentation_sources::peer_commands::Command::Call);
        break;
    case ActionMenuCommand::Cancel:
    default:
        contacts_focus_to_list();
        break;
    }
}

static void open_action_menu_modal()
{
    if (is_any_modal_open())
    {
        return;
    }
    if (g_contacts_state.current_mode == ContactsMode::Discover)
    {
        return;
    }
    if (g_contacts_state.selected_index < 0)
    {
        return;
    }

    ContactActions actions;
    if (!contact_actions(actions, true))
    {
        ::ui::feedback::show_notice("Contacts unavailable", 1800);
        return;
    }
    const int action_count = static_cast<int>(actions.count);
    int modal_h = (::ui::page_profile::current().large_touch_hitbox ? 84 : 62) + action_count * (page_button_height() + (::ui::page_profile::current().large_touch_hitbox ? 8 : 2));
    if (modal_h > 216)
    {
        modal_h = 216;
    }
    // Keep the title and focusable scroll area on compact landscape displays.
    const auto available = lv_obj_get_height(lv_screen_active()) - 8;
    if (available > 0 && modal_h > available) modal_h = available;

    modal_prepare_group();
    lv_obj_t* win = create_modal_root(g_contacts_state.action_menu_modal, 190, modal_h);
    if (!win)
    {
        modal_close(g_contacts_state.action_menu_modal);
        return;
    }

    std::string title = ::ui::i18n::tr("Actions");
    if (g_contacts_state.current_mode == ContactsMode::Team)
    {
        title = ::ui::i18n::tr("Team Actions");
    }
    else if (g_contacts_state.current_mode == ContactsMode::Groups)
    {
        title = ::ui::i18n::tr("Group Actions");
        if (const auto* group = get_selected_reticulum_group())
        {
            const std::string name = group->display_name.empty()
                                         ? std::string(group->long_name)
                                         : group->display_name;
            if (!name.empty())
            {
                title = ::ui::i18n::format("Actions: %s", name.c_str());
            }
        }
    }
    else if (g_contacts_state.current_mode == ContactsMode::Broadcast)
    {
        title = ::ui::i18n::tr("Channel Actions");
    }
    else if (const auto* node = get_selected_node())
    {
        std::string name = node_display_name_for_contacts(*node);
        if (!name.empty())
        {
            title = ::ui::i18n::format("Actions: %s", name.c_str());
        }
    }

    // Use flex layout to avoid stale height reads causing a too-short action list
    // on some devices (e.g. T-Deck). Let the list container grow to fill window.
    lv_obj_set_flex_flow(win, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(win, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(win, 4, LV_PART_MAIN);

    lv_obj_t* title_label = lv_label_create(win);
    ::ui::i18n::set_label_text_raw(title_label, title.c_str());
    apply_primary_text(title_label);
    lv_obj_set_width(title_label, LV_PCT(100));
    lv_label_set_long_mode(title_label, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(title_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_margin_bottom(title_label, 2, LV_PART_MAIN);

    lv_obj_t* list = lv_obj_create(win);
    lv_obj_set_width(list, LV_PCT(100));
    lv_obj_set_height(list, 0);
    lv_obj_set_flex_grow(list, 1);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(list, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);
    lv_obj_set_style_bg_opa(list, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_width(list, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(list, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_row(list, 2, LV_PART_MAIN);
    lv_obj_set_style_min_height(list, page_button_height() + (::ui::page_profile::current().large_touch_hitbox ? 10 : 4), LV_PART_MAIN);
    lv_obj_set_scrollbar_mode(list, LV_SCROLLBAR_MODE_AUTO);

    // Fit complete keyboard rows where the available height permits.
    // Preserve scrolling and comfortable targets on large-touch profiles.
    int row_height = page_button_height();
    if (!::ui::page_profile::current().large_touch_hitbox && action_count > 0)
    {
        lv_obj_update_layout(win);
        const auto available_rows = lv_obj_get_content_height(list);
        const int fitted = (available_rows - (action_count - 1) * 2) / action_count;
        if (fitted >= 18 && fitted < row_height) row_height = fitted;
    }
    lv_obj_t* first_focus = nullptr;
    auto add_action = [&](ActionMenuCommand cmd, const char* text)
    {
        lv_obj_t* btn = create_action_menu_button(list, text);
        if (row_height < page_button_height())
        {
            lv_obj_set_style_pad_ver(btn, 0, LV_PART_MAIN);
            lv_obj_set_height(btn, row_height);
        }
        lv_obj_add_event_cb(
            btn,
            on_action_menu_item_clicked,
            LV_EVENT_CLICKED,
            reinterpret_cast<void*>(static_cast<uintptr_t>(cmd)));
        lv_obj_add_event_cb(btn, on_action_menu_key, LV_EVENT_KEY, nullptr);
        lv_group_add_obj(g_contacts_state.modal_group, btn);
        if (!first_focus)
        {
            first_focus = btn;
        }
    };

    for (size_t i = 0; i < actions.count; ++i)
        add_action(actions.items[i].command, actions.items[i].label);

    if (first_focus)
    {
        lv_group_focus_obj(first_focus);
    }
}

// ---------------- UI refresh (public API) ----------------

static void step_node_card(int direction)
{
    auto& state = g_contacts_state;
    if (!node_card_count()) return;
    const int next = static_cast<int>(state.card_index) + direction;
    if (next < 0 || next >= static_cast<int>(node_card_count())) return;
    state.card_index = static_cast<size_t>(next);
    hydrate_node_card();
    refresh_ui();
}

#if defined(TRAIL_MATE_LINUX_APRS)
static bool open_station_card(bool details)
{
    const auto* selected = selected_aprs_contact();
    if (!selected) return false;
    auto& state = g_contacts_state;
    auto* service = ::platform::ui::aprs::service();
    communication::ContactView current;
    if (service && state.aprs_cards.readContact(*service, selected->address, current))
    {
        const auto peer = ::ui::aprs_runtime::resolvePeer(current);
        if (peer.key == ::ui::aprs_runtime::stationKey(selected->address) && peer.capabilities.details)
        {
            if (details)
            {
                if (const auto* station = std::get_if<communication::AprsStationId>(&current.address.value))
                    if (::ui::aprs_runtime::openNodeInfo(state.root, *station)) return true;
            }
            else if (::ui::aprs_runtime::openContactActions(state.root, current)) return true;
        }
    }
    ::ui::feedback::show_notice("Contacts unavailable", 1800);
    refresh_contacts_data();
    refresh_ui();
    return true;
}
#endif

static void on_card_details(lv_event_t*)
{
#if defined(TRAIL_MATE_LINUX_APRS)
    if (open_station_card(true)) return;
#endif
    if (const auto* entry = selected_mesh_entry()) open_node_info_screen_for_node(*entry);
}

#if defined(TRAIL_MATE_THEME_RUNTIME)
#include "contacts_interaction.inc"
#endif

static void on_card_step(lv_event_t* event)
{
    const int delta = static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(event)));
#if defined(TRAIL_MATE_THEME_RUNTIME)
    if (directory_ui::step_detail(delta)) return;
#endif
    step_node_card(delta);
}

static void on_card_navigation(lv_event_t* event)
{
#if defined(TRAIL_MATE_THEME_RUNTIME)
    if (directory_ui::navigate(event)) return;
#endif
    if (lv_event_get_code(event) == LV_EVENT_KEY)
    {
        const uint32_t key = lv_event_get_key(event);
        if (key == LV_KEY_DOWN || key == LV_KEY_RIGHT) step_node_card(1);
        else if (key == LV_KEY_UP || key == LV_KEY_LEFT) step_node_card(-1);
        else if (key == LV_KEY_ESC || key == LV_KEY_BACKSPACE)
        {
            lv_event_stop_processing(event);
            lv_event_stop_bubbling(event);
            // The filter menu already owns its first-level dismissal. Back
            // from the card must leave Contacts, not reopen that same menu.
            if (g_contacts_state.top_bar.back_btn)
                lv_obj_send_event(g_contacts_state.top_bar.back_btn, LV_EVENT_CLICKED, nullptr);
        }
    }
    else if (lv_event_get_code(event) == LV_EVENT_GESTURE)
    {
        auto* input = lv_indev_active();
        if (!input) return;
        const auto direction = lv_indev_get_gesture_dir(input);
        if (direction == LV_DIR_TOP) step_node_card(1);
        else if (direction == LV_DIR_BOTTOM) step_node_card(-1);
    }
}

static void on_card_actions(lv_event_t* event)
{
    if (lv_event_get_target(event) != g_contacts_state.node_card) return;
#if defined(TRAIL_MATE_THEME_RUNTIME)
    if (directory_ui::activate(event)) return;
#endif
#if defined(TRAIL_MATE_LINUX_APRS)
    if (open_station_card(false)) return;
#endif
    if (g_contacts_state.card_peer_valid) on_list_item_clicked(event);
}

static void on_footer_back(lv_event_t*)
{
#if defined(TRAIL_MATE_THEME_RUNTIME)
    if (directory_ui::leave_detail()) return;
#endif
    if (g_contacts_state.top_bar.back_btn)
        lv_obj_send_event(g_contacts_state.top_bar.back_btn, LV_EVENT_CLICKED, nullptr);
}

static void refresh_node_card_ui()
{
    auto& state = g_contacts_state;
    if (!state.card_context_valid || state.card_mode != state.current_mode ||
        state.card_protocol != chat::infra::canonicalMeshProtocol(chat_support::active_mesh_protocol()) ||
        std::strcmp(state.card_query, state.search_query) != 0) refresh_node_card_data();
    const bool created = !state.node_card;
    if (created)
    {
#if defined(TRAIL_MATE_LINUX_APRS)
        state.aprs_icon = state.aprs_overlay = nullptr;
#endif
        clear_footer_actions();
        lv_obj_clean(state.list_panel);
        state.sub_container = nullptr;
        state.empty_label = nullptr;
        state.list_items.clear();
        state.prev_btn = state.next_btn = state.back_btn = nullptr;
        const auto view = card_view::create(state.list_panel, ::ui::page_profile::resolve_body_font(),
                                            ::ui::page_profile::resolve_caption_font(), ::ui::page_profile::resolve_title_font(),
                                            state.bottom_container, ::ui::i18n::set_label_text);
        auto* card = view.root;
        state.node_card = view.root;
        state.card_name = view.name;
        state.card_identity = view.identity;
        state.card_region = view.region;
        state.card_distance = view.distance;
        state.card_status = view.status;
        state.card_counter = view.counter;
        state.prev_btn = view.previous;
        state.next_btn = view.next;
        auto* details = view.details;
        state.card_details_btn = details;
        for (auto* button : {state.prev_btn, state.next_btn, details})
        {
            ::ui::components::bottom_bar::style_button(button);
            lv_obj_set_size(button, 48, ::ui::components::bottom_bar::kButtonHeight);
        }
        lv_obj_set_user_data(card, nullptr);
        lv_obj_add_event_cb(card, on_card_actions, LV_EVENT_CLICKED, nullptr);
        lv_obj_add_event_cb(card, on_card_navigation, LV_EVENT_KEY, nullptr);
        lv_obj_add_event_cb(card, on_card_navigation, LV_EVENT_GESTURE, nullptr);
        bind_page_shortcuts(card);
        lv_obj_add_event_cb(state.prev_btn, on_card_step, LV_EVENT_CLICKED, reinterpret_cast<void*>(-1));
        lv_obj_add_event_cb(state.next_btn, on_card_step, LV_EVENT_CLICKED, reinterpret_cast<void*>(1));
#if defined(TRAIL_MATE_THEME_RUNTIME)
        if (directory_ui::enabled())
            directory_ui::bind(card, details);
        else
#endif
            lv_obj_add_event_cb(details, on_card_details, LV_EVENT_CLICKED, nullptr);
        state.back_btn = create_bottom_bar_button(state.bottom_container, "Back", kColorPanelBg, on_footer_back);
        bind_page_shortcuts(state.back_btn);
        state.list_items = {card, state.prev_btn, state.next_btn, details};
        arrange_footer_actions();
    }
#if defined(TRAIL_MATE_THEME_RUNTIME)
    if (directory_ui::prepare())
    {
        refresh_filter_checked_state();
        state.rendered_data_revision = state.contacts_data_revision;
        if (created) contacts_input_on_ui_refreshed();
        return;
    }
#endif
    char text[96]{};
    const auto& peer = state.card_peer;
#if defined(TRAIL_MATE_LINUX_APRS)
    if (state.aprs_icon) lv_obj_add_flag(state.aprs_icon, LV_OBJ_FLAG_HIDDEN);
    if (state.aprs_overlay) lv_obj_add_flag(state.aprs_overlay, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_style_pad_left(lv_obj_get_parent(state.card_distance), 3, 0);
    if (const auto* contact = selected_aprs_contact())
    {
        if (!state.aprs_display_settings) state.aprs_display_settings = std::make_unique<::aprs::Settings>();
        auto& display_settings = *state.aprs_display_settings;
        std::uint64_t display_revision = 0;
        auto* aprs = ::platform::ui::aprs::service();
        if (aprs) aprs->settings(display_settings, display_revision);
        const auto& station = std::get<communication::AprsStationId>(contact->address.value);
        std::string name(contact->display_name.bytes.data(), contact->display_name.size);
        if (name.empty()) name = ::ui::aprs_runtime::chatStationName(station);
        ::ui::i18n::set_content_label_text_raw(state.card_name, name.c_str());
        ::ui::i18n::set_label_text(state.card_identity, "APRS / RF");
        if (display_settings.presentation.show_distance) ::ui::i18n::set_label_text(state.card_distance, "Distance unknown");
        else ::ui::i18n::set_label_text_raw(state.card_distance, "");
        ::ui::i18n::set_label_text(state.card_region, "Position unknown");
        if (display_settings.presentation.show_age)
        {
            const auto summary = ::ui::aprs_runtime::receivedEpochSummary(
                contact->last_heard, sys::epoch_seconds_now(), true, ::ui::i18n::tr,
                [](const char* pattern, auto... args)
                { return ::ui::i18n::format(pattern, args...); });
            ::ui::i18n::set_label_text_raw(state.card_status, summary.c_str());
        }
        else ::ui::i18n::set_label_text(state.card_status, "APRS / RF");
        if (const auto* selected = state.aprs_cards.position(aprs, contact->address))
        {
            const auto& position = *selected;
            std::snprintf(text, sizeof(text), "%.5f, %.5f", position.latitude, position.longitude);
            ::ui::i18n::set_content_label_text_raw(state.card_region, text);
            if (display_settings.presentation.show_distance)
            {
                const auto own = ::platform::ui::gps::get_data();
                if (::ui::position::currentDevice(own))
                {
                    const auto relative = weave::protocol::relative_position(own.lat, own.lng, position.latitude, position.longitude);
                    if (relative.distance_km.valid())
                        ::ui::i18n::set_label_text_fmt(state.card_distance, "Distance %.1f km", relative.distance_km.value);
                }
                else ::ui::i18n::set_label_text(state.card_distance, "My position unknown");
            }
        }
        if (contact->has_symbol)
        {
            weave::protocol::AprsSymbol symbol;
            weave::protocol::decode_symbol(contact->symbol_table, contact->symbol_code, symbol);
            const auto* art = weave::protocol::symbol_art(symbol);
            if (art)
            {
                auto* location = lv_obj_get_parent(state.card_distance);
                lv_obj_set_style_pad_left(location, 34, 0);
                if (!state.aprs_icon)
                {
                    state.aprs_icon = lv_image_create(location);
                    lv_obj_add_flag(state.aprs_icon, LV_OBJ_FLAG_FLOATING);
                    lv_obj_set_pos(state.aprs_icon, -30, 9);
                    lv_obj_set_style_image_recolor(state.aprs_icon, lv_color_hex(0x245B50), 0);
                    lv_obj_set_style_image_recolor_opa(state.aprs_icon, LV_OPA_COVER, 0);
                    state.aprs_overlay = lv_label_create(location);
                    lv_obj_add_flag(state.aprs_overlay, LV_OBJ_FLAG_FLOATING);
                    lv_obj_set_pos(state.aprs_overlay, -14, 21);
                    lv_obj_set_style_text_font(state.aprs_overlay, ::ui::page_profile::resolve_caption_font(), 0);
                    lv_obj_set_style_bg_color(state.aprs_overlay, lv_color_hex(0x245B50), 0);
                    lv_obj_set_style_bg_opa(state.aprs_overlay, LV_OPA_COVER, 0);
                    lv_obj_set_style_text_color(state.aprs_overlay, lv_color_white(), 0);
                }
                auto& dsc = state.aprs_icon_descriptor;
                if (dsc.data != art->alpha)
                {
                    lv_image_cache_drop(&dsc);
                    lv_image_header_cache_drop(&dsc);
                    dsc = {};
                    dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
                    dsc.header.cf = LV_COLOR_FORMAT_A8;
                    dsc.header.w = dsc.header.h = dsc.header.stride = 24;
                    dsc.data_size = 576;
                    dsc.data = art->alpha;
                    lv_image_set_src(state.aprs_icon, &dsc);
                }
                lv_image_set_src(state.aprs_icon, &dsc);
                lv_obj_remove_flag(state.aprs_icon, LV_OBJ_FLAG_HIDDEN);
                if (symbol.overlay)
                {
                    const char overlay[] = {symbol.overlay, 0};
                    lv_label_set_text(state.aprs_overlay, overlay);
                    lv_obj_remove_flag(state.aprs_overlay, LV_OBJ_FLAG_HIDDEN);
                }
                else lv_obj_add_flag(state.aprs_overlay, LV_OBJ_FLAG_HIDDEN);
            }
        }
    }
    else
#endif
        if (!state.card_peer_valid)
    {
        ::ui::i18n::set_label_text(state.card_name, state.contacts_data_hydration_pending ? "Loading..." : "No nodes");
        lv_label_set_text(state.card_identity, "");
        lv_label_set_text(state.card_region, "");
        lv_label_set_text(state.card_distance, "");
        lv_label_set_text(state.card_status, "");
    }
    else
    {
        ::ui::i18n::set_content_label_text_raw(state.card_name, layout::preferred_node_display_name(peer).c_str());
        const auto& entry = state.card_entries[state.card_index];
        if (entry.kind == chat::MeshPeerIdentityKind::NodeId)
            std::snprintf(text, sizeof(text), "%s !%08lx", chat::infra::meshProtocolShortName(entry.protocol),
                          static_cast<unsigned long>(entry.node_id));
        else if (entry.identity_size >= 3 && entry.identity_size <= entry.identity_bytes.size())
            std::snprintf(text, sizeof(text), "%s %02x%02x%02x...%02x%02x",
                          ::ui::i18n::tr(entry.kind == chat::MeshPeerIdentityKind::PublicKey ? "MC Key" : "RT Dest"),
                          entry.identity_bytes[0], entry.identity_bytes[1], entry.identity_bytes[2],
                          entry.identity_bytes[entry.identity_size - 2], entry.identity_bytes[entry.identity_size - 1]);
        else text[0] = '\0';
        ::ui::i18n::set_label_text_raw(state.card_identity, text);
        namespace map_search = ::platform::ui::map_search;
        namespace policy = ::ui::position;
        const double latitude = peer.position.latitude_i * 1e-7;
        const double longitude = peer.position.longitude_i * 1e-7;
        const bool located = policy::evaluate(policy::Basis::Report, policy::Purpose::Detail, latitude, longitude, peer.position.valid) == policy::Decision::Available;
        if (located)
        {
            const bool moved = !state.card_region_coordinate_valid ||
                               state.card_region_latitude != peer.position.latitude_i ||
                               state.card_region_longitude != peer.position.longitude_i;
            if (moved)
            {
                state.card_region_request = 0;
                state.card_region_result.path[0] = 0;
                state.card_region_latitude = peer.position.latitude_i;
                state.card_region_longitude = peer.position.longitude_i;
                state.card_region_coordinate_valid = true;
            }
            if (!state.card_region_request)
                state.card_region_request = map_search::submitRegion(peer.position.latitude_i * 1e-7,
                                                                     peer.position.longitude_i * 1e-7);
            if (state.card_region_request && !map_search::pollRegion(state.card_region_request, state.card_region_result))
            {
                state.card_region_request = 0;
                state.card_region_result.path[0] = 0;
            }
            if (state.card_region_result.path[0])
            {
                const std::string region = std::string("~ ") + state.card_region_result.path;
                // Preserve the animation across periodic refreshes of the same path.
                if (std::strcmp(lv_label_get_text(state.card_region), region.c_str()) != 0)
                    ::ui::i18n::set_content_label_text_raw(state.card_region, region.c_str());
            }
            else ::ui::i18n::set_label_text(state.card_region, state.card_region_request &&
                                                                       state.card_region_result.status == map_search::Status::Searching
                                                                   ? "Location loading..."
                                                                   : "Region unknown");
        }
        else
        {
            state.card_region_coordinate_valid = false;
            state.card_region_request = 0;
            state.card_region_result.path[0] = 0;
            ::ui::i18n::set_label_text(state.card_region, "Position unknown");
        }
        const auto own = ::platform::ui::gps::get_data();
        const bool own_available = policy::currentDevice(own);
        if (located && own_available)
        {
            constexpr double rad = 3.14159265358979323846 / 180.0;
            const double dlat = (latitude - own.lat) * rad;
            const double dlon = (longitude - own.lng) * rad;
            const double a = std::sin(dlat / 2) * std::sin(dlat / 2) +
                             std::cos(latitude * rad) * std::cos(own.lat * rad) *
                                 std::sin(dlon / 2) * std::sin(dlon / 2);
            const double meters = 6371000.0 * 2 * std::asin(std::sqrt(std::clamp(a, 0.0, 1.0)));
            const auto distance = meters < 1000 ? ::ui::i18n::format("Distance %.0f m", meters) : ::ui::i18n::format("Distance %.1f km", meters / 1000);
            std::snprintf(text, sizeof(text), "%s", distance.c_str());
            lv_label_set_text(state.card_distance, text);
        }
        else ::ui::i18n::set_label_text(state.card_distance, own_available ? "Distance unknown" : "My position unknown");
        const auto age = format_time_status(peer.last_seen);
        using Trust = ::communication::business::PeerTrust;
        const auto trust = chat::contacts::describePeer(peer, false).relationship.trust;
        if (is_reticulum_node(peer) || trust != Trust::Unknown)
        {
            const auto* status = trust == Trust::VerifiedKey  ? "Verified"
                                 : trust == Trust::LocalTrust ? "Local trust"
                                 : trust == Trust::KeyKnown   ? "Key known"
                                                              : "Unverified";
            std::snprintf(text, sizeof(text), "%s | %s", age.c_str(), ::ui::i18n::tr(status));
        }
        else if (peer.position.valid && peer.position.timestamp && sys::epoch_seconds_now() > peer.position.timestamp &&
                 sys::epoch_seconds_now() - peer.position.timestamp > 3600)
            std::snprintf(text, sizeof(text), "%s | %s", age.c_str(), ::ui::i18n::tr("Old position"));
        else if (peer.has_snr && std::isfinite(peer.snr))
            std::snprintf(text, sizeof(text), "%s | SNR %.1f dB", age.c_str(), peer.snr);
        else std::snprintf(text, sizeof(text), "%s", age.c_str());
        ::ui::i18n::set_label_text_raw(state.card_status, text);
    }
    std::snprintf(text, sizeof(text), "%u / %u", !node_card_count() ? 0U : static_cast<unsigned>(state.card_index + 1),
                  static_cast<unsigned>(node_card_count()));
    lv_label_set_text(state.card_counter, text);
    if (state.card_index == 0) lv_obj_add_state(state.prev_btn, LV_STATE_DISABLED);
    else lv_obj_clear_state(state.prev_btn, LV_STATE_DISABLED);
    if (state.card_index + 1 >= node_card_count()) lv_obj_add_state(state.next_btn, LV_STATE_DISABLED);
    else lv_obj_clear_state(state.next_btn, LV_STATE_DISABLED);
#if defined(TRAIL_MATE_THEME_RUNTIME)
    directory_ui::detail_buttons();
#endif
    refresh_filter_checked_state();
    state.rendered_data_revision = state.contacts_data_revision;
    if (created) contacts_input_on_ui_refreshed();
}

static bool refresh_filter_availability()
{
    auto& state = g_contacts_state;
    const auto next = ::ui::presentation_sources::directorySections(
        chat_support::active_mesh_protocol(), is_team_available(), local_discovery_available());
    bool changed = next.announced != state.sections.announced;
    if (changed && state.nearby_label)
        ::ui::i18n::set_label_text(state.nearby_label, next.announced ? "Announced" : "Nearby");
    for (const auto& entry : kFilters)
    {
        auto* button = filterButton(entry);
        if (!button) continue;
        const bool show = next.allows(entry.mode);
        if (show != lv_obj_has_flag(button, LV_OBJ_FLAG_HIDDEN)) continue;
        if (show) lv_obj_clear_flag(button, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(button, LV_OBJ_FLAG_HIDDEN);
        changed = true;
    }
    state.sections = next;
    if (!next.allows(state.focused_filter_mode)) state.focused_filter_mode_valid = false;
    if (!next.allows(state.current_mode))
    {
        state.current_mode = next.retain(state.current_mode);
        state.selected_index = -1;
        clear_search_query();
        changed = true;
    }
    return changed;
}

void refresh_ui()
{
    if (g_contacts_state.list_panel == nullptr)
    {
        return;
    }
    if (s_refreshing_ui)
    {
        return;
    }
    s_refreshing_ui = true;
    // Filters belong to the page, including when its content is a node card.
    const bool filters_changed = refresh_filter_availability();
    if (uses_node_card())
    {
        const bool had_card = g_contacts_state.node_card != nullptr;
        refresh_node_card_ui();
        if (filters_changed && had_card) contacts_input_on_ui_refreshed();
        s_refreshing_ui = false;
        return;
    }
    if (g_contacts_state.node_card)
    {
        clear_footer_actions();
        lv_obj_clean(g_contacts_state.list_panel);
        g_contacts_state.node_card = nullptr;
        g_contacts_state.sub_container = nullptr;
        g_contacts_state.prev_btn = g_contacts_state.next_btn = g_contacts_state.back_btn = nullptr;
        g_contacts_state.list_items.clear();
        g_contacts_state.card_context_valid = false;
        refresh_contacts_data();
    }

    lv_obj_t* active = lv_screen_active();
    if (!active)
    {
        CONTACTS_LOG("[Contacts] WARNING: lv_screen_active() is null\n");
    }
    else
    {
        CONTACTS_LOG("[Contacts] refresh_ui: active=%p root=%p list_panel=%p\n",
                     active, g_contacts_state.root, g_contacts_state.list_panel);
    }
    if (g_contacts_state.root && !lv_obj_is_valid(g_contacts_state.root))
    {
        CONTACTS_LOG("[Contacts] WARNING: root is invalid\n");
    }
    if (g_contacts_state.list_panel && !lv_obj_is_valid(g_contacts_state.list_panel))
    {
        CONTACTS_LOG("[Contacts] WARNING: list_panel is invalid\n");
    }

    const bool same_render_context =
        g_contacts_state.rendered_mode_valid &&
        g_contacts_state.rendered_mode == g_contacts_state.current_mode &&
        std::strcmp(g_contacts_state.rendered_search_query,
                    g_contacts_state.search_query) == 0;
    const int saved_scroll_y =
        same_render_context && g_contacts_state.sub_container &&
                lv_obj_is_valid(g_contacts_state.sub_container)
            ? lv_obj_get_scroll_y(g_contacts_state.sub_container)
            : 0;

    lv_obj_clear_flag(g_contacts_state.list_panel, LV_OBJ_FLAG_SCROLLABLE);
    if (g_contacts_state.sub_container)
    {
        lv_obj_clear_flag(g_contacts_state.sub_container, LV_OBJ_FLAG_SCROLLABLE);
    }

    // Ensure list containers exist (structure handled in layout)
    contacts::ui::layout::ensure_list_subcontainers();

    if (g_contacts_state.empty_label != nullptr)
    {
        if (lv_obj_is_valid(g_contacts_state.empty_label))
        {
            lv_obj_del(g_contacts_state.empty_label);
        }
        g_contacts_state.empty_label = nullptr;
    }

    // Clear existing list items (unchanged)
    for (auto* item : g_contacts_state.list_items)
    {
        if (item != nullptr)
        {
            lv_obj_del(item);
        }
    }
    g_contacts_state.list_items.clear();
    auto& state = g_contacts_state;
    state.list_protocol = chat::infra::canonicalMeshProtocol(chat_support::active_mesh_protocol());
    const auto mode = state.current_mode;
    const bool use_scroll_list = mode != ContactsMode::Team;
    const int target_scroll_y = std::max(0, saved_scroll_y);
    state.display_list.clear();

    // Only a group owns a directory row. Other sections render their
    // actual values directly, without fabricating full peer records.
    auto append = [&](intptr_t slot, const char* title, const char* status)
    {
        auto* item = layout::create_list_item(state.sub_container, title, status);
        lv_obj_set_user_data(item, reinterpret_cast<void*>(slot));
        lv_obj_add_event_cb(item, on_list_item_clicked, LV_EVENT_CLICKED, nullptr);
        lv_obj_add_event_cb(item, on_list_item_focused, LV_EVENT_FOCUSED, nullptr);
        bind_page_shortcuts(item);
    };

    size_t data_rows = 0;
    if (mode == ContactsMode::Groups)
    {
        const auto& groups = state.reticulum_group_list;
        if (use_search_display_list_for_mode(mode)) build_display_list(groups);
        const auto& visible = search_active() ? state.display_list : groups;
        const char* add_status = state.reticulum_group_storage_ready
                                     ? "Configure"
                                     : (state.reticulum_group_storage_message[0] ? state.reticulum_group_storage_message : "SD card required");
        append(kAddReticulumGroupUserData, ::ui::i18n::tr("Add Group"), add_status);
        for (const auto& group : visible)
        {
            const auto request = ::ui::presentation_sources::groupConversation(group.reticulum_identity, state.list_protocol);
            append(data_rows++, layout::preferred_node_display_name(group).c_str(), request.isValid() ? "Ready" : "Unavailable");
        }
    }
    else if (mode == ContactsMode::Team)
    {
        ContactsTeamSnapshot team_snapshot;
        if (load_contacts_team_snapshot(team_snapshot))
        {
            state.displayed_team = team_snapshot.team_id;
            const auto name = contacts::ui::contactsTeamDisplayName(team_snapshot, ::ui::i18n::tr("Team"));
            append(data_rows++, name.c_str(), "Team");
        }
    }
    else if (mode == ContactsMode::Discover)
    {
        for (const auto& command : kDiscoveryActionSpecs)
            append(data_rows++, ::ui::i18n::tr(command.label), command.status);
    }
    else if (mode == ContactsMode::Broadcast)
    {
        const auto count = ::ui::presentation_sources::broadcastTargetCount(state.list_protocol);
        for (size_t slot = 0; slot < count; ++slot)
        {
            BroadcastTargetSpec channel{};
            if (!::ui::presentation_sources::readBroadcastTarget(static_cast<int>(slot), channel) ||
                channel.protocol != state.list_protocol) break;
            const auto label = ::ui::presentation_sources::broadcastTargetLabel(channel);
            const char* status = ::ui::presentation_sources::broadcastTargetStatus(channel);
            if (channel.chat_supported && (label == status || label == ::ui::i18n::tr(status))) status = "Ready";
            append(slot, label.c_str(), status);
            ++data_rows;
        }
    }
    state.total_items = state.list_items.size();
    if (state.selected_index >= static_cast<int>(data_rows)) state.selected_index = -1;
    if (!data_rows && search_active() && is_searchable_contacts_mode(mode))
    {
        state.empty_label = lv_label_create(state.sub_container);
        ::ui::i18n::set_label_text(state.empty_label, "No matches");
        style::apply_label_muted(state.empty_label);
        lv_obj_set_width(state.empty_label, LV_PCT(100));
        lv_obj_set_style_pad_all(state.empty_label, 8, LV_PART_MAIN);
        lv_obj_set_style_text_align(state.empty_label, LV_TEXT_ALIGN_LEFT, 0);
    }

    if (show_second_column_back() && !state.back_btn)
    {
        state.back_btn = create_bottom_bar_button(state.bottom_container, "Back", kColorAmber, on_back_clicked);
        bind_page_shortcuts(state.back_btn);
    }
    if (state.back_btn)
    {
        if (show_second_column_back()) lv_obj_clear_flag(state.back_btn, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(state.back_btn, LV_OBJ_FLAG_HIDDEN);
    }
    arrange_footer_actions();
    // Update filter highlights (visual-only, using CHECKED state).
    refresh_filter_checked_state();

    if (g_contacts_state.list_panel)
    {
        lv_obj_scroll_to_y(g_contacts_state.list_panel, 0, LV_ANIM_OFF);
        lv_obj_invalidate(g_contacts_state.list_panel);
        if (use_scroll_list)
        {
            lv_obj_clear_flag(g_contacts_state.list_panel, LV_OBJ_FLAG_SCROLLABLE);
            lv_obj_set_scrollbar_mode(g_contacts_state.list_panel, LV_SCROLLBAR_MODE_OFF);
        }
        else
        {
            lv_obj_add_flag(g_contacts_state.list_panel, LV_OBJ_FLAG_SCROLLABLE);
            lv_obj_set_scrollbar_mode(g_contacts_state.list_panel, LV_SCROLLBAR_MODE_AUTO);
        }
    }
    if (g_contacts_state.sub_container)
    {
        lv_obj_add_flag(g_contacts_state.sub_container, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_scroll_dir(g_contacts_state.sub_container, LV_DIR_VER);
        lv_obj_set_scrollbar_mode(g_contacts_state.sub_container,
                                  use_scroll_list ? LV_SCROLLBAR_MODE_AUTO : LV_SCROLLBAR_MODE_OFF);
        if (use_scroll_list)
        {
            lv_obj_update_layout(g_contacts_state.sub_container);
            lv_obj_scroll_to_y(g_contacts_state.sub_container, target_scroll_y, LV_ANIM_OFF);
        }
    }
    g_contacts_state.rendered_mode = g_contacts_state.current_mode;
    g_contacts_state.rendered_mode_valid = true;
    g_contacts_state.rendered_data_revision = g_contacts_state.contacts_data_revision;
    std::snprintf(g_contacts_state.rendered_search_query,
                  sizeof(g_contacts_state.rendered_search_query),
                  "%s",
                  g_contacts_state.search_query);
    s_refreshing_ui = false;
    contacts_input_on_ui_refreshed();
}

// ---------------- Modal cleanup (public API) ----------------

void cleanup_modals()
{
    if (g_contacts_state.reticulum_group_key_textarea)
        lv_textarea_set_text(g_contacts_state.reticulum_group_key_textarea, "");
    g_contacts_state.reticulum_group_key_textarea = nullptr;
    ::ui::components::floating_search_box::close(g_contacts_state.search_box);
    ::ui::components::floating_search_box::close(g_contacts_state.lxmf_address_box);
    if (g_contacts_state.empty_label != nullptr)
    {
        if (lv_obj_is_valid(g_contacts_state.empty_label))
        {
            lv_obj_del(g_contacts_state.empty_label);
        }
        g_contacts_state.empty_label = nullptr;
    }
    if (g_contacts_state.add_edit_modal != nullptr)
    {
        lv_obj_del(g_contacts_state.add_edit_modal);
        g_contacts_state.add_edit_modal = nullptr;
    }
    g_contacts_state.add_edit_textarea = nullptr;
    g_contacts_state.add_edit_error_label = nullptr;
    if (g_contacts_state.reticulum_group_modal != nullptr)
    {
        lv_obj_del(g_contacts_state.reticulum_group_modal);
        g_contacts_state.reticulum_group_modal = nullptr;
    }
    g_contacts_state.reticulum_group_name_textarea = nullptr;
    g_contacts_state.reticulum_group_destination_textarea = nullptr;
    g_contacts_state.reticulum_group_error_label = nullptr;
    if (g_contacts_state.del_confirm_modal != nullptr)
    {
        lv_obj_del(g_contacts_state.del_confirm_modal);
        g_contacts_state.del_confirm_modal = nullptr;
    }
    if (g_contacts_state.action_menu_modal != nullptr)
    {
        lv_obj_del(g_contacts_state.action_menu_modal);
        g_contacts_state.action_menu_modal = nullptr;
    }
    if (g_contacts_state.discover_modal != nullptr)
    {
        lv_obj_del(g_contacts_state.discover_modal);
        g_contacts_state.discover_modal = nullptr;
    }
    ::ui::components::shortcut_help_modal::close(s_help_modal);
    if (g_contacts_state.discover_scan_timer != nullptr)
    {
        lv_timer_del(g_contacts_state.discover_scan_timer);
        g_contacts_state.discover_scan_timer = nullptr;
    }
    if (g_contacts_state.node_info_root != nullptr)
    {
        if (g_contacts_state.reticulum_node_info_active)
        {
            if (lv_obj_is_valid(g_contacts_state.node_info_root))
            {
                lv_obj_del(g_contacts_state.node_info_root);
            }
            s_reticulum_node_info_top_bar = ::ui::widgets::TopBar{};
            g_contacts_state.reticulum_node_info_active = false;
        }
        else
        {
            node_info::ui::destroy();
        }
        g_contacts_state.node_info_root = nullptr;
    }
    if (g_contacts_state.node_info_group != nullptr)
    {
        lv_group_del(g_contacts_state.node_info_group);
        g_contacts_state.node_info_group = nullptr;
    }
    g_contacts_state.node_info_prev_group = nullptr;
    if (g_contacts_state.modal_group != nullptr)
    {
        lv_group_del(g_contacts_state.modal_group);
        g_contacts_state.modal_group = nullptr;
    }
    g_contacts_state.prev_group = nullptr;
}
