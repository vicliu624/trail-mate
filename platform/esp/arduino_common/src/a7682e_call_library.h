#pragma once

#include "platform/ui/settings_store.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace platform::ui::a7682e
{
namespace library
{
constexpr const char* kNamespace = "a7682e";

inline bool valid_number(const char* number)
{
    if (!number) return false;
    if (*number == '+') ++number;
    const auto n = std::strspn(number, "0123456789");
    return n > 0 && n <= 20 && number[n] == 0;
}

inline const char* comparable(const char* number)
{
    // Chinese mobile caller IDs can arrive in domestic or international
    // form. Never match a partial suffix or strip another country's code.
    if (!std::strncmp(number, "0086", 4) && std::strlen(number + 4) == 11 && number[4] == '1') return number + 4;
    if (!std::strncmp(number, "+86", 3) && std::strlen(number + 3) == 11 && number[3] == '1') return number + 3;
    return number;
}

inline bool valid_file(const char* file)
{
    return file && std::strlen(file) == 14 && !std::strncmp(file, "TM", 2) &&
           std::strspn(file + 2, "0123456789ABCDEF") == 8 && !std::strcmp(file + 10, ".amr");
}

// Only flat, validated entries from our own namespace may be used in AT
// commands. The serialized list is replaced in a single NVS write.
template <size_t Capacity, size_t Width>
struct List
{
    const char* key;
    bool (*valid)(const char*);
    size_t count = 0;
    char items[Capacity][Width]{};

    void load()
    {
        count = 0;
        std::string saved;
        if (!settings_store::get_string(kNamespace, key, saved) || saved.size() > Capacity * Width) return;
        char* cursor = saved.data();
        while (*cursor && count < Capacity)
        {
            auto* next = std::strchr(cursor, '\n');
            if (next) *next = 0;
            if (std::strlen(cursor) < Width && valid(cursor))
                std::strcpy(items[count++], cursor);
            if (!next) break;
            cursor = next + 1;
        }
    }

    bool read(size_t index, char* dest, size_t size) const
    {
        if (index >= count || !dest || std::strlen(items[index]) >= size) return false;
        std::strcpy(dest, items[index]);
        return true;
    }

    bool full() const { return count == Capacity; }

    bool change(const char* added, size_t removed)
    {
        if (added && (full() || !valid(added) || std::strlen(added) >= Width)) return false;
        if (!added && removed >= count) return false;
        std::string value = added ? added : "";
        for (size_t i = 0; i < count; ++i)
        {
            if (i == removed) continue;
            if (!value.empty()) value += '\n';
            value += items[i];
        }
        if (!settings_store::put_string(kNamespace, key, value.c_str())) return false;
        if (added)
        {
            std::memmove(items + 1, items, count * Width);
            std::strcpy(items[0], added);
            ++count;
        }
        else
        {
            --count;
            if (removed < count) std::memmove(items + removed, items + removed + 1, (count - removed) * Width);
            items[count][0] = 0;
        }
        return true;
    }
};

struct Catalog
{
    List<20, 22> blocked{"blocked", valid_number};
    List<10, 15> recordings{"recordings", valid_file};

    size_t find(const char* number) const
    {
        if (valid_number(number))
            for (size_t i = 0; i < blocked.count; ++i)
                if (!std::strcmp(comparable(blocked.items[i]), comparable(number))) return i;
        return blocked.count;
    }

    bool reserve(char* name, size_t capacity)
    {
        if (recordings.full()) return false;
        std::string sequence;
        settings_store::get_string(kNamespace, "rec_seq", sequence);
        if (sequence.size() > 10 || sequence.size() != std::strspn(sequence.c_str(), "0123456789")) return false;
        auto previous = std::strtoul(sequence.c_str(), nullptr, 10);
        for (size_t i = 0; i < recordings.count; ++i)
        {
            const auto used = std::strtoul(recordings.items[i] + 2, nullptr, 16);
            if (used > previous) previous = used;
        }
        if (previous >= UINT32_MAX) return false;
        const auto next = static_cast<unsigned>(previous + 1);
        char counter[12];
        std::snprintf(counter, sizeof(counter), "%u", next);
        if (!settings_store::put_string(kNamespace, "rec_seq", counter)) return false;
        std::snprintf(name, capacity, "TM%08X.amr", next);
        return true;
    }
};
} // namespace library
} // namespace platform::ui::a7682e
