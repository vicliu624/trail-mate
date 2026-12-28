#include "platform/ui/aprs_runtime.h"
#include "ui/app_runtime.h"
#include "ui/shell_ui_runner.h"
#if defined(TRAIL_MATE_LINUX_APRS)
#include "platform/linux/aprs_notification.h"
#include "platform/linux/aprs_runtime.h"
#include "ui/input/keyboard_shortcuts.h"
#include "ui/screens/chat/chat_page_runtime.h"
#include "ui/ui_status.h"
#include "ui/widgets/system_notification.h"
#include "ui_aprs_runtime/chat_adapter.h"
#include "ui_aprs_runtime/contact_adapter.h"
#include "ui_aprs_runtime/pages.h"
#endif

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "app/input_event.h"
#include "core/canvas.h"
#include "lvgl.h"
#include "platform/ui/settings_store.h"
#include "ui/localization.h"

#define LODEPNG_NO_COMPILE_CPP
#include "src/libs/lodepng/lodepng.h"

namespace
{

using trailmate::cardputer_zero::app::InputEvent;
using trailmate::cardputer_zero::app::InputKey;
using trailmate::cardputer_zero::core::Canvas;
using trailmate::cardputer_zero::linux_ui::CanvasLvglHost;
using trailmate::cardputer_zero::linux_ui::ShellSession;

constexpr auto kFrameDelay = std::chrono::milliseconds(16);
constexpr auto kBootSplashGate = std::chrono::milliseconds(3200);
#if defined(TRAIL_MATE_LINUX_APRS)
bool aprs_release_observed = false;
#endif

struct CaptureTarget
{
    const char* id = nullptr;
    const char* filename = nullptr;
    int menu_steps = 0;
};

constexpr CaptureTarget kTargets[] = {
    {"dashboard", "dashboard.png", -1},
    {"chat", "chat.png", 0},
    {"contacts", "contacts.png", 1},
    {"map", "map.png", 2},
    {"sky_plot", "sky-plot.png", 3},
    {"team", "team.png", 4},
    {"tracker", "tracker.png", 5},
    {"calculator", "calculator.png", 6},
    {"geocaching", "geocaching.png", 7},
    {"energy_sweep", "protocol-probe.png", 8},
    {"walkie", "walkie.png", 9},
    {"extensions", "extensions.png", 10},
    {"settings", "settings.png", 11},
    {"agenda", "agenda.png", 12},
};

void tick_for(ShellSession& shell,
              CanvasLvglHost& host,
              std::chrono::milliseconds duration)
{
    (void)shell;
    const auto end = std::chrono::steady_clock::now() + duration;
    do
    {
        host.tick();
        std::this_thread::sleep_for(kFrameDelay);
    } while (std::chrono::steady_clock::now() < end);

    host.tick();
}

void render_now(CanvasLvglHost& host)
{
    lv_obj_invalidate(lv_screen_active());
    lv_refr_now(nullptr);
    host.tick();
}

void wait_until_capture_ready(ShellSession& shell, CanvasLvglHost& host)
{
    const auto started = std::chrono::steady_clock::now();
    do
    {
        host.tick();
        std::this_thread::sleep_for(kFrameDelay);
    } while (!shell.ready() ||
             std::chrono::steady_clock::now() - started < kBootSplashGate);

    host.tick();
}

void press(ShellSession& shell, InputKey key)
{
    shell.enqueueInputs(std::vector<InputEvent>{{key, {}, '\0'}});
}

void press_char(ShellSession& shell, char ch)
{
    shell.enqueueInputs(std::vector<InputEvent>{
        {InputKey::Character, std::string(1, ch), ch}});
}

void capture_current(const CanvasLvglHost& host, const std::filesystem::path& output_dir, const char* filename);

#if defined(TRAIL_MATE_LINUX_APRS)
#include "aprs_editor_interaction_check.h"
#include "aprs_station_interaction_check.h"
#endif

void press_action(ShellSession& shell,
                  CanvasLvglHost& host,
                  const std::string& action,
                  [[maybe_unused]] const std::filesystem::path& output_dir)
{
#if defined(TRAIL_MATE_LINUX_APRS)
    if (aprsEditorInteractionCheck(shell, host, action)) return;
    if (aprsStationInteractionCheck(shell, host, action)) return;
    auto check_menu_toggle = [&](lv_obj_t* anchor, lv_obj_t* item)
    {
        if (!anchor || !item) throw std::runtime_error("Missing APRS menu controls");
        for (const auto key : {'m', 'M'})
        {
            press_char(shell, key);
            tick_for(shell, host, std::chrono::milliseconds(200));
            if (!lv_obj_is_visible(item)) throw std::runtime_error("APRS menu did not open");
            press(shell, InputKey::Down);
            tick_for(shell, host, std::chrono::milliseconds(200));
            press_char(shell, key);
            tick_for(shell, host, std::chrono::milliseconds(200));
            if (lv_obj_is_visible(item) || lv_group_get_focused(lv_group_get_default()) != lv_obj_get_parent(anchor))
                throw std::runtime_error("Repeated M did not close APRS menu and restore focus");
        }
    };
    if (action == "aprs-live-thread" || action == "aprs-live-list")
    {
        const char* ready = std::getenv("TRAIL_MATE_TEST_CHAT_READY");
        auto* service = ::platform::ui::aprs::service();
        ::aprs::Settings config;
        uint64_t revision = 0;
        if (!ready || !std::getenv("TRAIL_MATE_SETTINGS_ROOT") || !service ||
            service->settings(config, revision) != radio_link::Error::None || config.radio_tx_permitted)
            throw std::runtime_error("Expected private receive-only live Chat fixture");
        const bool thread = action == "aprs-live-thread";
        auto count_labels = [](auto&& self, lv_obj_t* object, const char* text) -> unsigned
        {
            unsigned found = lv_obj_check_type(object, &lv_label_class) && !std::strcmp(lv_label_get_text(object), text);
            for (uint32_t i = 0; i < lv_obj_get_child_count(object); ++i)
                found += self(self, lv_obj_get_child(object, i), text);
            return found;
        };
        auto count = [&](const char* text)
        { return count_labels(count_labels, lv_screen_active(), text); };
        ::aprs::ConversationView row;
        ::aprs::PageResult result;
        auto received = [&]
        {
            if (service->conversations({0, 1}, &row, 1, result) != radio_link::Error::None || result.written != 1) return 0U;
            return static_cast<unsigned>(row.latest.local_id);
        };
        for (unsigned i = 0; i < 200 && !received(); ++i)
            tick_for(shell, host, std::chrono::milliseconds(50));
        if (received() != 1) throw std::runtime_error("Missing initial APRS message");
        if (thread)
        {
            if (!::chat::ui::runtime::openConversation(::ui::aprs_runtime::chatId(row.key)))
                throw std::runtime_error("Could not enter the private APRS conversation");
        }
        else
        {
            for (unsigned i = 0; i < 80 && !::ui::SystemNotification::isIncomingVisible(); ++i)
                tick_for(shell, host, std::chrono::milliseconds(50));
            tick_for(shell, host, std::chrono::milliseconds(350));
            if (!::ui::SystemNotification::isIncomingVisible() || received() != 1 || row.unread != 1 ||
                ::ui::status::get_total_unread() != 1 || ::chat::ui::runtime::get_container())
                throw std::runtime_error("Incoming preview must leave the message unread");
            capture_current(host, output_dir, "notice-incoming.png");
            press(shell, InputKey::Enter);
        }
        tick_for(shell, host, std::chrono::milliseconds(600));
        ::ui::SystemNotification::dismissIncoming();
        tick_for(shell, host, std::chrono::milliseconds(450));
        if (!thread)
        {
            if (!::chat::ui::runtime::get_container() || !count("PRIVATE DBUS RX TEST") ||
                received() != 1 || row.unread || ::ui::status::get_total_unread())
                throw std::runtime_error("Preview did not open and acknowledge the visible message");
            capture_current(host, output_dir, "notice-open.png");
            press(shell, InputKey::Backspace);
            tick_for(shell, host, std::chrono::milliseconds(450));
        }
        if (!count("PRIVATE DBUS RX TEST") || received() != 1 || row.unread != 0)
            throw std::runtime_error("Missing initial Chat row or read state");
        std::ofstream(ready) << "ready";
        for (unsigned i = 0; i < 100; ++i)
        {
            tick_for(shell, host, std::chrono::milliseconds(50));
            // The last two texts are identical. The preview alone cannot
            // prove that the UI has consumed the most recent model revision.
            if (received() == 4 && count("pinq1") == (thread ? 2U : 1U) &&
                row.unread == (thread ? 0 : 3) && (thread || count("3")) &&
                ::ui::status::get_total_unread() == row.unread && ::ui::SystemNotification::isIncomingVisible()) break;
        }
        if (received() != 4 || !::ui::SystemNotification::isIncomingVisible())
            throw std::runtime_error("Missing committed arrivals or incoming notification");
        if (count("pinq1") != (thread ? 2U : 1U) || count("pinq") != (thread ? 1U : 0U))
            throw std::runtime_error("Four messages committed and notification visible, but Chat did not refresh");
        if (row.unread != (thread ? 0 : 3) || ::ui::status::get_total_unread() != row.unread || (!thread && !count("3")))
        {
            std::cerr << "Unread row=" << row.unread << " app=" << ::ui::status::get_total_unread() << " badge=" << count("3") << "\n";
            throw std::runtime_error("Live Chat unread state did not match visible conversation");
        }
        std::cout << "Live " << (thread ? "thread" : "list") << " updated with 3 new frames, unread=" << row.unread << "\n";
        const auto* release = std::getenv("TRAIL_MATE_CAPTURE_RELEASE_CHECK");
        if (!release || std::strcmp(release, "1")) ::ui::SystemNotification::dismissIncoming();
        tick_for(shell, host, std::chrono::milliseconds(500));
        return;
    }
    if (action == "aprs-inbox-receive")
    {
        auto* service = ::platform::ui::aprs::service();
        ::aprs::Settings config;
        uint64_t revision = 0;
        if (!std::getenv("TRAIL_MATE_SETTINGS_ROOT") || !service ||
            service->settings(config, revision) != radio_link::Error::None || config.radio_tx_permitted)
            throw std::runtime_error("Expected isolated receive-only APRS fixture");
        for (unsigned i = 0; i < 200 && !::ui::SystemNotification::isIncomingVisible(); ++i)
            tick_for(shell, host, std::chrono::milliseconds(50));
        tick_for(shell, host, std::chrono::milliseconds(1250));
        ::aprs::ConversationView conversation;
        ::aprs::PageResult result;
        if (service->conversations({0, 1}, &conversation, 1, result) != radio_link::Error::None ||
            result.total != 1 || result.written != 1 || conversation.unread != 1 ||
            ::ui::status::get_total_unread() != 1 || ui_is_overlay_active() || !::ui::SystemNotification::isIncomingVisible())
            throw std::runtime_error("Committed message, unread count and notification did not agree");
        auto find = [&](auto&& self, lv_obj_t* object, const char* text) -> bool
        {
            if (lv_obj_check_type(object, &lv_label_class) && lv_obj_is_visible(object) &&
                std::strcmp(lv_label_get_text(object), text) == 0) return true;
            for (uint32_t i = 0; i < lv_obj_get_child_count(object); ++i)
                if (self(self, lv_obj_get_child(object, i), text)) return true;
            return false;
        };
        if (!find(find, lv_layer_top(), "[APRS] BI8TCX-15\nPRIVATE DBUS RX TEST") || !find(find, lv_screen_active(), "1"))
            throw std::runtime_error("Missing shared message preview or Chat badge");
        return;
    }
    if (action == "aprs-contact-identity")
    {
        auto* service = ::platform::ui::aprs::service();
        ::aprs::Settings settings;
        std::uint64_t revision = 0;
        if (!std::getenv("TRAIL_MATE_SETTINGS_ROOT") || !service ||
            service->settings(settings, revision) != radio_link::Error::None || settings.radio_tx_permitted)
            throw std::runtime_error("Expected isolated receive-only contact fixture");
        auto peer = settings.local_station;
        peer.ssid = 15;
        const communication::Address expected{communication::Protocol::Aprs, peer};
        ::ui::aprs_runtime::ContactAdapter contacts;
        communication::ContactView contact;
        if (!contacts.readContact(*service, expected, contact) || !contact.favorite || contact.ignored ||
            !::ui::aprs_runtime::openContactActions(lv_screen_active(), contact))
            throw std::runtime_error("Missing selected station");
        tick_for(shell, host, std::chrono::milliseconds(200));
        auto find = [](auto&& self, lv_obj_t* root, const char* title) -> lv_obj_t*
        {
            if (lv_obj_check_type(root, &lv_label_class) && !std::strcmp(lv_label_get_text(root), title)) return root;
            for (uint32_t i = 0; i < lv_obj_get_child_count(root); ++i)
                if (auto* hit = self(self, lv_obj_get_child(root, i), title)) return hit;
            return nullptr;
        };
        const auto check_station_menu = [&]()
        {
            auto* overlay = lv_obj_get_child(lv_screen_active(), -1);
            check_menu_toggle(find(find, overlay, ::ui::i18n::tr("Menu")),
                              find(find, overlay, ::ui::i18n::tr("Station status")));
        };
        check_station_menu();
        auto* info = find(find, lv_obj_get_child(lv_screen_active(), -1), ::ui::i18n::tr("Info"));
        if (!info) throw std::runtime_error("Missing station info");
        lv_obj_send_event(lv_obj_get_parent(info), LV_EVENT_CLICKED, nullptr);
        tick_for(shell, host, std::chrono::milliseconds(250));
        check_station_menu();
        press(shell, InputKey::Backspace);
        tick_for(shell, host, std::chrono::milliseconds(250));
        const auto change = [&](const char* action_label, const char* next, bool favorite, bool ignored)
        {
            auto* overlay = lv_obj_get_child(lv_screen_active(), -1);
            auto* label = find(find, overlay, ::ui::i18n::tr(action_label));
            if (!label) throw std::runtime_error(std::string("Missing contact action ") + action_label);
            lv_obj_send_event(lv_obj_get_parent(label), LV_EVENT_CLICKED, nullptr);
            for (unsigned i = 0; i < 60; ++i)
            {
                tick_for(shell, host, std::chrono::milliseconds(50));
                if (contacts.readContact(*service, expected, contact) &&
                    contact.favorite == favorite && contact.ignored == ignored &&
                    find(find, overlay, ::ui::i18n::tr(next))) return;
            }
            throw std::runtime_error("Contact update not reflected in the selected station");
        };
        const auto before = ui::status::get_total_unread();
        change("Ignore", "Unignore", true, true);
        if (find(find, lv_obj_get_child(lv_screen_active(), -1), ::ui::i18n::tr("Message")))
            throw std::runtime_error("Ignored station still offers a message action");
        change("Unignore", "Ignore", true, false);
        change("Remove from Contacts", "Add to Contacts", false, false);
        change("Add to Contacts", "Remove from Contacts", true, false);
        if (ui::status::get_total_unread() != before) throw std::runtime_error("Contact edit changed read state");
        auto* message = find(find, lv_obj_get_child(lv_screen_active(), -1), ::ui::i18n::tr("Message"));
        if (!message) throw std::runtime_error("Contact cannot reopen its current conversation");
        lv_obj_send_event(lv_obj_get_parent(message), LV_EVENT_CLICKED, nullptr);
        tick_for(shell, host, std::chrono::milliseconds(950));
        auto* chat_root = ::chat::ui::runtime::get_container();
        if (!chat_root || !find(find, chat_root, "NEW SSID") || find(find, chat_root, "OLD SSID") ||
            before != 2 || ui::status::get_total_unread() != 1)
            throw std::runtime_error("Contact opened or acknowledged the wrong local identity");
        std::cout << "Station edit round trip preserved SSID and message status\n";
        return;
    }
    if (action == "aprs-ssid-history")
    {
        auto* service = ::platform::ui::aprs::service();
        ::aprs::Settings settings;
        std::uint64_t revision = 0;
        if (!std::getenv("TRAIL_MATE_SETTINGS_ROOT") || !service ||
            service->settings(settings, revision) != radio_link::Error::None || settings.radio_tx_permitted || settings.local_station.ssid != 7)
            throw std::runtime_error("Expected private --ssid-fixture with RF TX disabled");
        auto find = [](auto&& self, lv_obj_t* object, const char* text) -> lv_obj_t*
        {
            if (lv_obj_check_type(object, &lv_label_class) && std::strcmp(lv_label_get_text(object), text) == 0) return object;
            for (uint32_t i = 0; i < lv_obj_get_child_count(object); ++i)
                if (auto* found = self(self, lv_obj_get_child(object, i), text)) return found;
            return nullptr;
        };
        auto click = [&](lv_obj_t* root, const char* text)
        {
            auto* object = find(find, root, text);
            while (object && !lv_obj_has_flag(object, LV_OBJ_FLAG_CLICKABLE)) object = lv_obj_get_parent(object);
            if (!object) throw std::runtime_error(std::string("Missing message action: ") + text);
            lv_obj_send_event(object, LV_EVENT_CLICKED, nullptr);
            tick_for(shell, host, std::chrono::milliseconds(350));
        };
        auto check_badge = [](int expected)
        {
            if (ui::status::get_total_unread() != expected)
                throw std::runtime_error("Chat badge disagrees with unread APRS messages");
        };
        check_badge(2);
        auto check = [&](const char* selected, const char* other, int unread)
        {
            click(lv_screen_active(), selected);
            auto* root = lv_screen_active();
            const auto before = unread + 1;
            auto menu_root = [&]() -> lv_obj_t*
            {
                // Resolve controls inside the focused modal. The permanent
                // filter bar also contains an Info entry.
                auto* group = lv_group_get_default();
                auto* focused = group ? lv_group_get_focused(group) : nullptr;
                if (!focused || !find(find, focused, "Chat")) throw std::runtime_error("Chat menu lost focus");
                return lv_obj_get_parent(focused);
            };
            auto check_menu = [&]
            {
                auto* menu = menu_root();
                if (!find(find, menu, "Chat") || !find(find, menu, "Info") || !find(find, menu, "Cancel") ||
                    find(find, menu, "Ping") || find(find, menu, "Delete"))
                    throw std::runtime_error("Conversation menu does not match the address capabilities");
                check_badge(before);
            };
            check_menu();
            if (before == 2)
            {
                const auto directory = std::filesystem::path(std::getenv("TRAIL_MATE_SETTINGS_ROOT")).parent_path();
                render_now(host);
                capture_current(host, directory, "station-menu.png");
                click(menu_root(), "Cancel");
                check_badge(before);
                // Exercise the real keypad press AND release. Creating the
                // modal on key-down can deliver key-up to the first action.
                auto* selected_row = find(find, root, selected);
                while (selected_row && !lv_obj_get_group(selected_row))
                    selected_row = lv_obj_get_parent(selected_row);
                if (!selected_row) throw std::runtime_error("Selected row is not keyboard reachable");
                lv_group_focus_obj(selected_row);
                press(shell, InputKey::Enter);
                tick_for(shell, host, std::chrono::milliseconds(350));
                check_menu();
                click(menu_root(), "Info");
                render_now(host);
                capture_current(host, directory, "station-details.png");
                if (!ui_is_overlay_active() || !find(find, root, "BI8TCX-15"))
                    throw std::runtime_error("Station details did not use the selected peer");
                check_badge(before);
                ::ui::aprs_runtime::close();
                tick_for(shell, host, std::chrono::milliseconds(300));
                if (ui_is_overlay_active()) throw std::runtime_error("Station details kept the overlay");
                click(root, selected);
                check_menu();
            }
            click(menu_root(), "Chat");
            if (ui_is_overlay_active() || !find(find, root, selected) || find(find, root, other) ||
                !find(find, root, "Send") || find(find, root, "No messages"))
                throw std::runtime_error(std::string("Wrong Chat thread: ") + selected);
            // The read is committed on the radio worker. An aggregate of one
            // cannot distinguish a late commit from clearing the wrong SSID.
            const auto started = std::chrono::steady_clock::now();
            for (;;)
            {
                ::aprs::ConversationView rows[2]{};
                ::aprs::PageResult result;
                int old_count = -1;
                int new_count = -1;
                const auto status = service->conversations({0, 2}, rows, 2, result);
                if (status == radio_link::Error::None && result.written == 2)
                {
                    for (const auto& row : rows)
                    {
                        const auto* station = std::get_if<communication::AprsStationId>(&row.key.local.value);
                        if (station && station->ssid == 0) old_count = row.unread;
                        if (station && station->ssid == 7) new_count = row.unread;
                    }
                    if (old_count < 0 || old_count > unread || new_count < unread || new_count > 1)
                        throw std::runtime_error("Read state leaked between APRS identities");
                }
                const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now() - started);
                if (old_count == 0 && new_count == unread && ui::status::get_total_unread() == unread)
                {
                    std::cout << "SSID read " << selected << " old=" << old_count << " new=" << new_count
                              << " extra_wait_ms=" << elapsed.count() << '\n';
                    break;
                }
                if (elapsed >= std::chrono::seconds(3))
                    throw std::runtime_error("APRS read timeout old=" + std::to_string(old_count) +
                                             " new=" + std::to_string(new_count) + " status=" + std::to_string(int(status)));
                tick_for(shell, host, std::chrono::milliseconds(25));
            }
            check_badge(unread);
        };
        check("OLD SSID", "NEW SSID", 1);
        press_char(shell, 's');
        tick_for(shell, host, std::chrono::milliseconds(250));
        press_char(shell, 'm');
        tick_for(shell, host, std::chrono::milliseconds(150));
        auto* editor = lv_group_get_focused(lv_group_get_default());
        if (!editor || !lv_obj_check_type(editor, &lv_textarea_class) || std::strcmp(lv_textarea_get_text(editor), "m") != 0 ||
            lv_textarea_get_max_length(editor) != 67)
            throw std::runtime_error("APRS Chat editor lost focus, text or byte limit");
        // Tray and review layouts start with actions hidden. Exercise the
        // editor shortcut and never synthesize a click on a hidden button.
        auto* send = find(find, lv_screen_active(), "Send");
        if (send && !lv_obj_is_visible(send))
        {
            uint32_t key = ::ui::input::kControlEnter;
            lv_obj_send_event(editor, LV_EVENT_KEY, &key);
            tick_for(shell, host, std::chrono::milliseconds(200));
        }
        auto* cancel = find(find, lv_screen_active(), "Cancel");
        if (!send || !cancel || !lv_obj_is_visible(send) || !lv_obj_is_visible(cancel))
            throw std::runtime_error("Compose actions did not become visible");
        render_now(host);
        capture_current(host, std::filesystem::path(std::getenv("TRAIL_MATE_SETTINGS_ROOT")).parent_path(),
                        "ssid-editor.png");
        click(lv_screen_active(), "Send");
        if (!lv_obj_is_valid(editor) || std::strcmp(lv_textarea_get_text(editor), "m") != 0)
            throw std::runtime_error("Disabled RF discarded the draft");
        click(lv_screen_active(), "Cancel");
        if (!find(find, lv_screen_active(), "OLD SSID") || find(find, lv_screen_active(), "NEW SSID"))
            throw std::runtime_error("Cancelling a draft switched APRS identities");
        press(shell, InputKey::Backspace);
        tick_for(shell, host, std::chrono::milliseconds(350));
        check("NEW SSID", "OLD SSID", 0);
        return;
    }
    if (action == "aprs-return-focus")
    {
        auto* keypad = lv_indev_get_next(nullptr);
        while (keypad && lv_indev_get_type(keypad) != LV_INDEV_TYPE_KEYPAD)
            keypad = lv_indev_get_next(keypad);
        auto* group = keypad ? lv_indev_get_group(keypad) : nullptr;
        auto* focus = group ? lv_group_get_focused(group) : nullptr;
        if (!focus) throw std::runtime_error("Expected a focused page before opening APRS");
        auto* previous_default = lv_group_get_default();
        for (auto* initial : {static_cast<lv_group_t*>(nullptr), group})
        {
            lv_group_set_default(initial);
            for (int i = 0; i < 3; ++i)
            {
                if (!::ui::aprs_runtime::openSettings(lv_screen_active())) throw std::runtime_error("Cannot open APRS settings");
                if (!lv_indev_get_group(keypad) || lv_indev_get_group(keypad) == group)
                    throw std::runtime_error("APRS did not take keyboard focus");
                ::ui::aprs_runtime::close();
                host.tick();
                if (lv_indev_get_group(keypad) != group || lv_group_get_default() != initial || lv_group_get_focused(group) != focus)
                    throw std::runtime_error("APRS did not restore the page keypad, default group and focus");
            }
        }
        lv_group_set_default(previous_default);
        return;
    }
    if (action == "aprs-locale-failure-fallback")
    {
        const char* configured = std::getenv("TRAIL_MATE_RESOURCE_PACK_ROOT");
        if (!configured || !std::getenv("TRAIL_MATE_SETTINGS_ROOT")) throw std::runtime_error("Private locale failure fixture required");
        const std::filesystem::path packs(configured);
        if (!std::filesystem::exists(packs / ".private-aprs-fixture")) throw std::runtime_error("Locale failure marker missing");
        auto* control = ::platform::ui::aprs::radio();
        radio_link::RadioLinkSettings link;
        std::uint64_t revision = 0;
        if (!control) throw std::runtime_error("Locale failure control missing");
        control->settings(link, revision);
        if (link.enabled) throw std::runtime_error("Locale failure test requires radio disabled");
        auto find = [](auto&& self, lv_obj_t* object, const char* text) -> lv_obj_t*
        {
            if (lv_obj_check_type(object, &lv_label_class) && std::strcmp(lv_label_get_text(object), text) == 0) return object;
            for (uint32_t i = 0; i < lv_obj_get_child_count(object); ++i)
                if (auto* found = self(self, lv_obj_get_child(object, i), text)) return found;
            return nullptr;
        };
        auto require_locale = [](const char* id)
        {
            if (std::strcmp(::ui::i18n::current_locale_id(), id) != 0)
                throw std::runtime_error(std::string("Unexpected fallback locale: ") + ::ui::i18n::current_locale_id());
        };
        auto check_page = [&](const char* id)
        {
            require_locale(id);
            if (!::ui::aprs_runtime::openRadio(lv_screen_active())) throw std::runtime_error("Cannot open APRS after fallback");
            tick_for(shell, host, std::chrono::milliseconds(200));
            auto* root = lv_obj_get_child(lv_screen_active(), -1);
            if (!find(find, root, std::strcmp(id, "en") == 0 ? "APRS / Radio" : "APRS / 电台"))
                throw std::runtime_error("APRS page language incorrect after fallback");
            ::ui::aprs_runtime::close();
        };
        require_locale("zh-Hans");
        ::ui::i18n::set_locale("zz-not-installed", false);
        check_page("zh-Hans");
        for (std::size_t i = 0; i < ::ui::i18n::locale_count(); ++i)
            if (std::strcmp(::ui::i18n::locale_at(i)->id, "zz-missing-dependency") == 0)
                throw std::runtime_error("Missing dependency entered locale selector");
        ::ui::i18n::set_locale("zz-missing-dependency", false);
        check_page("zh-Hans");
        const auto simulate_loss = [&](const char* id, const std::filesystem::path& asset)
        {
            struct Restore
            {
                std::filesystem::path asset, held;
                ~Restore()
                {
                    std::error_code error;
                    std::filesystem::rename(held, asset, error);
                }
            } restore{asset, asset.string() + ".withheld"};
            std::filesystem::rename(restore.asset, restore.held);
            ::ui::i18n::set_locale(id, false);
            check_page("en");
            std::cout << "Locale resource loss fallback passed id=" << id << '\n';
        };
        simulate_loss("zz-lost-font", packs / "fonts/test-lost-font/font.bin");
        ::ui::i18n::set_locale("zh-Hans", false);
        check_page("zh-Hans");
        simulate_loss("zz-lost-strings", packs / "locales/zz-lost-strings/strings.tsv");
        ::ui::i18n::set_locale("zh-Hans", false);
        check_page("zh-Hans");
        if (!::ui::aprs_runtime::openRadio(lv_screen_active())) throw std::runtime_error("Cannot capture recovered locale");
        tick_for(shell, host, std::chrono::milliseconds(200));
        std::cout << "Native missing locale/dependency/font/table fallback and Chinese recovery passed\n";
        return;
    }
    if (action == "aprs-language-roundtrip")
    {
        if (!std::getenv("TRAIL_MATE_SETTINGS_ROOT") || !std::getenv("TRAIL_MATE_RESOURCE_PACK_ROOT"))
            throw std::runtime_error("Private settings and locale packs required");
        auto* service = ::platform::ui::aprs::service();
        auto* radio = ::platform::ui::aprs::radio();
        ::aprs::Settings settings;
        radio_link::RadioLinkSettings link;
        std::uint64_t revision = 0;
        if (!service || !radio || service->settings(settings, revision) != radio_link::Error::None)
            throw std::runtime_error("Locale service missing");
        std::uint64_t radio_revision = 0;
        radio->settings(link, radio_revision);
        if (link.enabled || settings.radio_tx_permitted) throw std::runtime_error("Locale test requires radio/TX disabled");
        const std::string callsign(settings.local_station.callsign.bytes.data(), settings.local_station.callsign.size);
        if (callsign != "BI8TCX") throw std::runtime_error("Locale fixture callsign missing");
        auto peer = settings.local_station;
        peer.ssid = 15;
        const auto thread = ::ui::aprs_runtime::chatId({{communication::Protocol::Aprs, settings.local_station}, {communication::Protocol::Aprs, peer}});
        auto find = [](auto&& self, lv_obj_t* object, const char* text) -> lv_obj_t*
        {
            if (lv_obj_check_type(object, &lv_label_class) && std::strcmp(lv_label_get_text(object), text) == 0) return object;
            for (uint32_t i = 0; i < lv_obj_get_child_count(object); ++i)
                if (auto* found = self(self, lv_obj_get_child(object, i), text)) return found;
            return nullptr;
        };
        const auto screen_children = lv_obj_get_child_count(lv_screen_active());
        lv_group_t* owner_group = nullptr;
        lv_obj_t* owner_focus = nullptr;
        auto remember_owner = [&]
        {
            owner_group = lv_group_get_default();
            owner_focus = owner_group ? lv_group_get_focused(owner_group) : nullptr;
        };
        auto close_page = [&]
        {
            ::ui::aprs_runtime::close();
            tick_for(shell, host, std::chrono::milliseconds(100));
            if (lv_obj_get_child_count(lv_screen_active()) != screen_children)
                throw std::runtime_error("Locale roundtrip retained APRS page objects");
            if (lv_group_get_default() != owner_group || (owner_group && lv_group_get_focused(owner_group) != owner_focus))
                throw std::runtime_error("Locale page failed to restore its owner focus");
        };
        for (const char* locale : {"en", "zh-Hans", "en", "zh-Hans"})
        {
            if (std::strcmp(::ui::i18n::current_locale_id(), locale) != 0) ::ui::i18n::set_locale(locale, false);
            tick_for(shell, host, std::chrono::milliseconds(200));
            if (std::strcmp(::ui::i18n::current_locale_id(), locale) != 0) throw std::runtime_error("Locale activation failed");
            const bool chinese = std::strcmp(locale, "zh-Hans") == 0;
            auto save_screen = [&](const char* suffix)
            {
                const auto directory = std::filesystem::path(std::getenv("TRAIL_MATE_SETTINGS_ROOT")).parent_path() / "images";
                std::filesystem::create_directories(directory);
                const auto filename = std::string(locale) + "-" + suffix + ".png";
                render_now(host);
                capture_current(host, directory, filename.c_str());
            };
            if (std::strcmp(::ui::i18n::tr("Radio diagnostics"), chinese ? "电台诊断" : "Radio diagnostics") != 0)
                throw std::runtime_error("Dynamic diagnostic title translation unavailable");
            if (chinese)
            {
                lv_font_glyph_dsc_t glyph{};
                const auto* font = ::ui::i18n::active_ui_font_fallback();
                if (!font || !lv_font_get_glyph_dsc(font, &glyph, 0x7535, 0) || glyph.is_placeholder)
                    throw std::runtime_error("Active Chinese font cannot render radio text");
            }
            remember_owner();
            if (!::ui::aprs_runtime::openRadio(lv_screen_active())) throw std::runtime_error("Cannot open localized radio");
            tick_for(shell, host, std::chrono::milliseconds(150));
            auto* root = lv_obj_get_child(lv_screen_active(), -1);
            if (!find(find, root, ::ui::i18n::tr("APRS / Radio")) || !find(find, root, ::ui::i18n::tr("Radio adapter")))
                throw std::runtime_error("Localized radio page labels missing");
            auto check_rows = [&](auto&& self, lv_obj_t* object) -> void
            {
                if (lv_obj_check_type(object, &lv_button_class) && lv_obj_get_child_count(object) == 2)
                {
                    auto* name = lv_obj_get_child(object, 0);
                    auto* value = lv_obj_get_child(object, 1);
                    if (lv_obj_check_type(name, &lv_label_class) && lv_obj_check_type(value, &lv_label_class))
                    {
                        lv_area_t bounds{}, left{}, right{};
                        lv_obj_get_content_coords(object, &bounds);
                        lv_obj_get_coords(name, &left);
                        lv_obj_get_coords(value, &right);
                        if (left.x1 < bounds.x1 || right.x2 > bounds.x2 || left.x2 >= right.x1)
                            throw std::runtime_error(std::string("Localized setting columns overlap or exceed row: ") + lv_label_get_text(name));
                    }
                }
                for (uint32_t i = 0; i < lv_obj_get_child_count(object); ++i) self(self, lv_obj_get_child(object, i));
            };
            check_rows(check_rows, root);
            if (!find(find, root, chinese ? "未配置 >" : "Not configured >"))
                throw std::runtime_error("Unselected radio prompt is not localized");
            save_screen("radio");
            auto* diagnostics = find(find, root, ::ui::i18n::tr("Diagnostics"));
            if (!diagnostics) throw std::runtime_error("Localized diagnostics action missing");
            lv_obj_send_event(lv_obj_get_parent(diagnostics), LV_EVENT_CLICKED, nullptr);
            tick_for(shell, host, std::chrono::milliseconds(150));
            if (!find(find, root, chinese ? "电台诊断" : "Radio diagnostics")) throw std::runtime_error("Localized diagnostic page missing");
            save_screen("diagnostics");
            close_page();
            remember_owner();
            if (!::ui::aprs_runtime::openSettings(lv_screen_active())) throw std::runtime_error("Cannot open localized settings");
            root = lv_obj_get_child(lv_screen_active(), -1);
            auto* identity = find(find, root, ::ui::i18n::tr("General & identity"));
            if (!identity) throw std::runtime_error("Localized identity action missing");
            lv_obj_send_event(lv_obj_get_parent(identity), LV_EVENT_CLICKED, nullptr);
            tick_for(shell, host, std::chrono::milliseconds(150));
            if (!find(find, root, callsign.c_str()) || !find(find, root, ::ui::i18n::tr("Callsign")))
                throw std::runtime_error("Localized callsign control changed user data");
            check_rows(check_rows, root);
            save_screen("identity");
            close_page();
            if (!::chat::ui::runtime::openConversation(thread)) throw std::runtime_error("Cannot open localized conversation");
            tick_for(shell, host, std::chrono::milliseconds(200));
            root = lv_screen_active();
            if (!find(find, root, "UI fixture: APRS source test") || !find(find, root, chinese ? "APRS / 射频" : "APRS / RF"))
                throw std::runtime_error("Localized conversation changed raw text or retained English status");
            if (!find(find, root, ::ui::i18n::tr("Send")))
                throw std::runtime_error("Localized footer missing");
            save_screen("conversation");
            press(shell, InputKey::Backspace);
            tick_for(shell, host, std::chrono::milliseconds(300));
            ::aprs::Settings after;
            std::uint64_t after_revision = 0;
            service->settings(after, after_revision);
            if (after_revision != revision || after.local_station.callsign.bytes != settings.local_station.callsign.bytes)
                throw std::runtime_error("Locale switch modified APRS identity/settings");
        }
        if (!::chat::ui::runtime::openConversation(thread)) throw std::runtime_error("Cannot capture localized conversation");
        tick_for(shell, host, std::chrono::milliseconds(200));
        std::cout << "Native en/zh-Hans locale roundtrip passed: radio, diagnostics, identity, content, footer and page ownership\n";
        return;
    }
    if (action == "aprs-message-pages" || action == "aprs-message-rejected")
    {
        if (!std::getenv("TRAIL_MATE_SETTINGS_ROOT")) throw std::runtime_error("Private message store required");
        auto* service = ::platform::ui::aprs::service();
        auto* radio = ::platform::ui::aprs::radio();
        ::aprs::Settings settings;
        radio_link::RadioLinkSettings link;
        std::uint64_t revision = 0;
        if (!service || !radio || service->settings(settings, revision) != radio_link::Error::None)
            throw std::runtime_error("Message service missing");
        radio->settings(link, revision);
        if (link.enabled || settings.radio_tx_permitted) throw std::runtime_error("Message test requires radio/TX disabled");
        auto peer = settings.local_station;
        peer.ssid = 15;
        const communication::ConversationKey conversation{{communication::Protocol::Aprs, settings.local_station}, {communication::Protocol::Aprs, peer}};
        ::aprs::PageResult count;
        service->messages(conversation, {0, 0}, nullptr, 0, count);
        if (action == "aprs-message-pages" && count.total != 70) throw std::runtime_error("Expected 70 private fixture messages");
        if (!::chat::ui::runtime::openConversation(::ui::aprs_runtime::chatId(conversation))) throw std::runtime_error("Cannot open conversation");
        tick_for(shell, host, std::chrono::milliseconds(350));
        auto* root = lv_screen_active();
        auto find = [](auto&& self, lv_obj_t* object, const char* text) -> lv_obj_t*
        {
            if (lv_obj_check_type(object, &lv_label_class) && std::strcmp(lv_label_get_text(object), text) == 0) return object;
            for (uint32_t i = 0; i < lv_obj_get_child_count(object); ++i)
                if (auto* found = self(self, lv_obj_get_child(object, i), text)) return found;
            return nullptr;
        };
        auto click = [&](const char* text)
        {
            auto* label = find(find, root, text);
            if (!label) throw std::runtime_error(std::string("Paging control missing: ") + text);
            auto* control = lv_obj_get_parent(label);
            if (lv_obj_has_state(control, LV_STATE_DISABLED)) throw std::runtime_error("Paging control disabled");
            lv_group_focus_obj(control);
            lv_obj_send_event(control, LV_EVENT_CLICKED, nullptr);
            tick_for(shell, host, std::chrono::milliseconds(100));
        };
        if (action == "aprs-message-rejected")
        {
            const auto before = count.total;
            click("Send");
            press_char(shell, 'x');
            tick_for(shell, host, std::chrono::milliseconds(150));
            auto* draft = lv_group_get_focused(lv_group_get_default());
            click("Send");
            service->messages(conversation, {0, 0}, nullptr, 0, count);
            if (!lv_obj_is_valid(draft) || !lv_obj_check_type(draft, &lv_textarea_class) ||
                std::strcmp(lv_textarea_get_text(draft), "x") != 0 || find(find, root, "Message queued") || count.total != before)
                throw std::runtime_error("Disabled RF must reject without a queued notice or a stored message");
            std::cout << "Disabled RF preserved the draft without a queued message\n";
            return;
        }
        std::array<bool, 70> seen{};
        unsigned maximum_rows = 0;
        for (unsigned page = 0; page < 70; ++page)
        {
            unsigned rows = 0;
            auto visit = [&](auto&& self, lv_obj_t* object) -> void
            {
                if (lv_obj_check_type(object, &lv_label_class))
                {
                    const std::string text = lv_label_get_text(object);
                    if (text.starts_with("UI message "))
                    {
                        const auto index = std::stoul(text.substr(11));
                        if (index >= seen.size() || seen[index]) throw std::runtime_error("Duplicate or invalid message page");
                        seen[index] = true;
                        ++rows;
                    }
                }
                for (uint32_t i = 0; i < lv_obj_get_child_count(object); ++i) self(self, lv_obj_get_child(object, i));
            };
            visit(visit, root);
            if (!rows || rows > ::ui::chat::ChatWorkspaceSnapshot::kMaxMessages) throw std::runtime_error("Message widgets exceed the shared page budget");
            maximum_rows = std::max(maximum_rows, rows);
            if (seen.front()) break;
            lv_group_send_data(lv_group_get_default(), LV_KEY_PREV);
            tick_for(shell, host, std::chrono::milliseconds(250));
        }
        if (!std::all_of(seen.begin(), seen.end(), [](bool value)
                         { return value; })) throw std::runtime_error("History older than 64 messages is inaccessible");
        for (unsigned page = 0; page < seen.size() && !find(find, root, "UI message 69"); ++page)
        {
            lv_group_send_data(lv_group_get_default(), LV_KEY_NEXT);
            tick_for(shell, host, std::chrono::milliseconds(250));
        }
        if (!find(find, root, "UI message 69")) throw std::runtime_error("Newer did not return to the latest message");
        std::cout << "Shared Chat paging reached all 70 messages; maximum live message rows=" << maximum_rows << "\n";
        return;
    }
    if (action == "aprs-navigation-cycles")
    {
        if (!std::getenv("TRAIL_MATE_SETTINGS_ROOT")) throw std::runtime_error("Private navigation store required");
        if (!::ui::aprs_runtime::openSettings(lv_screen_active())) throw std::runtime_error("Cannot open APRS settings");
        auto* root = lv_obj_get_child(lv_screen_active(), -1);
        auto find = [](auto&& self, lv_obj_t* object, const char* text) -> lv_obj_t*
        {
            if (lv_obj_check_type(object, &lv_label_class) && std::strcmp(lv_label_get_text(object), text) == 0) return object;
            for (uint32_t i = 0; i < lv_obj_get_child_count(object); ++i)
                if (auto* found = self(self, lv_obj_get_child(object, i), text)) return found;
            return nullptr;
        };
        auto click = [&](const char* text)
        {
            auto* label = find(find, root, text);
            if (!label) throw std::runtime_error(std::string("Navigation control missing: ") + text);
            lv_group_focus_obj(lv_obj_get_parent(label));
            lv_obj_send_event(lv_obj_get_parent(label), LV_EVENT_CLICKED, nullptr);
            tick_for(shell, host, std::chrono::milliseconds(80));
        };
        for (unsigned i = 0; i < 100; ++i)
        {
            click("General & identity");
            click("Menu");
            auto* general = find(find, root, "General & identity");
            if (!general || lv_group_get_focused(lv_group_get_default()) != lv_obj_get_parent(general))
                throw std::runtime_error("Navigation ancestor focus was not restored");
        }
        click("Menu");
        aprs_release_observed = false;
        const lv_event_cb_t deleted = +[](lv_event_t*)
        { aprs_release_observed = true; };
        lv_obj_add_event_cb(root, deleted, LV_EVENT_DELETE, nullptr);
        click("Back");
        if (!aprs_release_observed) throw std::runtime_error("Menu cycles retained navigation history");
        std::cout << "Native 100 navigation cycles, ancestor focus and root exit passed\n";
        return;
    }
    if (action == "aprs-radio-scan-empty" || action == "aprs-radio-scan-unavailable")
    {
        const char* bus = std::getenv("DBUS_SYSTEM_BUS_ADDRESS");
        if (!std::getenv("TRAIL_MATE_SETTINGS_ROOT") || !bus || std::string(bus).find("unix:path=/tmp/tm-ui-scan-") != 0)
            throw std::runtime_error("Private scan bus/store required");
        auto* control = ::platform::ui::aprs::radio();
        if (!control || !::ui::aprs_runtime::openRadio(lv_screen_active()))
            throw std::runtime_error("Cannot open scan control");
        tick_for(shell, host, std::chrono::milliseconds(200));
        auto* root = lv_obj_get_child(lv_screen_active(), -1);
        auto find = [](auto&& self, lv_obj_t* object, const char* text) -> lv_obj_t*
        {
            if (lv_obj_check_type(object, &lv_label_class) && std::strcmp(lv_label_get_text(object), text) == 0) return object;
            for (uint32_t i = 0; i < lv_obj_get_child_count(object); ++i)
                if (auto* found = self(self, lv_obj_get_child(object, i), text)) return found;
            return nullptr;
        };
        auto* selected = find(find, root, "Selected device");
        if (!selected) throw std::runtime_error("Selected-device entry missing");
        lv_obj_send_event(lv_obj_get_parent(selected), LV_EVENT_CLICKED, nullptr);
        const bool unavailable = action.ends_with("-unavailable");
        bool seen_scanning = false, backend_terminal = false, shown = false;
        for (unsigned i = 0; i < 340 && !shown; ++i)
        {
            tick_for(shell, host, std::chrono::milliseconds(50));
            radio_link::Snapshot snapshot;
            control->snapshot(snapshot);
            seen_scanning = seen_scanning || snapshot.phase == radio_link::Phase::Scanning;
            backend_terminal = unavailable ? snapshot.error == radio_link::Error::BackendUnavailable
                                           : seen_scanning && snapshot.phase != radio_link::Phase::Scanning && snapshot.error == radio_link::Error::None;
            shown = backend_terminal && find(find, root, unavailable ? "Bluetooth unavailable" : "No radios found");
        }
        if (!backend_terminal) throw std::runtime_error("Scan fixture did not reach its expected terminal state");
        if (!shown) throw std::runtime_error("Terminal scan state still shows stale scanning text");
        auto* retry = find(find, root, "Scan again");
        if (!retry) throw std::runtime_error("Completed scan offers no retry");
        if (!unavailable)
        {
            lv_group_focus_obj(lv_obj_get_parent(retry));
            press(shell, InputKey::Enter);
            bool restarted = false, completed = false;
            for (unsigned i = 0; i < 340 && !completed; ++i)
            {
                tick_for(shell, host, std::chrono::milliseconds(50));
                radio_link::Snapshot snapshot;
                control->snapshot(snapshot);
                restarted = restarted || snapshot.phase == radio_link::Phase::Scanning;
                completed = restarted && snapshot.phase != radio_link::Phase::Scanning && find(find, root, "No radios found");
            }
            if (!completed) throw std::runtime_error("Keyboard scan retry did not complete");
        }
        std::cout << "Native scan completion/retry passed: " << action << '\n';
        return;
    }
    if (action == "aprs-radio-diagnostics-rx")
    {
        const char* bus = std::getenv("DBUS_SYSTEM_BUS_ADDRESS");
        if (!std::getenv("TRAIL_MATE_SETTINGS_ROOT") || !bus || std::string(bus).find("unix:path=/tmp/tm-ui-radio-") != 0)
            throw std::runtime_error("Private radio diagnostic bus/store required");
        auto* control = ::platform::ui::aprs::radio();
        if (!control || !::ui::aprs_runtime::openRadio(lv_screen_active()))
            throw std::runtime_error("Radio diagnostic control unavailable");
        tick_for(shell, host, std::chrono::milliseconds(200));
        auto* root = lv_obj_get_child(lv_screen_active(), -1);
        auto find = [](auto&& self, lv_obj_t* object, const std::string& text, bool prefix = false) -> lv_obj_t*
        {
            if (lv_obj_check_type(object, &lv_label_class))
            {
                const std::string value = lv_label_get_text(object);
                if (value == text || (prefix && value.starts_with(text))) return object;
            }
            for (uint32_t i = 0; i < lv_obj_get_child_count(object); ++i)
                if (auto* found = self(self, lv_obj_get_child(object, i), text, prefix)) return found;
            return nullptr;
        };
        auto* diagnostics = find(find, root, "Diagnostics");
        if (!diagnostics) throw std::runtime_error("Diagnostics entry missing");
        lv_obj_send_event(lv_obj_get_parent(diagnostics), LV_EVENT_CLICKED, nullptr);
        tick_for(shell, host, std::chrono::milliseconds(250));
        auto* phase = find(find, root, "Connecting");
        auto* firmware = find(find, root, "Firmware: ", true);
        auto* counters = find(find, root, "RX 0 / ingress loss 0 / capture loss 0");
        if (!phase || !firmware || !counters) throw std::runtime_error("Delayed diagnostic baseline missing");
        auto* body = lv_obj_get_parent(counters);
        auto* menu = find(find, root, "Menu");
        auto* focus = menu ? lv_obj_get_parent(menu) : nullptr;
        if (!focus) throw std::runtime_error("Diagnostic footer missing");
        lv_group_focus_obj(focus);
        aprs_release_observed = false;
        const lv_event_cb_t deleted = +[](lv_event_t*)
        { aprs_release_observed = true; };
        lv_obj_add_event_cb(body, deleted, LV_EVENT_DELETE, nullptr);
        bool updated = false;
        for (unsigned i = 0; i < 300 && !updated; ++i)
        {
            tick_for(shell, host, std::chrono::milliseconds(50));
            radio_link::Snapshot snapshot;
            control->snapshot(snapshot);
            const auto expected = "RX " + std::to_string(snapshot.rx_frames) + " / ingress loss " + std::to_string(snapshot.ingress_drops) + " / capture loss " + std::to_string(snapshot.capture_drops);
            updated = snapshot.rx_frames >= 2 && find(find, root, expected) == counters &&
                      find(find, root, "Firmware: 8.01.49") == firmware;
        }
        if (!updated) throw std::runtime_error("Diagnostic firmware/RX counters did not update live");
        if (aprs_release_observed || lv_group_get_focused(lv_group_get_default()) != focus)
            throw std::runtime_error("Diagnostic update rebuilt the page or lost focus");
        lv_obj_remove_event_cb(body, deleted);
        std::cout << "Native private-GIO diagnostics firmware/RX update and focus passed\n";
        return;
    }
    if (action == "aprs-radio-live-status")
    {
        if (!std::getenv("TRAIL_MATE_SETTINGS_ROOT")) throw std::runtime_error("Private radio-status store required");
        auto* service = ::platform::ui::aprs::service();
        auto* control = ::platform::ui::aprs::radio();
        radio_link::RadioLinkSettings radio;
        std::uint64_t revision = 0;
        if (!service || !control) throw std::runtime_error("Radio-status service unavailable");
        control->settings(radio, revision);
        if (radio.enabled) throw std::runtime_error("Radio-status test requires adapter disabled");
        auto* runtime = static_cast<::platform::linux_runtime::LinuxAprsRuntime*>(service);
        struct Resume
        {
            ::platform::linux_runtime::LinuxAprsRuntime* runtime;
            ~Resume() { runtime->setSuspended(::platform::linux_runtime::AprsSuspendSource::Maintenance, false); }
        } resume{runtime};
        if (!::ui::aprs_runtime::openRadio(lv_screen_active())) throw std::runtime_error("Cannot open radio status");
        tick_for(shell, host, std::chrono::milliseconds(300));
        auto* root = lv_obj_get_child(lv_screen_active(), -1);
        auto find = [](auto&& self, lv_obj_t* object, const char* text) -> lv_obj_t*
        {
            if (lv_obj_check_type(object, &lv_label_class) && std::strcmp(lv_label_get_text(object), text) == 0) return object;
            for (uint32_t i = 0; i < lv_obj_get_child_count(object); ++i)
                if (auto* found = self(self, lv_obj_get_child(object, i), text)) return found;
            return nullptr;
        };
        auto* label = find(find, root, "Disabled");
        if (!label) throw std::runtime_error("Initial radio state is not Disabled");
        auto* row = lv_obj_get_parent(label);
        lv_group_focus_obj(row);
        aprs_release_observed = false;
        const lv_event_cb_t deleted = +[](lv_event_t*)
        { aprs_release_observed = true; };
        lv_obj_add_event_cb(row, deleted, LV_EVENT_DELETE, nullptr);
        runtime->setSuspended(::platform::linux_runtime::AprsSuspendSource::Maintenance, true);
        bool backend_paused = false;
        for (unsigned i = 0; i < 60; ++i)
        {
            tick_for(shell, host, std::chrono::milliseconds(50));
            radio_link::Snapshot snapshot;
            control->snapshot(snapshot);
            backend_paused = backend_paused || snapshot.phase == radio_link::Phase::Suspended;
            if (find(find, root, "Paused")) break;
        }
        if (!backend_paused) throw std::runtime_error("Radio runtime did not enter Suspended");
        if (!find(find, root, "Paused")) throw std::runtime_error("Radio status did not update to Paused");
        if (aprs_release_observed || lv_group_get_focused(lv_group_get_default()) != row)
            throw std::runtime_error("Radio status update rebuilt the focused control");
        runtime->setSuspended(::platform::linux_runtime::AprsSuspendSource::Maintenance, false);
        for (unsigned i = 0; i < 60 && !find(find, root, "Disabled"); ++i)
            tick_for(shell, host, std::chrono::milliseconds(50));
        if (!find(find, root, "Disabled")) throw std::runtime_error("Radio status did not recover to Disabled");
        lv_obj_remove_event_cb(row, deleted);
        std::cout << "Native radio status pause/resume and focus preservation passed\n";
        return;
    }
    if (action == "aprs-editor-mask-navigation" || action == "aprs-editor-mask-cancel" || action == "aprs-editor-choice-save" ||
        action == "aprs-editor-choice-cancel" || action == "aprs-editor-number-save" ||
        action == "aprs-editor-number-cancel" || action == "aprs-editor-number-invalid")
    {
        if (!std::getenv("TRAIL_MATE_SETTINGS_ROOT")) throw std::runtime_error("Private editor store required");
        auto* service = ::platform::ui::aprs::service();
        ::aprs::Settings settings;
        std::uint64_t before = 0;
        if (!service || service->settings(settings, before) != radio_link::Error::None || settings.radio_tx_permitted)
            throw std::runtime_error("Editor test requires service and RF TX disabled");
        if (settings.presentation.station_category_mask != 127)
            throw std::runtime_error("Editor test requires the default category mask");
        if (!::ui::aprs_runtime::openSettings(lv_screen_active())) throw std::runtime_error("Cannot open editor settings");
        auto* root = lv_obj_get_child(lv_screen_active(), -1);
        auto find = [](auto&& self, lv_obj_t* object, const char* text) -> lv_obj_t*
        {
            if (lv_obj_check_type(object, &lv_label_class) && std::strcmp(lv_label_get_text(object), text) == 0) return object;
            for (uint32_t i = 0; i < lv_obj_get_child_count(object); ++i)
                if (auto* found = self(self, lv_obj_get_child(object, i), text)) return found;
            return nullptr;
        };
        auto click = [&](const char* text)
        {
            tick_for(shell, host, std::chrono::milliseconds(250));
            auto* label = find(find, root, text);
            if (!label) throw std::runtime_error(std::string("Editor control missing: ") + text);
            lv_obj_send_event(lv_obj_get_parent(label), LV_EVENT_CLICKED, nullptr);
        };
        const bool choice = action.find("-choice-") != std::string::npos;
        const bool number = action.find("-number-") != std::string::npos;
        if (choice || number)
        {
            const bool cancel = action.ends_with("-cancel");
            const bool invalid = action.ends_with("-invalid");
            const auto original_source = settings.position.source;
            const auto original_age = settings.position.maximum_fix_age_ms;
            click("Position");
            click(choice ? "Position source" : "Max fix age");
            tick_for(shell, host, std::chrono::milliseconds(250));
            auto* input = lv_group_get_focused(lv_group_get_default());
            if (choice)
            {
                if (!lv_obj_check_type(input, &lv_dropdown_class)) throw std::runtime_error("Choice input missing");
                press(shell, InputKey::Enter);
                tick_for(shell, host, std::chrono::milliseconds(150));
                if (!lv_dropdown_is_open(input)) throw std::runtime_error("Choice did not open");
                press(shell, InputKey::Down);
                tick_for(shell, host, std::chrono::milliseconds(150));
                press(shell, InputKey::Enter);
                tick_for(shell, host, std::chrono::milliseconds(150));
                if (lv_dropdown_is_open(input) || lv_dropdown_get_selected(input) != 1)
                    throw std::runtime_error("Choice keyboard selection failed");
            }
            else
            {
                if (!lv_obj_check_type(input, &lv_textarea_class)) throw std::runtime_error("Number input missing");
                lv_textarea_set_cursor_pos(input, LV_TEXTAREA_CURSOR_LAST);
                const auto length = std::strlen(lv_textarea_get_text(input));
                for (std::size_t i = 0; i < length; ++i)
                {
                    press(shell, InputKey::Backspace);
                    tick_for(shell, host, std::chrono::milliseconds(60));
                }
                if (lv_textarea_get_text(input)[0]) throw std::runtime_error("Number backspace failed");
                for (const char ch : std::string(invalid ? "0" : "25"))
                {
                    press_char(shell, ch);
                    tick_for(shell, host, std::chrono::milliseconds(60));
                }
            }
            press(shell, InputKey::Down);
            tick_for(shell, host, std::chrono::milliseconds(150));
            if (number)
            {
                auto* unit = lv_group_get_focused(lv_group_get_default());
                if (!unit || !lv_obj_check_type(unit, &lv_dropdown_class) || lv_dropdown_get_selected(unit) != 0)
                    throw std::runtime_error("Max fix age should use seconds");
                press(shell, InputKey::Down);
                tick_for(shell, host, std::chrono::milliseconds(150));
            }
            if (choice && (lv_dropdown_is_open(input) || lv_dropdown_get_selected(input) != 1))
                throw std::runtime_error("Leaving dropdown changed its selection");
            if (cancel)
            {
                press(shell, InputKey::Down);
                tick_for(shell, host, std::chrono::milliseconds(150));
            }
            auto* action_label = find(find, root, cancel ? "Cancel" : "Save");
            if (!action_label || lv_group_get_focused(lv_group_get_default()) != lv_obj_get_parent(action_label))
                throw std::runtime_error("Editor action not keyboard reachable");
            press(shell, InputKey::Enter);
            tick_for(shell, host, std::chrono::milliseconds(500));
            std::uint64_t revision = 0;
            if (cancel || invalid)
            {
                if (service->settings(settings, revision) != radio_link::Error::None || revision != before ||
                    settings.position.source != original_source || settings.position.maximum_fix_age_ms != original_age)
                    throw std::runtime_error("Cancel or rejection changed persisted settings");
                if (invalid && (!lv_obj_is_valid(input) || !find(find, root, "Invalid value")))
                    throw std::runtime_error("Rejected number did not retain an editable error");
            }
            else
            {
                bool committed = false;
                for (unsigned i = 0; i < 100 && !committed; ++i)
                {
                    tick_for(shell, host, std::chrono::milliseconds(50));
                    committed = service->settings(settings, revision) == radio_link::Error::None && revision > before &&
                                (choice ? settings.position.source == ::aprs::PositionSource::LocalGnss : settings.position.maximum_fix_age_ms == 25000);
                }
                if (!committed) throw std::runtime_error("Editor value did not persist");
                tick_for(shell, host, std::chrono::milliseconds(300));
            }
            if (!invalid)
            {
                auto* field_label = find(find, root, choice ? "Position source" : "Max fix age");
                if (find(find, root, "Cancel") || !field_label ||
                    lv_group_get_focused(lv_group_get_default()) != lv_obj_get_parent(field_label))
                    throw std::runtime_error("Editor did not close and restore field focus");
                if (!cancel && (!find(find, root, "Saved") || !find(find, root, choice ? "Local GNSS" : "25 s")))
                    throw std::runtime_error("Saved editor value was not presented");
            }
            if (settings.radio_tx_permitted) throw std::runtime_error("Editor test enabled RF TX");
            std::cout << "Native editor case passed: " << action << " revision=" << revision << '\n';
            return;
        }
        click("Display & map");
        click("Station categories");
        tick_for(shell, host, std::chrono::milliseconds(250));
        auto* first = lv_group_get_focused(lv_group_get_default());
        if (!first || !lv_obj_check_type(first, &lv_checkbox_class) || !lv_obj_has_state(first, LV_STATE_CHECKED))
            throw std::runtime_error("First category is not initially checked/focused");
        press(shell, InputKey::Down);
        tick_for(shell, host, std::chrono::milliseconds(200));
        auto* second = lv_group_get_focused(lv_group_get_default());
        if (first == second || !second || !lv_obj_check_type(second, &lv_checkbox_class))
            throw std::runtime_error("Category Down did not move focus");
        if (!lv_obj_has_state(first, LV_STATE_CHECKED))
            throw std::runtime_error("Moving category focus unexpectedly cleared Mic-E");
        press(shell, InputKey::Enter);
        tick_for(shell, host, std::chrono::milliseconds(150));
        if (lv_obj_has_state(second, LV_STATE_CHECKED)) throw std::runtime_error("Enter did not toggle Position");
        press(shell, InputKey::Up);
        tick_for(shell, host, std::chrono::milliseconds(150));
        if (lv_obj_has_state(second, LV_STATE_CHECKED))
            throw std::runtime_error("Moving category focus unexpectedly checked Position");
        for (unsigned i = 0; i < 7; ++i)
        {
            press(shell, InputKey::Down);
            tick_for(shell, host, std::chrono::milliseconds(100));
        }
        auto* save = find(find, root, "Save");
        if (!save || lv_group_get_focused(lv_group_get_default()) != lv_obj_get_parent(save))
            throw std::runtime_error("Category navigation did not reach Save");
        if (action == "aprs-editor-mask-cancel")
        {
            press(shell, InputKey::Down);
            tick_for(shell, host, std::chrono::milliseconds(150));
            press(shell, InputKey::Enter);
            tick_for(shell, host, std::chrono::milliseconds(350));
            std::uint64_t revision = 0;
            if (service->settings(settings, revision) != radio_link::Error::None || revision != before ||
                settings.presentation.station_category_mask != 127 || find(find, root, "Cancel") || !find(find, root, "All"))
                throw std::runtime_error("Cancel persisted a category draft or kept the editor open");
            std::cout << "Native editor category cancel preserved settings revision=" << revision << '\n';
            return;
        }
        press(shell, InputKey::Enter);
        bool committed = false;
        for (unsigned i = 0; i < 100 && !committed; ++i)
        {
            tick_for(shell, host, std::chrono::milliseconds(50));
            std::uint64_t revision = 0;
            committed = service->settings(settings, revision) == radio_link::Error::None && revision > before &&
                        settings.presentation.station_category_mask == 125 && !settings.radio_tx_permitted;
        }
        if (!committed) throw std::runtime_error("Keyboard-selected category mask did not persist as 125");
        tick_for(shell, host, std::chrono::milliseconds(300));
        if (!find(find, root, "6 selected")) throw std::runtime_error("Category summary exposed a raw mask");
        std::cout << "Native editor checkbox navigation/toggle/save passed; category mask=125\n";
        return;
    }
    if (action == "aprs-node-display-on" || action == "aprs-node-display-off" ||
        action == "aprs-contact-display-on" || action == "aprs-contact-display-off" ||
        action == "aprs-node-display-age-only" || action == "aprs-node-display-path-only" ||
        action == "aprs-contact-display-age-only" || action == "aprs-contact-display-distance-only")
    {
        if (!std::getenv("TRAIL_MATE_SETTINGS_ROOT"))
            throw std::runtime_error("Display policy captures require private settings");
        auto* service = ::platform::ui::aprs::service();
        auto* control = ::platform::ui::aprs::radio();
        ::aprs::Settings settings;
        radio_link::RadioLinkSettings radio;
        std::uint64_t revision = 0, radio_revision = 0;
        if (!service || !control || service->settings(settings, revision) != radio_link::Error::None)
            throw std::runtime_error("Display policy service unavailable");
        control->settings(radio, radio_revision);
        if (radio.enabled || settings.radio_tx_permitted)
            throw std::runtime_error("Display policy captures require radio and TX disabled");
        const bool enabled = action.ends_with("-on");
        const bool show_age = enabled || action.ends_with("-age-only");
        const bool show_path = enabled || action.ends_with("-path-only");
        const bool show_distance = enabled || action.ends_with("-distance-only");
        settings.presentation.show_age = show_age;
        settings.presentation.show_path = show_path;
        settings.presentation.show_distance = show_distance;
        const auto before = revision;
        if (service->requestSettingsReplace(0xD150, revision, settings).admission == radio_link::Admission::Rejected)
            throw std::runtime_error("Display policy save rejected");
        bool committed = false;
        for (unsigned i = 0; i < 100 && !committed; ++i)
        {
            tick_for(shell, host, std::chrono::milliseconds(50));
            committed = service->settings(settings, revision) == radio_link::Error::None && revision > before &&
                        settings.presentation.show_age == show_age && settings.presentation.show_path == show_path &&
                        settings.presentation.show_distance == show_distance;
        }
        if (!committed) throw std::runtime_error("Display policy save did not commit");
        auto find = [](auto&& self, lv_obj_t* object, const std::string& text, bool prefix = false) -> lv_obj_t*
        {
            if (lv_obj_check_type(object, &lv_label_class))
            {
                const std::string value = lv_label_get_text(object);
                if (value == text || (prefix && value.starts_with(text))) return object;
            }
            for (uint32_t i = 0; i < lv_obj_get_child_count(object); ++i)
                if (auto* result = self(self, lv_obj_get_child(object, i), text, prefix)) return result;
            return nullptr;
        };
        if (action.starts_with("aprs-node"))
        {
            communication::PositionView position;
            communication::AprsStationId station;
            station.callsign.bytes = {'B', 'I', '8', 'T', 'C', 'X'};
            station.callsign.size = 6;
            station.ssid = 15;
            position.station = {communication::Protocol::Aprs, station};
            position.valid = true;
            position.latitude = 49.05833;
            position.longitude = -72.02917;
            position.symbol_table = '/';
            position.symbol_code = '[';
            position.source.domain = communication::IngressDomain::Radio;
            position.source.protocol = communication::Protocol::Aprs;
            position.source.boot_id = 1;
            position.source.observed_at_ms = static_cast<std::uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count()) - 12000;
            const std::string route = "WIDE1-1,WIDE2-1";
            position.path.size = static_cast<std::uint16_t>(route.size());
            std::copy(route.begin(), route.end(), position.path.bytes.begin());
            if (!::ui::aprs_runtime::openPositionInfo(lv_screen_active(), position))
                throw std::runtime_error("Display policy Node info failed to open");
            tick_for(shell, host, std::chrono::milliseconds(500));
            auto* root = lv_obj_get_child(lv_screen_active(), -1);
            if (bool(find(find, root, "Received ", true)) != show_age ||
                bool(find(find, root, "Path: WIDE1-1,WIDE2-1")) != show_path ||
                (!show_age && !find(find, root, "APRS RF")))
                throw std::runtime_error("Node info ignored age/path display policy");
            const unsigned steps = show_path ? 4 : 3;
            for (unsigned i = 0; i < steps; ++i)
            {
                press(shell, InputKey::Down);
                tick_for(shell, host, std::chrono::milliseconds(150));
            }
            auto* message = find(find, root, "Message");
            auto* message_button = message ? lv_obj_get_parent(message) : nullptr;
            if (!message_button || lv_group_get_focused(lv_group_get_default()) != message_button)
                throw std::runtime_error("Node info keyboard could not reach Message");
            lv_area_t button_bounds{}, body_bounds{};
            lv_obj_get_coords(message_button, &button_bounds);
            lv_obj_get_coords(lv_obj_get_parent(message_button), &body_bounds);
            if (button_bounds.y1 < body_bounds.y1 || button_bounds.y2 > body_bounds.y2)
                throw std::runtime_error("Node info focused Message is clipped");
            auto* age = find(find, root, show_age ? "Received " : "APRS RF", show_age);
            if (!age) throw std::runtime_error("Node info age label missing");
            const std::string before_age = lv_label_get_text(age);
            auto* body = lv_obj_get_parent(message_button);
            const auto scroll = lv_obj_get_scroll_y(body);
            const auto child_count = lv_obj_get_child_count(body);
            aprs_release_observed = false;
            const lv_event_cb_t watch_delete = +[](lv_event_t*)
            { aprs_release_observed = true; };
            lv_obj_add_event_cb(body, watch_delete, LV_EVENT_DELETE, nullptr);
            tick_for(shell, host, std::chrono::milliseconds(1400));
            if (aprs_release_observed)
                throw std::runtime_error("Node info age refresh rebuilt its body");
            lv_obj_remove_event_cb(body, watch_delete);
            if (lv_group_get_focused(lv_group_get_default()) != message_button ||
                lv_obj_get_scroll_y(body) != scroll || lv_obj_get_child_count(body) != child_count ||
                find(find, root, show_age ? "Received " : "APRS RF", show_age) != age)
                throw std::runtime_error("Node info age refresh disturbed focus, scroll or objects");
            const bool advanced = before_age != lv_label_get_text(age);
            if (advanced != show_age)
                throw std::runtime_error("Node info live age did not respect display policy");
            std::cout << "Native live age advanced=" << advanced << " focus/scroll/objects preserved\n";
            for (unsigned i = 0; i < steps; ++i)
            {
                press(shell, InputKey::Up);
                tick_for(shell, host, std::chrono::milliseconds(150));
            }
            if (lv_group_get_focused(lv_group_get_default()) != find(find, root, "BI8TCX-15"))
                throw std::runtime_error("Node info keyboard could not return to callsign");
            std::cout << "Node info detail/Message keyboard scrolling verified\n";
        }
        else
        {
            tick_for(shell, host, std::chrono::milliseconds(2500));
            std::string age_prefix = ::ui::i18n::tr("Received %s / %s");
            age_prefix.resize(age_prefix.find("%s"));
            auto* age = find(find, lv_screen_active(), age_prefix, true);
            if (!find(find, lv_screen_active(), ::ui::i18n::tr("APRS / RF")) ||
                bool(find(find, lv_screen_active(), ::ui::i18n::tr("Distance unknown"))) != show_distance ||
                bool(age) != show_age || !find(find, lv_screen_active(), "BI8TCX-15 [UI fixture]"))
                throw std::runtime_error("APRS contact card ignored distance policy or fixture missing");
            auto* focused = lv_group_get_focused(lv_group_get_default());
            if (age)
            {
                const std::string before = lv_label_get_text(age);
                aprs_release_observed = false;
                const lv_event_cb_t deleted = +[](lv_event_t*)
                { aprs_release_observed = true; };
                lv_obj_add_event_cb(age, deleted, LV_EVENT_DELETE, nullptr);
                tick_for(shell, host, std::chrono::milliseconds(2200));
                if (aprs_release_observed || before == lv_label_get_text(age))
                    throw std::runtime_error("Contact age did not advance in place");
                lv_obj_remove_event_cb(age, deleted);
            }
            if (lv_group_get_focused(lv_group_get_default()) != focused)
                throw std::runtime_error("Contact age update disturbed keyboard focus");
        }
        std::cout << "Native display policy verified " << action << " revision=" << revision << '\n';
        return;
    }
    if (action == "aprs-symbol-browser" || action == "aprs-symbol-next" || action == "aprs-symbol-alternate" ||
        action == "aprs-symbol-save" || action == "aprs-symbol-verify" || action == "aprs-symbol-menu" || action == "aprs-symbol-menu-keys" ||
        action == "aprs-symbol-overlay-preview" || action == "aprs-symbol-overlay-save" ||
        action == "aprs-symbol-overlay-cancel" || action == "aprs-symbol-overlay-verify")
    {
        if (!std::getenv("TRAIL_MATE_SETTINGS_ROOT"))
            throw std::runtime_error("Symbol captures require private settings");
        if (!::ui::aprs_runtime::openSettings(lv_screen_active()))
            throw std::runtime_error("Cannot open APRS settings");
        auto* capture_root = lv_obj_get_child(lv_screen_active(), -1);
        auto find = [](auto&& self, lv_obj_t* object, const char* text) -> lv_obj_t*
        {
            if (lv_obj_check_type(object, &lv_label_class) &&
                std::strcmp(lv_label_get_text(object), text) == 0) return object;
            for (uint32_t i = 0; i < lv_obj_get_child_count(object); ++i)
                if (auto* found = self(self, lv_obj_get_child(object, i), text)) return found;
            return nullptr;
        };
        auto click = [&](const char* text)
        {
            tick_for(shell, host, std::chrono::milliseconds(300));
            auto* label = find(find, capture_root, text);
            if (!label) throw std::runtime_error(std::string("Missing APRS symbol control: ") + text);
            auto* control = lv_obj_get_parent(label);
            if (!lv_obj_check_type(control, &lv_button_class) || lv_obj_has_state(control, LV_STATE_DISABLED))
                throw std::runtime_error("Symbol control is not an enabled button");
            lv_obj_send_event(control, LV_EVENT_CLICKED, nullptr);
        };
        click("General & identity");
        click("Symbol presets");
        if (action.find("aprs-symbol-overlay-") == 0)
        {
            auto* service = ::platform::ui::aprs::service();
            ::aprs::Settings initial;
            std::uint64_t before = 0;
            if (!service || service->settings(initial, before) != radio_link::Error::None ||
                initial.enabled || initial.radio_tx_permitted)
                throw std::runtime_error("Overlay captures require APRS and TX disabled");
            if (action == "aprs-symbol-overlay-verify")
            {
                if (initial.symbols[0][0] != 'A' || initial.symbols[0][1] != '#' || initial.selected_symbol != 0)
                    throw std::runtime_error("Persisted overlay symbol did not reload as A#");
                std::cout << "Verified persisted overlay A# revision=" << before << '\n';
                return;
            }
            click("Person");
            click("Menu");
            click("Switch symbol table");
            click("Overlay digipeater");
            tick_for(shell, host, std::chrono::milliseconds(300));
            auto find_input = [](auto&& self, lv_obj_t* object) -> lv_obj_t*
            {
                if (lv_obj_check_type(object, &lv_textarea_class)) return object;
                for (uint32_t i = 0; i < lv_obj_get_child_count(object); ++i)
                    if (auto* found = self(self, lv_obj_get_child(object, i))) return found;
                return nullptr;
            };
            auto* input = find_input(find_input, capture_root);
            if (!input) throw std::runtime_error("Alternate symbol overlay input missing");
            lv_group_focus_obj(input);
            press_char(shell, 'A');
            tick_for(shell, host, std::chrono::milliseconds(300));
            if (std::strcmp(lv_textarea_get_text(input), "A") != 0)
                throw std::runtime_error("Overlay did not accept keyboard input");
            if (action == "aprs-symbol-overlay-preview") return;
            if (action == "aprs-symbol-overlay-cancel")
            {
                click("Back");
                tick_for(shell, host, std::chrono::milliseconds(500));
                ::aprs::Settings stored;
                std::uint64_t revision = 0;
                if (service->settings(stored, revision) != radio_link::Error::None || revision != before ||
                    stored.symbols != initial.symbols || stored.selected_symbol != initial.selected_symbol ||
                    stored.enabled || stored.radio_tx_permitted ||
                    !find(find, capture_root, "Symbols / Alternate"))
                    throw std::runtime_error("Cancel changed persisted symbol or left the wrong page");
                std::cout << "Overlay canceled without changing settings revision=" << revision << '\n';
                return;
            }
            click("Save & use");
            bool committed = false;
            for (unsigned i = 0; i < 100 && !committed; ++i)
            {
                tick_for(shell, host, std::chrono::milliseconds(50));
                ::aprs::Settings stored;
                std::uint64_t revision = 0;
                committed = service->settings(stored, revision) == radio_link::Error::None && revision > before &&
                            stored.symbols[0][0] == 'A' && stored.symbols[0][1] == '#' &&
                            stored.selected_symbol == 0 && !stored.enabled && !stored.radio_tx_permitted;
            }
            if (!committed) throw std::runtime_error("Overlay A# Save & use did not commit");
            std::cout << "Overlay A# committed with APRS and TX disabled\n";
            return;
        }
        auto verify_symbol = [&]()
        {
            ::aprs::Settings stored;
            std::uint64_t revision = 0;
            auto* service = ::platform::ui::aprs::service();
            if (!service || service->settings(stored, revision) != radio_link::Error::None ||
                stored.symbols[0][0] != '/' || stored.symbols[0][1] != '!' || stored.selected_symbol != 0 ||
                stored.enabled || stored.radio_tx_permitted)
                throw std::runtime_error("Symbol persistence or disabled-radio invariant failed");
            std::cout << "Verified persisted symbol /! active=0 APRS=off TX=off revision=" << revision << '\n';
        };
        if (action == "aprs-symbol-verify")
        {
            verify_symbol();
            tick_for(shell, host, std::chrono::milliseconds(300));
            return;
        }
        click("Person");
        if (action == "aprs-symbol-save")
        {
            ::aprs::Settings initial;
            std::uint64_t before = 0;
            auto* service = ::platform::ui::aprs::service();
            if (!service || service->settings(initial, before) != radio_link::Error::None ||
                initial.enabled || initial.radio_tx_permitted)
                throw std::runtime_error("Symbol save requires APRS and TX disabled");
            click("Police");
            click("Save & use");
            bool committed = false;
            for (unsigned i = 0; i < 100 && !committed; ++i)
            {
                tick_for(shell, host, std::chrono::milliseconds(50));
                ::aprs::Settings stored;
                std::uint64_t revision = 0;
                committed = service->settings(stored, revision) == radio_link::Error::None && revision > before &&
                            stored.symbols[0][0] == '/' && stored.symbols[0][1] == '!';
            }
            if (!committed) throw std::runtime_error("Symbol Save & use did not commit");
            verify_symbol();
            return;
        }
        if (action == "aprs-symbol-next" || action == "aprs-symbol-alternate") click("Menu");
        if (action == "aprs-symbol-next") click("Next page");
        if (action == "aprs-symbol-alternate") click("Switch symbol table");
        if (action == "aprs-symbol-menu" || action == "aprs-symbol-menu-keys")
        {
            tick_for(shell, host, std::chrono::milliseconds(300));
            if (action == "aprs-symbol-menu-keys")
                check_menu_toggle(find(find, capture_root, "Menu"), find(find, capture_root, "Next page"));
            press_char(shell, 'm');
            tick_for(shell, host, std::chrono::milliseconds(300));
            auto* item = find(find, capture_root, "Next page");
            if (!item || !lv_obj_is_visible(item)) throw std::runtime_error("Symbol Menu shortcut failed");
            if (action == "aprs-symbol-menu-keys")
            {
                press(shell, InputKey::Backspace);
                tick_for(shell, host, std::chrono::milliseconds(300));
                auto* menu_label = find(find, capture_root, "Menu");
                if (lv_obj_is_visible(item) || !menu_label ||
                    lv_group_get_focused(lv_group_get_default()) != lv_obj_get_parent(menu_label))
                    throw std::runtime_error("Symbol menu dismiss did not restore Menu focus");
                press_char(shell, 'm');
                tick_for(shell, host, std::chrono::milliseconds(300));
                press(shell, InputKey::Down);
                tick_for(shell, host, std::chrono::milliseconds(200));
                auto* table = find(find, capture_root, "Switch symbol table");
                if (!table || lv_group_get_focused(lv_group_get_default()) != lv_obj_get_parent(table))
                    throw std::runtime_error("Symbol menu direction key did not reach table switch");
                press(shell, InputKey::Enter);
            }
        }
        tick_for(shell, host, std::chrono::milliseconds(300));
        if (!find(find, capture_root, (action == "aprs-symbol-alternate" || action == "aprs-symbol-menu-keys") ? "Symbols / Alternate" : "Symbols / Primary"))
            throw std::runtime_error("Symbol browser title missing");
        auto* menu_label = find(find, capture_root, "Menu");
        auto* footer = menu_label ? lv_obj_get_parent(lv_obj_get_parent(menu_label)) : nullptr;
        if (!footer || lv_obj_get_child_count(footer) != 2)
            throw std::runtime_error("Symbol footer must contain only Back and Menu");
        std::cout << "Native symbol browser action completed: " << action << '\n';
    }
    else if (action == "aprs-node-chat")
    {
        auto find = [](auto&& self, lv_obj_t* root, const char* value) -> lv_obj_t*
        {
            if (lv_obj_check_type(root, &lv_label_class) && !std::strcmp(lv_label_get_text(root), value)) return root;
            for (uint32_t i = 0; i < lv_obj_get_child_count(root); ++i)
                if (auto* found = self(self, lv_obj_get_child(root, i), value)) return found;
            return nullptr;
        };
        auto* overlay = lv_screen_active();
        auto* message = find(find, overlay, "Message");
        if (!message || !find(find, overlay, "BI8TCX-15"))
            throw std::runtime_error("Missing message action for the selected map station");
        // The private peer sends one text followed by a separate position.
        // Inspecting the map must neither acknowledge the text nor count the report.
        if (ui::status::get_total_unread() != 1)
            throw std::runtime_error("Position or its details mutated Chat unread");
        capture_current(host, output_dir, "map-station.png");
        lv_obj_send_event(lv_obj_get_parent(message), LV_EVENT_CLICKED, nullptr);
        tick_for(shell, host, std::chrono::milliseconds(1050));
        auto* chat_root = ::chat::ui::runtime::get_container();
        if (!chat_root || !find(find, chat_root, "[APRS] BI8TCX-15") ||
            !find(find, chat_root, "PRIVATE DBUS RX TEST") || ui::status::get_total_unread())
            throw std::runtime_error("Map to chat lost the selected APRS station");
    }
    else if (action == "aprs-map-wait" || action == "aprs-map-open" || action == "aprs-map-report" || action == "aprs-map-keyboard")
    {
        bool position = false;
        for (unsigned i = 0; i < 100 && !position; ++i)
        {
            tick_for(shell, host, std::chrono::milliseconds(100));
            communication::PositionView rows[4];
            ::aprs::PageResult result;
            auto* service = ::platform::ui::aprs::service();
            if (service && service->stations({0, 4}, rows, 4, result) == radio_link::Error::None)
                for (std::size_t j = 0; j < result.written; ++j) position = position || rows[j].valid;
        }
        if (!position) throw std::runtime_error("No APRS fixture position received");
        tick_for(shell, host, std::chrono::milliseconds(600));
        if (action == "aprs-map-report" && !::ui::SystemNotification::isIncomingVisible())
            throw std::runtime_error("Expected APRS report notice is not visible");
        if (action == "aprs-map-open" || action == "aprs-map-keyboard")
        {
            auto find = [](auto&& self, lv_obj_t* object) -> lv_obj_t*
            {
                if (lv_obj_get_width(object) == 30 && lv_obj_get_height(object) == 30 && !lv_obj_has_flag(object, LV_OBJ_FLAG_HIDDEN))
                    for (uint32_t i = 0; i < lv_obj_get_child_count(object); ++i)
                        if (lv_obj_check_type(lv_obj_get_child(object, i), &lv_image_class)) return object;
                for (uint32_t i = 0; i < lv_obj_get_child_count(object); ++i)
                    if (auto* found = self(self, lv_obj_get_child(object, i))) return found;
                return nullptr;
            };
            auto* marker = find(find, lv_screen_active());
            if (!marker) throw std::runtime_error("APRS map marker missing");
            if (action == "aprs-map-keyboard")
            {
                unsigned steps = 0;
                while (lv_group_get_focused(lv_group_get_default()) != marker && steps < 32)
                {
                    press(shell, InputKey::Tab);
                    tick_for(shell, host, std::chrono::milliseconds(100));
                    ++steps;
                }
                if (lv_group_get_focused(lv_group_get_default()) != marker)
                    throw std::runtime_error("APRS marker cannot be reached by keyboard focus");
                std::cout << "APRS marker keyboard focus steps=" << steps << '\n';
                tick_for(shell, host, std::chrono::milliseconds(600));
                if (lv_group_get_focused(lv_group_get_default()) != marker)
                    throw std::runtime_error("APRS marker focus lost during refresh");
                press(shell, InputKey::Enter);
            }
            else lv_obj_send_event(marker, LV_EVENT_CLICKED, nullptr);
            tick_for(shell, host, std::chrono::milliseconds(600));
            if (action == "aprs-map-keyboard")
            {
                auto has_text = [](auto&& self, lv_obj_t* object, const char* value) -> bool
                {
                    if (lv_obj_check_type(object, &lv_label_class) && lv_obj_is_visible(object) &&
                        std::strcmp(lv_label_get_text(object), value) == 0) return true;
                    for (uint32_t i = 0; i < lv_obj_get_child_count(object); ++i)
                        if (self(self, lv_obj_get_child(object, i), value)) return true;
                    return false;
                };
                if (!ui_is_overlay_active() || !ui_get_active_app() ||
                    !has_text(has_text, lv_screen_active(), "Node info / APRS") ||
                    !has_text(has_text, lv_screen_active(), "BI8TCX-15"))
                    throw std::runtime_error("Keyboard confirmation did not open APRS Node info");
            }
        }
    }
    else
