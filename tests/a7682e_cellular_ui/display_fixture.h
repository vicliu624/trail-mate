#pragma once

#define LODEPNG_NO_COMPILE_CPP
#include "src/libs/lodepng/lodepng.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace
{
void check(bool result, int line, const char* expression)
{
    if (result) return;
    std::fprintf(stderr, "Line %d failed: %s\n", line, expression);
    std::exit(1);
}
#define CHECK(expr) check((expr), __LINE__, #expr)

std::filesystem::path preview_dir;
std::vector<uint16_t> pixels(240 * 320);
lv_indev_t* pointer;
lv_indev_data_t touch_sample{};

void touch(int x, int y, bool hold = false)
{
    lv_obj_update_layout(lv_screen_active());
    touch_sample.point = {x, y};
    touch_sample.state = LV_INDEV_STATE_PRESSED;
    lv_indev_read(pointer);
    if (hold)
    {
        lv_tick_inc(750);
        lv_indev_read(pointer);
    }
    touch_sample.state = LV_INDEV_STATE_RELEASED;
    lv_indev_read(pointer);
    lv_tick_inc(40);
    lv_timer_handler();
}

// Capture LVGL's full frame with the same RGB565 threshold as TDeckProBoard.
void capture(const char* name)
{
    if (preview_dir.empty()) return;
    lv_refr_now(lv_display_get_default());
    std::vector<uint8_t> gray;
    gray.reserve(pixels.size());
    for (const auto pixel : pixels)
    {
        const auto r = (pixel >> 11) & 31U;
        const auto g = (pixel >> 5) & 63U;
        const auto b = pixel & 31U;
        gray.push_back(r * 299U + g * 587U + b * 114U < 16384U ? 0 : 255);
    }
    unsigned char* png = nullptr;
    size_t size = 0;
    CHECK(lodepng_encode_memory(&png, &size, gray.data(), 240, 320, LCT_GREY, 8) == 0);
    std::ofstream file(preview_dir / (std::string(name) + ".png"), std::ios::binary);
    file.write(reinterpret_cast<char*>(png), size);
    lv_free(png);
    CHECK(file.good());
}

lv_obj_t* label(lv_obj_t* object, const std::string& text)
{
    if (lv_obj_has_flag(object, LV_OBJ_FLAG_HIDDEN)) return nullptr;
    if (lv_obj_check_type(object, &lv_label_class) && lv_label_get_text(object) == text)
        return object;
    for (uint32_t i = 0; i < lv_obj_get_child_count(object); ++i)
        if (auto* found = label(lv_obj_get_child(object, i), text)) return found;
    return nullptr;
}

lv_display_t* init_display(int argc, char** argv)
{
    if (argc > 1)
    {
        preview_dir = argv[1];
        std::filesystem::create_directories(preview_dir);
    }
    lv_init();
    auto* display = lv_display_create(240, 320);
    lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(display, pixels.data(), nullptr, pixels.size() * 2, LV_DISPLAY_RENDER_MODE_FULL);
    lv_display_set_flush_cb(display, [](lv_display_t* d, const lv_area_t*, uint8_t*)
                            { lv_display_flush_ready(d); });
    pointer = lv_indev_create();
    lv_indev_set_type(pointer, LV_INDEV_TYPE_POINTER);
    lv_indev_set_display(pointer, display);
    lv_indev_set_read_cb(pointer, [](lv_indev_t*, lv_indev_data_t* out)
                         { *out = touch_sample; });
    return display;
}
} // namespace
