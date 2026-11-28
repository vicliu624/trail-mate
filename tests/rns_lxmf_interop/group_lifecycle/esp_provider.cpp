#include "chat/infra/mesh_protocol_utils.h"
#include "platform/ui/reticulum_group_config_runtime.h"
#include "platform/ui/reticulum_group_edit.h"
#include "platform/ui/reticulum_group_metadata.h"
#include "platform/ui/reticulum_network_config_runtime.h"
#include "platform/ui/setting_sensitivity.h"
#include "platform/ui/settings_reset_policy.h"
#include "platform/ui/settings_reset_runtime.h"
#include "typed_preferences.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <map>
#include <set>
#include <string>
#include <vector>

using esp_err_t = int;
namespace platform::esp::common
{
using ConfigPreferences = ::Preferences;
}
using nvs_handle_t = unsigned;
constexpr int ESP_OK = 0, ESP_ERR_NVS_NOT_FOUND = 1, ESP_ERR_NVS_TYPE_MISMATCH = 2;
constexpr int ESP_ERR_NVS_INVALID_LENGTH = 3, NVS_READONLY = 0, NVS_READWRITE = 1;
struct Handle
{
    std::string ns;
    bool write = false;
    std::map<std::string, std::vector<uint8_t>> staged;
    std::set<std::string> erased;
};
std::map<std::string, std::map<std::string, std::vector<uint8_t>>> durable;
std::map<nvs_handle_t, Handle> handles;
unsigned handle_sequence = 0, notifications = 0, cases = 0;
int fail_open_read = 0, fail_open_write = 0, fail_measure = 0, fail_read = 0, fail_set = 0, fail_commit = 0;
int fail_erase = 0;
int erase_prefix = -1;
bool commit_applies_then_fails = false;
bool commit_decision = false;
std::string erase_target = "rt_group";
bool mirror_failure;
bool fail_meta_read = false;
int erase_cut = -1;
struct PowerCut
{
};
int nvs_open(const char* ns, int mode, nvs_handle_t* output)
{
    if (mode == NVS_READONLY && fail_open_read) return fail_open_read;
    if (mode == NVS_READWRITE && fail_open_write) return fail_open_write;
    if (mode == NVS_READONLY && !durable.count(ns)) return ESP_ERR_NVS_NOT_FOUND;
    *output = ++handle_sequence;
    handles[*output] = {ns, mode == NVS_READWRITE, {}, {}};
    return ESP_OK;
}
void nvs_close(nvs_handle_t handle) { assert(handles.erase(handle) == 1); }
int nvs_get_blob(nvs_handle_t handle, const char* key, void* out, size_t* size)
{
    assert(handles.count(handle));
    if (!out && fail_measure) return fail_measure;
    if (out && fail_read) return fail_read;
    if (out && fail_meta_read && !std::strcmp(key, "group_meta")) return 9;
    const auto& data = durable[handles.at(handle).ns];
    const auto found = data.find(key);
    if (found == data.end()) return ESP_ERR_NVS_NOT_FOUND;
    if (out && *size < found->second.size()) return ESP_ERR_NVS_INVALID_LENGTH;
    if (out) std::memcpy(out, found->second.data(), found->second.size());
    *size = found->second.size();
    return ESP_OK;
}
int nvs_set_blob(nvs_handle_t handle, const char* key, const void* data, size_t size)
{
    assert(handles.at(handle).write && std::strlen(key) <= 15);
    if (fail_set) return fail_set;
    const auto* bytes = static_cast<const uint8_t*>(data);
    // ESP NVS setters/erases can become durable before nvs_commit returns.
    durable[handles.at(handle).ns][key] = {bytes, bytes + size};
    if (!std::strcmp(key, "group_edit") && size == 224 && bytes[4] == 3) commit_decision = true;
    return ESP_OK;
}
int nvs_erase_key(nvs_handle_t handle, const char* key)
{
    assert(handles.at(handle).write);
    if (fail_erase) return fail_erase;
    if (!durable[handles.at(handle).ns].count(key)) return ESP_ERR_NVS_NOT_FOUND;
    durable[handles.at(handle).ns].erase(key);
    return ESP_OK;
}
int nvs_commit(nvs_handle_t handle)
{
    if (fail_commit) return fail_commit;
    auto& state = handles.at(handle);
    for (const auto& key : state.erased) durable[state.ns].erase(key);
    for (const auto& [key, value] : state.staged) durable[state.ns][key] = value;
    return commit_applies_then_fails && state.ns == "rt_group" ? 9 : ESP_OK;
}
int nvs_erase_all(nvs_handle_t handle)
{
    auto& blobs = durable[handles.at(handle).ns];
    auto& scalars = nvram[handles.at(handle).ns];
    int erased = 0;
    while (!blobs.empty() || !scalars.empty())
    {
        if (handles.at(handle).ns == erase_target && erase_prefix >= 0 && erased == erase_prefix) return 9;
        if (!blobs.empty()) blobs.erase(blobs.begin());
        else scalars.erase(scalars.begin());
        ++erased;
        if (handles.at(handle).ns == erase_target && erased == erase_cut) throw PowerCut{};
    }
    return ESP_OK;
}
namespace platform::esp::common::settings_store_detail
{
const char* resolve_storage_key(const char* key) { return key; }
bool validate_storage_key(const char*, const char* ns, const char*, const char* key)
{
    return ns && std::strlen(ns) <= 15 && key && std::strlen(key) <= 15;
}
const char* safe_label(const char* text) { return text ? text : "-"; }
const char* bool_label(bool flag) { return flag ? "true" : "false"; }
template <typename... Args>
void logf(const char*, Args...) {}
template <typename... Args>
void log_open_failure(Args...) {}
void notify_change(const char*, const char*) { ++notifications; }
#include "esp_helpers.inc"
} // namespace platform::esp::common::settings_store_detail

