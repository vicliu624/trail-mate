#include "app/tms_config_codec.h"
#include "platform/esp/arduino_common/app_config_tms_settings_extension.h"
#include "platform/esp/arduino_common/chat/infra/store/fixed_slot_journal.h"
#include "platform/esp/arduino_common/storage/sd_card_runtime.h"
#include "platform/ui/reticulum_group_edit.h"
#include <nvs.h>

#include <array>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>

namespace sd = platform::esp::arduino_common::storage;
namespace keys = platform::ui::reticulum_group_keys;
namespace edits = platform::ui::reticulum_group_edits;
namespace store = platform::ui::settings_store;
namespace extension = app::sd_tms::settings_extension;

namespace platform::ui::device
{
void restart() { assert(false && "A correctness probe must not restart its host"); }
} // namespace platform::ui::device
namespace platform::ui::reticulum_groups
{
bool discardLegacySource()
{
    assert(false && "Reset is outside this probe");
    return false;
}
} // namespace platform::ui::reticulum_groups
namespace platform::ui::reticulum_network_config
{
bool discardLegacySource()
{
    assert(false && "Reset is outside this probe");
    return false;
}
} // namespace platform::ui::reticulum_network_config
namespace chat::storage::v2
{
namespace storage = ::platform::esp::arduino_common::storage;
#include "atomic_files_actual.inc"
} // namespace chat::storage::v2

// The complete SD runtime, including its real document reader, promotion,
// recovery, web/backup entrypoints and finalizer ordering, is compiled intact.
#include "../../../platform/esp/arduino_common/src/app_config_sd_tms_runtime.cpp"