#endif
#if defined(TRAIL_MATE_LINUX_APRS)
        if (action == "aprs-notice" || action == "aprs-notice-timeout" || action == "aprs-notice-preempt" ||
            action == "aprs-notice-dismiss" || action == "aprs-notice-report" || action == "aprs-notice-muted" ||
            action == "mesh-notice-mt" || action == "mesh-notice-mc" || action == "mesh-notice-rt")
    {
        if (!std::getenv("TRAIL_MATE_SETTINGS_ROOT"))
            throw std::runtime_error("Notice tests require private settings");
        using ::trailmate::linux_app::IncomingNotice;
        using ::ui::SystemNotification;
        const bool timeout = action == "aprs-notice-timeout";
        const bool preempt = action == "aprs-notice-preempt";
        const bool muted = action == "aprs-notice-muted";
        const bool report = action == "aprs-notice-report";
        const bool mesh = action.starts_with("mesh-");
        ::platform::linux_runtime::AprsNotification radio;
        radio.popup = true;
        radio.alert_seconds = timeout ? 1 : 0;
        communication::AprsStationId sender;
        sender.callsign.bytes = {'B', 'I', '8', 'T', 'C', 'X'};
        sender.callsign.size = 6;
        sender.ssid = preempt ? 15 : 0;
        radio.message.sender = {communication::Protocol::Aprs, sender};
        radio.is_report = report;
        radio.report.station = sender;
        radio.report.category = 1;
        const std::string body = "TEST 183";
        radio.message.text.size = static_cast<std::uint16_t>(body.size());
        std::copy(body.begin(), body.end(), radio.message.text.bytes.begin());
        auto notice = IncomingNotice::fromRadio(radio);
        if (mesh)
        {
            ::chat::ChatMessage message;
            message.protocol = action == "mesh-notice-mt"   ? ::chat::MeshProtocol::Meshtastic
                               : action == "mesh-notice-mc" ? ::chat::MeshProtocol::MeshCore
                                                            : ::chat::MeshProtocol::Reticulum;
            message.from = 0x0123abcd;
            message.text = "Back";
            notice = IncomingNotice::fromMessage(message);
        }
        notice.sound = false;
        const int unread = ::ui::status::get_total_unread();
        auto* previous_group = lv_group_get_default();
        auto* keypad = lv_indev_get_next(nullptr);
        while (keypad && lv_indev_get_type(keypad) != LV_INDEV_TYPE_KEYPAD)
            keypad = lv_indev_get_next(keypad);
        auto* bound = keypad ? lv_indev_get_group(keypad) : nullptr;
        if (!bound) throw std::runtime_error("Expected keypad binding before incoming notice");
        auto* previous_focus = lv_group_get_focused(bound);
        const bool previous_editing = lv_group_get_editing(bound);
        auto check_focus = [&]
        {
            if (ui_is_overlay_active() || lv_group_get_default() != previous_group || lv_indev_get_group(keypad) != bound ||
                lv_group_get_focused(bound) != previous_focus || lv_group_get_editing(bound) != previous_editing)
                throw std::runtime_error("Incoming notification changed the application's input state");
            if (::ui::status::get_total_unread() != unread) throw std::runtime_error("Presentation mutated the unread count");
        };
        if (muted) ::platform::ui::settings_store::put_int("settings", "chat_message_alerts", 0);
        shell.incomingNotices().deliver(notice);
        if (preempt) shell.incomingNotices().deliver(notice);
        tick_for(shell, host, std::chrono::milliseconds(600));
        check_focus();
        if (muted)
        {
            ::platform::ui::settings_store::put_int("settings", "chat_message_alerts", 1);
            if (SystemNotification::isIncomingVisible()) throw std::runtime_error("Muted message became visible");
            return;
        }
        auto check_visible = [&]
        {
            if (!SystemNotification::isIncomingVisible()) throw std::runtime_error("Shared SystemNotification did not present the message");
            const auto expected = notice.title + (preempt ? " (+1)" : "") + "\n" +
                                  (report ? ::ui::i18n::tr("Position report") : mesh ? "Back"
                                                                                     : body);
            auto find = [&](auto&& self, lv_obj_t* object) -> bool
            {
                if (lv_obj_check_type(object, &lv_label_class) && lv_obj_is_visible(object) &&
                    expected == lv_label_get_text(object)) return true;
                for (uint32_t i = 0; i < lv_obj_get_child_count(object); ++i)
                    if (self(self, lv_obj_get_child(object, i))) return true;
                return false;
            };
            if (!find(find, lv_layer_top())) throw std::runtime_error("Missing incoming preview: " + expected);
        };
        check_visible();
        if (preempt)
        {
            auto* other_group = lv_group_create();
            set_default_group(other_group);
            ui_set_overlay_active(true);
            tick_for(shell, host, std::chrono::milliseconds(400));
            if (SystemNotification::isIncomingVisible() || lv_group_get_default() != other_group || !ui_is_overlay_active())
                throw std::runtime_error("Message notification stole the preempting overlay");
            set_default_group(bound);
            lv_group_set_default(previous_group);
            lv_group_set_editing(bound, previous_editing);
            ui_set_overlay_active(false);
            lv_group_delete(other_group);
            tick_for(shell, host, std::chrono::milliseconds(650));
            check_visible();
        }
        if (timeout || action == "aprs-notice-dismiss")
        {
            if (!timeout) press(shell, InputKey::Enter);
            tick_for(shell, host, std::chrono::milliseconds(1100));
            if (SystemNotification::isIncomingVisible()) throw std::runtime_error("Message did not expire or dismiss");
        }
        check_focus();
    }
    else
