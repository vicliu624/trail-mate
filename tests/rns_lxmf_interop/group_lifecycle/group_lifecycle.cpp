#include "app/app_config_edit.h"
#include "app/config_persistence_runtime.h"
#include "app/linux_app_config_blob.h"
#include "chat/domain/reticulum_group_name.h"
#include "platform/linux/runtime_paths.h"
#include "platform/linux/settings_reset_storage.h"
#include "platform/ui/reticulum_group_edit.h"
#include "platform/ui/reticulum_group_keys.h"
#include "ui/presentation_sources/contacts_group_commands.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <sqlite3.h>
#include <string>
#include <vector>

namespace sys
{
uint32_t now_ms = 100;
uint32_t millis_now() { return now_ms; }
} // namespace sys
namespace app::tms
{
enum class DocumentKind : uint8_t;
}
namespace platform::ui::reticulum_call
{
}
namespace platform::linux_runtime
{
bool application_lifecycle_active() { return true; }
} // namespace platform::linux_runtime
namespace trailmate::linux_app
{
struct TmsCommitOptions;
using PersistedConfigBlob = LinuxAppConfigBlob;
bool sync_reticulum_group_config(app::AppConfig&) { return false; }
class LinuxAppServices
{
  public:
    app::AppConfig config_;
    app::ConfigPersistenceRuntime config_persistence_runtime_;
    bool settings_reset_pending_ = false, settings_import_pending_ = false, identity_restore_pending_ = false;
    struct
    {
        bool ble_supported = false;
    } options_;
    bool initialized_ = true;
    enum class SettingsImportResult
    {
        RestartPending,
        Busy,
        Unavailable,
        InvalidDocument,
        StorageError,
        Conflict
    };
    SettingsImportResult importSettingsDocument(const char*, size_t, app::tms::DocumentKind, const TmsCommitOptions*);
    bool prepareSettingsFactoryReset();
    app::AppConfigEdit beginConfigEdit();
    void saveConfig(app::AppConfigChangeSet);
    void flushConfigPersistence(uint32_t);
    bool writePersistedConfig(const app::AppConfig&);
    bool loadPersistedConfig();
    static void commitConfigEdit(void*, app::AppConfigChangeSet);
    static void cancelConfigEdit(void*);
    static bool persistConfigEdit(void*, app::AppConfigChangeSet);
    void applyMeshConfig() {}
};
#include "group_admission.inc"
#include "group_services.inc"
static LinuxAppServices service;
} // namespace trailmate::linux_app
namespace app
{
trailmate::linux_app::LinuxAppServices& configFacade() { return trailmate::linux_app::service; }
} // namespace app

struct lv_event_t
{
};
struct Textarea
{
    std::string text;
} name_input, destination_input, key_input;
enum class ContactsMode
{
    Groups
};
struct
{
    Textarea* reticulum_group_name_textarea = &name_input;
    Textarea* reticulum_group_destination_textarea = &destination_input;
    Textarea* reticulum_group_key_textarea = &key_input;
    void* reticulum_group_error_label = nullptr;
    void* reticulum_group_modal = nullptr;
    void* del_confirm_modal = nullptr;
    char reticulum_group_storage_message[96]{};
    chat::ReticulumPeerIdentity modal_reticulum_group{};
    ContactsMode current_mode = ContactsMode::Groups;
    int selected_index = -1;
} g_contacts_state;
static std::string ui_error, notice;
const char* lv_textarea_get_text(Textarea* input) { return input->text.c_str(); }
void lv_textarea_set_text(Textarea* input, const char* text) { input->text = text; }
void show_reticulum_group_error(const char* error) { ui_error = error; }
bool reticulum_group_storage_ready_for_edit() { return true; }
void modal_close(void*&) {}
void refresh_contacts_data() {}
void refresh_ui() {}
void contacts_focus_to_list() {}
namespace ui::feedback
{
void show_notice(const char* text, unsigned) { notice = text; }
} // namespace ui::feedback
#include "group_ui.inc"

namespace group_faults
{
extern unsigned writes;
void configure(const char*, unsigned);
} // namespace group_faults

