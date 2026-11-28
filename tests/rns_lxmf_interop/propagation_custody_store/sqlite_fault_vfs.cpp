#include <cstring>
#include <sqlite3.h>

// Actual SQLite I/O fault, not a mocked custody outcome. The underlying default
// VFS still performs real native disk I/O; one sync can fail before or after it.
namespace custody_test
{
int fail_sync = 0;
bool lose_confirmation = false;
unsigned sync_calls = 0;
struct File
{
    sqlite3_file base;
    sqlite3_file* actual;
};
static sqlite3_vfs wrapper;
static sqlite3_vfs* original;
static sqlite3_io_methods methods;
static sqlite3_file* actual(sqlite3_file* file) { return reinterpret_cast<File*>(file)->actual; }
static int close(sqlite3_file* f) { return actual(f)->pMethods->xClose(actual(f)); }
static int read(sqlite3_file* f, void* p, int n, sqlite3_int64 o) { return actual(f)->pMethods->xRead(actual(f), p, n, o); }
static int write(sqlite3_file* f, const void* p, int n, sqlite3_int64 o) { return actual(f)->pMethods->xWrite(actual(f), p, n, o); }
static int truncate(sqlite3_file* f, sqlite3_int64 n) { return actual(f)->pMethods->xTruncate(actual(f), n); }
static int sync(sqlite3_file* f, int flags)
{
    ++sync_calls;
    const bool fail = fail_sync > 0 && --fail_sync == 0;
    if (fail && !lose_confirmation) return SQLITE_IOERR_FSYNC;
    const auto result = actual(f)->pMethods->xSync(actual(f), flags);
    return fail ? SQLITE_IOERR_FSYNC : result;
}
static int size(sqlite3_file* f, sqlite3_int64* n) { return actual(f)->pMethods->xFileSize(actual(f), n); }
static int lock(sqlite3_file* f, int n) { return actual(f)->pMethods->xLock(actual(f), n); }
static int unlock(sqlite3_file* f, int n) { return actual(f)->pMethods->xUnlock(actual(f), n); }
static int reserved(sqlite3_file* f, int* n) { return actual(f)->pMethods->xCheckReservedLock(actual(f), n); }
static int control(sqlite3_file* f, int op, void* p) { return actual(f)->pMethods->xFileControl(actual(f), op, p); }
static int sector(sqlite3_file* f) { return actual(f)->pMethods->xSectorSize(actual(f)); }
static int characteristics(sqlite3_file* f) { return actual(f)->pMethods->xDeviceCharacteristics(actual(f)); }
static int open(sqlite3_vfs*, const char* name, sqlite3_file* file, int flags, int* out)
{
    auto* wrapped = reinterpret_cast<File*>(file);
    wrapped->actual = reinterpret_cast<sqlite3_file*>(reinterpret_cast<unsigned char*>(file) + sizeof(File));
    std::memset(wrapped->actual, 0, original->szOsFile);
    const auto result = original->xOpen(original, name, wrapped->actual, flags, out);
    if (result == SQLITE_OK) file->pMethods = &methods;
    return result;
}
void install_vfs()
{
    original = sqlite3_vfs_find(nullptr);
    methods = {1, close, read, write, truncate, sync, size, lock, unlock, reserved, control, sector, characteristics,
               nullptr, nullptr, nullptr, nullptr, nullptr, nullptr};
    wrapper = *original;
    wrapper.zName = "custody-fault-vfs";
    wrapper.szOsFile = int(sizeof(File)) + original->szOsFile;
    wrapper.xOpen = open;
    sqlite3_vfs_register(&wrapper, 1);
}
} // namespace custody_test