unsigned effects = 0, fault_at = 0;
std::string fault;
template <typename Write>
bool effect(Write write)
{
    const bool selected = ++effects == fault_at;
    if (selected && fault == "before") return false;
    const bool ok = write();
    if (ok && selected && fault == "cut") throw PowerCut{};
    if (ok && selected && fault == "after") return false;
    return ok;
}
namespace platform::ui::settings_store
{
#define put_blob backend_put_blob
#include "esp_provider.inc"
#undef put_blob
bool put_blob(const char* ns, const char* key, const void* data, std::size_t size)
{
    if (mirror_failure && !std::strcmp(ns, "rt_group") && !std::strcmp(key, "group_meta")) return false;
    return effect([&]
                  { return backend_put_blob(ns, key, data, size); });
}
} // namespace platform::ui::settings_store

using Groups = std::array<chat::ReticulumGroupDestinationConfig, 4>;
Groups canonical;
Groups candidate;
bool sd_present = true, load_valid = true;
bool canonical_exists = false;
unsigned configuration_promotions = 0, reset_calls = 0;
uint32_t millis() { return 100; }
struct
{
    template <typename... Args>
    void printf(const char*, Args...) {}
    void println(const char*) {}
} Serial;
namespace ui::boot
{
void set_log_line(const char*) {}
} // namespace ui::boot
namespace platform::esp::arduino_common::storage
{
bool sd_card_ready() { return sd_present; }
bool sd_exists(const char*) { return true; }
} // namespace platform::esp::arduino_common::storage
namespace platform::ui::reticulum_groups
{
LegacyImportResult importLegacy(chat::ReticulumGroupDestinationConfig*, size_t) { return LegacyImportResult::NotPresent; }
bool discardLegacySource() { return true; }
} // namespace platform::ui::reticulum_groups
namespace platform::ui::reticulum_network_config
{
LegacyImportResult importLegacy(const chat::MeshConfig&) { return LegacyImportResult::NotPresent; }
bool discardLegacySource() { return true; }
} // namespace platform::ui::reticulum_network_config
void emulatePowerOn();
namespace app
{
namespace tms
{
enum class DocumentKind
{
    Working,
    Backup
};
struct DocumentInfo
{
};
} // namespace tms
namespace sd_tms
{
enum class LoadResult
{
    Unavailable,
    Missing,
    Legacy,
    Invalid,
    Applied
};
uint32_t s_web_restart_at = 0, s_next_sync_attempt_ms = 0;
bool s_sync_pending = false, s_repair_required = false, s_reset_in_progress = false;
constexpr const char *kBackupPath = "backup", *kBackupTempPath = "backup.tmp", *kBackupRecoveryPath = "backup.old";
constexpr const char *kConfigTempPath = "config.tmp", *kConfigPath = "config", *kConfigRecoveryPath = "config.old";
constexpr const char* kWebCandidatePath = "web.tmp";
constexpr const char* kConfigDir = "config.dir";
constexpr const char* kResetNamespace = "cfgreset";
constexpr const char* kResetPendingKey = "working";
void bindWorkingConfig(const AppConfig&) {}
void requestWorkingConfigSync() {}
bool sd_available() { return sd_present; }
bool recover_transaction(const char*, const char*, const char*, tms::DocumentKind = tms::DocumentKind::Working, bool = false) { return true; }
template <typename A, typename B>
bool read_document(const char*, tms::DocumentKind, A, B, tms::DocumentInfo*, bool = false, bool = false) { return true; }
bool copy_backup_as_working_candidate() { return true; }
bool remove_if_present(const char*) { return true; }
bool validateWebWorkingCandidate() { return true; }
bool promote_candidate(const char*, const char*, const char*)
{
    return effect([&]
                  {
        ++configuration_promotions;
        canonical = candidate;
        canonical_exists = true;
        return true; });
}
void beginWorkingConfigReset() { s_reset_in_progress = true; }
void endWorkingConfigReset() { s_reset_in_progress = false; }
bool remove_working_documents()
{
    ++reset_calls;
    return effect([&]
                  {
        canonical = {};
        canonical_exists = false;
        return true; });
}
bool remove_backup_documents() { return true; }
bool write_document_candidate(const AppConfig& config, tms::DocumentKind, const char*, const char*)
{
    std::copy(std::begin(config.reticulumConfig().reticulum_groups),
              std::end(config.reticulumConfig().reticulum_groups), candidate.begin());
    return true;
}
#include "esp_reset_working.inc"
void requireWorkingConfigRepair()
{
    s_repair_required = true;
}
LoadResult loadWorkingConfig(AppConfig& config)
{
    if (!load_valid) return LoadResult::Invalid;
    if (!sd_present) return LoadResult::Unavailable;
    if (reset_pending())
    {
        if (!remove_working_documents() || !remove_backup_documents() || !set_reset_pending(false)) return LoadResult::Invalid;
    }
    if (!canonical_exists) return LoadResult::Missing;
    std::copy(canonical.begin(), canonical.end(), std::begin(config.reticulumConfig().reticulum_groups));
    return LoadResult::Applied;
}
bool applyLegacyWorkingConfig(AppConfig&)
{
    assert(false);
    return false;
}
const char* loadResultName(LoadResult) { return "fixture"; }
void scheduleWebManagementRestart();
#include "esp_import.inc"
#include "esp_sync.inc"
} // namespace sd_tms
#include "esp_store.inc"

bool loadConfiguration(AppConfig& config)
{
    config = AppConfig{};
    config.mesh_protocol = chat::MeshProtocol::Reticulum;
    return loadAppConfig(config);
}
class AppContext
{
  public:
    AppConfig config_;
    bool config_preloaded_ = false;
    struct
    {
        bool (*load_app_config)(AppConfig&) = &loadConfiguration;
        bool (*save_app_config)(const AppConfig&, AppConfigChangeSet) = &saveAppConfig;
    } platform_bindings_;
    bool preloadConfig();
    static bool persistConfigEdit(void*, AppConfigChangeSet);
    bool reboot()
    {
        assert(handles.empty());
        emulatePowerOn();
        config_preloaded_ = false;
        return preloadConfig();
    }
    AppConfigEdit edit()
    {
        return {&config_, this, nullptr, nullptr, &persistConfigEdit};
    }
};
#include "esp_context.inc"
} // namespace app
#include "esp_reset.inc"
void emulatePowerOn()
{
    quiescent = false;
    platform::ui::reticulum_group_edits::endMutation();
    app::sd_tms::s_web_restart_at = 0;
    app::sd_tms::s_reset_in_progress = false;
    app::sd_tms::s_repair_required = false;
}

