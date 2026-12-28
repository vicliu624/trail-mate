#include "app/app_facade_access.h"
#include "app/input_event.h"
#include "chat/linux_sqlite_chat_store.h"
#include "chat/usecase/contact_service.h"
#if defined(TRAIL_MATE_LINUX_APRS)
#include "platform/linux/aprs_file_store.h"
#include "ui_aprs_runtime/contact_adapter.h"
#endif
#include "platform/ui/team_ui_snapshot_store.h"
#include "ui/app_runtime.h"
#include "ui/chat_ui_runtime.h"
#include "ui/localization.h"
#include "ui/menu/menu_layout.h"
#include "ui/presentation_sources/mesh_text_access.h"
#include "ui/screens/chat/chat_page_runtime.h"
#include "ui/screens/contacts/contacts_page_components.h"
#include "ui/screens/contacts/contacts_page_runtime.h"
#include "ui/screens/contacts/contacts_state.h"
#include "ui/shell_ui_runner.h"
#include <cassert>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <thread>
#include <unistd.h>
#define LODEPNG_NO_COMPILE_CPP
#include "src/libs/lodepng/lodepng.h"

static lv_obj_t* visible_label(lv_obj_t* object, const char* text)
{
    if (lv_obj_has_flag(object, LV_OBJ_FLAG_HIDDEN)) return nullptr;
    if (lv_obj_check_type(object, &lv_label_class) && !std::strcmp(lv_label_get_text(object), text)) return object;
    for (uint32_t index = 0; index < lv_obj_get_child_count(object); ++index)
        if (auto* found = visible_label(lv_obj_get_child(object, index), text)) return found;
    return nullptr;
}

