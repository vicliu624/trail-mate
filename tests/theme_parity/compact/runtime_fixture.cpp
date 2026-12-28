#define __wrap_open flash_open
#include "host_fixture.h"
#undef __wrap_open
#include "parity.h"
#include "ui/theme/data_color.h"
#include "ui/theme/design.h"
#include "ui/theme/renderer.h"
#include <algorithm>
#include <cstdlib>
#include <png.h>

extern "C" int __wrap_open(const char* path, int flags, ...)
{
    if (!std::strncmp(path, "/maps/", 6) && flags == O_RDONLY)
        return __real_open((std::string("data") + path).c_str(), flags);
    return flash_open(path, flags);
}

extern "C" FILE* __real_fopen(const char*, const char*);
extern "C" FILE* __wrap_fopen(const char* path, const char* mode)
{
    if (!std::strncmp(path, "/maps/", 6))
        return __real_fopen((std::string("data") + path).c_str(), mode);
    return __real_fopen(path, mode);
}

namespace parity
{
void start()
{
    const bool external = std::getenv("PARITY_SD") != nullptr;
    platform::esp::arduino_common::storage::inserted = external;
    initialize(false);
    initialize(true);
    assert(!rescue() && !console() && !design() && active_console() == nullptr);
    const bool paper = kPins.profile == 5 || kPins.profile == 6;
    assert((native_palette() != nullptr) == !paper);
    assert((library::provider.prefix[0] != '\0') == external);
    assert(next_console() == external);
    for (int id = 1; id < int(Route::Count); ++id) assert(layout(static_cast<Route>(id)).native());
}

lv_display_t* display(int width, int height)
{
    lv_init();
    auto* display = lv_display_create(width, height);
    pixels.resize(width * height);
    lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(display, pixels.data(), nullptr, pixels.size() * 2, LV_DISPLAY_RENDER_MODE_FULL);
    lv_display_set_flush_cb(display, [](lv_display_t* d, const lv_area_t*, uint8_t*)
                            { lv_display_flush_ready(d); });
    start();
    return display;
}

void frame(const char* route, const char* state)
{
    auto* display = lv_display_get_default();
    lv_obj_invalidate(lv_screen_active());
    lv_obj_invalidate(lv_layer_top());
    lv_refr_now(display);
    assert(!rescue() && next_console() == (std::getenv("PARITY_SD") != nullptr));
    auto* buf = lv_display_get_buf_active(display);
    const int w = lv_display_get_horizontal_resolution(display);
    const int h = lv_display_get_vertical_resolution(display);
    assert(buf && buf->header.w == w && buf->header.h == h && buf->header.stride == 2 * w);
    const auto* data = reinterpret_cast<const uint16_t*>(buf->data);
    assert(std::any_of(data + 1, data + w * h, [data](uint16_t v)
                       { return v != data[0]; }));
    const auto name = std::string(std::getenv("PARITY_OUTPUT")) + "/" + route + "." + state;
    std::ofstream raw(name + ".rgb565", std::ios::binary);
    raw.write(reinterpret_cast<const char*>(data), 2 * w * h);
    assert(raw.good());
    std::vector<uint8_t> rgb;
    rgb.reserve(w * h * 3);
    for (int i = 0; i < w * h; ++i)
    {
        const auto r = (data[i] >> 11) & 31u, g = (data[i] >> 5) & 63u, b = data[i] & 31u;
#if defined(ARDUINO_T_DECK_PRO)
        // Same RGB565-to-monochrome threshold as the panel.
        rgb.insert(rgb.end(), 3, r * 299u + g * 587u + b * 114u < 16384u ? 0 : 255);
#else
        rgb.push_back((r << 3) | (r >> 2));
        rgb.push_back((g << 2) | (g >> 4));
        rgb.push_back((b << 3) | (b >> 2));
#endif
    }
    png_image image{};
    image.version = PNG_IMAGE_VERSION;
    image.width = w;
    image.height = h;
    image.format = PNG_FORMAT_RGB;
    assert(png_image_write_to_file(&image, (name + ".png").c_str(), 0, rgb.data(), 0, nullptr));
    png_image_free(&image);
}
} // namespace parity
