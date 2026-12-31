#pragma once

#include "ui/theme/presentation.h"
#include "ui/theme/selection.h"
#include <cstdint>

namespace ui::skin
{
// The Pager index has eight slots. This snapshot belongs to the visible
// directory only. Selection always resolves a full immutable reference.
struct PagerThemeDirectory
{
    struct Row
    {
        char id[48];
        char version[24];
        uint8_t reference[32];
        bool selected;
    };
    static constexpr unsigned capacity = 8;
    Row rows[capacity];
    uint32_t session;
    unsigned count;
    unsigned focus;
    ThemeScope scope;
    bool available;
};

// False means this build has no signed library. Empty groups remain empty.
bool read_theme_directory(ThemeScope scope, PagerThemeDirectory& directory, bool restore_focus);
bool review_theme_release(const PagerThemeDirectory& directory, unsigned index);
bool theme_directory_stale(const PagerThemeDirectory& directory);

struct PagerThemeSample
{
    static constexpr unsigned edge = 24;
    static constexpr unsigned slots = 12;
    Record theme;
    Design design;
    Layout layout;
    uint8_t icons[slots][edge * edge * 3];
};
bool read_pager_sample(PagerThemeSample& sample, bool alternate);
} // namespace ui::skin
