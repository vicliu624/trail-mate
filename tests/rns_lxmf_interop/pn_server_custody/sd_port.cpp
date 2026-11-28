#include "platform/esp/arduino_common/storage/sd_card_runtime.h"
#include <filesystem>
#include <unistd.h>
namespace platform::esp::arduino_common::storage
{
std::string test_root;
uint32_t test_session = 1;
bool test_ready = true, test_external = false;
int test_fail_write = 0, test_fail_sync = 0, test_retire_sync = 0;
int test_fail_read = 0, test_retire_read = 0;
uint32_t test_read_calls = 0;
std::string path(const char* p) { return test_root + p; }
bool sd_card_ready() { return test_ready; }
uint32_t sd_media_session() { return test_session; }
bool sd_external_block_owner_active() { return test_external; }
bool sd_is_directory(const char* p) { return std::filesystem::is_directory(path(p)); }
bool sd_mkdir(const char* p, uint32_t s)
{
    if (s != test_session || !test_ready || test_external) return false;
    if (sd_is_directory(p)) return false; // SdFat mkdir uses O_EXCL for the final component.
    std::error_code ec;
    std::filesystem::create_directories(path(p), ec);
    return !ec;
}
bool sd_rename(const char* a, const char* b, uint32_t s)
{
    return s == test_session && !std::rename(path(a).c_str(), path(b).c_str());
}
SdFileReadResult sd_read_file(const char* p, void*, size_t)
{
    return {std::filesystem::exists(path(p)) ? SdFileReadStatus::Invalid : SdFileReadStatus::Missing};
}
SdRuntimeFile::~SdRuntimeFile()
{
    if (file_) std::fclose(file_);
}
bool SdRuntimeFile::open(const char* p, const char* m, uint32_t s)
{
    if (s != test_session || !test_ready || test_external) return false;
    file_ = std::fopen(path(p).c_str(), m);
    return file_;
}
uint64_t SdRuntimeFile::size()
{
    const auto pos = ftello(file_);
    fseeko(file_, 0, SEEK_END);
    const auto size = ftello(file_);
    fseeko(file_, pos, SEEK_SET);
    return size;
}
bool SdRuntimeFile::seek(uint64_t n) { return !fseeko(file_, n, SEEK_SET); }
int SdRuntimeFile::read(void* p, size_t n)
{
    ++test_read_calls;
    if (test_fail_read && !--test_fail_read) return 0;
    const int result = std::fread(p, 1, n, file_);
    if (test_retire_read && !--test_retire_read) ++test_session;
    return result;
}
size_t SdRuntimeFile::write(const void* p, size_t n)
{
    if (test_fail_write && !--test_fail_write) return 0;
    return std::fwrite(p, 1, n, file_);
}
bool SdRuntimeFile::flush()
{
    if (test_fail_sync && !--test_fail_sync) return false;
    const bool ok = !std::fflush(file_) && !fsync(fileno(file_));
    if (test_retire_sync && !--test_retire_sync) ++test_session;
    return ok;
}
} // namespace platform::esp::arduino_common::storage
