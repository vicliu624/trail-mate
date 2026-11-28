#include "platform/linux/runtime_paths.h"
#include "platform/linux/settings_reset_storage.h"
#include "platform/ui/reticulum_group_keys.h"
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <sqlite3.h>
#include <string>

namespace keys = platform::ui::reticulum_group_keys;
namespace store = platform::ui::settings_store;

int main(int argc, char** argv)
{
    assert(argc == 3);
    assert(setenv("TRAIL_MATE_SETTINGS_ROOT", argv[1], 1) == 0);
    const std::string operation = argv[2];
    uint8_t destination[16]{1}, other[16]{2};
    keys::Secret key, loaded;
    keys::Result result = keys::Result::Invalid;
    int write_result = -1;
    bool committed = false;
    if (operation == "save32" || operation == "rotate64" || operation == "fail_rotate")
    {
        key.size = operation == "rotate64" ? 64 : 32;
        for (size_t i = 0; i < key.size; ++i) key.bytes[i] = static_cast<uint8_t>(i + 19);
        sqlite3* db = nullptr;
        if (operation == "fail_rotate")
        {
            const auto path = platform::linux_runtime::sqlite_database_path();
            assert(sqlite3_open(path.c_str(), &db) == SQLITE_OK);
            assert(sqlite3_exec(db, "CREATE TRIGGER review_fail BEFORE UPDATE ON settings WHEN NEW.namespace='rt_group' BEGIN SELECT RAISE(FAIL,'review injected failure'); END;", nullptr, nullptr, nullptr) == SQLITE_OK);
        }
        result = keys::save(destination, key);
        if (db)
        {
            assert(sqlite3_exec(db, "DROP TRIGGER review_fail;", nullptr, nullptr, nullptr) == SQLITE_OK);
            sqlite3_close(db);
        }
        const uint8_t control[]{11, 22, 33, 44};
        assert(store::put_blob("rns_review_control", "keep", control, sizeof(control)));
    }
    else if (operation == "load") result = keys::load(destination, loaded);
    else if (operation == "other") result = keys::load(other, loaded);
    else if (operation == "erase") result = keys::erase(destination);
    else if (operation == "reset" || operation == "fail_reset")
    {
        sqlite3* db = nullptr;
        if (operation == "fail_reset")
        {
            const auto path = platform::linux_runtime::sqlite_database_path();
            assert(sqlite3_open(path.c_str(), &db) == SQLITE_OK);
            assert(sqlite3_exec(db, "CREATE TRIGGER review_fail BEFORE DELETE ON settings WHEN OLD.namespace='rt_group' BEGIN SELECT RAISE(ABORT,'review injected reset failure'); END;", nullptr, nullptr, nullptr) == SQLITE_OK);
        }
        const uint8_t defaults[]{0, 1, 2, 3};
        committed = platform::linux_runtime::settings_storage::commit_factory_reset(defaults, sizeof(defaults));
        result = keys::load(destination, loaded);
        key.size = 32;
        for (size_t i = 0; i < key.size; ++i) key.bytes[i] = static_cast<uint8_t>(i + 79);
        write_result = static_cast<int>(keys::save(other, key));
        if (db)
        {
            assert(sqlite3_exec(db, "DROP TRIGGER review_fail;", nullptr, nullptr, nullptr) == SQLITE_OK);
            sqlite3_close(db);
        }
    }
    else if (operation == "control")
    {
        uint8_t control[4]{};
        size_t size = 0;
        const auto read = store::read_blob_into("rns_review_control", "keep", control, sizeof(control), &size);
        committed = read == store::BlobReadResult::Ok && size == 4 && control[0] == 11 && control[3] == 44;
    }
    else return 2;
    bool bytes_match = loaded.valid();
    for (size_t i = 0; i < loaded.size; ++i) bytes_match &= loaded.bytes[i] == static_cast<uint8_t>(i + 19);
    std::cout << "{\"result\":" << static_cast<int>(result) << ",\"size\":" << unsigned(loaded.size)
              << ",\"bytes_match\":" << (bytes_match ? "true" : "false")
              << ",\"committed\":" << (committed ? "true" : "false")
              << ",\"write_result\":" << write_result << "}" << std::endl;
}
