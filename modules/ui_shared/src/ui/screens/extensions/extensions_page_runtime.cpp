#include "ui/screens/extensions/extensions_page_runtime.h"
#include "platform/ui/tmap_creation_runtime.h"
#include "ui/screens/extensions/tmap_creator_page.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "platform/ui/device_runtime.h"
#include "platform/ui/network_runtime.h"
#include "platform/ui/pack_repository_runtime.h"
#include "platform/ui/wifi_runtime.h"
#include "ui/app_runtime.h"
#include "ui/components/bottom_bar.h"
#include "ui/components/info_card.h"
#include "ui/components/page_layout.h"
#include "ui/components/widget_styles.h"
#include "ui/localization.h"
#include "ui/page/page_profile.h"
#include "ui/runtime/ui_feedback.h"
#include "ui/support/item_caption.h"
#include "ui/theme/design_style.h"
#include "ui/theme/layout.h"
#include "ui/ui_theme.h"
#include "ui/widgets/foreground_operation_overlay.h"
#include "ui/widgets/top_bar.h"
#if defined(TRAIL_MATE_THEME_RUNTIME)
#include "ui/theme/selection.h"
#if defined(ARDUINO_T_LORA_PAGER)
#include "platform/memory/psram_ptr.h"
#include "ui/theme/pager_directory.h"
#if __has_include("src/libs/bin_decoder/lv_bin_decoder.h")
#include "src/draw/lv_image_decoder_private.h"
#include "src/libs/bin_decoder/lv_bin_decoder.h"
#else
#include "lvgl/src/draw/lv_image_decoder_private.h"
#include "lvgl/src/libs/bin_decoder/lv_bin_decoder.h"
#endif
#endif
#endif
#if defined(TRAIL_MATE_LINUX_APRS)
#include "platform/ui/aprs_runtime.h"
#include "ui_aprs_runtime/pages.h"
#endif

#if defined(ESP_PLATFORM)
#include "esp_log.h"
#endif

#if !defined(LV_FONT_MONTSERRAT_16) || !LV_FONT_MONTSERRAT_16
#define lv_font_montserrat_16 lv_font_montserrat_14
#endif
#if !defined(LV_FONT_MONTSERRAT_14) || !LV_FONT_MONTSERRAT_14
#define lv_font_montserrat_14 lv_font_montserrat_16
#endif