void resetCompleteConfigFixture();
namespace
{
unsigned checks = 0;
void require(bool condition)
{
    ++checks;
    assert(condition);
}

void reset()
{
    resetCompleteConfigFixture();
    sd::files.clear();
    sd::ready = true;
    sd::fail_rename = false;
    sd::mutations = 0;
    fake_nvs::commits = 0;
    app::sd_tms::s_web_restart_at = 0;
    app::sd_tms::s_sync_pending = app::sd_tms::s_repair_required = app::sd_tms::s_reset_in_progress = false;
    app::sd_tms::s_working_config = nullptr;
    store::set_change_observer(nullptr, nullptr);
}

void group(app::AppConfig& config, unsigned slot, uint8_t id)
{
    auto& value = config.reticulumConfig().reticulum_groups[slot];
    value = {};
    value.enabled = true;
    uint8_t destination[16]{};
    destination[0] = id;
    destination[15] = static_cast<uint8_t>(id + 37);
    value.identity = chat::makeReticulumDestinationIdentity(destination);
    std::snprintf(value.name, sizeof(value.name), "Group %u", id);
}

void saveKey(const chat::ReticulumGroupDestinationConfig& group, uint8_t value = 7, uint8_t key_size = 32)
{
    keys::Secret secret;
    secret.size = key_size;
    std::memset(secret.bytes, value, secret.size);
    require(keys::save(group.identity.destination_hash, secret) == keys::Result::Ok);
}

std::unique_ptr<app::AppConfig> seeded(unsigned count = 4)
{
    auto config = std::make_unique<app::AppConfig>();
    for (unsigned index = 0; index < count; ++index)
    {
        group(*config, index, static_cast<uint8_t>(index + 1));
        saveKey(config->reticulumConfig().reticulum_groups[index]);
    }
    return config;
}

std::string document(const app::AppConfig& config, app::tms::DocumentKind kind)
{
    std::string text;
    auto scratch = std::make_unique<app::tms::LineScratch>();
    require(app::tms::writeDocument(config, kind,
                                    {&text, [](void* context, const char* bytes, size_t size)
                                     { static_cast<std::string*>(context)->append(bytes, size); return true; }},
                                    *scratch, nullptr, extension::writeRecords, const_cast<app::AppConfig*>(&config)));
    return text;
}

void rejectEntry(unsigned entry, bool recovery_file)
{
    reset();
    auto original = seeded();
    auto incoming = std::make_unique<app::AppConfig>(*original);
    group(*incoming, 3, 50);
    std::strcpy(incoming->node_name, "Rejected import");
    const auto kind = entry == 1 ? app::tms::DocumentKind::Backup : app::tms::DocumentKind::Working;
    const std::string text = document(*incoming, kind);
    const char* final = entry == 1 ? app::sd_tms::kBackupPath : entry == 2 ? app::sd_tms::kWebCandidatePath
                                                                           : app::sd_tms::kConfigPath;
    const char* recovery = entry == 1 ? app::sd_tms::kBackupRecoveryPath : app::sd_tms::kConfigRecoveryPath;
    sd::files[recovery_file ? recovery : final] = text;
    sd::files[app::sd_tms::kConfigTempPath] = "preserve unfinished evidence";
    if (entry != 0) sd::files[app::sd_tms::kConfigPath] = document(*original, app::tms::DocumentKind::Working);
    const auto nvs_before = fake_nvs::values;
    const auto files_before = sd::files;
    const auto commits_before = fake_nvs::commits;
    const auto changes_before = sd::mutations;
    bool accepted = entry == 0   ? app::sd_tms::loadWorkingConfig(*original) == app::sd_tms::LoadResult::Applied
                    : entry == 1 ? app::sd_tms::restoreWorkingConfig()
                                 : app::sd_tms::commitWebWorkingCandidate();
    require(!accepted);
    require(fake_nvs::values == nvs_before);
    require(sd::files == files_before && sd::mutations == changes_before);
    require(fake_nvs::commits == commits_before);
    require(app::sd_tms::s_web_restart_at == 0);
    require(original->reticulumConfig().reticulum_groups[3].identity.destination_hash[0] == 4);
}

void acceptedMetadata(unsigned variant, unsigned entry)
{
    reset();
    auto config = seeded(variant == 4 ? 3 : 4);
    auto candidate = std::make_unique<app::AppConfig>(*config);
    if (variant == 0) std::strcpy(candidate->reticulumConfig().reticulum_groups[0].name, "Renamed");
    if (variant == 1) std::swap(candidate->reticulumConfig().reticulum_groups[0], candidate->reticulumConfig().reticulum_groups[3]);
    if (variant == 2) candidate->reticulumConfig().reticulum_groups[0].enabled = false;
    if (variant == 3) config->reticulumConfig().reticulum_groups[0] = {}; // Heal an existing orphan.
    if (variant == 4) group(*candidate, 3, 91);                           // No existing key is displaced.
    const auto key_rows = fake_nvs::values.at("rt_group");
    const auto kind = entry == 1 ? app::tms::DocumentKind::Backup : app::tms::DocumentKind::Working;
    const char* path = entry == 0 ? app::sd_tms::kConfigPath : entry == 1 ? app::sd_tms::kBackupPath
                                                                          : app::sd_tms::kWebCandidatePath;
    sd::files[path] = document(*candidate, kind);
    if (entry != 0) sd::files[app::sd_tms::kConfigPath] = document(*config, app::tms::DocumentKind::Working);
    require(entry == 0   ? app::sd_tms::loadWorkingConfig(*config) == app::sd_tms::LoadResult::Applied
            : entry == 1 ? app::sd_tms::restoreWorkingConfig()
                         : app::sd_tms::commitWebWorkingCandidate());
    require(fake_nvs::values.at("rt_group") == key_rows);
    if (entry == 0)
    {
        require(!std::memcmp(config->reticulumConfig().reticulum_groups, candidate->reticulumConfig().reticulum_groups,
                             sizeof(config->reticulumConfig().reticulum_groups)));
    }
    else require(app::sd_tms::s_web_restart_at != 0);
}

void journal(app::AppConfig& candidate, unsigned phase, unsigned operation, bool after_metadata, bool after_key, uint8_t key_size)
{
    std::array<uint8_t, 224> bytes{};
    std::memcpy(bytes.data(), "RGJ1", 4);
    bytes[4] = static_cast<uint8_t>(phase);
    bytes[5] = 0;
    const bool before_present = operation != 0;
    const bool after_present = operation != 1;
    bytes[6] = before_present ? key_size : 0;
    bytes[7] = after_present ? key_size : 0;
    group(candidate, 0, 1);
    const auto value = candidate.reticulumConfig().reticulum_groups[0];
    std::memcpy(bytes.data() + 8, value.identity.destination_hash, 16);
    for (bool after : {false, true})
    {
        const size_t at = after ? 58 : 24;
        bytes[at] = after ? after_present : before_present;
        bytes[at + 1] = 1;
        if (bytes[at]) std::memcpy(bytes.data() + at + 2, value.name, sizeof(value.name));
    }
    std::memset(bytes.data() + 92, 7, bytes[6]);
    std::memset(bytes.data() + 156, 9, bytes[7]);
    uint32_t crc = 0xffffffffU;
    for (size_t index = 0; index < bytes.size() - 4; ++index)
    {
        crc ^= bytes[index];
        for (unsigned bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ (0xedb88320U & (0U - (crc & 1U)));
    }
    crc = ~crc;
    for (unsigned index = 0; index < 4; ++index) bytes[bytes.size() - 4 + index] = uint8_t(crc >> (index * 8));
    if (!(after_metadata ? after_present : before_present)) candidate.reticulumConfig().reticulum_groups[0] = {};
    const bool key_present = after_key ? after_present : before_present;
    if (key_present) saveKey(value, after_key ? 9 : 7, key_size);
    require(store::put_blob(keys::detail::kNamespace, keys::detail::kJournalKey, bytes.data(), bytes.size()));
}

void startupJournal(unsigned phase, unsigned operation, bool after_metadata, bool after_key, unsigned corrupt, uint8_t key_size = 32)
{
    reset();
    auto config = std::make_unique<app::AppConfig>();
    journal(*config, phase, operation, after_metadata, after_key, key_size);
    if (corrupt == 1)
    {
        auto changed = std::make_unique<app::AppConfig>();
        group(*changed, 0, 1);
        saveKey(changed->reticulumConfig().reticulum_groups[0], 33);
    }
    if (corrupt == 2) group(*config, 0, 99);
    if (corrupt == 3)
    {
        auto changed = std::make_unique<app::AppConfig>();
        group(*changed, 0, 88);
        saveKey(changed->reticulumConfig().reticulum_groups[0]);
    }
    if (corrupt == 4) std::get<std::vector<uint8_t>>(fake_nvs::values["rt_group"]["group_edit"])[220] ^= 1;
    sd::files[app::sd_tms::kConfigPath] = document(*config, app::tms::DocumentKind::Working);
    const auto before = fake_nvs::values;
    const auto files_before = sd::files;
    const auto commits = fake_nvs::commits;
    const auto result = app::sd_tms::loadWorkingConfig(*config);
    require((result == app::sd_tms::LoadResult::Applied) == (corrupt == 0));
    if (corrupt)
    {
        require(fake_nvs::values == before && fake_nvs::commits == commits);
        require(sd::files == files_before && app::sd_tms::s_web_restart_at == 0);
    }
    else
    {
        require(edits::recover(*config, config.get(), [](void* opaque, app::AppConfigChangeSet)
                               { return app::sd_tms::syncWorkingConfig(*static_cast<app::AppConfig*>(opaque)); }));
        require(edits::idle());
        const bool committed = phase == 3;
        const bool present = committed ? operation != 1 : operation != 0;
        require(chat::hasReticulumDestinationIdentity(config->reticulumConfig().reticulum_groups[0].identity) == present);
        const uint8_t destination[16]{1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 38};
        keys::Secret restored;
        require(keys::load(destination, restored) == (present ? keys::Result::Ok : keys::Result::Missing));
        if (present)
        {
            require(restored.size == key_size);
            for (unsigned index = 0; index < restored.size; ++index) require(restored.bytes[index] == (committed ? 9 : 7));
        }
        auto reloaded = std::make_unique<app::AppConfig>();
        require(app::sd_tms::loadWorkingConfig(*reloaded) == app::sd_tms::LoadResult::Applied);
        require(!std::memcmp(reloaded->reticulumConfig().reticulum_groups, config->reticulumConfig().reticulum_groups,
                             sizeof(config->reticulumConfig().reticulum_groups)));
    }
}

void webCommitRechecksOwnership()
{
    reset();
    auto config = seeded(3);
    sd::files[app::sd_tms::kConfigPath] = document(*config, app::tms::DocumentKind::Working);
    sd::files[app::sd_tms::kWebCandidatePath] = sd::files.at(app::sd_tms::kConfigPath);
    require(app::sd_tms::validateWebWorkingCandidate());
    auto edited = std::make_unique<app::AppConfig>(*config);
    group(*edited, 3, 88);
    keys::Secret added;
    added.size = 32;
    std::memset(added.bytes, 17, added.size);
    app::AppConfigEdit edit(config.get(), config.get(), nullptr, nullptr, [](void* opaque, app::AppConfigChangeSet changes)
                            { return changes.empty() || app::sd_tms::syncWorkingConfig(*static_cast<app::AppConfig*>(opaque)); });
    require(edits::GroupEditJournal::commit(edit, 3, edited->reticulumConfig().reticulum_groups[3], &added) == edits::Result::Ok);
    require(edits::idle());
    const auto before = fake_nvs::values;
    const auto files_before = sd::files;
    const auto commits = fake_nvs::commits;
    const auto writes = sd::mutations;
    require(!app::sd_tms::commitWebWorkingCandidate());
    require(fake_nvs::values == before && fake_nvs::commits == commits);
    require(sd::files == files_before && sd::mutations == writes);
    require(app::sd_tms::s_web_restart_at == 0);
    require(config->reticulumConfig().reticulum_groups[3].identity.destination_hash[0] == 88);
    keys::Secret retained;
    require(keys::load(edited->reticulumConfig().reticulum_groups[3].identity.destination_hash, retained) == keys::Result::Ok);
    require(retained.size == added.size && !std::memcmp(retained.bytes, added.bytes, added.size));
}

void legacyBaseline(bool recovery_file, bool orphan)
{
    reset();
    auto config = seeded();
    if (orphan) config->reticulumConfig().reticulum_groups[0] = {};
    std::strcpy(config->node_name, "Original");
    const std::string legacy = "TMSET2\nschema.version=u16:2\ndocument.kind=enum:working\ndevice.node_name=str:Legacy\nEND\n";
    sd::files[recovery_file ? app::sd_tms::kConfigRecoveryPath : app::sd_tms::kConfigPath] = legacy;
    const auto before = fake_nvs::values;
    const auto files_before = sd::files;
    const auto commits = fake_nvs::commits;
    require(app::sd_tms::loadWorkingConfig(*config) == app::sd_tms::LoadResult::Legacy);
    require(fake_nvs::values == before && fake_nvs::commits == commits);
    require(sd::files == files_before && !std::strcmp(config->node_name, "Original"));
    require(app::sd_tms::applyLegacyWorkingConfig(*config) == !orphan);
    require(fake_nvs::values.at("rt_group") == before.at("rt_group"));
    if (orphan)
    {
        require(fake_nvs::values == before && fake_nvs::commits == commits);
        require(sd::files == files_before && !std::strcmp(config->node_name, "Original"));
    }
    else
    {
        require(!std::strcmp(config->node_name, "Legacy"));
        require(sd::files.count(app::sd_tms::kConfigPath) && !sd::files.count(app::sd_tms::kConfigRecoveryPath));
    }
}

void recoveryIoFailure(bool legacy)
{
    reset();
    auto config = seeded();
    const auto text = legacy
                          ? "TMSET2\nschema.version=u16:2\ndocument.kind=enum:working\ndevice.node_name=str:Legacy\nEND\n"
                          : document(*config, app::tms::DocumentKind::Working);
    sd::files[app::sd_tms::kConfigRecoveryPath] = text;
    sd::files[app::sd_tms::kConfigTempPath] = "unfinished";
    const auto files_before = sd::files;
    const auto keys_before = fake_nvs::values.at("rt_group");
    sd::fail_rename = true;
    if (legacy)
    {
        require(app::sd_tms::loadWorkingConfig(*config) == app::sd_tms::LoadResult::Legacy);
        require(!app::sd_tms::applyLegacyWorkingConfig(*config));
        // Admission was valid. Its settings cache may already have replayed;
        // this failure is not an ownership rejection or a rollback claim.
        require(!std::strcmp(config->node_name, "Legacy"));
    }
    else
    {
        const auto nvs_before = fake_nvs::values;
        const auto commits_before = fake_nvs::commits;
        require(app::sd_tms::loadWorkingConfig(*config) == app::sd_tms::LoadResult::Invalid);
        require(fake_nvs::values == nvs_before && fake_nvs::commits == commits_before);
    }
    require(sd::files == files_before && fake_nvs::values.at("rt_group") == keys_before);
    require(app::sd_tms::s_web_restart_at == 0);
    sd::fail_rename = false;
    require(legacy ? app::sd_tms::applyLegacyWorkingConfig(*config)
                   : app::sd_tms::loadWorkingConfig(*config) == app::sd_tms::LoadResult::Applied);
    require(sd::files.count(app::sd_tms::kConfigPath) && !sd::files.count(app::sd_tms::kConfigRecoveryPath));
    require(fake_nvs::values.at("rt_group") == keys_before);
}
} // namespace

int main(int argc, char** argv)
{
    if (argc == 2 && !std::strcmp(argv[1], "issue138"))
    {
        reset();
        auto config = seeded();
        std::strcpy(config->node_name, "Recovered");
        const auto valid = document(*config, app::tms::DocumentKind::Working);
        sd::files[app::sd_tms::kConfigRecoveryPath] = valid;
        sd::files[app::sd_tms::kConfigPath] = valid.substr(0, valid.size() / 2);
        auto restored = std::make_unique<app::AppConfig>();
        require(app::sd_tms::loadWorkingConfig(*restored) == app::sd_tms::LoadResult::Applied);
        require(!std::strcmp(restored->node_name, "Recovered"));
        require(sd::files.at(app::sd_tms::kConfigPath) == valid);
        // A second startup sees the recovered authority, not a one-shot RAM fix.
        require(app::sd_tms::loadWorkingConfig(*restored) == app::sd_tms::LoadResult::Applied);
        require(!std::strcmp(restored->node_name, "Recovered"));

        reset();
        config = seeded();
        sd::files[app::sd_tms::kConfigRecoveryPath] = valid;
        sd::files[app::sd_tms::kConfigPath] = valid.substr(0, valid.size() / 2);
        sd::fail_rename = true;
        require(app::sd_tms::loadWorkingConfig(*restored) == app::sd_tms::LoadResult::Invalid);
        require(sd::files.at(app::sd_tms::kConfigRecoveryPath) == valid);
        sd::fail_rename = false;
        require(app::sd_tms::loadWorkingConfig(*restored) == app::sd_tms::LoadResult::Applied);
        require(sd::files.at(app::sd_tms::kConfigPath) == valid);

        reset();
        config = seeded();
        sd::files[app::sd_tms::kConfigPath] = valid.substr(0, valid.size() / 2);
        sd::files[app::sd_tms::kConfigRecoveryPath] = "unfinished";
        const auto invalid_files = sd::files;
        require(app::sd_tms::loadWorkingConfig(*restored) == app::sd_tms::LoadResult::Invalid);
        require(sd::files == invalid_files);

        reset();
        config = seeded();
        sd::files[app::sd_tms::kConfigRecoveryPath] = valid;
        group(*config, 0, 99); // Structurally valid, but no owned key.
        sd::files[app::sd_tms::kConfigPath] = document(*config, app::tms::DocumentKind::Working);
        const auto guarded_files = sd::files;
        const auto guarded_nvs = fake_nvs::values;
        require(app::sd_tms::loadWorkingConfig(*restored) == app::sd_tms::LoadResult::Invalid);
        require(sd::files == guarded_files && fake_nvs::values == guarded_nvs);
        reset();
        config = seeded();
        sd::files[app::sd_tms::kConfigPath] = valid;
        sd::files[app::sd_tms::kConfigRecoveryPath] = valid;
        const auto unread_files = sd::files;
        const auto unread_nvs = fake_nvs::values;
        const auto unread_mutations = sd::mutations;
        sd::fail_read_path = app::sd_tms::kConfigPath;
        require(app::sd_tms::loadWorkingConfig(*restored) == app::sd_tms::LoadResult::Invalid);
        require(sd::files == unread_files && sd::mutations == unread_mutations);
        require(fake_nvs::values == unread_nvs);
        sd::fail_read_path.clear();
        require(app::sd_tms::loadWorkingConfig(*restored) == app::sd_tms::LoadResult::Applied);
        reset();
        config = seeded();
        sd::files[app::sd_tms::kConfigPath] = "";
        sd::files[app::sd_tms::kConfigRecoveryPath] = valid;
        require(app::sd_tms::loadWorkingConfig(*restored) == app::sd_tms::LoadResult::Applied);
        require(sd::files.at(app::sd_tms::kConfigPath) == valid);
        require(!std::strcmp(restored->node_name, "Recovered"));
        std::printf("{\"issue138_checks\":%u}\n", checks);
        return 0;
    }
    for (unsigned entry = 0; entry < 3; ++entry)
    {
        rejectEntry(entry, false);
        if (entry < 2) rejectEntry(entry, true);
        for (unsigned variant = 0; variant < 5; ++variant) acceptedMetadata(variant, entry);
    }
    for (uint8_t key_size : {uint8_t{32}, uint8_t{64}})
        for (unsigned phase = 1; phase <= 3; ++phase)
            for (unsigned operation = 0; operation < 3; ++operation)
                for (bool metadata : {false, true})
                    for (bool key : {false, true}) startupJournal(phase, operation, metadata, key, 0, key_size);
    for (unsigned corrupt = 1; corrupt <= 4; ++corrupt) startupJournal(1, 2, false, true, corrupt);
    for (bool recovery : {false, true})
        for (bool orphan : {false, true}) legacyBaseline(recovery, orphan);
    for (bool legacy : {false, true}) recoveryIoFailure(legacy);
    webCommitRechecksOwnership();
    std::printf("{\"checks\":%u,\"scope\":\"Actual complete ESP SD TMS runtime, settings extension, codec, GROUP guard and journal; in-memory SD and typed NVS collaborators, no device/flash claim\"}\n", checks);
}
