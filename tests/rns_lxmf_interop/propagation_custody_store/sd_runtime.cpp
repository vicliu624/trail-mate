#include "platform/esp/arduino_common/storage/sd_card_runtime.h"
#include <cerrno>
#include <climits>
#include <unistd.h>
namespace platform::esp::arduino_common::storage
{
bool test_media_ready = true, test_external_owner = false;
uint32_t test_session = 1;
bool sd_card_ready() { return test_media_ready; }
bool sd_external_block_owner_active() { return test_external_owner; }
uint32_t sd_media_session() { return test_session; }
SdFileReadResult sd_read_file(const char* path, void*, size_t)
{
    auto* file = std::fopen(path, "rb");
    if (!file) return {errno == ENOENT ? SdFileReadStatus::Missing : SdFileReadStatus::IoError};
    std::fclose(file);
    return {SdFileReadStatus::Invalid};
}
bool sd_rename(const char* from, const char* to, uint32_t session)
{
    return session == test_session && test_media_ready && !test_external_owner && std::rename(from, to) == 0;
}
SdRuntimeFile::~SdRuntimeFile() { close(); }
bool SdRuntimeFile::open(const char* path, const char* mode, uint32_t session)
{
    if (file_ || session != test_session || !test_media_ready || test_external_owner) return false;
    file_ = std::fopen(path, mode);
    session_ = session;
    return file_;
}
bool SdRuntimeFile::is_open() const { return file_ && session_ == test_session && test_media_ready && !test_external_owner; }
void SdRuntimeFile::close()
{
    if (file_) std::fclose(file_);
    file_ = nullptr;
}
uint64_t SdRuntimeFile::size() const
{
    if (!is_open() || std::fseek(file_, 0, SEEK_END)) return 0;
    const auto size = std::ftell(file_);
    return size < 0 ? 0 : uint64_t(size);
}
bool SdRuntimeFile::seek(uint64_t offset) { return is_open() && offset <= LONG_MAX && std::fseek(file_, long(offset), SEEK_SET) == 0; }
int SdRuntimeFile::read(void* bytes, size_t size) { return is_open() ? int(std::fread(bytes, 1, size, file_)) : 0; }
size_t SdRuntimeFile::write(const void* bytes, size_t size) { return is_open() ? std::fwrite(bytes, 1, size, file_) : 0; }
bool SdRuntimeFile::flush() { return is_open() && std::fflush(file_) == 0 && ::fsync(::fileno(file_)) == 0; }
} // namespace platform::esp::arduino_common::storage
