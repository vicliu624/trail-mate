#include "ui/theme/draw_bindings.h"

#include <cassert>
#include <cstdio>
#include <cstdlib>

namespace ui::skin
{
const Record* active_console()
{
    static Record record{};
    static bool read = false;
    if (!read)
    {
        const char* path = std::getenv("TM_TEST_THEME");
        if (!path) return nullptr;
        auto* input = std::fopen(path, "rb");
        assert(input);
        assert(std::fread(&record, 1, sizeof(record), input) == sizeof(record));
        assert(std::fseek(input, 0, SEEK_END) == 0);
        assert(std::ftell(input) == long(sizeof(record) + 12 * record.count));
        std::fclose(input);
        assert(valid(record, record.profile, record.console));
        read = true;
    }
    return record.console ? &record : nullptr;
}
} // namespace ui::skin
