#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdio>
namespace platform::esp::arduino_common::storage
{
// Host storage port only: production SdRecordFileIo is compiled unchanged.
extern bool test_media_ready, test_external_owner;
extern uint32_t test_session;
bool sd_card_ready();
bool sd_external_block_owner_active();
uint32_t sd_media_session();
enum class SdFileReadStatus
{
    Missing,
    Invalid,
    IoError
};
struct SdFileReadResult
{
    SdFileReadStatus status;
};
SdFileReadResult sd_read_file(const char*, void*, std::size_t);
bool sd_rename(const char*, const char*, uint32_t);
class SdRuntimeFile
{
  public:
    ~SdRuntimeFile();
    bool open(const char*, const char*, uint32_t);
    bool is_open() const;
    void close();
    uint64_t size() const;
    bool seek(uint64_t);
    int read(void*, size_t);
    size_t write(const void*, size_t);
    bool flush();

  private:
    std::FILE* file_ = nullptr;
    uint32_t session_ = 0;
};
} // namespace platform::esp::arduino_common::storage