int main(int argc, char** argv)
{
    const auto root = std::filesystem::temp_directory_path() / ("trailmate-contacts-team-" + std::to_string(getpid()));
    if (!std::filesystem::create_directories(root)) return 1;
    struct Cleanup
    {
        const std::filesystem::path& directory;
        ~Cleanup()
        {
            std::error_code ignored;
            std::filesystem::remove_all(directory, ignored);
        }
    } cleanup{root};
    setenv("TRAIL_MATE_SETTINGS_ROOT", root.c_str(), 1);
    setenv("TRAIL_MATE_CACHE_ROOT", root.c_str(), 1);
    setenv("TRAIL_MATE_SD_ROOT", (root / "sd").c_str(), 1);
    setenv("TRAIL_MATE_RUNTIME_MODE", "local", 1);
    setenv("TRAIL_MATE_LORA_DISABLE", "1", 1);
    setenv("TRAIL_MATE_GPS_DEVICE", "/dev/trailmate-test-missing", 1);
    setenv("SDL_AUDIODRIVER", "dummy", 1);
#if defined(TRAIL_MATE_LINUX_APRS)
    const bool mixed = argc == 4 && std::strcmp(argv[3], "--mixed") == 0;
    if (mixed)
    {
        platform::linux_runtime::AprsFileStore history((root / "aprs").string());
        assert(history.initialize() == radio_link::Error::None);
        aprs::Settings settings{};
        settings.enabled = true;
        settings.radio_tx_permitted = false;
        uint64_t revision = 0;
        assert(history.compareExchange(0, settings, revision) == radio_link::Error::None);
        for (int ssid : {1, 7})
        {
            communication::AprsStationId station{};
            std::memcpy(station.callsign.bytes.data(), "N0CALL", 6);
            station.callsign.size = 6;
            station.ssid = ssid;
            communication::ContactView contact{};
            contact.address = {communication::Protocol::Aprs, station};
            contact.favorite = true;
            assert(history.saveContact(contact) == radio_link::Error::None);
        }
    }
#endif
    {
        trailmate::cardputer_zero::linux_ui::ShellSession shell;
        trailmate::cardputer_zero::linux_ui::CanvasLvglHost host(shell);
        assert(shell.begin());
        const auto capture = [&](const char* name)
        {
            if (argc < 2) return;
            lv_refr_now(nullptr);
            host.tick();
            const auto& canvas = host.canvas();
            assert(canvas.width() == 320 && canvas.height() == 170);
            static_assert(sizeof(trailmate::cardputer_zero::core::Color) == 4);
            const auto* pixels = reinterpret_cast<const unsigned char*>(canvas.pixels().data());
            unsigned char* encoded = nullptr;
            size_t size = 0;
            assert(lodepng_encode32(&encoded, &size, pixels, canvas.width(), canvas.height()) == 0);
            std::filesystem::create_directories(argv[1]);
            std::ofstream file(std::filesystem::path(argv[1]) / name, std::ios::binary);
            file.write(reinterpret_cast<const char*>(encoded), size);
            std::free(encoded);
            assert(file.good());
        };
        {
            auto edit = shell.facade().beginConfigEdit();
            assert(edit);
            edit.config().mesh_protocol = chat::MeshProtocol::Meshtastic;
            edit.commit(app::AppConfigChangeSet::mesh());
            shell.facade().applyMeshConfig();
        }
        const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(3300);
        while (std::chrono::steady_clock::now() < end)
        {
            host.tick();
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        const auto press = [&](lv_obj_t* root, const char* text)
        {
            assert(root);
            auto* label = visible_label(root, ::ui::i18n::tr(text));
            assert(label);
            lv_obj_send_event(lv_obj_get_parent(label), LV_EVENT_CLICKED, nullptr);
        };
        if (argc >= 3 && std::strcmp(argv[2], ::ui::i18n::current_locale_id()))
            assert(::ui::i18n::set_locale(argv[2], false));
#if defined(TRAIL_MATE_LINUX_APRS)
        if (mixed)
        {
            assert(shell.facade().switchMeshProtocol(chat::MeshProtocol::MeshCore, false));
            auto& directory = app::messagingFacade().getContactService();
            auto insert = [&](uint8_t i)
            {
                chat::MeshPeerRecord record{};
                record.valid = true;
                record.source = chat::MeshPeerSource::DiscoveryResponse;
                record.first_seen_s = record.last_seen_s = 100 + i;
                record.meshcore.has_public_key = true;
                record.meshcore.node_id_hint = 100 + i;
                record.meshcore.public_key[0] = 1;
                record.meshcore.public_key[31] = i;
                assert(chat::makeMeshPeerPublicKeyIdentity(chat::MeshProtocol::MeshCore, record.meshcore.public_key,
                                                           sizeof(record.meshcore.public_key), record.identity));
                assert(directory.recordPeer(record));
                chat::contacts::PeerBrowseEntry entry;
                assert(chat::contacts::PeerBrowseEntry::fromRecord(record, entry));
                assert(directory.editContact(entry, ("Peer " + std::to_string(i)).c_str()));
            };
            for (uint8_t i = 1; i <= 6; ++i) insert(i);
            // Use the launcher's opaque app panel. Theme gaps would otherwise
            // reveal the previous screen behind a transparent Contacts root.
            assert(ui::menu_layout::launchAppByStableId("contacts"));
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
            auto& state = contacts::ui::g_contacts_state;
            while (!state.node_card && std::chrono::steady_clock::now() < deadline)
            {
                host.tick();
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
            assert(state.node_card);
            assert(state.card_entries.size() == 6 && state.aprs_entries.size() == 2);
            auto step = [&](lv_obj_t* button)
            {
                assert(button && !lv_obj_has_state(button, LV_STATE_DISABLED));
                lv_obj_send_event(button, LV_EVENT_CLICKED, nullptr);
                lv_obj_update_layout(state.node_card);
            };
            assert(state.card_index == 0);
            for (int i = 0; i < 6; ++i) step(state.next_btn);
            auto selected = []()
            {
                const auto* station = contacts::ui::selected_aprs_contact();
                assert(station);
                return ui::aprs_runtime::stationKey(station->address);
            };
            const auto first_station = selected();
            assert(first_station.isValid() && !state.card_peer_valid);
            step(state.next_btn);
            const auto last_station = selected();
            assert(last_station.isValid() && last_station != first_station && lv_obj_has_state(state.next_btn, LV_STATE_DISABLED));
            capture("mixed-last.png");
            step(state.prev_btn);
            assert(selected() == first_station);
            insert(7);
            refresh_contacts_data();
            refresh_ui();
            assert(state.card_entries.size() == 7 && selected() == first_station);
            capture("mixed-reordered.png");
            step(state.prev_btn);
            assert(state.card_peer_valid && !contacts::ui::selected_aprs_contact());
            shell.enqueueInputs({{trailmate::cardputer_zero::app::InputKey::Home}});
            host.tick();
            return 0;
        }
#endif
        auto& store = team::ui::team_ui_snapshot_store();
        store.clear();
        contacts::ui::runtime::enter(nullptr, lv_screen_active());
        auto& state = contacts::ui::g_contacts_state;
        assert(contacts::ui::uses_node_card());
        assert(state.node_card && state.team_btn);
        assert(lv_obj_has_flag(state.team_btn, LV_OBJ_FLAG_HIDDEN));
        assert(!activate_contacts_filter(state.team_btn));
        assert(!activate_contacts_filter(state.groups_btn));
        assert(activate_contacts_filter(state.broadcast_btn));
        assert(state.list_items.size() == 8 && !state.node_card && !state.prev_btn && !state.next_btn);
        assert(visible_label(state.list_items[2], ::ui::i18n::format("Slot %u", 2U).c_str()) && visible_label(state.list_items[2], ::ui::i18n::tr("Disabled")));
        assert(visible_label(state.list_items[7], ::ui::i18n::format("Slot %u", 7U).c_str()));
        capture("contacts-mt-channels.png");

        // Keep the page open across a provider switch. RT exposes named groups
        // and the old channel index must never become a Reticulum destination.
        assert(shell.facade().switchMeshProtocol(chat::MeshProtocol::Reticulum, false));
        {
            auto edit = shell.facade().beginConfigEdit();
            assert(edit);
            auto& group = edit.config().reticulumConfig().reticulum_groups[0];
            group.enabled = true;
            group.identity.valid = true;
            group.identity.destination_hash[0] = 0xA1;
            group.identity.destination_hash[7] = 0x0B;
            lv_strlcpy(group.name, "Summit", sizeof(group.name));
            edit.commit(app::AppConfigChangeSet::mesh());
        }
        refresh_contacts_data();
        refresh_ui();
        assert(state.current_mode == contacts::ui::ContactsMode::Contacts && state.node_card);
        assert(!activate_contacts_filter(state.broadcast_btn) && !activate_contacts_filter(state.discover_btn));
        assert(!std::strcmp(lv_label_get_text(state.nearby_label), ::ui::i18n::tr("Announced")));
        assert(activate_contacts_filter(state.groups_btn));
        assert(!state.list_items.empty() && visible_label(state.list_items.front(), ::ui::i18n::tr("Add Group")));
        assert(state.list_items.size() == 2 && visible_label(state.list_items[1], "Summit"));
        const auto check_glyph = [](lv_obj_t* object, lv_part_t part, uint32_t codepoint)
        {
            assert(object);
            lv_font_glyph_dsc_t glyph{};
            const auto* font = lv_obj_get_style_text_font(object, part);
            assert(font && lv_font_get_glyph_dsc(font, &glyph, codepoint, 0) && !glyph.is_placeholder);
        };
        const bool chinese = !std::strcmp(::ui::i18n::current_locale_id(), "zh-Hans");
        if (chinese)
        {
            check_glyph(visible_label(state.list_items[0], "添加群组"), LV_PART_MAIN, 0x6DFB);
            check_glyph(visible_label(state.list_items[0], "配置"), LV_PART_MAIN, 0x914D);
        }
        capture("contacts-rt-groups.png");
        auto group_form = [&](bool editing)
        {
            auto* overlay = state.reticulum_group_modal;
            assert(overlay);
            lv_obj_update_layout(overlay);
            auto* win = lv_obj_get_child(overlay, 0);
            assert(lv_obj_get_height(win) <= 170 && lv_obj_get_width(win) <= 320);
            auto* destination = state.reticulum_group_destination_textarea;
            assert(lv_obj_has_state(destination, LV_STATE_DISABLED) == editing);
            assert((lv_obj_get_group(destination) == state.modal_group) != editing);
            auto* save = visible_label(win, ::ui::i18n::tr("Save"));
            auto* cancel = visible_label(win, ::ui::i18n::tr("Cancel"));
            assert(save && cancel);
            if (chinese)
            {
                check_glyph(visible_label(win, "名称"), LV_PART_MAIN, 0x540D);
                check_glyph(visible_label(win, ::ui::i18n::tr("Destination hash")), LV_PART_MAIN, 0x76EE);
                if (editing) check_glyph(state.reticulum_group_key_textarea, LV_PART_TEXTAREA_PLACEHOLDER, 0x7559);
            }
            lv_area_t footer, panel, fields;
            lv_obj_get_coords(lv_obj_get_parent(save), &footer);
            lv_obj_get_coords(win, &panel);
            lv_obj_get_coords(lv_obj_get_parent(destination), &fields);
            assert(panel.y1 >= 0 && panel.y2 < 170 && footer.y1 > fields.y2 && footer.y2 <= panel.y2);
            capture(editing ? "rt-group-edit.png" : "rt-group-add.png");
            if (!editing)
            {
                press(win, "Save");
                lv_obj_update_layout(win);
                assert(visible_label(win, ::ui::i18n::tr("Name required")) && visible_label(win, ::ui::i18n::tr("Save")));
                capture("rt-group-error.png");
            }
            press(win, "Cancel");
            assert(!state.reticulum_group_modal);
        };
        lv_obj_send_event(state.list_items[0], LV_EVENT_CLICKED, nullptr);
        group_form(false);
        lv_obj_send_event(state.list_items[1], LV_EVENT_CLICKED, nullptr);
        assert(state.action_menu_modal && !visible_label(state.action_menu_modal, ::ui::i18n::tr("Ping")) &&
               !visible_label(state.action_menu_modal, ::ui::i18n::tr("Call")));
        press(state.action_menu_modal, "Settings");
        group_form(true);

        // Two complete MeshCore keys can share the same displayed number.
        // The selected card can still be named and ignored independently,
        // while the numeric-only chat route must not be offered.
        assert(shell.facade().switchMeshProtocol(chat::MeshProtocol::MeshCore, false));
        refresh_contacts_data();
        refresh_ui();
        assert(state.current_mode == contacts::ui::ContactsMode::Contacts && !activate_contacts_filter(state.groups_btn));
        assert(!std::strcmp(lv_label_get_text(state.nearby_label), ::ui::i18n::tr("Nearby")));
        assert(activate_contacts_filter(state.broadcast_btn));
        assert(state.list_items.size() == chat::kMeshCoreChannelMaxCount && !state.prev_btn && !state.next_btn);
        assert(visible_label(state.list_items.back(), ::ui::i18n::format("Slot %u", 7U).c_str()));
        capture("contacts-mc-channels.png");
        // The same physical slot was reserved in MT. It can now open a
        // channel draft, but a permission change must invalidate the menu.
        auto enable_last = [&](bool enabled)
        {
            auto edit = shell.facade().beginConfigEdit();
            assert(edit);
            auto& channel = edit.config().meshcore_config.meshCoreChannel(7);
            channel.enabled = enabled;
            channel.key[0] = enabled ? 0x11 : 0;
            edit.commit(app::AppConfigChangeSet::channels());
        };
        enable_last(true);
        refresh_contacts_data();
        refresh_ui();
        auto* slot = state.list_items.back();
        assert(visible_label(slot, ::ui::i18n::format("Slot %u", 7U).c_str()) && visible_label(slot, ::ui::i18n::tr("Ready")));
        lv_obj_scroll_to_view(slot, LV_ANIM_OFF);
        capture("contacts-mc-slot7.png");
        lv_obj_send_event(slot, LV_EVENT_CLICKED, nullptr);
        assert(state.action_menu_modal && static_cast<unsigned>(state.modal_channel) == 7);
        capture("contacts-mc-channel-actions.png");
        auto* old_action = visible_label(state.action_menu_modal, ::ui::i18n::tr("Chat"));
        if (!old_action)
        {
            const chat::ConversationId selected(state.modal_channel, 0, state.modal_protocol);
            std::fprintf(stderr, "No channel action: configured=%u active=%u backend=%u slot=%u admission=%u locale=%s\n",
                         unsigned(app::configFacade().readConfig().mesh_protocol), unsigned(state.modal_protocol),
                         unsigned(shell.facade().getMeshAdapter()->backendProtocol()), unsigned(state.modal_channel),
                         unsigned(::ui::presentation_sources::meshTextAdmission(selected)), ::ui::i18n::current_locale_id());
        }
        assert(old_action);
        enable_last(false);
        lv_obj_send_event(lv_obj_get_parent(old_action), LV_EVENT_CLICKED, nullptr);
        assert(!state.action_menu_modal && !app::runtimeFacade().getChatUiRuntime());
        assert(visible_label(state.list_items.back(), ::ui::i18n::tr("Disabled")));
        assert(activate_contacts_filter(state.contacts_btn));
        auto& service = app::messagingFacade().getContactService();
        const auto add_peer = [&](uint8_t suffix, const char* alias, uint32_t seen)
        {
            chat::MeshPeerRecord record{};
            record.valid = true;
            record.source = chat::MeshPeerSource::DiscoveryResponse;
            record.first_seen_s = record.last_seen_s = seen;
            record.meshcore.has_public_key = true;
            record.meshcore.node.channel = 7;
            record.meshcore.node_id_hint = 0x01234567;
            record.meshcore.public_key[0] = 1;
            record.meshcore.public_key[31] = suffix;
            assert(chat::makeMeshPeerPublicKeyIdentity(chat::MeshProtocol::MeshCore, record.meshcore.public_key,
                                                       sizeof(record.meshcore.public_key), record.identity));
            assert(service.recordPeer(record));
            chat::contacts::PeerBrowseEntry entry;
            assert(chat::contacts::PeerBrowseEntry::fromRecord(record, entry));
            assert(service.editContact(entry, alias));
            return entry;
        };
        const auto first = add_peer(1, "Alpha", 101);
        const auto second = add_peer(2, "Bravo", 102);
        refresh_contacts_data();
        refresh_ui();
        assert(state.card_peer_valid && state.card_entries.at(state.card_index).samePeer(second));
        assert(!std::strcmp(lv_label_get_text(state.card_name), "Bravo"));
        assert(!service.hasUniqueAddress(second));
        (void)add_peer(1, "Alpha", 103);
        refresh_contacts_data();
        refresh_ui();
        assert(state.card_index == 1 && state.card_entries.at(1).samePeer(second));
        lv_strlcpy(state.search_query, "bravo", sizeof(state.search_query));
        refresh_ui();
        assert(state.card_entries.size() == 1 && state.card_entries.front().samePeer(second));
        // A newly matching sibling reorders this search without replacing the
        // selected recipient, even though both entries have the same hint.
        (void)add_peer(1, "Bravo One", 104);
        refresh_contacts_data();
        refresh_ui();
        assert(state.card_entries.size() == 2 && state.card_index == 1);
        assert(state.card_entries.at(state.card_index).samePeer(second));
        capture("contacts-mc-shared.png");
        (void)add_peer(1, "Alpha", 105);
        refresh_contacts_data();
        refresh_ui();
        assert(state.card_index == 0 && state.card_entries.at(0).samePeer(second));
        lv_obj_send_event(state.node_card, LV_EVENT_CLICKED, nullptr);
        assert(state.action_menu_modal && !visible_label(state.action_menu_modal, ::ui::i18n::tr("Chat")));
        lv_obj_update_layout(state.action_menu_modal);
        auto* panel = lv_obj_get_child(state.action_menu_modal, 0);
        assert(panel && lv_obj_get_height(panel) <= lv_obj_get_height(lv_screen_active()));
        capture("contacts-mc-shared-actions.png");
        press(state.action_menu_modal, "Ignore");
        chat::contacts::PeerDirectoryItem row;
        assert(service.readPeer(second, row).succeeded() && row.is_ignored);
        assert(service.readPeer(first, row).succeeded() && !row.is_ignored);
        assert(activate_contacts_filter(state.ignored_btn));
        assert(state.card_peer_valid && state.card_entries.at(state.card_index).samePeer(second));
        lv_obj_send_event(state.node_card, LV_EVENT_CLICKED, nullptr);
        press(state.action_menu_modal, "Unignore");
        assert(service.readPeer(second, row).succeeded() && !row.is_ignored);
        assert(activate_contacts_filter(state.contacts_btn));
        lv_strlcpy(state.search_query, "bravo", sizeof(state.search_query));
        refresh_ui();
        lv_obj_send_event(state.node_card, LV_EVENT_CLICKED, nullptr);
        press(state.action_menu_modal, "Edit");
        lv_textarea_set_text(state.add_edit_textarea, "New name");
        press(state.add_edit_modal, "Save");
        assert(service.readPeer(second, row).succeeded() && row.display_name == "New name");
        assert(service.readPeer(first, row).succeeded() && row.display_name == "Alpha");
        assert(shell.facade().switchMeshProtocol(chat::MeshProtocol::Meshtastic, false));
        state.search_query[0] = '\0';
        refresh_ui();
        assert(!state.card_peer_valid);

        team::ui::TeamUiSnapshot snapshot;
        snapshot.has_team_id = snapshot.has_team_psk = snapshot.in_team = true;
        snapshot.team_id = {1, 2, 3, 4, 5, 6, 7, 8};
        snapshot.team_name = "Visibility test";
        snapshot.pending_join = true;
        store.save(snapshot);
        refresh_ui();
        assert(lv_obj_has_flag(state.team_btn, LV_OBJ_FLAG_HIDDEN));
        snapshot.pending_join = false;
        snapshot.kicked_out = true;
        store.save(snapshot);
        refresh_ui();
        assert(lv_obj_has_flag(state.team_btn, LV_OBJ_FLAG_HIDDEN));
        snapshot.kicked_out = false;
        store.save(snapshot);
        for (const auto mode : {contacts::ui::ContactsMode::Contacts, contacts::ui::ContactsMode::Nearby,
                                contacts::ui::ContactsMode::Ignored})
        {
            state.current_mode = mode;
            refresh_ui();
            assert(contacts::ui::uses_node_card());
            assert(!lv_obj_has_flag(state.team_btn, LV_OBJ_FLAG_HIDDEN));
        }
        assert(activate_contacts_filter(state.team_btn));
        assert(state.current_mode == contacts::ui::ContactsMode::Team);

        // Leaving while the Team filter is open must return to the node card.
        store.clear();
        refresh_ui();
        assert(state.current_mode == contacts::ui::ContactsMode::Contacts);
        assert(state.node_card && contacts::ui::uses_node_card());
        assert(lv_obj_has_flag(state.team_btn, LV_OBJ_FLAG_HIDDEN));
        contacts::ui::runtime::exit(lv_screen_active());

        // A previously persisted membership must be visible on first entry.
        store.save(snapshot);
        contacts::ui::runtime::enter(nullptr, lv_screen_active());
        assert(contacts::ui::uses_node_card());
        assert(!lv_obj_has_flag(state.team_btn, LV_OBJ_FLAG_HIDDEN));
        contacts::ui::runtime::exit(lv_screen_active());

        const auto tick = [&]
        {
            const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(300);
            do
            {
                host.tick();
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            } while (std::chrono::steady_clock::now() < end);
        };
        const auto close_history = [&]
        {
            for (unsigned i = 0; i < 2; ++i)
            {
                shell.enqueueInputs({{trailmate::cardputer_zero::app::InputKey::Home}});
                tick();
            }
            assert(!app::runtimeFacade().getChatUiRuntime());
        };
        // A single complete key can open the chat composer. Back out without
        // sending and verify the native slot through two distinct histories.
        assert(shell.facade().switchMeshProtocol(chat::MeshProtocol::MeshCore, false));
        assert(service.removeContact(first) && service.removeNode(first));
        assert(service.hasUniqueAddress(second));
        trailmate::linux_app::LinuxSqliteChatStore histories;
        chat::ChatMessage message;
        message.protocol = chat::MeshProtocol::MeshCore;
        message.from = message.peer = second.node_id;
        message.channel = chat::ChannelId::PRIMARY;
        message.msg_id = message.timestamp = 201;
        message.text = "Slot zero";
        assert(histories.appendDurably(message));
        message.channel = static_cast<chat::ChannelId>(7);
        message.msg_id = message.timestamp = 202;
        message.text = "Slot seven";
        assert(histories.appendDurably(message));
        assert(ui::menu_layout::launchAppByStableId("contacts"));
        tick();
        assert(state.card_entries.size() == 1 && state.card_entries.front().samePeer(second));
        assert(state.card_peer.channel == 7);
        // Let the success notices from the previous operations finish before
        // capturing the card. The route assertions also run without capture.
        if (argc >= 2)
            for (unsigned i = 0; i < 12; ++i) tick();
        capture("contacts-mc-unique.png");
        lv_obj_send_event(state.node_card, LV_EVENT_CLICKED, nullptr);
        capture("contacts-mc-unique-actions.png");
        lv_obj_update_layout(state.action_menu_modal);
        auto* cancel = visible_label(state.action_menu_modal, ::ui::i18n::tr("Cancel"));
        assert(cancel);
        auto* cancel_button = lv_obj_get_parent(cancel);
        auto* action_list = lv_obj_get_parent(cancel_button);
        assert(lv_obj_get_y(cancel_button) + lv_obj_get_height(cancel_button) <= lv_obj_get_content_height(action_list));
        press(state.action_menu_modal, "Chat");
        tick();
        auto* runtime = app::runtimeFacade().getChatUiRuntime();
        assert(runtime && runtime->getState() == chat::ui::ChatUiState::Compose);
        // An incoming navigation request must not replace a contact draft
        // or mark the other slot read before any of its messages are shown.
        ::ui::chat::ConversationId incoming;
        incoming.protocol = ::ui::chat::ChatProtocolKind::MeshCore;
        incoming.kind = ::ui::chat::ConversationKind::DirectPeer;
        incoming.primary = second.node_id;
        assert(!chat::ui::runtime::openConversation(incoming));
        assert(runtime->getState() == chat::ui::ChatUiState::Compose);
        assert(histories.getUnread({chat::ChannelId::PRIMARY, second.node_id, message.protocol}) == 1);
        assert(histories.getUnread({message.channel, second.node_id, message.protocol}) == 1);
        press(chat::ui::runtime::get_container(), "Cancel");
        tick();
        assert(runtime->getState() == chat::ui::ChatUiState::Conversation);
        assert(visible_label(chat::ui::runtime::get_container(), "Slot seven"));
        assert(!visible_label(chat::ui::runtime::get_container(), "Slot zero"));
        assert(histories.getUnread({chat::ChannelId::PRIMARY, second.node_id, message.protocol}) == 1);
        assert(histories.getUnread({message.channel, second.node_id, message.protocol}) == 0);
        close_history();

        // Follow the actual app navigation, not just the filter's visibility.
        assert(shell.facade().switchMeshProtocol(chat::MeshProtocol::Meshtastic, false));
        assert(ui::menu_layout::launchAppByStableId("contacts"));
        tick();
        assert(activate_contacts_filter(state.team_btn));
        assert(state.list_items.size() == 1);
        lv_obj_send_event(state.list_items[0], LV_EVENT_CLICKED, nullptr);
        assert(state.action_menu_modal);
        auto replacement = snapshot;
        replacement.team_id[7] ^= 1;
        store.save(replacement);
        press(state.action_menu_modal, "Chat");
        tick();
        assert(!app::runtimeFacade().getChatUiRuntime());
        snapshot.has_team_psk = false;
        store.save(snapshot);
        refresh_ui();
        lv_obj_send_event(state.list_items.at(0), LV_EVENT_CLICKED, nullptr);
        assert(state.action_menu_modal && !visible_label(state.action_menu_modal, ::ui::i18n::tr("Position")));
        press(state.action_menu_modal, "Chat");
        tick();
        runtime = app::runtimeFacade().getChatUiRuntime();
        assert(runtime && runtime->getState() == chat::ui::ChatUiState::Conversation && runtime->isTeamConversationActive());
        auto* send = visible_label(chat::ui::runtime::get_container(), ::ui::i18n::tr("Send"));
        assert(send && lv_obj_has_state(lv_obj_get_parent(send), LV_STATE_DISABLED));
        close_history();
        snapshot.has_team_psk = true;
        store.save(snapshot);
        assert(ui::menu_layout::launchAppByStableId("contacts"));
        tick();
        assert(activate_contacts_filter(state.team_btn));
        assert(state.list_items.size() == 1);
        lv_obj_send_event(state.list_items[0], LV_EVENT_CLICKED, nullptr);
        tick();
        assert(state.action_menu_modal);
        auto* chat = visible_label(state.action_menu_modal, ::ui::i18n::tr("Chat"));
        assert(chat);
        lv_obj_send_event(lv_obj_get_parent(chat), LV_EVENT_CLICKED, nullptr);
        tick();
        assert(ui_get_active_app() && !std::strcmp(ui_get_active_app()->stable_id(), "chat"));
        assert(app::runtimeFacade().getChatUiRuntime() && app::runtimeFacade().getChatUiRuntime()->isTeamConversationActive());
        assert(visible_label(lv_screen_active(), snapshot.team_name.c_str()));
        assert(!visible_label(lv_screen_active(), "[MT] Broadcast"));
        assert(visible_label(lv_screen_active(), ::ui::i18n::tr("Position")));
    }
}