int main(int argc, char** argv)
{
    assert(argc == 4 || argc == 6);
    assert(setenv("TRAIL_MATE_SETTINGS_ROOT", argv[1], 1) == 0);
    const std::string operation = argv[2];
    const auto id = uint8_t(std::stoul(argv[3]));
    auto& facade = app::configFacade();
    facade.config_persistence_runtime_.initialize();
    const std::string injection = argc == 6 ? argv[4] : "none";
    const unsigned injection_at = argc == 6 ? unsigned(std::stoul(argv[5])) : 0;
    const bool recovering_fault = injection.starts_with("recover-");
    if (recovering_fault) group_faults::configure(injection.substr(8).c_str(), injection_at);
    const bool raw = operation.starts_with("raw_");
    const bool loaded_config = !raw && facade.loadPersistedConfig();
    if (!raw && operation != "inspect_unrecoverable") assert(loaded_config);
    facade.config_.mesh_protocol = chat::MeshProtocol::Reticulum;
    uint8_t destination[16];
    std::memset(destination, id, sizeof(destination));
    if (operation == "save_collision_source" || operation == "inspect_collision_source") destination[0] ^= 1;
    chat::ReticulumPeerIdentity identity = chat::makeReticulumDestinationIdentity(destination);
    assert(chat::hasReticulumDestinationIdentity(identity));
    if (operation == "seed") assert(facade.writePersistedConfig(facade.config_));
    if (!recovering_fault) group_faults::configure(injection.c_str(), injection_at);
    namespace group_keys = platform::ui::reticulum_group_keys;
    if (operation == "raw_key_c")
    {
        group_keys::Secret changed;
        assert(group_keys::parseHex(std::string(64, 'c').c_str(), changed));
        assert(group_keys::save(destination, changed) == group_keys::Result::Ok);
    }
    if (operation == "raw_corrupt")
    {
        std::vector<uint8_t> journal;
        assert(platform::ui::settings_store::get_blob("rt_group", "group_edit", journal) && !journal.empty());
        journal.back() ^= 1;
        assert(platform::ui::settings_store::put_blob("rt_group", "group_edit", journal.data(), journal.size()));
    }
    if (operation == "raw_padding")
    {
        std::vector<uint8_t> bytes;
        assert(platform::ui::settings_store::get_blob(trailmate::linux_app::kConfigNamespace,
                                                      trailmate::linux_app::kConfigBlobKey, bytes));
        assert(bytes.size() == sizeof(trailmate::linux_app::LinuxAppConfigBlob));
        trailmate::linux_app::LinuxAppConfigBlob saved{};
        std::memcpy(&saved, bytes.data(), sizeof(saved));
        saved.config.reticulumConfig().reticulum_groups[0].name[31] = 'x';
        assert(platform::ui::settings_store::put_blob(trailmate::linux_app::kConfigNamespace,
                                                      trailmate::linux_app::kConfigBlobKey, &saved, sizeof(saved)));
    }
    if (operation == "raw_reset")
    {
        const uint8_t retained = 77;
        assert(platform::ui::settings_store::put_blob("rt_annclock", "sentinel", &retained, 1));
        const trailmate::linux_app::LinuxAppConfigBlob defaults{
            .magic = trailmate::linux_app::kConfigBlobMagic,
            .version = trailmate::linux_app::kConfigBlobVersion,
            .config = app::AppConfig{}};
        assert(platform::linux_runtime::settings_storage::commit_factory_reset(&defaults, sizeof(defaults)));
    }
    sqlite3* injected = nullptr;
    if (operation == "save_key_failure" || operation == "save_metadata_failure")
    {
        assert(sqlite3_open(platform::linux_runtime::sqlite_database_path().c_str(), &injected) == SQLITE_OK);
        const char* sql = operation == "save_key_failure"
                              ? "CREATE TRIGGER group_ui_failure BEFORE INSERT ON settings WHEN NEW.namespace='rt_group' AND NEW.key LIKE 'group_key%' BEGIN SELECT RAISE(FAIL,'injected key failure'); END;"
                              : "CREATE TRIGGER group_ui_failure BEFORE INSERT ON settings WHEN NEW.namespace='linux_app_facade' BEGIN SELECT RAISE(FAIL,'injected metadata failure'); END;";
        assert(sqlite3_exec(injected, sql, nullptr, nullptr, nullptr) == SQLITE_OK);
    }
    if (operation.starts_with("save"))
    {
        if (operation == "save_rename" || operation == "save_rotate" || operation == "save_stale" || operation == "save_redirect")
            g_contacts_state.modal_reticulum_group = identity;
        if (operation == "save_redirect")
        {
            // The edited target and attempted replacement share the last four bytes.
            g_contacts_state.modal_reticulum_group.destination_hash[0] ^= 1;
        }
        name_input.text = operation == "save_rename" ? "Renamed group" : "Synthetic group";
        char text[33]{};
        chat::formatReticulumDestinationHashText(identity, text, sizeof(text));
        assert(text[0]);
        destination_input.text = text;
        const bool blank = operation == "save_rename" || operation == "save_blank";
        const bool alternate = operation == "save_rotate" || operation == "save_duplicate" ||
                               operation == "save_redirect" || operation == "save_collision_source";
        key_input.text = blank ? "" : std::string(64, alternate ? 'b' : 'a');
        on_reticulum_group_save_clicked(nullptr);
    }
    if (operation == "upsert")
    {
        const auto result = ::ui::presentation_sources::saveContactGroup(facade, identity, "Programmatic", std::string(64, 'c').c_str());
        assert(result == ::ui::presentation_sources::GroupCommandResult::Saved);
    }
    if (operation.starts_with("delete"))
    {
        g_contacts_state.modal_reticulum_group = identity;
        on_del_confirm_clicked(nullptr);
    }
    if (operation == "save_flush" || operation == "delete_flush" || operation == "save_metadata_failure")
    {
        sys::now_ms = 350;
        facade.flushConfigPersistence(350);
    }
    if (injected)
    {
        assert(sqlite3_exec(injected, "DROP TRIGGER group_ui_failure;", nullptr, nullptr, nullptr) == SQLITE_OK);
        sqlite3_close(injected);
    }
    unsigned groups = 0;
    bool configured = false;
    for (const auto& group : facade.config_.reticulumConfig().reticulum_groups)
    {
        groups += group.enabled && chat::hasReticulumDestinationIdentity(group.identity);
        configured |= group.enabled && chat::sameReticulumDestinationHash(group.identity, identity);
    }
    platform::ui::reticulum_group_keys::Secret loaded;
    const auto key_status = platform::ui::reticulum_group_keys::load(destination, loaded);
    group_keys::Secret stored;
    const auto stored_status = group_keys::detail::loadStored(destination, stored);
    uint8_t retained = 0;
    std::size_t retained_size = 0;
    const bool clock_retained = platform::ui::settings_store::read_blob_into(
                                    "rt_annclock", "sentinel", &retained, 1, &retained_size) ==
                                    platform::ui::settings_store::BlobReadResult::Ok &&
                                retained == 77;
    int import_result = -1;
    bool reset_admitted = false;
    if (operation == "raw_admission" || operation == "admission" || operation == "admission_leased")
    {
        const bool held = operation == "admission_leased";
        if (held) assert(platform::ui::reticulum_group_edits::tryBeginMutation());
        import_result = int(facade.importSettingsDocument(nullptr, 0, app::tms::DocumentKind(0), nullptr));
        reset_admitted = facade.prepareSettingsFactoryReset();
        if (held) platform::ui::reticulum_group_edits::endMutation();
    }
    std::cout << "{\"groups\":" << groups << ",\"configured\":" << configured << ",\"key_present\":" << loaded.valid()
              << ",\"key_status\":" << unsigned(key_status)
              << ",\"pending\":" << facade.config_persistence_runtime_.hasPending()
              << ",\"loaded_config\":" << loaded_config
              << ",\"journal_idle\":" << platform::ui::reticulum_group_edits::idle()
              << ",\"key_first\":" << (loaded.valid() ? unsigned(loaded.bytes[0]) : 0)
              << ",\"writes\":" << group_faults::writes
              << ",\"stored_status\":" << unsigned(stored_status)
              << ",\"stored_first\":" << (stored.valid() ? unsigned(stored.bytes[0]) : 0)
              << ",\"clock_retained\":" << clock_retained
              << ",\"import_result\":" << import_result
              << ",\"reset_admitted\":" << reset_admitted
              << ",\"saved_notice\":" << (notice == "Reticulum group saved")
              << ",\"missing\":" << (notice == "Group not found" || ui_error == "Group not found")
              << ",\"duplicate\":" << (ui_error == "Group address already in use")
              << ",\"redirected\":" << (ui_error == "Invalid destination")
              << ",\"recovery_pending\":" << (notice.starts_with("Group recovery ") || ui_error.starts_with("Group recovery "))
              << ",\"error\":" << (!ui_error.empty() || (!notice.empty() && notice != "Reticulum group saved")) << "}\n";
}
