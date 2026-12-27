#pragma once

#if defined(TRAIL_MATE_THEME_RUNTIME)
#include "lvgl.h"
#include <cstring>

// Include in the single runtime translation unit linked with --wrap=lv_image_set_src.
// Catalogs still expose stable descriptor identities and original geometry.
// A tagged descriptor is resolved before LVGL sees it as a variable image.
namespace ui::skin
{
const char* image_path(unsigned id);
}

extern "C"
{
    void __real_lv_image_set_src(lv_obj_t* object, const void* source);

    void __wrap_lv_image_set_src(lv_obj_t* object, const void* source)
    {
        if (source && *static_cast<const unsigned char*>(source) == LV_IMAGE_HEADER_MAGIC)
        {
            const auto* header = static_cast<const lv_image_header_t*>(source);
            const unsigned tag = header->reserved_2;
            if ((tag & 0xff00u) == 0x5400u)
            {
                const unsigned id = tag & 0xffu;
                const char* path = id >= 1 && id <= 40 ? ui::skin::image_path(id) : nullptr;
                const void* current = lv_image_get_src(object);
                // Top-bar updates can resubmit unchanged descriptors every tick.
                // LVGL copies file paths, so pointer equality alone misses this case.
                if (path && current && lv_image_src_get_type(current) == LV_IMAGE_SRC_FILE &&
                    std::strcmp(path, static_cast<const char*>(current)) == 0)
                    return;
                source = path;
            }
        }
        __real_lv_image_set_src(object, source);
    }
}
#endif
