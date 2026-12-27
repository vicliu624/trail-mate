#include "ui/theme/images.h"
#include <cassert>
#include <cstdio>
#include <string>
#include <vector>

extern "C" const lv_image_dsc_t* const all_images[40];

namespace
{
bool rescue = false;
unsigned opens = 0;
lv_fs_drv_t driver;

void mount_assets()
{
    lv_fs_drv_init(&driver);
    driver.letter = 'T';
    driver.open_cb = [](lv_fs_drv_t*, const char* path, lv_fs_mode_t mode) -> void*
    {
        assert(mode == LV_FS_MODE_RD);
        ++opens;
        return std::fopen((std::string("assets/") + (path[0] == '/' ? path + 1 : path)).c_str(), "rb");
    };
    driver.read_cb = [](lv_fs_drv_t*, void* file, void* bytes, uint32_t n, uint32_t* count)
    {
        *count = std::fread(bytes, 1, n, static_cast<FILE*>(file));
        return LV_FS_RES_OK;
    };
    driver.seek_cb = [](lv_fs_drv_t*, void* file, uint32_t pos, lv_fs_whence_t origin)
    {
        return std::fseek(static_cast<FILE*>(file), pos, origin) == 0 ? LV_FS_RES_OK : LV_FS_RES_FS_ERR;
    };
    driver.tell_cb = [](lv_fs_drv_t*, void* file, uint32_t* pos)
    {
        *pos = std::ftell(static_cast<FILE*>(file));
        return LV_FS_RES_OK;
    };
    driver.close_cb = [](lv_fs_drv_t*, void* file)
    {
        std::fclose(static_cast<FILE*>(file));
        return LV_FS_RES_OK;
    };
    lv_fs_drv_register(&driver);
}
} // namespace

const char* ui::skin::image_path(unsigned id)
{
    static char path[16];
    std::snprintf(path, sizeof(path), "T:/%u.bin", id);
    return rescue ? nullptr : path;
}

int main(int argc, char**)
{
    lv_init();
    mount_assets();
    auto* display = lv_display_create(320, 240);
    std::vector<uint16_t> pixels(320 * 240);
    lv_display_set_buffers(display, pixels.data(), nullptr, pixels.size() * 2, LV_DISPLAY_RENDER_MODE_FULL);
    lv_display_set_flush_cb(display, [](lv_display_t* d, const lv_area_t*, uint8_t*)
                            { lv_display_flush_ready(d); });
    auto* image = lv_image_create(lv_screen_active());
    lv_obj_center(image);
    for (unsigned id = 1; id <= 40; ++id)
    {
        const auto* descriptor = all_images[id - 1];
        assert(descriptor->header.reserved_2 == 0x5400u + id);
        assert(!descriptor->data && !descriptor->data_size);
        lv_image_set_src(image, descriptor);
        auto* current = static_cast<const char*>(lv_image_get_src(image));
        assert(current && !std::strcmp(current, ui::skin::image_path(id)));
        const bool small = argc > 1 && id == 18;
        assert(lv_image_get_src_width(image) == (small ? 90 : descriptor->header.w));
        assert(lv_image_get_src_height(image) == (small ? 59 : descriptor->header.h));
        const unsigned before = opens;
        lv_image_set_src(image, descriptor);
        assert(opens == before && current == lv_image_get_src(image));
        lv_refr_now(display);
        assert(opens > before);
    }
    rescue = true;
    lv_image_set_src(image, all_images[0]);
    assert(!lv_image_get_src(image));
    const uint8_t pixel[3] = {0xff, 0xff, 0xff};
    lv_image_dsc_t ordinary{};
    ordinary.header.magic = LV_IMAGE_HEADER_MAGIC;
    ordinary.header.cf = LV_COLOR_FORMAT_RGB565A8;
    ordinary.header.w = ordinary.header.h = 1;
    ordinary.header.stride = 2;
    ordinary.data = pixel;
    ordinary.data_size = 3;
    lv_image_set_src(image, &ordinary);
    assert(lv_image_get_src(image) == &ordinary);
    lv_image_set_src(image, nullptr);
    assert(!lv_image_get_src(image));
    lv_display_delete(display);
    lv_deinit();
}
