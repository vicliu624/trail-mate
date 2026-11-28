#include "app/linux_app_config_blob.h"
#include "app/linux_tms_store.h"
#include "platform/linux/geocaching_crypto.h"
#include "platform/linux/runtime_paths.h"
#include "platform/ui/reticulum_group_keys.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <sqlite3.h>
#include <sstream>
#include <string>

namespace native = platform::linux_runtime;
namespace store = platform::ui::settings_store;
namespace keys = platform::ui::reticulum_group_keys;
namespace tms = app::tms;
using namespace trailmate::linux_app;
using Destination = std::array<uint8_t, 16>;
constexpr char kOldReceipt[] = "synthetic old transfer receipt";
constexpr char kNewReceipt[] = "synthetic new transfer receipt";

bool putInt(const char* ns, const char* key, int value)
{
    const native::SettingsMutation mutation{key, 'i', std::to_string(value)};
    return native::write_settings_batch(ns, &mutation, 1);
}

Destination destination(unsigned number)
{
    Destination value{0x41, 0x29, 0x72, 0x17};
    value[4] = static_cast<uint8_t>(number);
    // Every test destination shares its last four bytes. Only the complete
    // sixteen-byte identity can associate these metadata and key owners.
    value[12] = 0xaa;
    value[13] = 0xbb;
    value[14] = 0xcc;
    value[15] = 0xdd;
    return value;
}
std::string hex(const uint8_t* bytes, size_t size)
{
    constexpr char digits[] = "0123456789abcdef";
    std::string result(size * 2, '0');
    for (size_t index = 0; index < size; ++index)
    {
        result[2 * index] = digits[bytes[index] >> 4];
        result[2 * index + 1] = digits[bytes[index] & 15];
    }
    return result;
}
std::array<uint8_t, 32> hash(const std::string& text)
{
    std::array<uint8_t, 32> result{};
    native::LinuxGeocachingCrypto crypto;
    assert(crypto.sha256({reinterpret_cast<const uint8_t*>(text.data()), text.size()}, result.data()));
    return result;
}
struct Database
{
    sqlite3* handle = nullptr;
    Database()
    {
        assert(sqlite3_open_v2(native::sqlite_database_path().c_str(), &handle, SQLITE_OPEN_READWRITE, nullptr) == SQLITE_OK);
    }
    ~Database() { assert(sqlite3_close(handle) == SQLITE_OK); }
    void exec(const char* sql)
    {
        char* error = nullptr;
        const int result = sqlite3_exec(handle, sql, nullptr, nullptr, &error);
        sqlite3_free(error);
        assert(result == SQLITE_OK);
    }
};
std::string digest(bool keys_only = false)
{
    Database database;
    sqlite3_stmt* statement = nullptr;
    const auto query = std::string("SELECT hex(namespace),hex(key),hex(kind),hex(payload),updated_at FROM settings") +
                       (keys_only ? " WHERE namespace='rt_group'" : "") + " ORDER BY namespace,key";
    assert(sqlite3_prepare_v2(database.handle, query.c_str(), -1, &statement, nullptr) == SQLITE_OK);
    std::string rows;
    int status;
    while ((status = sqlite3_step(statement)) == SQLITE_ROW)
    {
        for (int column = 0; column < 5; ++column)
        {
            rows += reinterpret_cast<const char*>(sqlite3_column_text(statement, column));
            rows += column == 4 ? '\n' : '|';
        }
    }
    assert(status == SQLITE_DONE && sqlite3_finalize(statement) == SQLITE_OK);
    const auto result = hash(rows);
    return hex(result.data(), result.size());
}
std::string document()
{
    std::string value;
    assert(export_linux_tms_snapshot(tms::DocumentKind::Working, value));
    return value;
}
void installKey(unsigned number)
{
    const auto address = destination(number);
    keys::Secret secret;
    secret.size = number % 2 ? 32 : 64;
    std::memset(secret.bytes, static_cast<int>(number + 17), secret.size);
    assert(keys::save(address.data(), secret) == keys::Result::Ok);
}
void setGroup(chat::ReticulumGroupDestinationConfig& group, unsigned number)
{
    const auto address = destination(number);
    group = {};
    group.enabled = true;
    group.identity = chat::makeReticulumDestinationIdentity(address.data());
    std::snprintf(group.name, sizeof(group.name), "Synthetic group %u", number);
}
void seed(const std::string& scenario)
{
    assert(!std::filesystem::exists(native::sqlite_database_path()));
    // A complete default snapshot supplies every required compatibility block.
    const auto initial = document();
    auto base = LinuxTmsDocument::parse(initial.data(), initial.size(), tms::DocumentKind::Working);
    assert(base);
    base->config.mesh_protocol = chat::MeshProtocol::Reticulum;
    const unsigned key_count = scenario == "free_slot" || scenario == "late_key" ? 3 : 4;
    for (unsigned index = 1; index <= key_count; ++index) installKey(index);
    for (unsigned slot = 0; slot < 4; ++slot)
    {
        auto& group = base->config.reticulumConfig().reticulum_groups[slot];
        if (slot == 3 && (scenario == "free_slot" || scenario == "heal_orphan")) group = {};
        else setGroup(group, slot + 1);
    }
    auto blob = std::make_unique<LinuxAppConfigBlob>();
    blob->config = base->config;
    assert(store::put_blob(native::settings_storage::kAppNamespace, native::settings_storage::kAppConfigKey, blob.get(), sizeof(*blob)));
    assert(putInt("settings", "screen_brightness", 73));
    assert(store::put_blob(kTmsTransferNamespace, kTmsTransferKey, kOldReceipt, sizeof(kOldReceipt) - 1));
    const uint8_t sentinel[]{0x12, 0x34, 0x56, 0x78};
    for (const char* ns : {"team_ui", "tm_author", "rt_annclock"}) assert(store::put_blob(ns, "synthetic_keep", sentinel, sizeof(sentinel)));
    if (scenario == "corrupt" || scenario == "duplicate_key")
    {
        keys::detail::Record record;
        assert(store::read_blob_into(keys::detail::kNamespace, keys::detail::kKeys[0], record.bytes.data(), record.bytes.size(), &record.size) == store::BlobReadResult::Ok);
        if (scenario == "corrupt") record.bytes[0] ^= 0xff;
        assert(store::put_blob(keys::detail::kNamespace, keys::detail::kKeys[scenario == "corrupt" ? 0 : 1], record.bytes.data(), record.size));
    }
    if (scenario == "journal") assert(store::put_blob(keys::detail::kNamespace, keys::detail::kJournalKey, sentinel, sizeof(sentinel)));
}
bool receiptMatches(const char* expected)
{
    std::array<char, 128> receipt{};
    size_t size = 0;
    return store::read_blob_into(kTmsTransferNamespace, kTmsTransferKey, receipt.data(), receipt.size(), &size) == store::BlobReadResult::Ok &&
           size == std::strlen(expected) && !std::memcmp(receipt.data(), expected, size);
}
void attempt(const std::string& scenario, bool protected_commit)
{
    const auto initial = document();
    auto candidate = LinuxTmsDocument::parse(initial.data(), initial.size(), tms::DocumentKind::Working);
    assert(candidate);
    auto& groups = candidate->config.reticulumConfig().reticulum_groups;
    bool accept = true;
    bool storage_error = false;
    if (scenario == "rename") std::strcpy(groups[0].name, "Renamed synthetic group");
    else if (scenario == "reorder") std::swap(groups[0], groups[3]);
    else if (scenario == "disabled")
        for (auto& group : groups) group.enabled = false;
    else if (scenario == "replace_one" || scenario == "late_key")
    {
        setGroup(groups[3], 99);
        accept = false;
    }
    else if (scenario == "replace_all")
    {
        for (unsigned slot = 0; slot < 4; ++slot) setGroup(groups[slot], slot + 90);
        accept = false;
    }
    else if (scenario == "full_hash")
    {
        groups[0].identity.destination_hash[8] ^= 0x80;
        accept = false;
    }
    else if (scenario == "free_slot" || scenario == "heal_orphan") setGroup(groups[3], 4);
    else if (scenario == "duplicate_metadata")
    {
        groups[1] = groups[0];
        accept = false;
        storage_error = true;
    }
    else if (scenario == "corrupt" || scenario == "duplicate_key" || scenario == "journal")
    {
        accept = false;
        storage_error = true;
    }
    else if (scenario == "base_mismatch")
    {
        assert(protected_commit);
        accept = false;
    }
    else if (scenario == "receipt_sql_failure")
    {
        assert(protected_commit);
        accept = false;
        storage_error = true;
    }
    else assert(scenario == "unchanged");
    candidate->settings.screen_brightness = 29;
    const auto before_prepare = digest();
    std::string incoming;
    const bool written = candidate->write(tms::DocumentKind::Working, incoming);
    auto plan = written ? LinuxTmsImport::prepare(incoming.data(), incoming.size(), tms::DocumentKind::Working) : nullptr;
    assert(digest() == before_prepare && !native::settings_import_committed());
    if (scenario == "duplicate_metadata" && !plan)
    {
        std::cout << "{\"phase\":\"attempt\",\"accepted\":false,\"prepare_rejected\":true,\"fence\":false,\"before\":\"" << before_prepare << "\",\"after\":\"" << digest() << "\"}\n";
        return;
    }
    assert(plan);
    if (scenario == "late_key") installKey(4);
    // The newly stored secret is intentionally outside the TMS projection.
    // A protected rejection must therefore exercise key ownership at commit,
    // rather than being explained by an unrelated stale metadata base hash.
    assert(hash(document()) == hash(initial));
    if (scenario == "receipt_sql_failure")
    {
        Database database;
        database.exec("CREATE TRIGGER fail_transfer_receipt BEFORE INSERT ON settings WHEN NEW.namespace='linux_config_transfer' AND NEW.key='upload' BEGIN SELECT RAISE(ABORT,'injected receipt failure'); END;");
    }
    const auto before_commit = digest();
    const auto keys_before = digest(true);
    bool committed;
    int result = -1;
    if (protected_commit)
    {
        TmsCommitOptions options;
        options.expected_base_hash = hash(initial);
        if (scenario == "base_mismatch") options.expected_base_hash[0] ^= 1;
        options.receipt = kNewReceipt;
        const auto outcome = plan->commit(options);
        result = static_cast<int>(outcome);
        committed = outcome == LinuxTmsImport::CommitResult::Committed;
        const auto expected = accept ? LinuxTmsImport::CommitResult::Committed : storage_error ? LinuxTmsImport::CommitResult::StorageError
                                                                                               : LinuxTmsImport::CommitResult::Conflict;
        assert(outcome == expected);
    }
    else committed = plan->commit();
    assert(committed == accept && native::settings_import_committed() == accept);
    const auto after_commit = digest();
    if (!accept) assert(after_commit == before_commit);
    assert(digest(true) == keys_before);
    assert(receiptMatches(accept && protected_commit ? kNewReceipt : kOldReceipt));
    if (accept)
    {
        const auto persisted = document();
        auto loaded = LinuxTmsDocument::parse(persisted.data(), persisted.size(), tms::DocumentKind::Working);
        assert(loaded && loaded->settings.screen_brightness == 29);
        for (unsigned slot = 0; slot < 4; ++slot)
        {
            const auto& actual = loaded->config.reticulumConfig().reticulum_groups[slot];
            assert(actual.enabled == groups[slot].enabled && !std::strcmp(actual.name, groups[slot].name) &&
                   !std::memcmp(actual.identity.destination_hash, groups[slot].identity.destination_hash, 16));
        }
        assert(!putInt("settings", "screen_brightness", 99));
        assert(digest() == after_commit);
    }
    std::cout << "{\"phase\":\"attempt\",\"accepted\":" << (committed ? "true" : "false") << ",\"prepare_rejected\":false,\"result\":" << result
              << ",\"fence\":" << (native::settings_import_committed() ? "true" : "false") << ",\"before\":\"" << before_commit
              << "\",\"after\":\"" << after_commit << "\",\"restart_digest\":\"" << digest() << "\",\"receipt_matches\":true}\n";
}
int main(int argc, char** argv)
{
    assert(argc == 5 || argc == 6);
    const std::string phase = argv[1], scenario = argv[2], mode = argv[3];
    assert(mode == "normal" || mode == "protected");
    const auto state = std::filesystem::path(argv[4]);
    assert(state.is_absolute());
    setenv("TRAIL_MATE_SETTINGS_ROOT", (state / "settings").c_str(), 1);
    setenv("TRAIL_MATE_CACHE_ROOT", (state / "cache").c_str(), 1);
    setenv("TRAIL_MATE_SD_ROOT", (state / "sd").c_str(), 1);
    assert(!native::settings_import_committed());
    if (phase == "seed")
    {
        seed(scenario);
        std::cout << "{\"phase\":\"seed\",\"digest\":\"" << digest() << "\"}\n";
    }
    else if (phase == "attempt") attempt(scenario, mode == "protected");
    else
    {
        assert(phase == "verify" && argc == 6);
        const auto actual = digest();
        assert(actual == argv[5]);
        assert(putInt("settings", "restart_probe", 7));
        if (scenario == "free_slot") installKey(4);
        std::cout << "{\"phase\":\"verify\",\"fresh_process\":true,\"restart_fence_open\":true,\"digest\":\"" << actual << "\"}\n";
    }
}