unsigned ui_restarts = 0, ui_snapshot_clears = 0;
std::string reset_notice;
namespace ui::i18n
{
const char* tr(const char* text) { return text; }
} // namespace ui::i18n
namespace ui::feedback
{
void show_notice(const char* text, unsigned) { reset_notice = text; }
} // namespace ui::feedback
namespace team::ui
{
struct Snapshot
{
    void clear() { ++ui_snapshot_clears; }
} snapshot;
Snapshot& team_ui_snapshot_store() { return snapshot; }
} // namespace team::ui
void platform_delay_ms(unsigned) {}
void platform_restart() { ++ui_restarts; }
#define ARDUINO_ARCH_ESP32 1
#include "esp_reset_ui.inc"
#undef ARDUINO_ARCH_ESP32

app::AppContext context;
namespace edits = platform::ui::reticulum_group_edits;
namespace keys = platform::ui::reticulum_group_keys;

void reset()
{
    assert(handles.empty());
    durable.clear();
    nvram.clear();
    canonical = Groups{};
    candidate = Groups{};
    canonical_exists = false;
    sd_present = true;
    mirror_failure = false;
    app::sd_tms::s_web_restart_at = 0;
    configuration_promotions = reset_calls = 0;
    load_valid = true;
    effects = fault_at = 0;
    fault.clear();
    assert(context.reboot());
    effects = 0;
    configuration_promotions = reset_calls = 0;
    commit_decision = false;
}

