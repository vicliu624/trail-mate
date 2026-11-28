// Compile the real SQLite provider, intercepting only its completed blob API
// boundary. Every successful injected crash occurs after the actual COMMIT.
#define put_blob group_backend_put_blob
#include "../../../../platform/linux/common/src/platform/ui/settings_store.cpp"
#undef put_blob

#include <cstdio>
#include <cstdlib>
#include <string>

namespace group_faults
{
unsigned writes = 0, at = 0;
std::string mode;
void configure(const char* kind, unsigned number)
{
    writes = 0;
    at = number;
    mode = kind;
}
} // namespace group_faults

namespace platform::ui::settings_store
{
bool put_blob(const char* ns, const char* key, const void* data, std::size_t size)
{
    const unsigned number = ++group_faults::writes;
    const bool selected = number == group_faults::at;
    if (selected && group_faults::mode == "fail-before") return false;
    const bool ok = group_backend_put_blob(ns, key, data, size);
    if (ok && selected && group_faults::mode == "crash-after")
    {
        std::fflush(nullptr);
        std::_Exit(86);
    }
    if (ok && selected && group_faults::mode == "fail-after") return false;
    return ok;
}
} // namespace platform::ui::settings_store