#endif
        if (action == "help")
    {
        press_char(shell, 'h');
    }
    else if (action == "menu")
    {
        press_char(shell, 'm');
    }
    else if (action == "escape")
    {
        press(shell, InputKey::Home);
    }
    else if (action == "tab")
    {
        press(shell, InputKey::Tab);
    }
    else if (action == "f1")
    {
        press(shell, InputKey::F1);
    }
    else if (action == "left")
    {
        press(shell, InputKey::Left);
    }
    else if (action == "right")
    {
        press(shell, InputKey::Right);
    }
    else if (action == "up")
    {
        press(shell, InputKey::Up);
    }
    else if (action == "down")
    {
        press(shell, InputKey::Down);
    }
    else if (action == "plus")
    {
        press_char(shell, '+');
    }
    else if (action == "minus")
    {
        press_char(shell, '-');
    }
    else if (action == "pos" || action == "position" || action == "center" ||
             action == "p" || action == "c")
    {
        press_char(shell, 'p');
    }
    else if (action == "layer" || action == "l")
    {
        press_char(shell, 'l');
    }
    else if (action == "contour" || action == "cont" || action == "o")
    {
        press_char(shell, 'o');
    }
    else if (action == "route" || action == "r")
    {
        press_char(shell, 'r');
    }
    else if (action.size() == 1)
    {
        press_char(shell, action[0]);
    }
    else if (action == "enter")
    {
        press(shell, InputKey::Enter);
    }
    else if (action == "back")
    {
        press(shell, InputKey::Backspace);
    }
    else
    {
        throw std::runtime_error("unknown capture action: " + action);
    }
    tick_for(shell, host, std::chrono::milliseconds(220));
    render_now(host);
}