namespace
{

using Host = extensions::ui::shell::Host;
namespace info_card = ::ui::components::info_card;
namespace page_layout = ::ui::components::page_layout;
namespace widget_styles = ::ui::components::widget_styles;
namespace packs = ::ui::runtime::packs;

constexpr std::size_t kInvalidIndex = static_cast<std::size_t>(-1);

#if defined(ESP_PLATFORM)
constexpr char kLogTag[] = "extensions";
#endif

enum class MainView : uint8_t
{
    Sections = 0,
    Languages,
    Themes,
    List,
    Detail,
    Creator,
#if defined(TRAIL_MATE_THEME_RUNTIME)
    Theme,
#if defined(ARDUINO_T_LORA_PAGER)
    ThemeDirectory,
#endif
#endif
};

enum class PackageFilter : uint8_t
{
    Installed = 0,
    Uninstalled,
};

struct RuntimeState
{
    const Host* host = nullptr;
    lv_group_t* previous_group = nullptr;
    lv_obj_t* root = nullptr;
    lv_obj_t* content = nullptr;
    ::ui::components::bottom_bar::Menu menu{};
#if defined(TRAIL_MATE_THEME_RUNTIME)
    lv_obj_t* theme_btn = nullptr;
#endif
    lv_obj_t* main_panel = nullptr;
    lv_obj_t* header_card = nullptr;
    lv_obj_t* title_label = nullptr;
    lv_obj_t* status_label = nullptr;
    lv_obj_t* body_host = nullptr;
    lv_obj_t* body_panel = nullptr;
    lv_obj_t* visible_body_panel = nullptr;
    lv_obj_t* detail_back_btn = nullptr;
    lv_obj_t* primary_action_btn = nullptr;
    lv_obj_t* uninstall_btn = nullptr;
    lv_obj_t* connect_btn = nullptr;
    lv_timer_t* install_timer = nullptr;
    ::ui::widgets::TopBar top_bar;
    MainView view = MainView::Sections;
    PackageFilter filter = PackageFilter::Installed;
    bool remote_catalog_loaded = false;
    bool install_was_busy = false;
    std::uint32_t catalog_revision = 0;
    std::string catalog_error;
    std::string selected_package_id;
    std::vector<packs::PackageRecord> packages;
    std::vector<std::size_t> filtered_indices;
    std::vector<lv_obj_t*> list_buttons;
};

RuntimeState s_runtime{};

void request_exit()
{
    if (s_runtime.host)
    {
        ::ui::page::request_exit(s_runtime.host);
        return;
    }
    ui_request_exit_to_menu();
}

void show_list_view();
void show_directory(MainView page);
void open_creator();
bool is_extension_package(const packs::PackageRecord&);
bool can_install_or_update(const packs::PackageRecord&);
std::string format_size(std::size_t);
std::string state_badge_text(const packs::PackageRecord&);
lv_color_t state_color(const packs::PackageRecord&);
void on_focus_scroll(lv_event_t*);
#include "extension_interaction.inc"
#if defined(ARDUINO_T_LORA_PAGER)
bool pager_pack_key(uint32_t key);
#endif
#if defined(TRAIL_MATE_THEME_RUNTIME)
void show_theme(const char* result);
#if defined(ARDUINO_T_LORA_PAGER)
bool show_theme_directory(bool installed, bool restore_focus);
bool pager_theme_key(uint32_t key);
bool pager_theme_toolbar()
{
    return s_runtime.view == MainView::Theme && s_runtime.primary_action_btn &&
           lv_obj_get_parent(s_runtime.primary_action_btn) != s_runtime.body_panel;
}
#endif
void theme_chooser_bind();
void theme_chooser_paint();
bool theme_reviewing();
bool theme_chooser_key(uint32_t key);
#endif

void on_back(void*)
{
    if (s_runtime.menu.is_open())
    {
        s_runtime.menu.close();
        return;
    }
    switch (s_runtime.view)
    {
    case MainView::Detail:
        show_list_view();
        return;
    case MainView::List:
        show_directory(MainView::Languages);
        return;
#if defined(TRAIL_MATE_THEME_RUNTIME)
#if defined(ARDUINO_T_LORA_PAGER)
    case MainView::ThemeDirectory:
        show_directory(MainView::Themes);
        return;
#endif
    case MainView::Theme:
        if (theme_reviewing()) show_theme(nullptr);
        else if (const auto* item = ::ui::skin::preview(); item && item->confirming)
        {
            ::ui::skin::browse(2);
            show_theme(nullptr);
        }
#if defined(ARDUINO_T_LORA_PAGER)
        else if (item && show_theme_directory(item->scope == ::ui::skin::ThemeScope::Installed, true)) return;
#endif
        else show_directory(MainView::Themes);
        return;
#endif
    case MainView::Languages:
    case MainView::Themes:
        show_directory(MainView::Sections);
        return;
    case MainView::Sections:
        request_exit();
        return;
    case MainView::Creator:
        return;
    }
}

bool is_back_key(uint32_t key)
{
    return key == LV_KEY_ESC || key == LV_KEY_BACKSPACE;
}

void on_key(lv_event_t* event)
{
    if (lv_event_get_code(event) != LV_EVENT_KEY)
    {
        return;
    }
    const uint32_t key = lv_event_get_key(event);
#if defined(ARDUINO_T_LORA_PAGER)
    if (s_runtime.view == MainView::Detail && pager_pack_key(key))
    {
        lv_event_stop_processing(event);
        lv_event_stop_bubbling(event);
        return;
    }
#endif
#if defined(TRAIL_MATE_THEME_RUNTIME)
#if defined(ARDUINO_T_LORA_PAGER)
    if (pager_theme_toolbar() && pager_theme_key(key))
    {
        lv_event_stop_processing(event);
        lv_event_stop_bubbling(event);
        return;
    }
#endif
    if (s_runtime.view == MainView::Theme && theme_chooser_key(key))
    {
        lv_event_stop_processing(event);
        lv_event_stop_bubbling(event);
        return;
    }
#endif
    if (package_key(lv_event_get_target_obj(event), key))
    {
        lv_event_stop_processing(event);
        lv_event_stop_bubbling(event);
        return;
    }
    if ((key == 't' || key == 'T') && s_runtime.view != MainView::Creator &&
        ::platform::ui::tmap_creation::supported())
    {
        lv_event_stop_processing(event);
        lv_event_stop_bubbling(event);
        open_creator();
        return;
    }
    if ((key == 'm' || key == 'M') && s_runtime.menu.button() &&
        !lv_obj_has_flag(s_runtime.menu.button(), LV_OBJ_FLAG_HIDDEN))
    {
        lv_event_stop_processing(event);
        lv_event_stop_bubbling(event);
        s_runtime.menu.toggle();
        return;
    }
    if (is_back_key(key))
    {
        lv_event_stop_processing(event);
        lv_event_stop_bubbling(event);
        on_back(nullptr);
    }
}

void on_focus_scroll(lv_event_t* event)
{
    if (lv_event_get_code(event) != LV_EVENT_FOCUSED)
    {
        return;
    }

    lv_obj_t* target = lv_event_get_target_obj(event);
    if (target && lv_obj_is_valid(target))
    {
        lv_obj_scroll_to_view(target, LV_ANIM_ON);
    }
}

void add_focusable(lv_obj_t* obj)
{
    if (obj == nullptr || app_g == nullptr)
    {
        return;
    }
    lv_group_add_obj(app_g, obj);
    lv_obj_remove_event_cb(obj, on_key);
    lv_obj_add_event_cb(obj, on_key, LV_EVENT_KEY, nullptr);
}

std::string format_size(std::size_t bytes)
{
    char buffer[32];
    if (bytes >= (1024U * 1024U))
    {
        const unsigned whole = static_cast<unsigned>(bytes / (1024U * 1024U));
        const unsigned tenth =
            static_cast<unsigned>((bytes % (1024U * 1024U)) * 10U / (1024U * 1024U));
        std::snprintf(buffer, sizeof(buffer), "%u.%u MB", whole, tenth);
    }
    else
    {
        std::snprintf(buffer,
                      sizeof(buffer),
                      "%lu KB",
                      static_cast<unsigned long>((bytes + 1023U) / 1024U));
    }
    return buffer;
}

std::string join_values(const std::vector<std::string>& values)
{
    if (values.empty())
    {
        return ::ui::i18n::tr("None");
    }

    std::string joined;
    for (std::size_t i = 0; i < values.size(); ++i)
    {
        if (i > 0)
        {
            joined += ", ";
        }
        joined += values[i];
    }
    return joined;
}

bool is_extension_package(const packs::PackageRecord& package)
{
    return package.package_type.empty() ||
           package.package_type == "installed" ||
           package.package_type == "locale-bundle" ||
           package.package_type == "font-bundle" ||
           package.package_type == "ime-bundle" ||
           package.package_type == "content-bundle" ||
           package.package_type == "input-bundle";
}

bool can_install_or_update(const packs::PackageRecord& package)
{
    return package.compatible_firmware && package.compatible_memory_profile &&
           (!package.installed || package.update_available);
}

const char* primary_action_label(const packs::PackageRecord& package)
{
    if (!package.compatible_firmware || !package.compatible_memory_profile)
    {
        return "Incompatible";
    }
    if (package.update_available)
    {
        return "Update";
    }
    return "Install";
}

std::string compatibility_text(const packs::PackageRecord& package)
{
    if (package.compatible_firmware && package.compatible_memory_profile)
    {
        return ::ui::i18n::tr("Compatible with this device");
    }

    std::vector<std::string> issues;
    if (!package.compatible_memory_profile)
    {
        issues.emplace_back(::ui::i18n::tr("memory profile mismatch"));
    }
    if (!package.compatible_firmware)
    {
        issues.emplace_back(::ui::i18n::format("needs %s", package.min_firmware_version.c_str()));
    }
    return ::ui::i18n::format("Compatibility: %s", join_values(issues).c_str());
}

std::string state_text(const packs::PackageRecord& package)
{
    if (!package.compatible_firmware || !package.compatible_memory_profile)
    {
        return ::ui::i18n::tr("Incompatible");
    }
    if (package.update_available)
    {
        return ::ui::i18n::format("Update available: %s", package.version.c_str());
    }
    if (package.installed)
    {
        return ::ui::i18n::format("Installed: %s", package.installed_record.version.c_str());
    }
    return ::ui::i18n::tr("Available to install");
}

std::string state_badge_text(const packs::PackageRecord& package)
{
    if (!package.compatible_firmware || !package.compatible_memory_profile)
    {
        return ::ui::i18n::tr("Blocked");
    }
    if (package.update_available)
    {
        return ::ui::i18n::tr("Update");
    }
    if (package.installed)
    {
        return ::ui::i18n::tr("Installed");
    }
    return ::ui::i18n::tr("Ready");
}

lv_color_t state_color(const packs::PackageRecord& package)
{
    if (!package.compatible_firmware || !package.compatible_memory_profile)
    {
        return ::ui::theme::error();
    }
    if (package.update_available)
    {
        return ::ui::theme::status_blue();
    }
    if (package.installed)
    {
        return ::ui::theme::status_green();
    }
    return lv_color_hex(::ui::theme::widgets::kAccent);
}

std::string package_counts_text(const packs::PackageRecord& package)
{
    return ::ui::i18n::format("%lu locales  %lu fonts  %lu IME  %s",
                              static_cast<unsigned long>(package.provided_locale_ids.size()),
                              static_cast<unsigned long>(package.provided_font_ids.size()),
                              static_cast<unsigned long>(package.provided_ime_ids.size()),
                              format_size(package.archive_size_bytes).c_str());
}

void update_top_bar_status()
{
    const auto network = platform::ui::network::status();
    if (!network.supported)
    {
        ::ui::widgets::top_bar_set_right_text(s_runtime.top_bar, ::ui::i18n::tr("No network"));
        return;
    }
    if (!network.connected)
    {
        ::ui::widgets::top_bar_set_right_text(s_runtime.top_bar, ::ui::i18n::tr("Offline"));
        return;
    }
    ::ui::widgets::top_bar_set_right_text(s_runtime.top_bar, ::ui::i18n::tr("Online"));
}

void set_header_title(const char* text)
{
    if (s_runtime.title_label == nullptr)
    {
        return;
    }
    if (text == nullptr || text[0] == '\0')
    {
        lv_obj_add_flag(s_runtime.title_label, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(s_runtime.title_label, "");
        return;
    }

    lv_obj_clear_flag(s_runtime.title_label, LV_OBJ_FLAG_HIDDEN);
    ::ui::i18n::set_label_text(s_runtime.title_label, text);
}

void set_status_text(const char* text)
{
    if (s_runtime.status_label == nullptr)
    {
        return;
    }
    ::ui::i18n::set_content_label_text_raw(s_runtime.status_label, text ? text : "");
}

void set_status_text(const std::string& text)
{
    set_status_text(text.c_str());
}

void apply_root_style(lv_obj_t* obj)
{
    if (!obj)
    {
        return;
    }
    lv_obj_set_style_bg_color(obj, lv_color_hex(::ui::theme::widgets::kSurfaceBg), 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
}

void apply_list_item_style(lv_obj_t* item)
{
    if (!item)
    {
        return;
    }
    if (info_card::use_tdeck_layout())
    {
        info_card::apply_item_style(item);
        return;
    }
    widget_styles::apply_list_item(item);
}

void style_detail_card(lv_obj_t* card)
{
    if (!card)
    {
        return;
    }

    lv_obj_set_width(card, LV_PCT(100));
    lv_obj_set_height(card, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(card, lv_color_hex(::ui::theme::widgets::kSurfaceBg), 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(card, 1, 0);
    lv_obj_set_style_border_color(card, lv_color_hex(::ui::theme::widgets::kBorder), 0);
    lv_obj_set_style_radius(card, 10, 0);
    lv_obj_set_style_pad_all(card, 8, 0);
    lv_obj_set_style_pad_row(card, 5, 0);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
    lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);
}

lv_obj_t* create_wrapped_label(lv_obj_t* parent,
                               const std::string& text,
                               lv_color_t color,
                               bool use_title_font = false)
{
    lv_obj_t* label = lv_label_create(parent);
    lv_obj_set_width(label, LV_PCT(100));
    lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_color(label, color, 0);
    if (use_title_font)
    {
        lv_obj_set_style_text_font(label, &lv_font_montserrat_16, 0);
    }
    ::ui::i18n::set_content_label_text_raw(label, text.c_str());
    return label;
}

lv_obj_t* create_section_card(lv_obj_t* parent,
                              const char* title,
                              const std::string& body,
                              lv_color_t body_color = lv_color_hex(::ui::theme::widgets::kTextMuted))
{
    lv_obj_t* card = lv_obj_create(parent);
    style_detail_card(card);

    lv_obj_t* title_label = lv_label_create(card);
    lv_obj_set_width(title_label, LV_PCT(100));
    lv_label_set_long_mode(title_label, LV_LABEL_LONG_WRAP);
    widget_styles::apply_label_primary(title_label);
    ::ui::i18n::set_label_text(title_label, title ? title : "");

    lv_obj_t* body_label = lv_label_create(card);
    lv_obj_set_width(body_label, LV_PCT(100));
    lv_label_set_long_mode(body_label, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_color(body_label, body_color, 0);
    ::ui::i18n::set_content_label_text_raw(body_label, body.c_str());
    return card;
}

lv_obj_t* create_staged_body_panel(lv_obj_t* parent)
{
    if (parent == nullptr)
    {
        return nullptr;
    }

    const auto& profile = ::ui::page_profile::current();
    lv_obj_t* panel = lv_obj_create(parent);
    if (panel == nullptr)
    {
        return nullptr;
    }
    lv_obj_set_width(panel, LV_PCT(100));
    lv_obj_set_height(panel, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(panel, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_width(panel, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(panel, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_row(panel, profile.list_panel_pad_row, LV_PART_MAIN);
    lv_obj_set_flex_flow(panel, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(panel,
                          LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_START);
    lv_obj_clear_flag(panel, LV_OBJ_FLAG_SCROLLABLE);
    return panel;
}

void commit_body_transaction()
{
    if (s_runtime.body_panel == nullptr ||
        s_runtime.body_panel == s_runtime.visible_body_panel)
    {
        return;
    }

    const auto page = s_runtime.view;
    bool directory = page == MainView::Sections || page == MainView::Languages || page == MainView::Themes;
#if defined(ARDUINO_T_LORA_PAGER)
    const bool pack_bar = (page == MainView::List || page == MainView::Detail) && s_runtime.detail_back_btn &&
                          lv_obj_get_parent(lv_obj_get_parent(s_runtime.detail_back_btn)) == s_runtime.root;
    if (pack_bar) directory = true;
#endif
#if defined(TRAIL_MATE_THEME_RUNTIME) && defined(ARDUINO_T_LORA_PAGER)
    if (page == MainView::ThemeDirectory || pager_theme_toolbar()) directory = true;
#endif
    if (directory) lv_obj_add_flag(s_runtime.header_card, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_remove_flag(s_runtime.header_card, LV_OBJ_FLAG_HIDDEN);
    const char* title = page == MainView::Sections ? "Extensions" : page == MainView::Themes ? "Theme"
                                                                                             : "Language packs";
#if defined(ARDUINO_T_LORA_PAGER)
    if (pack_bar)
        title = page == MainView::Detail                       ? "Package Details"
                : s_runtime.filter == PackageFilter::Installed ? "Installed"
                                                               : "Uninstalled";
#endif
#if defined(TRAIL_MATE_THEME_RUNTIME)
    if (page == MainView::Theme) title = "Theme";
#if defined(ARDUINO_T_LORA_PAGER)
    if (page == MainView::ThemeDirectory) title = s_runtime.filter == PackageFilter::Installed ? "Installed" : "Uninstalled";
#endif
    if (auto* button = s_runtime.menu.button())
    {
        bool actions = page == MainView::Theme && s_runtime.primary_action_btn;
#if defined(ARDUINO_T_LORA_PAGER)
        if (pager_theme_toolbar()) actions = false;
#endif
        if (actions) lv_obj_remove_flag(button, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(button, LV_OBJ_FLAG_HIDDEN);
        auto* bar = lv_obj_get_parent(button);
        if (actions || lv_obj_get_child_count(bar) > 1) lv_obj_remove_flag(bar, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(bar, LV_OBJ_FLAG_HIDDEN);
    }
#endif
    ::ui::widgets::top_bar_set_title(s_runtime.top_bar, ::ui::i18n::tr(title));

#if defined(TRAIL_MATE_THEME_RUNTIME) || defined(TRAIL_MATE_LAYOUT_TEST)
    using ::ui::skin::Route;
    auto route = page == MainView::Detail ? Route::ExtensionsDetail : Route::ExtensionsList;
#if defined(TRAIL_MATE_THEME_RUNTIME)
    if (page == MainView::Theme)
    {
        route = Route::ThemeActivate;
        if (s_runtime.theme_btn)
        {
            const auto* item = ::ui::skin::preview();
            if (auto* caption = ::ui::support::item_caption(s_runtime.theme_btn))
                ::ui::i18n::set_label_text(caption, item && !item->valid ? "Recheck" : ::ui::skin::layout_label());
            for (int i = 0; i < 2; ++i)
            {
                auto* step = lv_obj_get_child(s_runtime.menu.content(), i);
                if (item && item->multiple) lv_obj_remove_flag(step, LV_OBJ_FLAG_HIDDEN);
                else lv_obj_add_flag(step, LV_OBJ_FLAG_HIDDEN);
            }
        }
    }
#endif
    const auto plan = ::ui::skin::layout(route);
    // The header and body host survive navigation. Restore the native geometry
    // too when a theme customizes only one of the extension views.
    lv_obj_set_flex_flow(s_runtime.main_panel, plan.reverse() ? LV_FLEX_FLOW_COLUMN_REVERSE : LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(s_runtime.main_panel,
                             plan.native() ? ::ui::page_profile::current().list_panel_pad_row : plan.gap(), 0);
    auto content = plan;
#if defined(TRAIL_MATE_THEME_RUNTIME)
    if (route == Route::ThemeActivate)
    {
        const auto* view = ::ui::skin::preview();
        const bool restore = view ? view->selected : ::ui::skin::next_console();
        content = ::ui::skin::layout(restore ? Route::Restore : Route::Preview);
        if (view && view->can_change_layout() && (content.interaction() || plan.interaction()))
            theme_chooser_bind();
    }
#endif
    if (!plan.native() || !content.native())
    {
        auto* body = s_runtime.body_panel;
        lv_obj_set_style_pad_row(body, content.native() ? plan.gap() : content.gap(), 0);
        if (route == Route::ThemeActivate && s_runtime.primary_action_btn && s_runtime.detail_back_btn)
        {
            auto* confirm = s_runtime.primary_action_btn;
            auto* cancel = s_runtime.detail_back_btn;
            // Native creates Back first. Explicit forms use the contract's
            // confirm/cancel ranks. sync_focus_group still selects Back.
            const bool confirm_first = !plan.native() && plan.rank(2) < plan.rank(3);
            if (content.reverse())
            {
                lv_obj_move_to_index(confirm_first ? confirm : cancel, 0);
                lv_obj_move_to_index(confirm_first ? cancel : confirm, 1);
            }
            else if (confirm_first)
                lv_obj_move_to_index(confirm, lv_obj_get_index(cancel));
            if (plan.columns() == 2)
            {
                // Keep the full-width status on its own row. Leave room for
                // the maximum 8 px gap even on a compact panel.
                lv_obj_set_flex_flow(body, LV_FLEX_FLOW_ROW_WRAP);
                lv_obj_set_flex_align(body, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);
                lv_obj_set_style_pad_column(body, plan.gap(), 0);
                lv_obj_set_width(confirm, LV_PCT(47));
                lv_obj_set_width(cancel, LV_PCT(47));
            }
        }
    }
#endif
#if defined(TRAIL_MATE_THEME_RUNTIME)
    if (s_runtime.view == MainView::Theme && lv_obj_get_user_data(s_runtime.body_panel))
        theme_chooser_paint();
#endif
    lv_obj_clear_flag(s_runtime.body_panel, LV_OBJ_FLAG_HIDDEN);
    if (s_runtime.visible_body_panel != nullptr)
    {
        lv_obj_del(s_runtime.visible_body_panel);
    }
    s_runtime.visible_body_panel = s_runtime.body_panel;
#if defined(ESP_PLATFORM)
    ESP_LOGI(kLogTag, "[UI][Txn] extensions kind=structure visible_clean=0 staging_commit=1");
#endif
}

void clear_body()
{
    if (s_runtime.status_label && lv_obj_has_flag(s_runtime.status_label, LV_OBJ_FLAG_CLICKABLE))
    {
        lv_obj_remove_event_cb(s_runtime.status_label, package_task_cb);
        lv_obj_remove_flag(s_runtime.status_label, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_ext_click_area(s_runtime.status_label, 0);
    }
    s_runtime.detail_back_btn = nullptr;
    s_runtime.primary_action_btn = nullptr;
    s_runtime.uninstall_btn = nullptr;
    s_runtime.connect_btn = nullptr;
    s_runtime.list_buttons.clear();

    if (s_runtime.body_panel != nullptr &&
        s_runtime.body_panel != s_runtime.visible_body_panel)
    {
        // A nested render replaces only the not-yet-visible staging tree.
        // Keep the previous complete view alive until its successor is ready.
        lv_obj_del(s_runtime.body_panel);
        s_runtime.body_panel = s_runtime.visible_body_panel;
    }

    lv_obj_t* staged_panel = create_staged_body_panel(s_runtime.body_host);
    if (staged_panel == nullptr)
    {
#if defined(ESP_PLATFORM)
        ESP_LOGE(kLogTag, "[UI][Txn] extensions kind=structure staging_begin_failed");
#endif
        return;
    }
    lv_obj_add_flag(staged_panel, LV_OBJ_FLAG_HIDDEN);
    s_runtime.body_panel = staged_panel;
}

void sync_focus_group(lv_obj_t* preferred_focus = nullptr)
{
    commit_body_transaction();
    if (app_g == nullptr)
    {
        return;
    }

    lv_group_remove_all_objs(app_g);

    if (s_runtime.menu.is_open())
    {
        auto* panel = s_runtime.menu.content();
        for (uint32_t i = 0; i < lv_obj_get_child_count(panel); ++i)
        {
            auto* button = lv_obj_get_child(panel, i);
            if (!lv_obj_has_flag(button, LV_OBJ_FLAG_HIDDEN)) add_focusable(button);
        }
        set_default_group(app_g);
        return;
    }

    if (s_runtime.top_bar.back_btn != nullptr)
    {
        add_focusable(s_runtime.top_bar.back_btn);
    }
    if (auto* button = s_runtime.menu.button(); button && !lv_obj_has_flag(button, LV_OBJ_FLAG_HIDDEN))
        add_focusable(button);
    if (s_runtime.detail_back_btn != nullptr)
    {
        add_focusable(s_runtime.detail_back_btn);
    }
    for (lv_obj_t* btn : s_runtime.list_buttons)
    {
        if (btn != nullptr)
        {
            add_focusable(btn);
        }
    }
    if (s_runtime.primary_action_btn != nullptr)
    {
        add_focusable(s_runtime.primary_action_btn);
    }
    if (s_runtime.uninstall_btn != nullptr)
    {
        add_focusable(s_runtime.uninstall_btn);
    }
    if (s_runtime.connect_btn != nullptr)
    {
        add_focusable(s_runtime.connect_btn);
    }

    if (preferred_focus != nullptr && lv_obj_is_valid(preferred_focus))
    {
        lv_group_focus_obj(preferred_focus);
    }
    else if (!s_runtime.list_buttons.empty())
    {
        for (auto* row : s_runtime.list_buttons)
        {
            if (lv_obj_has_flag(row, LV_OBJ_FLAG_HIDDEN)) continue;
            lv_group_focus_obj(row);
            break;
        }
    }
    else if (s_runtime.top_bar.back_btn != nullptr)
    {
        lv_group_focus_obj(s_runtime.top_bar.back_btn);
    }

    set_default_group(app_g);
    lv_group_set_editing(app_g, false);
}

void rebuild_filtered_indices()
{
    s_runtime.filtered_indices.clear();
    for (std::size_t i = 0; i < s_runtime.packages.size(); ++i)
    {
        const packs::PackageRecord& package = s_runtime.packages[i];
        if (!is_extension_package(package))
        {
            continue;
        }

        const bool include =
            s_runtime.filter == PackageFilter::Installed ? package.installed
                                                         : !package.installed;
        if (include)
        {
            s_runtime.filtered_indices.push_back(i);
        }
    }
}

std::size_t find_package_index(const std::string& id)
{
    if (id.empty())
    {
        return kInvalidIndex;
    }

    for (std::size_t i = 0; i < s_runtime.packages.size(); ++i)
    {
        if (s_runtime.packages[i].id == id)
        {
            return i;
        }
    }
    return kInvalidIndex;
}

packs::PackageRecord make_offline_installed_package(
    const packs::InstalledPackageRecord& installed)
{
    packs::PackageRecord package{};
    package.id = installed.id;
    package.package_type = "installed";
    package.version = installed.version;
    package.display_name = installed.id.empty() ? ::ui::i18n::tr("Installed package")
                                                : installed.id;
    package.summary = ::ui::i18n::tr("Installed locally");
    package.description =
        ::ui::i18n::tr("Remote catalog is unavailable. Connect Wi-Fi to view package details and updates.");
    package.installed = true;
    package.installed_record = installed;
    package.archive_sha256 = installed.archive_sha256;
    package.compatible_firmware = true;
    package.compatible_memory_profile = true;
    return package;
}

bool load_catalog(std::string& out_error)
{
    out_error.clear();
    s_runtime.packages.clear();
    s_runtime.remote_catalog_loaded = false;
    s_runtime.catalog_error.clear();

    std::vector<packs::InstalledPackageRecord> installed;
    std::string installed_error;
    const bool installed_loaded = packs::load_installed_packages(installed, installed_error);

    std::vector<packs::PackageRecord> remote_packages;
    std::string remote_error;
    if (packs::fetch_catalog(remote_packages, remote_error))
    {
        s_runtime.packages = std::move(remote_packages);
        s_runtime.remote_catalog_loaded = true;
        return true;
    }

    s_runtime.catalog_error = remote_error;
    if (!installed_loaded)
    {
        out_error = installed_error.empty() ? remote_error : installed_error;
        return false;
    }

    s_runtime.packages.reserve(installed.size());
    for (const auto& record : installed)
    {
        if (!record.id.empty())
        {
            s_runtime.packages.push_back(make_offline_installed_package(record));
        }
    }
    std::sort(s_runtime.packages.begin(),
              s_runtime.packages.end(),
              [](const packs::PackageRecord& lhs, const packs::PackageRecord& rhs)
              {
                  return lhs.display_name < rhs.display_name;
              });
    return true;
}

void show_list_view();
void render_current_view();
void refresh_catalog_and_render();

void set_install_action_buttons_disabled(bool busy)
{
    if (!s_runtime.primary_action_btn && !s_runtime.uninstall_btn) return;
    const auto index = find_package_index(s_runtime.selected_package_id);
    const auto* package = index == kInvalidIndex ? nullptr : &s_runtime.packages[index];
    auto update = [](lv_obj_t* button, bool enabled)
    {
        if (!button) return;
        if (enabled) lv_obj_clear_state(button, LV_STATE_DISABLED);
        else lv_obj_add_state(button, LV_STATE_DISABLED);
    };
    update(s_runtime.primary_action_btn, !busy && s_runtime.install_timer && package && can_install_or_update(*package));
    update(s_runtime.uninstall_btn, !busy && package && package->installed);
}

void mark_package_installed(const std::string& package_id)
{
    const std::size_t package_index = find_package_index(package_id);
    if (package_index == kInvalidIndex)
    {
        return;
    }

    packs::PackageRecord& package = s_runtime.packages[package_index];
    package.installed = true;
    package.update_available = false;
    package.installed_record.id = package.id;
    package.installed_record.version = package.version;
    package.installed_record.archive_sha256 = package.archive_sha256;
}

void sync_install_ui(bool notify_completion)
{
    const packs::PackageInstallStatus status = packs::install_status();
    if (status.busy)
    {
        const char* title = status.message.empty()
                                ? ::ui::i18n::tr("Installing package...")
                                : status.message.c_str();
        const char* detail = !status.detail.empty()
                                 ? status.detail.c_str()
                                 : (status.package_id.empty() ? nullptr : status.package_id.c_str());
        namespace foreground = ::ui::widgets::foreground_operation;
        foreground::publish(
            foreground::make_snapshot(foreground::Slot::PackageInstall,
                                      foreground::Policy::Overlay,
                                      foreground::Priority::Foreground,
                                      title,
                                      detail,
                                      status.progress_percent));
        set_status_text(title);
        if (!s_runtime.install_was_busy) set_install_action_buttons_disabled(true);
    }
    else
    {
        ::ui::widgets::foreground_operation::clear(
            ::ui::widgets::foreground_operation::Slot::PackageInstall);
        if (s_runtime.install_was_busy) set_install_action_buttons_disabled(false);
    }

    if (notify_completion && s_runtime.install_was_busy && !status.busy)
    {
        if (status.phase == packs::PackageInstallPhase::Succeeded)
        {
            ::ui::i18n::reload_language();
            ::ui::feedback::show_notice(::ui::i18n::tr("Package installed"), 2000);
            if (!status.package_id.empty())
            {
                mark_package_installed(status.package_id);
                s_runtime.selected_package_id = status.package_id;
            }
            if (s_runtime.view == MainView::List || s_runtime.view == MainView::Detail)
            {
                s_runtime.filter = PackageFilter::Installed;
                package_pin(kInvalidIndex);
                s_runtime.view = MainView::Detail;
                render_current_view();
            }
#if defined(ESP_PLATFORM)
            ESP_LOGI(kLogTag,
                     "[UI][Txn] extensions install_complete package=%s full_app_rebuild=0",
                     status.package_id.empty() ? "<none>" : status.package_id.c_str());
#endif
        }
        else if (status.phase == packs::PackageInstallPhase::Failed)
        {
            const std::string error = status.message.empty()
                                          ? std::string(::ui::i18n::tr("Install package failed"))
                                          : status.message;
            set_status_text(error);
            ::ui::feedback::show_notice(error.c_str(), 3000);
        }
    }

    s_runtime.install_was_busy = status.busy;
}

void install_timer_cb(lv_timer_t* /*timer*/)
{
#if defined(TRAIL_MATE_THEME_RUNTIME)
#if defined(ARDUINO_T_LORA_PAGER)
    if (s_runtime.view == MainView::ThemeDirectory)
    {
        auto* list = static_cast<const ::ui::skin::PagerThemeDirectory*>(lv_obj_get_user_data(s_runtime.body_panel));
        if (list && (!app_g || lv_group_get_default() == app_g) && ::ui::skin::theme_directory_stale(*list))
            show_theme_directory(s_runtime.filter == PackageFilter::Installed, false);
        return;
    }
#endif
    if (s_runtime.view == MainView::Theme)
    {
        // Poll only the media session, not the files. Never rebind the
        // reviewed action while the user is navigating an open popup.
        if (!s_runtime.menu.is_open() && (!app_g || lv_group_get_default() == app_g) && ::ui::skin::preview_stale())
        {
            ::ui::skin::browse(0);
            show_theme(nullptr);
        }
        return;
    }
#endif
    if (s_runtime.view == MainView::Creator || s_runtime.menu.is_open() ||
        (app_g && lv_group_get_default() != app_g)) return;
    if (s_runtime.view != MainView::List && s_runtime.view != MainView::Detail)
    {
        // Navigation is independent of package service updates.
        if (s_runtime.install_was_busy) sync_install_ui(true);
        return;
    }
    auto* selected = app_g ? lv_group_get_focused(app_g) : nullptr;
    const bool keep_selection = selected && selected == s_runtime.top_bar.back_btn;
    sync_install_ui(true);
    const auto catalog = packs::catalog_status();
    if (catalog.revision != s_runtime.catalog_revision && !s_runtime.install_was_busy)
    {
        s_runtime.catalog_revision = catalog.revision;
        refresh_catalog_and_render();
    }
    if (keep_selection && app_g && lv_obj_is_valid(selected) && lv_group_get_focused(app_g) != selected)
        sync_focus_group(selected);
}

void on_package_clicked(lv_event_t* event)
{
    const uintptr_t raw_index = reinterpret_cast<uintptr_t>(lv_event_get_user_data(event));
    if (s_runtime.view != MainView::List || raw_index == 0U)
    {
        return;
    }

    const std::size_t package_index = static_cast<std::size_t>(raw_index - 1U);
    if (package_index >= s_runtime.packages.size())
    {
        return;
    }

    s_runtime.selected_package_id = s_runtime.packages[package_index].id;
    s_runtime.view = MainView::Detail;
    refresh_catalog_and_render();
}

void on_detail_back_clicked(lv_event_t* event)
{
    if (lv_event_get_target(event) == s_runtime.detail_back_btn) on_back(nullptr);
}

void on_primary_action_clicked(lv_event_t* event)
{
    if (lv_event_get_target(event) != s_runtime.primary_action_btn || s_runtime.install_was_busy) return;
    const auto index = find_package_index(s_runtime.selected_package_id);
    if (index == kInvalidIndex) return;
    const auto& package = s_runtime.packages[index];
    if (!s_runtime.install_timer || !can_install_or_update(package)) return;
    std::string error;
    if (!packs::start_install_package(package, error))
    {
        set_status_text(error);
        ::ui::feedback::show_notice(error.c_str(), 3000);
        sync_install_ui(false);
        return;
    }

    s_runtime.install_was_busy = true;
    set_install_action_buttons_disabled(true);
    sync_install_ui(true);
}

void on_uninstall_clicked(lv_event_t* event)
{
    if (lv_event_get_target(event) != s_runtime.uninstall_btn || s_runtime.install_was_busy) return;
    const auto index = find_package_index(s_runtime.selected_package_id);
    if (index == kInvalidIndex) return;
    const auto& package = s_runtime.packages[index];
    if (!package.installed) return;
    std::string error;
    set_status_text(::ui::i18n::tr("Uninstalling package..."));
    if (!packs::uninstall_package(package, error))
    {
        set_status_text(error);
        ::ui::feedback::show_notice(error.c_str(), 3000);
        return;
    }

    ::ui::i18n::reload_language();
    ::ui::feedback::show_notice(::ui::i18n::tr("Package uninstalled"), 2000);
    s_runtime.selected_package_id = package.id;
    s_runtime.view = MainView::Detail;
    refresh_catalog_and_render();
    ui_request_rebuild_active_app();
}

lv_obj_t* create_action_button(lv_obj_t* parent,
                               const char* label,
                               lv_event_cb_t handler,
                               void* user_data,
                               bool enabled)
{
    lv_obj_t* button = lv_btn_create(parent);
    lv_obj_set_width(button, LV_PCT(100));
    lv_obj_set_height(button, ::ui::page_profile::resolve_control_button_height());
    page_layout::make_non_scrollable(button);
    widget_styles::apply_btn_basic(button);
    lv_obj_add_event_cb(button, handler, LV_EVENT_CLICKED, user_data);
    lv_obj_add_event_cb(button, on_focus_scroll, LV_EVENT_FOCUSED, nullptr);
    if (!enabled)
    {
        lv_obj_add_state(button, LV_STATE_DISABLED);
    }

    lv_obj_t* text = lv_label_create(button);
    ::ui::i18n::set_label_text(text, label ? label : "");
    lv_obj_center(text);
    return button;
}

bool wifi_has_saved_credentials(platform::ui::wifi::Config& out_config)
{
    if (!platform::ui::wifi::load_config(out_config))
    {
        return false;
    }
    return out_config.ssid[0] != '\0';
}

void on_connect_wifi_clicked(lv_event_t* event)
{
    (void)event;
    if (!platform::ui::wifi::is_supported())
    {
        const char* text = ::ui::i18n::tr("Wi-Fi unsupported");
        set_status_text(text);
        ::ui::feedback::show_notice(text, 3000);
        return;
    }

    platform::ui::wifi::Config config{};
    if (!wifi_has_saved_credentials(config))
    {
        const char* text = ::ui::i18n::tr("Configure Wi-Fi in Settings first");
        set_status_text(text);
        ::ui::feedback::show_notice(text, 3500);
        return;
    }

    config.enabled = true;
    (void)platform::ui::wifi::save_config(config);
    if (!platform::ui::wifi::apply_enabled(true) ||
        !platform::ui::wifi::connect(&config))
    {
        const platform::ui::wifi::Status wifi = platform::ui::wifi::status();
        const char* text = wifi.message[0] ? wifi.message : ::ui::i18n::tr("Wi-Fi connect failed");
        set_status_text(text);
        ::ui::feedback::show_notice(text, 3500);
        update_top_bar_status();
        return;
    }

    const platform::ui::wifi::Status wifi = platform::ui::wifi::status();
    if (wifi.connected)
    {
        packs::request_catalog_refresh();
        ::ui::feedback::show_notice(::ui::i18n::tr("Wi-Fi connected"), 2000);
        refresh_catalog_and_render();
        return;
    }

    const char* text =
        wifi.message[0] ? wifi.message : ::ui::i18n::tr("Wi-Fi connecting");
    set_status_text(text);
    ::ui::feedback::show_notice(text, 2500);
    update_top_bar_status();
}

#if defined(ARDUINO_T_LORA_PAGER)
#include "pager_language_packs.inc"
#endif

void show_message_body(const char* text)
{
    clear_body();
    set_header_title(nullptr);

    lv_obj_t* card = lv_obj_create(s_runtime.body_panel);
    style_detail_card(card);

    lv_obj_t* label = lv_label_create(card);
    lv_obj_set_width(label, LV_PCT(100));
    lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(::ui::theme::widgets::kTextMuted), 0);
    ::ui::i18n::set_content_label_text_raw(label, text ? text : "");
}

void show_uninstalled_offline_body()
{
    clear_body();
    set_header_title("Uninstalled");

    if (platform::ui::network::status().connected)
    {
        const char* text = s_runtime.catalog_error.empty() ? "Package catalog unavailable" : s_runtime.catalog_error.c_str();
        set_status_text(text);
        show_message_body(text);
        set_header_title("Uninstalled");
#if defined(ARDUINO_T_LORA_PAGER)
        if (pager_language_list()) pager_pack_bar();
#endif
        sync_focus_group();
        update_top_bar_status();
        return;
    }

    const platform::ui::wifi::Status wifi = platform::ui::wifi::status();
    platform::ui::wifi::Config saved_wifi{};
    const bool has_saved_credentials = wifi_has_saved_credentials(saved_wifi);
    const char* text = nullptr;
    if (!wifi.supported)
    {
        text = ::ui::i18n::tr("Wi-Fi unsupported on this device");
    }
    else if (!has_saved_credentials)
    {
        text = ::ui::i18n::tr("Configure Wi-Fi in Settings first");
    }
    else
    {
        text = ::ui::i18n::tr("Connect Wi-Fi to browse uninstalled packages");
    }
    set_status_text(text);

    lv_obj_t* card = lv_obj_create(s_runtime.body_panel);
    style_detail_card(card);
    create_wrapped_label(card,
                         s_runtime.catalog_error.empty()
                             ? std::string(text)
                             : s_runtime.catalog_error,
                         lv_color_hex(::ui::theme::widgets::kTextMuted));

#if defined(ARDUINO_T_LORA_PAGER)
    if (pager_language_list())
    {
        auto* bar = pager_pack_bar();
        if (wifi.supported)
            s_runtime.connect_btn = ::ui::components::bottom_bar::add_button(bar, "Connect Wi-Fi", on_connect_wifi_clicked);
        sync_focus_group(s_runtime.connect_btn);
        return;
    }
#endif
    if (wifi.supported)
    {
        s_runtime.connect_btn =
            create_action_button(card, "Connect Wi-Fi", on_connect_wifi_clicked, nullptr, true);
    }
    sync_focus_group(s_runtime.connect_btn);
}

void create_package_list_item(const packs::PackageRecord& package, std::size_t package_index)
{
    const auto& profile = ::ui::page_profile::current();

    lv_obj_t* item = lv_btn_create(s_runtime.body_panel);
    lv_obj_set_width(item, LV_PCT(100));
    lv_obj_add_event_cb(item,
                        on_package_clicked,
                        LV_EVENT_CLICKED,
                        reinterpret_cast<void*>(static_cast<uintptr_t>(package_index + 1U)));
    lv_obj_add_event_cb(item, on_focus_scroll, LV_EVENT_FOCUSED, nullptr);
    apply_list_item_style(item);

#if defined(ARDUINO_T_LORA_PAGER)
    if (pager_language_list())
    {
        pager_pack_row(item, package);
        s_runtime.list_buttons.push_back(item);
        return;
    }
#endif
    if (directory_mode() != DirectoryMode::Original)
        directory_item(item, package, directory_mode());
    else if (info_card::use_tdeck_layout())
    {
        info_card::configure_item(item, profile.list_item_height);
        info_card::ContentOptions options{};
        options.header_meta = true;
        options.body_meta = true;
        const auto slots = info_card::create_content(item, options);

        ::ui::i18n::set_content_label_text_raw(slots.header_main_label, package.display_name.c_str());
        widget_styles::apply_label_primary(slots.header_main_label);

        ::ui::i18n::set_content_label_text_raw(slots.header_meta_label, state_badge_text(package).c_str());
        widget_styles::apply_label_primary(slots.header_meta_label);

        ::ui::i18n::set_content_label_text_raw(slots.body_main_label, package.summary.c_str());
        widget_styles::apply_label_muted(slots.body_main_label);

        const std::string detail = package_counts_text(package);
        ::ui::i18n::set_content_label_text_raw(slots.body_meta_label, detail.c_str());
        lv_obj_set_style_text_color(slots.body_meta_label, state_color(package), 0);
    }
    else
    {
        lv_obj_set_height(item, LV_SIZE_CONTENT);
        lv_obj_set_style_pad_all(item, 8, 0);
        lv_obj_set_style_pad_row(item, 4, 0);
        lv_obj_set_flex_flow(item, LV_FLEX_FLOW_COLUMN);
        lv_obj_clear_flag(item, LV_OBJ_FLAG_SCROLLABLE);

        create_wrapped_label(item,
                             package.display_name,
                             lv_color_hex(::ui::theme::widgets::kTextPrimary),
                             true);
        create_wrapped_label(item, state_badge_text(package), state_color(package));
        create_wrapped_label(item,
                             package.summary,
                             lv_color_hex(::ui::theme::widgets::kTextMuted));

        const std::string detail = package_counts_text(package);
        create_wrapped_label(item,
                             detail,
                             (!package.compatible_firmware || !package.compatible_memory_profile)
                                 ? ::ui::theme::error()
                                 : lv_color_hex(::ui::theme::widgets::kTextMuted));
    }

    s_runtime.list_buttons.push_back(item);
}

void render_list_view()
{
    clear_body();
    set_header_title(nullptr);

    if (s_runtime.filtered_indices.empty())
    {
        package_pin(kInvalidIndex);
        if (s_runtime.filter == PackageFilter::Uninstalled && !s_runtime.remote_catalog_loaded)
        {
            show_uninstalled_offline_body();
            return;
        }

        const char* empty_text =
            s_runtime.filter == PackageFilter::Installed
                ? ::ui::i18n::tr("No installed packages")
                : ::ui::i18n::tr("No uninstalled packages");
        set_status_text(::ui::i18n::tr(s_runtime.filter == PackageFilter::Installed ? "Installed" : "Uninstalled"));
        show_message_body(empty_text);
#if defined(ARDUINO_T_LORA_PAGER)
        if (pager_language_list()) pager_pack_bar();
#endif
        sync_focus_group();
        return;
    }

    set_status_text(::ui::i18n::format(
        s_runtime.filter == PackageFilter::Installed ? "Installed packages: %lu"
                                                     : "Uninstalled packages: %lu",
        static_cast<unsigned long>(s_runtime.filtered_indices.size())));

    const auto mode = directory_mode();
    if (mode == DirectoryMode::Tiles)
    {
        lv_obj_set_flex_flow(s_runtime.body_panel, LV_FLEX_FLOW_ROW_WRAP);
        lv_obj_set_style_pad_column(s_runtime.body_panel, 3, 0);
        lv_obj_set_flex_align(s_runtime.body_panel, LV_FLEX_ALIGN_SPACE_BETWEEN,
                              LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    }
    lv_obj_t* restored = nullptr;
    for (std::size_t index : s_runtime.filtered_indices)
    {
        create_package_list_item(s_runtime.packages[index], index);
        if (s_runtime.packages[index].id == s_runtime.selected_package_id)
            restored = s_runtime.list_buttons.back();
    }
    if (mode != DirectoryMode::Original)
    {
        auto* command = s_runtime.status_label;
        lv_obj_add_flag(command, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_ext_click_area(command, 5);
        lv_obj_add_event_cb(command, package_task_cb, LV_EVENT_CLICKED, nullptr);
        const auto anchor = package_anchor();
        if (anchor == kInvalidIndex)
            package_task_label(mode);
        else
        {
            package_apply(mode, anchor, false);
            if (!restored || lv_obj_has_flag(restored, LV_OBJ_FLAG_HIDDEN))
            {
                auto& indices = s_runtime.filtered_indices;
                const auto it = std::find(indices.begin(), indices.end(), anchor);
                if (it != indices.end()) restored = s_runtime.list_buttons[it - indices.begin()];
            }
        }
    }

#if defined(ARDUINO_T_LORA_PAGER)
    if (pager_language_list())
    {
        pager_pack_bar(lv_label_get_text(s_runtime.status_label));
        if (!restored) restored = s_runtime.list_buttons.front();
        sync_focus_group(restored);
        lv_obj_scroll_to_view(restored, LV_ANIM_OFF);
        return;
    }
#endif
    sync_focus_group(restored);
}

void render_detail_view(std::size_t package_index)
{
    if (package_index >= s_runtime.packages.size())
    {
        show_list_view();
        return;
    }

    const packs::PackageRecord& package = s_runtime.packages[package_index];
    clear_body();
    const auto mode = detail_mode();
    const bool custom = mode != DetailMode::Original;
    set_header_title(custom ? nullptr : "Package Details");
    set_status_text(state_text(package));

    auto* reader = custom ? lv_obj_create(s_runtime.body_panel) : s_runtime.body_panel;
    if (custom)
    {
        lv_obj_set_user_data(s_runtime.body_panel, reader);
        style_detail_card(reader);
        set_status_text(package.display_name + "   /   " + state_text(package));
    }
    lv_obj_t* hero = lv_obj_create(reader);
    style_detail_card(hero);
    const auto title = custom
                           ? (mode == DetailMode::Pages ? ::ui::i18n::tr("Package Details") : package.version)
                           : ::ui::i18n::format("%s  %s", package.display_name.c_str(), package.version.c_str());
    create_wrapped_label(hero, title, lv_color_hex(::ui::theme::widgets::kTextPrimary), !custom);
    if (!custom || mode == DetailMode::Pages)
        create_wrapped_label(hero, custom ? package.version : state_text(package), state_color(package));
    create_wrapped_label(hero, package.summary, lv_color_hex(::ui::theme::widgets::kTextMuted));

    bool docked = false;
    lv_obj_t* actions = nullptr;
#if defined(ARDUINO_T_LORA_PAGER)
    docked = pager_language_detail();
    if (docked) actions = pager_pack_actions();
#endif
    if (!actions)
    {
        actions = lv_obj_create(s_runtime.body_panel);
        style_detail_card(actions);
    }
    const auto action = [&](const char* label, lv_event_cb_t handler, bool enabled)
    {
        if (!docked) return create_action_button(actions, label, handler, nullptr, enabled);
        auto* button = ::ui::components::bottom_bar::add_button(actions, label, handler);
        if (!enabled) lv_obj_add_state(button, LV_STATE_DISABLED);
        return button;
    };
    if (!docked) s_runtime.detail_back_btn = action("Back to list", on_detail_back_clicked, true);

    if (can_install_or_update(package) || !package.compatible_firmware ||
        !package.compatible_memory_profile)
    {
        s_runtime.primary_action_btn = action(primary_action_label(package), on_primary_action_clicked,
                                              s_runtime.install_timer && !s_runtime.install_was_busy && can_install_or_update(package));
    }

    if (package.installed)
    {
        s_runtime.uninstall_btn = action("Uninstall", on_uninstall_clicked, !s_runtime.install_was_busy);
    }

    if (!package.description.empty())
    {
        create_section_card(reader,
                            "About",
                            package.description,
                            lv_color_hex(::ui::theme::widgets::kTextMuted));
    }

    std::string details = ::ui::i18n::format("Archive: %s\nExtra font RAM: %s\nProfiles: %s\n%s",
                                             format_size(package.archive_size_bytes).c_str(),
                                             format_size(package.estimated_unique_font_ram_bytes).c_str(),
                                             join_values(package.supported_memory_profiles).c_str(),
                                             compatibility_text(package).c_str());
    create_section_card(reader,
                        "Package Info",
                        details,
                        package.compatible_firmware && package.compatible_memory_profile
                            ? lv_color_hex(::ui::theme::widgets::kTextMuted)
                            : ::ui::theme::error());

    std::string contents = ::ui::i18n::format("Locales: %s\nFonts: %s\nIME: %s",
                                              join_values(package.provided_locale_ids).c_str(),
                                              join_values(package.provided_font_ids).c_str(),
                                              join_values(package.provided_ime_ids).c_str());
    create_section_card(reader, "Contents", contents);

    std::string source = ::ui::i18n::format("Author: %s\nHomepage: %s",
                                            package.author.empty() ? ::ui::i18n::tr("Unknown")
                                                                   : package.author.c_str(),
                                            package.homepage.empty() ? "-" : package.homepage.c_str());
    create_section_card(reader, "Source", source);

    if (custom)
    {
        reader_geometry(reader, actions, mode);
        sync_focus_group(s_runtime.detail_back_btn);
        if (mode != DetailMode::Pages)
        {
            lv_obj_update_layout(reader);
            const int line = lv_obj_get_style_text_font(reader, LV_PART_MAIN)->line_height + 2;
            const int height = lv_obj_get_height(reader);
            if (height >= line) lv_obj_set_style_max_height(reader, height - height % line, 0);
        }
        return;
    }

    if (docked)
    {
        sync_focus_group(s_runtime.detail_back_btn);
        lv_obj_scroll_to_y(s_runtime.body_host, 0, LV_ANIM_OFF);
        return;
    }
    lv_obj_t* preferred = s_runtime.primary_action_btn ? s_runtime.primary_action_btn
                                                       : (s_runtime.uninstall_btn ? s_runtime.uninstall_btn
                                                                                  : s_runtime.detail_back_btn);
    sync_focus_group(preferred);
}

void render_current_view()
{
    update_top_bar_status();
    rebuild_filtered_indices();

    if (s_runtime.filtered_indices.empty())
    {
        s_runtime.view = MainView::List;
        render_list_view();
        return;
    }

    if (s_runtime.view == MainView::Detail)
    {
        const std::size_t selected_index = find_package_index(s_runtime.selected_package_id);
        const auto& indices = s_runtime.filtered_indices;
        if (std::find(indices.begin(), indices.end(), selected_index) != indices.end())
        {
            render_detail_view(selected_index);
            return;
        }

        s_runtime.view = MainView::List;
        s_runtime.selected_package_id.clear();
    }

    render_list_view();
}

void refresh_catalog_and_render()
{
    update_top_bar_status();

    // load_catalog discards every old record. Move only the saved ID out of
    // that storage, and never trust a former array position in the new list.
    const auto anchor = package_anchor();
    std::string saved_id;
    const char* saved_kind = nullptr;
    if (anchor != kInvalidIndex)
    {
        auto& package = s_runtime.packages[anchor];
        saved_kind = package_kind(package);
        saved_id = std::move(package.id);
    }
    package_pin(kInvalidIndex);
    std::string error;
    if (!load_catalog(error))
    {
        s_runtime.view = MainView::List;
        set_status_text(error);
        show_message_body(error.c_str());
        sync_focus_group();
        return;
    }

    if (!saved_id.empty())
    {
        const auto found = find_package_index(saved_id);
        if (package_eligible(found) && !std::strcmp(saved_kind, package_kind(s_runtime.packages[found])))
            package_pin(found);
    }
    render_current_view();
}

void show_list_view()
{
    s_runtime.view = MainView::List;
    render_current_view();
}

#if defined(TRAIL_MATE_THEME_RUNTIME)
void on_theme_apply(lv_event_t* event)
{
    if (s_runtime.view != MainView::Theme || s_runtime.menu.is_open() ||
        lv_event_get_target(event) != s_runtime.primary_action_btn)
        return;
    const auto* item = ::ui::skin::preview();
    const bool manage = item && (item->confirming || (item->valid && item->offered));
    show_theme(manage ? ::ui::skin::manage() : ::ui::skin::toggle());
}

void on_theme_remove(lv_event_t* event)
{
    const auto* item = ::ui::skin::preview();
    if (s_runtime.view != MainView::Theme || s_runtime.menu.is_open() ||
        lv_event_get_target(event) != s_runtime.uninstall_btn || !item || !item->removable() || item->confirming)
        return;
    show_theme(::ui::skin::manage());
}

void on_theme_cancel(lv_event_t* event)
{
    if (s_runtime.view != MainView::Theme || s_runtime.menu.is_open() ||
        lv_event_get_target(event) != s_runtime.detail_back_btn)
        return;
    ::ui::skin::browse(2);
    show_theme(nullptr);
}

#if defined(ARDUINO_T_LORA_PAGER)
#include "pager_theme_preview.inc"
#endif

void show_theme(const char* result)
{
    s_runtime.view = MainView::Theme;
    clear_body();
    auto* body = s_runtime.body_panel;
    if (const auto* item = ::ui::skin::preview())
    {
#if defined(ARDUINO_T_LORA_PAGER)
        if (item->valid && item->scope != ::ui::skin::ThemeScope::All &&
            ::ui::skin::layout(::ui::skin::Route::ThemeActivate).native() &&
            ::ui::skin::layout(item->selected ? ::ui::skin::Route::Restore : ::ui::skin::Route::Preview).native())
        {
            show_pager_theme(*item, result, false);
            return;
        }
#endif
        // Release identifiers and versions are user data. Translate only
        // the surrounding labels and the built-in fallback name.
        const auto identity = [](const char* value)
        { return std::strcmp(value, "Default") == 0 || std::strcmp(value, "Theme unavailable") == 0 ? ::ui::i18n::tr(value) : value; };
        set_header_title(::ui::i18n::format("Active: %s", identity(item->active)).c_str());
        if (result) set_status_text(::ui::i18n::tr(result));
#if defined(TRAIL_MATE_CARDPUTER_ZERO_LINUX)
        // Keep the locked-release instruction in the visible header. The
        // 170 px display cannot fit a third paragraph under every layout.
        else if (item->valid && item->locked && !item->confirming)
            set_status_text(::ui::i18n::tr("To uninstall, use Default and restart."));
#endif
        else if (item->valid)
        {
            const auto* status = ::ui::i18n::tr(item->offered ? "Available to install" : item->previous ? "Previous"
                                                                                                        : "Installed");
            if (item->columns && item->rows)
                set_status_text(::ui::i18n::format("%s | %ux%u | %u routes", status, unsigned(item->columns), unsigned(item->rows), unsigned(item->routes)).c_str());
            else
                set_status_text(::ui::i18n::format("%s | Native layout | %u routes", status, unsigned(item->routes)).c_str());
        }
        else set_status_text(item->verification_failed ? ::ui::i18n::tr("Verification failed") : ::ui::i18n::tr("Theme unavailable"));
        const char* release = item->release;
        if (std::strcmp(release, "SD unavailable") == 0 || std::strcmp(release, "No compatible themes") == 0)
            release = ::ui::i18n::tr(release);
        create_wrapped_label(body, ::ui::i18n::format("%s\nNext: %s", release, identity(item->next)).c_str(), lv_color_hex(::ui::theme::widgets::kTextPrimary));
#if !defined(TRAIL_MATE_CARDPUTER_ZERO_LINUX)
        if (item->valid && item->locked && !item->confirming)
            create_wrapped_label(body, ::ui::i18n::tr("To uninstall, use Default and restart."), lv_color_hex(::ui::theme::widgets::kTextPrimary));
#endif
    }
    else
    {
        const auto choice = [](bool grid, bool term)
        { return grid ? ::ui::i18n::tr("Term Grid") : term ? ::ui::i18n::tr("Term List")
                                                           : ::ui::i18n::tr("Default"); };
        set_header_title(::ui::i18n::format("Active theme: %s", choice(::ui::skin::alternate(), ::ui::skin::console())).c_str());
        set_status_text(result ? ::ui::i18n::tr(result) : ::ui::i18n::tr("Changes take effect on restart."));
        create_wrapped_label(body, ::ui::i18n::format("Next boot: %s  |  Menu: layout", choice(::ui::skin::next_alternate(), ::ui::skin::next_console())).c_str(), lv_color_hex(::ui::theme::widgets::kTextPrimary));
    }
    const auto* view = ::ui::skin::preview();
    const bool confirm = view && view->confirming;
    s_runtime.detail_back_btn = create_action_button(body, confirm ? "Cancel" : "Back", confirm ? on_theme_cancel : on_detail_back_clicked, nullptr, true);
    s_runtime.primary_action_btn = create_action_button(body, ::ui::skin::selection_label(), on_theme_apply, nullptr, true);
    if (view && !confirm && view->removable())
        s_runtime.uninstall_btn = create_action_button(body, "Uninstall", on_theme_remove, nullptr, true);
#if defined(TRAIL_MATE_CARDPUTER_ZERO_LINUX)
    // The 170 px display has room for one action row below the release
    // summary. Do not override author-provided activation or preview layouts.
    using ::ui::skin::Route;
    const bool compact = !view || !view->can_change_layout() ||
                         (::ui::skin::layout(Route::ThemeActivate).native() &&
                          ::ui::skin::layout(view->selected ? Route::Restore : Route::Preview).native());
    if (compact)
    {
        lv_obj_set_flex_flow(body, LV_FLEX_FLOW_ROW_WRAP);
        lv_obj_set_flex_align(body, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);
        lv_obj_set_style_pad_column(body, 4, 0);
        lv_obj_set_style_pad_row(body, 1, 0);
    }
    for (auto* button : {s_runtime.detail_back_btn, s_runtime.primary_action_btn, s_runtime.uninstall_btn})
    {
        if (!button) continue;
        lv_obj_set_height(button, 20);
        if (compact) lv_obj_set_width(button, LV_PCT(s_runtime.uninstall_btn ? 32 : 49));
    }
#endif
    sync_focus_group(s_runtime.detail_back_btn);
}

void on_theme_open(lv_event_t* event)
{
    if (lv_event_get_target(event) != s_runtime.theme_btn || !s_runtime.menu.is_open()) return;
    const bool change_layout = s_runtime.view == MainView::Theme;
    s_runtime.menu.close();
    const auto* view = ::ui::skin::preview();
    const bool layout = change_layout && (!view || view->can_change_layout());
    if (!layout) ::ui::skin::browse(change_layout ? 2 : 0);
    show_theme(layout ? ::ui::skin::toggle_layout() : nullptr);
}
#endif

#if defined(TRAIL_MATE_THEME_RUNTIME)
#include "theme_chooser.inc"
#endif

#if defined(TRAIL_MATE_THEME_RUNTIME) && !defined(ARDUINO_T_WATCH_S3)
void create_theme_actions(lv_obj_t* bar)
{
    const auto& profile = ::ui::page_profile::current();
    page_layout::MenuPanelSpec spec{};
    spec.width = profile.filter_panel_width;
    spec.pad_row = profile.filter_panel_pad_row;
    auto* panel = page_layout::create_menu_panel(s_runtime.content, spec);
    widget_styles::apply_menu_panel(panel);

    const auto step = [](lv_event_t* event)
    {
        const auto* item = ::ui::skin::preview();
        if (s_runtime.view != MainView::Theme || !s_runtime.menu.is_open() || !item || !item->multiple) return;
        const int index = lv_obj_get_index(lv_event_get_target_obj(event));
        s_runtime.menu.close();
        ::ui::skin::browse(index == 0 ? -1 : 1);
        show_theme(nullptr);
    };
    const auto action = [&](const char* label, lv_event_cb_t cb)
    {
        auto* button = create_action_button(panel, label, cb, nullptr, true);
        lv_obj_set_height(button, profile.filter_button_height);
        ::ui::components::bottom_bar::style_item(button);
        return button;
    };
    action("Previous", step);
    action("Next", step);
    s_runtime.theme_btn = action("Theme", theme_chooser_menu);
    auto* button = ::ui::components::bottom_bar::add_button(bar, "Menu");
    s_runtime.menu.init(s_runtime.root, button, panel, [](void*, bool)
                        { sync_focus_group(); });
}
#endif

void open_creator()
{
    if (s_runtime.view == MainView::Creator || !::platform::ui::tmap_creation::supported()) return;
    s_runtime.menu.close();
    s_runtime.view = MainView::Creator;
    ::extensions::ui::tmap_creator::open(
        s_runtime.root, [](void*)
        { show_directory(MainView::Sections); },
        nullptr);
}

#if defined(TRAIL_MATE_THEME_RUNTIME) && defined(ARDUINO_T_LORA_PAGER)
#include "pager_theme_directory.inc"
#endif

void open_group(lv_event_t* event)
{
    const bool installed = !lv_event_get_user_data(event);
    if (s_runtime.view == MainView::Languages)
    {
        s_runtime.view = MainView::List;
        s_runtime.filter = installed ? PackageFilter::Installed : PackageFilter::Uninstalled;
        s_runtime.selected_package_id.clear();
        package_pin(kInvalidIndex);
        if (!installed || platform::ui::network::status().connected) packs::request_catalog_refresh();
        s_runtime.catalog_revision = packs::catalog_status().revision;
        refresh_catalog_and_render();
    }
#if defined(TRAIL_MATE_THEME_RUNTIME)
    else if (s_runtime.view == MainView::Themes)
    {
#if defined(ARDUINO_T_LORA_PAGER)
        if (show_theme_directory(installed, false)) return;
#endif
        using ::ui::skin::ThemeScope;
        ::ui::skin::browse(0, installed ? ThemeScope::Installed : ThemeScope::Uninstalled);
        if (!installed && !::ui::skin::preview())
        {
            // Legacy builds can toggle the bundled theme but have no library.
            s_runtime.view = MainView::Theme;
            set_status_text(::ui::i18n::tr("Uninstalled"));
            show_message_body(::ui::i18n::tr("No compatible themes"));
            sync_focus_group();
            return;
        }
        show_theme(nullptr);
    }
#endif
}

void show_directory(MainView page)
{
    const auto previous = s_runtime.view;
    bool uninstalled = previous == MainView::List && s_runtime.filter == PackageFilter::Uninstalled;
#if defined(TRAIL_MATE_THEME_RUNTIME)
#if defined(ARDUINO_T_LORA_PAGER)
    if (previous == MainView::ThemeDirectory) uninstalled = s_runtime.filter == PackageFilter::Uninstalled;
#endif
    if (previous == MainView::Theme)
    {
        const auto* item = ::ui::skin::preview();
        uninstalled = item ? item->scope == ::ui::skin::ThemeScope::Uninstalled
                           : !s_runtime.primary_action_btn;
    }
#endif
    s_runtime.view = page;
    clear_body();
    package_pin(kInvalidIndex);
    // Packages can hold fonts, locale descriptions and input metadata. Do
    // not retain that catalog while reviewing themes or creating maps.
    std::vector<packs::PackageRecord>().swap(s_runtime.packages);
    std::vector<std::size_t>().swap(s_runtime.filtered_indices);
    update_top_bar_status();
    lv_obj_t* focus = nullptr;
    const auto row = [&](const char* text, lv_event_cb_t action, bool selected, void* data = nullptr)
    {
        auto* button = create_action_button(s_runtime.body_panel, text, action, data, true);
        apply_list_item_style(button);
        auto* label = ::ui::support::item_caption(button);
        lv_obj_set_width(label, LV_PCT(90));
        lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
        lv_obj_align(label, LV_ALIGN_LEFT_MID, 0, 0);
        auto* arrow = lv_label_create(button);
        lv_label_set_text(arrow, LV_SYMBOL_RIGHT);
        lv_obj_align(arrow, LV_ALIGN_RIGHT_MID, 0, 0);
        s_runtime.list_buttons.push_back(button);
        if (selected) focus = button;
    };
    if (page == MainView::Sections)
    {
        row(
            "Language packs", [](lv_event_t*)
            { show_directory(MainView::Languages); },
            previous == MainView::Languages);
        if (::platform::ui::tmap_creation::supported())
            row(
                "Make TMAP", [](lv_event_t*)
                { open_creator(); },
                previous == MainView::Creator);
#if defined(TRAIL_MATE_THEME_RUNTIME) && !defined(ARDUINO_T_WATCH_S3)
        row(
            "Theme", [](lv_event_t*)
            { show_directory(MainView::Themes); },
            previous == MainView::Themes);
#endif
#if defined(TRAIL_MATE_LINUX_APRS)
        if (::platform::ui::aprs::available())
            row(
                "Radio adapters", [](lv_event_t*)
                { lv_async_call([](void*)
                                { ::ui::aprs_runtime::openRadio(s_runtime.root); },
                                nullptr); },
                false);
#endif
    }
    else
    {
        row("Installed", open_group, !uninstalled);
        row("Uninstalled", open_group, uninstalled, reinterpret_cast<void*>(1U));
    }
    sync_focus_group(focus);
    lv_obj_scroll_to_y(s_runtime.body_host, 0, LV_ANIM_OFF);
    if (focus) lv_obj_scroll_to_view(focus, LV_ANIM_OFF);
}

void create_main_panel(lv_obj_t* parent)
{
    const auto& profile = ::ui::page_profile::current();

    page_layout::MainPanelSpec panel_spec{};
    panel_spec.pad_all = 0;
    panel_spec.pad_row = profile.list_panel_pad_row;
    panel_spec.pad_left = profile.list_panel_pad_left;
    panel_spec.pad_right = profile.list_panel_pad_right;
    panel_spec.pad_bottom = profile.list_panel_margin_bottom;
    panel_spec.scrollbar_mode = LV_SCROLLBAR_MODE_OFF;

    s_runtime.main_panel = page_layout::create_main_panel(parent, panel_spec);
    widget_styles::apply_panel_main(s_runtime.main_panel);

    s_runtime.header_card = lv_obj_create(s_runtime.main_panel);
    style_detail_card(s_runtime.header_card);
    lv_obj_set_style_pad_all(s_runtime.header_card, 6, 0);
    lv_obj_set_style_pad_row(s_runtime.header_card, 2, 0);

    s_runtime.title_label = lv_label_create(s_runtime.header_card);
    lv_obj_set_width(s_runtime.title_label, LV_PCT(100));
    lv_label_set_long_mode(s_runtime.title_label, LV_LABEL_LONG_WRAP);
    widget_styles::apply_label_muted(s_runtime.title_label);
    lv_obj_set_style_text_font(s_runtime.title_label, &lv_font_montserrat_14, 0);
    lv_obj_add_flag(s_runtime.title_label, LV_OBJ_FLAG_HIDDEN);

    s_runtime.status_label = lv_label_create(s_runtime.header_card);
    lv_obj_set_width(s_runtime.status_label, LV_PCT(100));
    lv_label_set_long_mode(s_runtime.status_label, LV_LABEL_LONG_WRAP);
    widget_styles::apply_label_muted(s_runtime.status_label);
    ::ui::i18n::set_label_text(s_runtime.status_label, "Loading...");

    s_runtime.body_host = lv_obj_create(s_runtime.main_panel);
    lv_obj_set_width(s_runtime.body_host, LV_PCT(100));
    lv_obj_set_height(s_runtime.body_host, 0);
    lv_obj_set_flex_grow(s_runtime.body_host, 1);
    lv_obj_set_style_bg_opa(s_runtime.body_host, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_runtime.body_host, 0, 0);
    lv_obj_set_style_pad_all(s_runtime.body_host, 0, 0);
    lv_obj_set_scrollbar_mode(s_runtime.body_host, LV_SCROLLBAR_MODE_AUTO);

    s_runtime.body_panel = create_staged_body_panel(s_runtime.body_host);
    s_runtime.visible_body_panel = s_runtime.body_panel;
}

} // namespace

namespace extensions::ui::runtime
{

bool is_available()
{
    return true;
}

void enter(const shell::Host* host, lv_obj_t* parent)
{
    s_runtime = RuntimeState{};
    s_runtime.host = host;
    s_runtime.previous_group = lv_group_get_default();
    set_default_group(nullptr);

    const auto& profile = ::ui::page_profile::current();
    page_layout::RootSpec root_spec{};
    root_spec.pad_row = profile.top_content_gap;
    s_runtime.root = page_layout::create_root(parent, root_spec);
    apply_root_style(s_runtime.root);

    ::ui::widgets::TopBarConfig top_bar_config{};
    top_bar_config.power_indicator = false;
    ::ui::widgets::top_bar_init(s_runtime.top_bar, s_runtime.root, top_bar_config);
    ::ui::widgets::top_bar_set_title(s_runtime.top_bar, ::ui::i18n::tr("Extensions"));
    ::ui::widgets::top_bar_set_back_callback(s_runtime.top_bar, on_back, nullptr);

    page_layout::ContentSpec content_spec{};
    content_spec.pad_left = profile.content_pad_left;
    content_spec.pad_right = profile.content_pad_right;
    content_spec.pad_top = profile.content_pad_top;
    content_spec.pad_bottom = profile.content_pad_bottom;
    s_runtime.content = page_layout::create_content_row(s_runtime.root, content_spec);

    create_main_panel(s_runtime.content);
#if defined(TRAIL_MATE_THEME_RUNTIME) && !defined(ARDUINO_T_WATCH_S3)
    create_theme_actions(::ui::components::bottom_bar::create(s_runtime.root));
#elif defined(TRAIL_MATE_DISABLE_DASHBOARD_WIDGETS)
    ::ui::components::bottom_bar::create(s_runtime.root);
#endif
    show_directory(MainView::Sections);
    s_runtime.install_timer = lv_timer_create(install_timer_cb, 250, nullptr);
    if (s_runtime.install_timer != nullptr)
    {
        lv_timer_set_repeat_count(s_runtime.install_timer, -1);
        sync_install_ui(false);
    }
    else
    {
        s_runtime.install_was_busy = packs::install_status().busy;
        set_status_text(::ui::i18n::tr("Not enough memory"));
    }

    if (app_g == nullptr && s_runtime.previous_group != nullptr)
    {
        set_default_group(s_runtime.previous_group);
    }
}

void exit(lv_obj_t* parent)
{
    (void)parent;
    ::extensions::ui::tmap_creator::shutdown();
    s_runtime.menu.reset();
    if (s_runtime.install_timer != nullptr)
    {
        lv_timer_del(s_runtime.install_timer);
        s_runtime.install_timer = nullptr;
    }
    ::ui::widgets::foreground_operation::clear(
        ::ui::widgets::foreground_operation::Slot::PackageInstall);
    if (s_runtime.root != nullptr)
    {
        lv_obj_del(s_runtime.root);
    }
    if (s_runtime.previous_group != nullptr)
    {
        set_default_group(s_runtime.previous_group);
    }
    s_runtime = RuntimeState{};
}

} // namespace extensions::ui::runtime
