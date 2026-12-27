#pragma once

// Production LVGL renderer, simulated storage only.
#include "lvgl.h"
#include "src/misc/cache/instance/lv_image_cache.h"
#include "src/misc/cache/instance/lv_image_header_cache.h"
#include "ui/theme/layout.h"
#include "ui/theme/selection.h"

#include "theme_io.h"
#if TM_SIGNED_LIBRARY
#include "theme_library.h"
#endif
#include <cassert>
#include <fstream>
#include <string>
#include <vector>
using namespace ui::skin;
namespace platform::esp::idf_common::flash_storage_runtime
{
bool ensure_ready(bool format)
{
    assert(!format);
    return true;
}
} // namespace platform::esp::idf_common::flash_storage_runtime
namespace platform::esp::arduino_common::storage
{
bool inserted = true;
bool sd_card_ready() { return inserted; }
uint32_t sid = 10;
uint32_t sd_media_session() { return sid; }
bool sd_external_block_owner_active() { return false; }
std::string pathFor(const char* p) { return std::string("sd") + p; }
SdFileReadResult sd_read_file(const char* p, uint8_t* data, size_t bytes)
{
    SdFileReadResult r;
    FILE* f = fopen(pathFor(p).c_str(), "rb");
    if (!f)
    {
        r.status = SdFileReadStatus::Missing;
        return r;
    }
    r.status = SdFileReadStatus::Ready;
    r.bytes_read = fread(data, 1, bytes, f);
    fseek(f, 0, SEEK_END);
    r.file_size = ftell(f);
    fclose(f);
    return r;
}
class SdRuntimeFile::Impl
{
  public:
    FILE* f = nullptr;
    bool layout = false;
};
bool busy_layout_once = false;
SdRuntimeFile::SdRuntimeFile() : impl_(new Impl) {}
SdRuntimeFile::~SdRuntimeFile()
{
    if (impl_->f) fclose(impl_->f);
    delete impl_;
}
bool SdRuntimeFile::open(const char* p, const char* mode, uint32_t session)
{
    assert(session == sid);
    read_busy_ = false;
    impl_->layout = std::strstr(p, "/theme.tmb") != nullptr;
    impl_->f = fopen(pathFor(p).c_str(), mode);
    return impl_->f != nullptr;
}
void SdRuntimeFile::close()
{
    if (impl_->f) fclose(impl_->f);
    impl_->f = nullptr;
}
int SdRuntimeFile::read(void* out, size_t n)
{
    read_busy_ = false;
    if (busy_layout_once && impl_->layout && ftell(impl_->f) > 80)
    {
        // A route was already decoded when another SPI client took the bus.
        busy_layout_once = false;
        read_busy_ = true;
        return -1;
    }
    return fread(out, 1, n, impl_->f);
}
size_t SdRuntimeFile::write(const void* data, size_t n) { return fwrite(data, 1, n, impl_->f); }
bool SdRuntimeFile::seek(uint64_t n) { return fseek(impl_->f, n, SEEK_SET) == 0; }
bool fail_flush = false;
bool SdRuntimeFile::flush()
{
    const bool flushed = !fflush(impl_->f);
    if (!fail_flush) return flushed;
    fail_flush = false;
    return false;
}
uint64_t SdRuntimeFile::size() const
{
    fseek(impl_->f, 0, SEEK_END);
    long s = ftell(impl_->f);
    rewind(impl_->f);
    return s;
}
} // namespace platform::esp::arduino_common::storage
extern "C" int __real_open(const char*, int, ...);
extern "C" int __wrap_open(const char* path, int flags, ...)
{
    assert(!strncmp(path, "/fs/", 4) && flags == O_RDONLY);
    return __real_open((std::string("ffat") + (path + 3)).c_str(), flags);
}

namespace
{
std::vector<uint16_t> pixels(320 * 240);

void init_display()
{
    lv_init();
    auto* display = lv_display_create(320, 240);
    lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(display, pixels.data(), nullptr, pixels.size() * 2, LV_DISPLAY_RENDER_MODE_FULL);
    lv_display_set_flush_cb(display, [](lv_display_t* d, const lv_area_t*, uint8_t*)
                            { lv_display_flush_ready(d); });
}

void refresh()
{
    lv_obj_invalidate(lv_screen_active());
    lv_refr_now(lv_display_get_default());
}
} // namespace