std::vector<std::string> split_actions(const std::string& text)
{
    std::vector<std::string> actions;
    std::string current;
    for (const char ch : text)
    {
        if (ch == ',')
        {
            if (!current.empty())
            {
                actions.push_back(current);
                current.clear();
            }
            continue;
        }
        current.push_back(ch);
    }
    if (!current.empty())
    {
        actions.push_back(current);
    }
    return actions;
}

void save_png(const Canvas& canvas, const std::filesystem::path& path)
{
    std::filesystem::create_directories(path.parent_path());

    std::vector<unsigned char> rgba;
    rgba.reserve(static_cast<std::size_t>(canvas.width() * canvas.height() * 4));
    for (int y = 0; y < canvas.height(); ++y)
    {
        for (int x = 0; x < canvas.width(); ++x)
        {
            const auto& pixel = canvas.pixel(x, y);
            rgba.push_back(pixel.r);
            rgba.push_back(pixel.g);
            rgba.push_back(pixel.b);
            rgba.push_back(pixel.a);
        }
    }

    unsigned char* encoded = nullptr;
    std::size_t encoded_size = 0;
    const unsigned error = lodepng_encode32(
        &encoded,
        &encoded_size,
        rgba.data(),
        static_cast<unsigned>(canvas.width()),
        static_cast<unsigned>(canvas.height()));
    if (error != 0U)
    {
        throw std::runtime_error("failed to encode " + path.string() + ": " +
                                 lodepng_error_text(error));
    }

    std::ofstream out(path, std::ios::binary);
    if (!out)
    {
        free(encoded);
        throw std::runtime_error("failed to open " + path.string() +
                                 " for writing");
    }
    out.write(reinterpret_cast<const char*>(encoded),
              static_cast<std::streamsize>(encoded_size));
    free(encoded);
    if (!out)
    {
        throw std::runtime_error("failed to write " + path.string());
    }
}

