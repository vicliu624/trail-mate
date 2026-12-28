// Consumer-side ABI check. The Python verifier independently authenticates the
// exact bytes against the source tree before this exercise of the C++ rules.
#include "../theme/test_launcher_reader.h"
#include "ui/theme/layout_reader.h"
#include <fstream>

int main(int argc, char** argv)
{
    if (argc != 2) return 2;
    std::ifstream stream(argv[1], std::ios::binary);
    using namespace ui::skin;
    for (unsigned profile = 1; profile <= 9; ++profile)
    {
        for (unsigned term = 0; term < 2; ++term)
        {
            Record record{};
            if (!stream.read(reinterpret_cast<char*>(&record), sizeof(record)) || !valid(record, profile, term))
                return 1;

            unsigned count = 0;
            wire::Entry entries[unsigned(Route::Count)]{};
            for (unsigned id = 1; id < unsigned(Route::Count); ++id)
            {
                const auto& rule = wire::rules[id];
                if (!(rule.profiles & (1u << (profile - 1)))) continue;
                auto& entry = entries[count];
                if (!stream.read(reinterpret_cast<char*>(&entry), sizeof(entry)) ||
                    entry.id != id || entry.count != rule.slots ||
                    unsigned(entry.tag[0] | (entry.tag[1] << 8)) != rule.tag ||
                    !wire::legal(entry.primary, rule.kind, profile) ||
                    !wire::legal(entry.alternate, rule.kind, profile))
                    return 1;
                ++count;
            }
            if (count != record.count) return 1;
            if (term) check_launcher_reader(record, entries);
        }
    }
    return stream.peek() == std::ifstream::traits_type::eof() ? 0 : 1;
}
