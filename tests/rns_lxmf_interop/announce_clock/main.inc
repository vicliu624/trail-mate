int main(int argc, char** argv)
{
    assert(argc == 6);
    assert(setenv("TRAIL_MATE_SETTINGS_ROOT", argv[1], 1) == 0);
    const std::string profile = argv[2], operation = argv[5];
    epoch_clock_s = static_cast<uint32_t>(std::stoul(argv[3]));
    clock_ms = static_cast<uint32_t>(std::stoul(argv[4]));
    Adapter adapter;
    if (profile == "esp_other") adapter.identity_.seed[0] = 1;
    const bool is_linux = profile == "linux";
    platform::linux_runtime::LinuxReticulumIdentity identity(std::filesystem::path(argv[1]) / "identity.sqlite3");
    std::unique_ptr<trailmate::linux_app::LinuxReticulumAnnounce> native;
    uint8_t destination[16]{};
    if (is_linux)
    {
        assert(identity.begin());
        native = std::make_unique<trailmate::linux_app::LinuxReticulumAnnounce>(identity);
        native->destination(trailmate::linux_app::LinuxReticulumAnnounce::Aspect::Delivery, destination);
    }
    else adapter.localDestinationHash(Adapter::LocalDestinationKind::Delivery, destination);
    namespace store = platform::ui::settings_store;
    namespace clock = platform::ui::reticulum_announce_clock;
    if (!is_linux)
    {
        size_t size = 0;
        const auto loaded = store::read_blob_into("clock_fixture", "generation", &adapter.identity_.generation, sizeof(uint32_t), &size);
        assert(loaded == store::BlobReadResult::Missing || (loaded == store::BlobReadResult::Ok && size == sizeof(uint32_t)));
        if (loaded == store::BlobReadResult::Missing) adapter.identity_.generation = 1;
    }
    if (operation == "fresh") adapter.identity_.announce_bootstrap.grant();
    if (operation == "trusted_emit") (void)sys::observe_system_epoch(sys::EpochSource::Manual, epoch_clock_s);
    const char* ns = clock::kNamespace;
    char key[15]{};
    for (size_t index = 0; index < 7; ++index) std::snprintf(key + index * 2, 3, "%02x", destination[index]);
    sqlite3* injected = nullptr;
    if (operation == "fail_write" || operation == "fail_read")
    {
        uint8_t record[clock::kRecordBytes]{};
        size_t size = 0;
        (void)store::read_blob_into(ns, key, record, sizeof(record), &size);
        assert(sqlite3_open(platform::linux_runtime::sqlite_database_path().c_str(), &injected) == SQLITE_OK);
        const char* sql = operation == "fail_write"
            ? "CREATE TRIGGER clock_fail BEFORE INSERT ON settings WHEN NEW.namespace='rt_annclock' BEGIN SELECT RAISE(FAIL,'injected clock failure'); END;"
            : "ALTER TABLE settings RENAME TO clock_saved; CREATE TABLE settings(dummy);";
        assert(sqlite3_exec(injected, sql, nullptr, nullptr, nullptr) == SQLITE_OK);
    }
    if (operation == "reset")
    {
        const uint8_t defaults[]{1, 2, 3};
        assert(platform::linux_runtime::settings_storage::commit_factory_reset(defaults, sizeof(defaults)));
    }
    if (operation == "corrupt" || operation == "exhausted")
    {
        uint8_t record[clock::kRecordBytes]{};
        size_t size = 0;
        assert(store::read_blob_into(ns, key, record, sizeof(record), &size) == store::BlobReadResult::Ok && size == sizeof(record));
        if (operation == "corrupt") record[sizeof(record) - 1] ^= 1;
        else
        {
            std::memset(record + 20, 0xff, 5);
            const auto digest = clock::checksum(record, sizeof(record) - 4);
            for (unsigned index = 0; index < 4; ++index) record[sizeof(record) - 4 + index] = uint8_t(digest >> (8 * (3 - index)));
        }
        assert(store::put_blob(ns, key, record, sizeof(record)));
    }
    if (operation == "wrong_type") assert(store::put_string(ns, key, "bad"));
    if (operation == "short") assert(store::put_blob(ns, key, "RAC1", 4));
    if (operation == "legacy_low" || operation == "legacy_plausible")
    {
        uint8_t record[29] = {'R', 'A', 'C', '1'};
        std::memcpy(record + 4, destination, 16);
        const uint64_t floor = operation == "legacy_low" ? 8 : 1794441600;
        for (unsigned index = 0; index < 5; ++index) record[20 + index] = uint8_t(floor >> (8 * (4 - index)));
        const auto digest = clock::checksum(record, 25);
        for (unsigned index = 0; index < 4; ++index) record[25 + index] = uint8_t(digest >> (8 * (3 - index)));
        assert(store::put_blob(ns, key, record, sizeof(record)));
    }
    bool ok = false;
    uint64_t special = 0;
    unsigned deferred_writes = 0, genuine_failures = 0;
    transmissions.clear();
    const bool no_emit = operation == "init_only" || operation == "restore_same";
    if (operation == "restore_same")
    {
        if (is_linux)
        {
            uint8_t private_key[96]{};
            size_t written = 0;
            assert(identity.copyPrivateKey(identity.generation(), private_key, sizeof(private_key), written));
            assert(identity.replaceKeyPair(identity.generation(), identity.publicKey().data(), identity.privateFormat(),
                                           private_key, written, identity.publicKey().data()) == chat::DeviceIdentityRestoreResult::CommittedRebootRequired);
            std::memset(private_key, 0, sizeof(private_key));
        }
        else
        {
            const uint32_t generation = adapter.identity_.generation + 1;
            assert(store::put_blob("clock_fixture", "generation", &generation, sizeof(generation)));
        }
    }
    if (no_emit) {}
    else if (operation == "collision")
    {
        destination[15] ^= 1;
        ok = clock::next(destination, epoch_clock_s, 1, special);
    }
    else if (operation == "overflow") ok = clock::next(destination, clock::kMaximum + 1, 1, special);
    else if (operation == "plan_sync")
    {
        assert(!is_linux);
        sqlite3* trace = nullptr;
        assert(sqlite3_open(platform::linux_runtime::sqlite_database_path().c_str(), &trace) == SQLITE_OK);
        assert(sqlite3_exec(trace, "CREATE TABLE clock_events(value); CREATE TRIGGER clock_trace AFTER INSERT ON settings WHEN NEW.namespace='rt_annclock' BEGIN INSERT INTO clock_events VALUES(1); END;", nullptr, nullptr, nullptr) == SQLITE_OK);
        adapter.interfaces_.wifi_selected = false;
        adapter.announce_plan_.beginCycle();
        for (unsigned index = 0; index < 100; ++index)
        {
            (void)adapter.sendPendingAnnounces(clock_ms);
            clock_ms += 2000;
        }
        assert(transmissions.empty());
        sqlite3_stmt* count = nullptr;
        assert(sqlite3_prepare_v2(trace, "SELECT count(*) FROM clock_events", -1, &count, nullptr) == SQLITE_OK);
        assert(sqlite3_step(count) == SQLITE_ROW);
        deferred_writes = sqlite3_column_int(count, 0);
        assert(deferred_writes == 0);
        sqlite3_finalize(count);
        assert(sys::observe_system_epoch(sys::EpochSource::Manual, epoch_clock_s));
        fail_interface = 1;
        // The source event wakes the owner before its next scheduled retry.
        for (unsigned index = 0; index < 10; ++index)
        {
            (void)adapter.sendPendingAnnounces(clock_ms);
            if (!index) assert(failed_attempts == 1);
            clock_ms += Adapter::kPendingAnnounceRetryMs;
        }
        genuine_failures = failed_attempts;
        assert(genuine_failures == 3);
        fail_interface = 0;
        assert(!adapter.sendPendingAnnounces(clock_ms));
        adapter.announce_plan_.beginCycle();
        ok = adapter.sendPendingAnnounces(clock_ms);
        assert(ok && transmissions.size() == 1);
        assert(sqlite3_exec(trace, "DROP TRIGGER clock_trace; DROP TABLE clock_events", nullptr, nullptr, nullptr) == SQLITE_OK);
        sqlite3_close(trace);
    }
    else if (is_linux)
        ok = native->build(trailmate::linux_app::LinuxReticulumAnnounce::Aspect::Delivery, "Clock native", epoch_clock_s);
    else ok = adapter.sendAnnounce(Adapter::LocalDestinationKind::Delivery, chat::reticulum::PacketContext::None, 1);
    if (injected)
    {
        assert(sqlite3_exec(injected, operation == "fail_write" ? "DROP TRIGGER clock_fail;"
            : "DROP TABLE settings; ALTER TABLE clock_saved RENAME TO settings;", nullptr, nullptr, nullptr) == SQLITE_OK);
        sqlite3_close(injected);
    }
    std::cout << "{\"ok\":" << ok << ",\"special\":" << special << ",\"wire\":\"";
    if (ok && operation != "collision" && operation != "overflow")
    {
        const auto* data = is_linux ? native->data() : transmissions.at(0).wire.data();
        const auto size = is_linux ? native->size() : transmissions.at(0).wire.size();
        for (size_t index = 0; index < size; ++index) std::printf("%02x", data[index]);
    }
    std::cout << "\"";
    if (operation == "plan_sync") std::cout << ",\"deferred_writes\":" << deferred_writes << ",\"genuine_failures\":" << genuine_failures;
    std::cout << "}\n";
}