void capture_current(const CanvasLvglHost& host,
                     const std::filesystem::path& output_dir,
                     const char* filename)
{
    const auto path = output_dir / filename;
    save_png(host.canvas(), path);
    std::cout << "captured " << path.string() << '\n';
}

void open_focused_app(ShellSession& shell, CanvasLvglHost& host)
{
    press(shell, InputKey::Enter);
    tick_for(shell, host, std::chrono::milliseconds(650));
    render_now(host);
}

void return_to_menu(ShellSession& shell, CanvasLvglHost& host)
{
    press(shell, InputKey::Backspace);
    tick_for(shell, host, std::chrono::milliseconds(650));
}

void focus_next_menu_item(ShellSession& shell, CanvasLvglHost& host)
{
    press(shell, InputKey::Next);
    tick_for(shell, host, std::chrono::milliseconds(180));
}

} // namespace

int main(int argc, char** argv)
{
    const std::filesystem::path output_dir =
        argc >= 2 ? std::filesystem::path(argv[1])
                  : std::filesystem::path("cardputerzero-screenshots");
    const std::string requested_id = argc >= 3 ? argv[2] : "";
    const auto actions = argc >= 4 ? split_actions(argv[3])
                                   : std::vector<std::string>{};
    const std::string requested_locale = argc >= 5 ? argv[4] : "";

    try
    {
        for (const auto& target : kTargets)
        {
            if (!requested_id.empty() && requested_id != target.id)
            {
                continue;
            }

            ShellSession shell;
            CanvasLvglHost host{shell};

            if (!requested_locale.empty())
            {
                const char* private_settings = std::getenv("TRAIL_MATE_SETTINGS_ROOT");
                if (!private_settings || private_settings[0] == '\0')
                    throw std::runtime_error("Locale captures require a private TRAIL_MATE_SETTINGS_ROOT");
                if (!::platform::ui::settings_store::put_string("settings", "display_locale", requested_locale.c_str()))
                    throw std::runtime_error("Failed to configure capture locale");
                ::platform::ui::settings_store::put_bool("settings", "radio_enabled", false);
            }

            if (!shell.begin())
            {
                std::cerr << "failed to start Cardputer Zero shell session\n";
                return 1;
            }

            wait_until_capture_ready(shell, host);
            if (!requested_locale.empty() && requested_locale != ::ui::i18n::current_locale_id())
                throw std::runtime_error("Requested capture locale is unavailable");
            // The first Enter belongs to the visible notification. Opening
            // Chat here would consume it before the unread assertion.
            const bool from_notice = !actions.empty() && actions.front() == "aprs-live-list";
            if (target.menu_steps >= 0 && !from_notice)
            {
                for (int step = 0; step < target.menu_steps; ++step)
                {
                    focus_next_menu_item(shell, host);
                }
                open_focused_app(shell, host);
            }
            for (const auto& action : actions)
            {
                press_action(shell, host, action, output_dir);
            }
            capture_current(host, output_dir, target.filename);

            if (!requested_id.empty())
            {
#if defined(TRAIL_MATE_LINUX_APRS)
                const char* release_check = std::getenv("TRAIL_MATE_CAPTURE_RELEASE_CHECK");
                if (release_check && std::string(release_check) == "1")
                {
                    auto find = [](auto&& self, lv_obj_t* object, const char* text) -> lv_obj_t*
                    {
                        if (lv_obj_check_type(object, &lv_label_class) && lv_obj_is_visible(object) &&
                            std::strcmp(lv_label_get_text(object), text) == 0) return object;
                        for (uint32_t i = 0; i < lv_obj_get_child_count(object); ++i)
                            if (auto* found = self(self, lv_obj_get_child(object, i), text)) return found;
                        return nullptr;
                    };
                    auto* parent = lv_screen_active();
                    auto* overlay = find(find, parent, "Node info / APRS");
                    if (!overlay && ::ui::SystemNotification::isIncomingVisible())
                    {
                        shell.releaseUiBindings();
                        if (::ui::SystemNotification::isIncomingVisible()) throw std::runtime_error("Incoming notification survived release");
                        return 0;
                    }
                    if (!overlay) throw std::runtime_error("Release check needs node details or an incoming notice");
                    while (lv_obj_get_parent(overlay) && lv_obj_get_parent(overlay) != parent)
                        overlay = lv_obj_get_parent(overlay);
                    aprs_release_observed = false;
                    lv_obj_add_event_cb(
                        overlay, [](lv_event_t*)
                        { aprs_release_observed = true; },
                        LV_EVENT_DELETE, nullptr);
                    shell.releaseUiBindings();
                    if (!aprs_release_observed)
                    {
                        std::cerr << "APRS overlay survived UI release\n";
                        std::fflush(nullptr);
                        std::_Exit(3);
                    }
                    std::cout << "APRS overlay released before display destruction\n";
                    return 0;
                }
#endif
                std::fflush(stdout);
                std::_Exit(0);
            }
        }

        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