edits::Result change(const std::string& operation)
{
    auto edit = context.edit();
    chat::ReticulumGroupDestinationConfig desired{};
    keys::Secret key;
    if (operation != "delete")
    {
        uint8_t destination[16];
        std::memset(destination, 17, sizeof(destination));
        desired.identity = chat::makeReticulumDestinationIdentity(destination);
        desired.enabled = true;
        std::strcpy(desired.name, "Synthetic group");
        assert(keys::parseHex(std::string(64, operation == "rotate" ? 'b' : 'a').c_str(), key));
    }
    return edits::GroupEditJournal::commit(edit, 0, desired, operation == "delete" ? nullptr : &key);
}

void paired(bool configured, uint8_t first)
{
    assert(context.reboot() && edits::idle() && handles.empty());
    const auto& group = context.config_.reticulumConfig().reticulum_groups[0];
    assert((group.enabled && chat::hasReticulumDestinationIdentity(group.identity)) == configured);
    uint8_t destination[16];
    std::memset(destination, 17, sizeof(destination));
    keys::Secret key;
    const auto result = keys::load(destination, key);
    assert((result == keys::Result::Ok) == configured);
    assert(key.valid() == configured);
    if (configured) assert(key.bytes[0] == first);
}

int main()
{
    for (const bool sd : {false, true})
    {
        for (const auto& operation : {"new", "rotate", "delete"})
        {
            for (const auto& failure : {"cut", "before", "after"})
            {
                for (unsigned at = 1; at <= (sd ? 6U : 5U); ++at)
                {
                    reset();
                    sd_present = sd;
                    if (operation != std::string("new")) assert(change("new") == edits::Result::Ok);
                    commit_decision = false;
                    effects = 0;
                    fault = failure;
                    fault_at = at;
                    try
                    {
                        const auto result = change(operation);
                        // A failed mirror acknowledgement may be resolved by the
                        // owner's bounded readback before the commit decision.
                        if (result == edits::Result::Ok) assert(commit_decision);
                    }
                    catch (const PowerCut&)
                    {
                        assert(fault == "cut");
                    }
                    fault.clear();
                    fault_at = 0;
                    const bool after = commit_decision;
                    if (operation == std::string("new")) paired(after, 170);
                    else if (operation == std::string("delete")) paired(!after, 170);
                    else paired(true, after ? 187 : 170);
                    ++cases;
                }
            }
        }
    }
    reset();
    mirror_failure = true;
    assert(change("new") != edits::Result::Ok && !edits::idle());
    mirror_failure = false;
    sd_present = false;
    paired(false, 0); // Failed mirror never acknowledges Saved, even if SD promoted.
    ++cases;
    reset();
    sd_present = false;
    assert(change("new") == edits::Result::Ok);
    paired(true, 170);
    ++cases;
    reset();
    app::sd_tms::s_web_restart_at = 2000;
    assert(change("new") == edits::Result::Busy && effects == 0 && durable.empty());
    ++cases;
    reset();
    assert(change("new") == edits::Result::Ok);
    for (auto* failure : {&fail_open_read, &fail_measure, &fail_read, &fail_open_write, &fail_set, &fail_commit})
    {
        const auto before = durable;
        *failure = 9;
        assert(change("rotate") != edits::Result::Ok);
        *failure = 0;
        paired(true, 170);
        assert(durable == before && handles.empty());
        ++cases;
    }
    reset();
    load_valid = false;
    assert(!context.reboot() && !context.config_preloaded_);
    ++cases;
    reset();
    {
        edits::MutationLease imported;
        assert(imported);
        assert(!app::sd_tms::restoreWorkingConfig() && !app::sd_tms::commitWebWorkingCandidate());
        assert(!platform::ui::settings_reset::begin());
        assert(change("new") == edits::Result::Busy && effects == 0);
        assert(configuration_promotions == 0 && reset_calls == 0);
    }
    ++cases;
    reset();
    fault = "cut";
    fault_at = 2;
    try
    {
        (void)change("new");
        assert(false);
    }
    catch (const PowerCut&)
    {
    }
    fault.clear();
    fault_at = 0;
    assert(!app::sd_tms::restoreWorkingConfig() && !app::sd_tms::commitWebWorkingCandidate());
    assert(!platform::ui::settings_reset::begin());
    assert(configuration_promotions == 0 && reset_calls == 0);
    paired(false, 0);
    ++cases;
    reset();
    assert(app::sd_tms::commitWebWorkingCandidate() && configuration_promotions == 1);
    assert(change("new") == edits::Result::Busy && effects == 1);
    ++cases;
    reset();
    assert(app::sd_tms::restoreWorkingConfig() && configuration_promotions == 1);
    assert(change("new") == edits::Result::Busy && effects == 1);
    ++cases;
    reset();
    assert(platform::ui::settings_reset::begin() && reset_calls == 1);
    assert(change("new") == edits::Result::Busy && !app::sd_tms::commitWebWorkingCandidate());
    platform::ui::settings_reset::finish();
    assert(change("new") == edits::Result::Busy && platform::ui::settings_reset::pending());
    assert(!app::saveAppConfig(context.config_, app::AppConfigChangeSet::mesh()));
    ++cases;
    for (const unsigned initial_cut : {2U, 5U})
    {
        for (auto* failure : {&fail_open_read, &fail_measure, &fail_read, &fail_open_write,
                              &fail_set, &fail_commit, &fail_erase})
        {
            reset();
            fault = "cut";
            fault_at = initial_cut;
            try
            {
                (void)change("new");
                assert(false);
            }
            catch (const PowerCut&)
            {
            }
            fault.clear();
            fault_at = 0;
            *failure = 9;
            const bool booted = context.reboot();
            const bool already_mirrored = initial_cut == 5 && failure == &fail_set;
            assert(booted == already_mirrored && context.config_preloaded_ == already_mirrored && handles.empty());
            *failure = 0;
            paired(initial_cut == 5, 170);
            ++cases;
        }
    }
    // The previous real-Preferences counterexample: no SD, four successful
    // adds must stay visible across reboot with their full-destination keys.
    reset();
    sd_present = false;
    for (unsigned slot = 0; slot < 4; ++slot)
    {
        auto edit = context.edit();
        auto desired = context.config_.reticulumConfig().reticulum_groups[0];
        uint8_t destination[16];
        std::memset(destination, 30 + slot, sizeof(destination));
        desired.identity = chat::makeReticulumDestinationIdentity(destination);
        desired.enabled = true;
        std::strcpy(desired.name, "No SD group");
        keys::Secret key;
        assert(keys::parseHex(std::string(64, 'a').c_str(), key));
        assert(edits::GroupEditJournal::commit(edit, slot, desired, &key) == edits::Result::Ok);
        edit.finishPersisted();
        std::strcpy(context.config_.node_name, "NVS control");
        assert(app::saveAppConfig(context.config_, app::AppConfigChangeSet::mesh()));
        assert(context.reboot());
        assert(!std::strcmp(context.config_.node_name, "NVS control"));
        unsigned visible = 0;
        for (const auto& group : context.config_.reticulumConfig().reticulum_groups)
            visible += chat::hasReticulumDestinationIdentity(group.identity);
        assert(visible == slot + 1);
        keys::Secret loaded;
        assert(keys::load(destination, loaded) == keys::Result::Ok && loaded.bytes[0] == 170);
        ++cases;
    }
    // Delete and reuse real persisted capacity; disabled groups retain slots.
    {
        auto edit = context.edit();
        const chat::ReticulumGroupDestinationConfig empty{};
        assert(edits::GroupEditJournal::commit(edit, 0, empty, nullptr) == edits::Result::Ok);
        edit.finishPersisted();
        assert(context.reboot());
        auto desired = context.config_.reticulumConfig().reticulum_groups[1];
        desired.enabled = false;
        uint8_t destination[16];
        std::memset(destination, 44, sizeof(destination));
        desired.identity = chat::makeReticulumDestinationIdentity(destination);
        keys::Secret key;
        assert(keys::parseHex(std::string(64, 'b').c_str(), key));
        auto add = context.edit();
        assert(edits::GroupEditJournal::commit(add, 0, desired, &key) == edits::Result::Ok);
        add.finishPersisted();
        assert(context.reboot());
        const auto& saved = context.config_.reticulumConfig().reticulum_groups[0];
        assert(!saved.enabled && chat::hasReticulumDestinationIdentity(saved.identity));
        assert(!std::memcmp(saved.identity.destination_hash, destination, 16));
        ++cases;
    }
    // Factory reset must survive a prefix erase or a committed-but-unacked
    // namespace clear without accepting any old-RAM save before restart.
    for (const bool sd : {false, true})
    {
        for (int prefix : {0, 1, 2})
        {
            reset();
            sd_present = sd;
            assert(change("new") == edits::Result::Ok);
            durable["rt_annclock"]["clock"] = {1, 2, 3};
            durable["tm_author"]["epoch"] = {4, 5, 6};
            durable["lxmf_ident"]["private"] = {7, 8, 9};
            const auto clock = durable["rt_annclock"];
            const auto identity = durable["tm_author"];
            const auto lxmf_identity = durable["lxmf_ident"];
            erase_prefix = prefix;
            const bool cleared = platform::ui::settings_reset::begin();
            assert(cleared == (prefix == 2));
            assert(platform::ui::settings_reset::pending() && !edits::tryBeginMutation());
            assert(!app::saveAppConfig(context.config_, app::AppConfigChangeSet::allPersisted()));
            erase_prefix = -1;
            assert(context.reboot());
            assert(!chat::hasReticulumDestinationIdentity(context.config_.reticulumConfig().reticulum_groups[0].identity));
            assert(durable["rt_annclock"] == clock && durable["tm_author"] == identity && durable["lxmf_ident"] == lxmf_identity);
            assert(!durable["cfgreset"].count("factory") && edits::idle());
            ++cases;
        }
        reset();
        sd_present = sd;
        assert(change("new") == edits::Result::Ok);
        commit_applies_then_fails = true;
        assert(!platform::ui::settings_reset::begin() && platform::ui::settings_reset::pending());
        assert(!app::saveAppConfig(context.config_, app::AppConfigChangeSet::mesh()));
        commit_applies_then_fails = false;
        assert(context.reboot() && edits::idle());
        assert(!chat::hasReticulumDestinationIdentity(context.config_.reticulumConfig().reticulum_groups[0].identity));
        ++cases;
    }
    // Missing mirror does not authorize deleting an unknown old key.
    reset();
    assert(change("new") == edits::Result::Ok);
    sd_present = false;
    durable["rt_group"].erase("group_meta");
    const auto unknown = durable["rt_group"]["group_key0"];
    assert(context.reboot());
    assert(!chat::hasReticulumDestinationIdentity(context.config_.reticulumConfig().reticulum_groups[0].identity));
    assert(durable["rt_group"]["group_key0"] == unknown);
    ++cases;
    reset();
    assert(change("new") == edits::Result::Ok);
    sd_present = false;
    paired(true, 170); // Successful SD save has a usable no-SD fallback.
    ++cases;

    // Reject invalid inputs before replacing a previously usable mirror.
    for (const std::string invalid : {"duplicate", "zero", "name"})
    {
        reset();
        assert(change("new") == edits::Result::Ok);
        const auto before = durable;
        Groups input;
        std::copy(std::begin(context.config_.reticulumConfig().reticulum_groups),
                  std::end(context.config_.reticulumConfig().reticulum_groups), input.begin());
        if (invalid == "duplicate") input[1] = input[0];
        if (invalid == "zero") std::memset(input[0].identity.destination_hash, 0, 16);
        if (invalid == "name") std::memset(input[0].name, 'x', sizeof(input[0].name));
        assert(!platform::ui::reticulum_group_metadata::save(input.data()));
        assert(durable == before);
        paired(true, 170);
        ++cases;
    }
    // Wrong CRC/length never silently becomes an empty configuration, and
    // never authorizes erasing a key. A valid SD document can repair its mirror.
    for (const bool truncate : {false, true})
    {
        reset();
        assert(change("new") == edits::Result::Ok);
        auto& blob = durable["rt_group"]["group_meta"];
        if (truncate) blob.pop_back();
        else blob[20] ^= 1;
        const auto key = durable["rt_group"]["group_key0"];
        sd_present = false;
        assert(!context.reboot() && !context.config_preloaded_);
        assert(durable["rt_group"]["group_key0"] == key);
        sd_present = true;
        paired(true, 170);
        ++cases;
    }
    // Equal names/prefixes cannot disguise an incomplete mirror for another
    // full destination. A read error also cannot confirm Saved.
    for (const bool unreadable : {false, true})
    {
        reset();
        assert(change("new") == edits::Result::Ok);
        auto desired = context.config_.reticulumConfig().reticulum_groups[0];
        desired.identity.destination_hash[15] = 18;
        keys::Secret key;
        assert(keys::parseHex(std::string(64, 'b').c_str(), key));
        mirror_failure = true;
        fail_meta_read = unreadable;
        auto edit = context.edit();
        assert(edits::GroupEditJournal::commit(edit, 1, desired, &key) != edits::Result::Ok);
        edit.finishPersisted();
        mirror_failure = fail_meta_read = false;
        paired(true, 170);
        assert(!chat::hasReticulumDestinationIdentity(context.config_.reticulumConfig().reticulum_groups[1].identity));
        assert(keys::load(desired.identity.destination_hash, key) == keys::Result::Missing);
        ++cases;
    }
    reset();
    sd_present = false;
    for (unsigned attempt = 0; attempt < 4; ++attempt)
    {
        effects = 0;
        fault = "cut";
        fault_at = 2;
        try
        {
            (void)change("new");
            assert(false);
        }
        catch (const PowerCut&)
        {
        }
        fault.clear();
        fault_at = 0;
        paired(false, 0);
    }
    assert(change("new") == edits::Result::Ok);
    paired(true, 170);
    ++cases;

    for (const bool sd : {false, true})
    {
        for (const std::string failure : {"before", "after", "cut"})
        {
            for (unsigned at = 1; at <= (sd ? 2U : 1U); ++at)
            {
                reset();
                sd_present = sd;
                assert(change("new") == edits::Result::Ok);
                effects = 0;
                fault = failure;
                fault_at = at;
                try
                {
                    (void)platform::ui::settings_reset::begin();
                }
                catch (const PowerCut&)
                {
                }
                assert(platform::ui::settings_reset::pending() && !edits::tryBeginMutation());
                assert(!app::saveAppConfig(context.config_, app::AppConfigChangeSet::allPersisted()));
                fault.clear();
                fault_at = 0;
                assert(context.reboot());
                const bool original = failure == "before" && at == 1;
                assert(chat::hasReticulumDestinationIdentity(context.config_.reticulumConfig().reticulum_groups[0].identity) == original);
                ++cases;
            }
        }
        // Reset recovery can itself lose power before or after retiring its
        // intent. Retry is idempotent and cannot restore the old group.
        for (const std::string failure : {"before", "after", "cut"})
        {
            reset();
            sd_present = sd;
            assert(change("new") == edits::Result::Ok);
            assert(platform::ui::settings_reset::begin());
            platform::ui::settings_reset::finish();
            effects = 0;
            fault = failure;
            fault_at = sd ? 2 : 1;
            try
            {
                assert(!context.reboot());
            }
            catch (const PowerCut&)
            {
            }
            fault.clear();
            fault_at = 0;
            assert(context.reboot() && edits::idle());
            assert(!chat::hasReticulumDestinationIdentity(context.config_.reticulumConfig().reticulum_groups[0].identity));
            ++cases;
        }
        reset();
        sd_present = sd;
        assert(change("new") == edits::Result::Ok);
        erase_cut = 1;
        try
        {
            (void)platform::ui::settings_reset::begin();
            assert(false);
        }
        catch (const PowerCut&)
        {
            handles.clear();
        } // Power loss drops open handles.
        erase_cut = -1;
        erase_prefix = 0;
        assert(!context.reboot() && platform::ui::settings_reset::pending());
        assert(!app::saveAppConfig(context.config_, app::AppConfigChangeSet::mesh()));
        erase_prefix = -1;
        assert(context.reboot() && edits::idle());
        assert(!chat::hasReticulumDestinationIdentity(context.config_.reticulumConfig().reticulum_groups[0].identity));
        ++cases;
    }
    // Reset without a card, then use the device and reinsert its old card.
    reset();
    assert(change("new") == edits::Result::Ok);
    sd_present = false;
    assert(platform::ui::settings_reset::begin());
    platform::ui::settings_reset::finish();
    assert(context.reboot() && app::sd_tms::reset_pending());
    assert(!chat::hasReticulumDestinationIdentity(context.config_.reticulumConfig().reticulum_groups[0].identity));
    {
        chat::ReticulumGroupDestinationConfig desired{};
        uint8_t destination[16];
        std::memset(destination, 44, sizeof(destination));
        desired.identity = chat::makeReticulumDestinationIdentity(destination);
        desired.enabled = true;
        std::strcpy(desired.name, "New no-SD group");
        keys::Secret key;
        assert(keys::parseHex(std::string(64, 'b').c_str(), key));
        auto edit = context.edit();
        assert(edits::GroupEditJournal::commit(edit, 0, desired, &key) == edits::Result::Ok);
        edit.finishPersisted();
    }
    assert(context.reboot()); // Does not repeatedly clear newly saved no-SD state.
    assert(chat::hasReticulumDestinationIdentity(context.config_.reticulumConfig().reticulum_groups[0].identity));
    sd_present = true;
    assert(context.reboot());
    const auto& replacement = context.config_.reticulumConfig().reticulum_groups[0];
    assert(chat::hasReticulumDestinationIdentity(replacement.identity));
    for (uint8_t byte : replacement.identity.destination_hash) assert(byte == 44);
    keys::Secret replacement_key;
    assert(keys::load(replacement.identity.destination_hash, replacement_key) == keys::Result::Ok && replacement_key.bytes[0] == 187);
    uint8_t old_destination[16];
    std::memset(old_destination, 17, sizeof(old_destination));
    assert(keys::load(old_destination, replacement_key) == keys::Result::Missing);
    assert(!app::sd_tms::reset_pending());
    ++cases;
    reset();
    assert(change("new") == edits::Result::Ok);
    ui_restarts = ui_snapshot_clears = 0;
    assert(perform_factory_reset());
    assert(ui_restarts == 1 && ui_snapshot_clears == 1 && reset_notice == "Resetting...");
    assert(platform::ui::settings_reset::pending());
    assert(context.reboot() && !chat::hasReticulumDestinationIdentity(context.config_.reticulumConfig().reticulum_groups[0].identity));
    ++cases;
    reset();
    ui_restarts = ui_snapshot_clears = 0;
    {
        edits::MutationLease lease;
        assert(lease && !perform_factory_reset());
        assert(ui_restarts == 0 && ui_snapshot_clears == 0 && reset_notice == "Unable to reset configuration");
    }
    ++cases;
    reset();
    assert(change("new") == edits::Result::Ok);
    ui_restarts = ui_snapshot_clears = 0;
    effects = 0;
    fault = "after";
    fault_at = 1;
    assert(!perform_factory_reset());
    assert(ui_restarts == 1 && ui_snapshot_clears == 0 && reset_notice == "Resetting...");
    assert(platform::ui::settings_reset::pending());
    fault.clear();
    fault_at = 0;
    assert(context.reboot() && !chat::hasReticulumDestinationIdentity(context.config_.reticulumConfig().reticulum_groups[0].identity));
    ++cases;
    std::printf("{\"passed\":%u,\"handles_closed\":true,\"scope\":\"actual full Preferences owner/save/load, ESP blob/checked-clear provider, AppContext and reset owner; typed Preferences, NVS durability and canonical files simulated\"}\n", cases);
}
