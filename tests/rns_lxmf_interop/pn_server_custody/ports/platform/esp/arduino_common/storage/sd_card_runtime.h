#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
namespace platform::esp::arduino_common::storage
{
extern std::string test_root;
extern uint32_t test_session;
extern bool test_ready, test_external;
extern int test_fail_write, test_fail_sync, test_retire_sync;
extern int test_fail_read, test_retire_read;
extern uint32_t test_read_calls;
bool sd_card_ready();
uint32_t sd_media_session();
bool sd_external_block_owner_active();
bool sd_mkdir(const char*, uint32_t);
bool sd_is_directory(const char*);
bool sd_rename(const char*, const char*, uint32_t);
enum class SdFileReadStatus
{
    Ready,
    Missing,
    Invalid,
    IoError
};
struct SdFileReadResult
{
    SdFileReadStatus status;
};
SdFileReadResult sd_read_file(const char*, void*, size_t);
class SdRuntimeFile
{
  public:
    ~SdRuntimeFile();
    bool open(const char*, const char*, uint32_t);
    bool is_open() const { return file_ != nullptr; }
    uint64_t size();
    bool seek(uint64_t);
    int read(void*, size_t);
    size_t write(const void*, size_t);
    bool flush();

  private:
    FILE* file_ = nullptr;
};
} // namespace platform::esp::arduino_common::storage
