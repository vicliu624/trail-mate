#pragma once

#include <algorithm>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ui::i18n::detail
{
using TranslationTable = std::vector<std::pair<std::string, std::string>>;

inline std::string decode_translation_text(std::string_view text)
{
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i)
    {
        const char ch = text[i];
        if (ch != '\\' || i + 1 >= text.size())
        {
            out.push_back(ch);
            continue;
        }
        switch (const char next = text[++i])
        {
        case 'n':
            out.push_back('\n');
            break;
        case 't':
            out.push_back('\t');
            break;
        case 'r':
            out.push_back('\r');
            break;
        case '\\':
            out.push_back('\\');
            break;
        default:
            out.push_back(next);
            break;
        }
    }
    return out;
}

inline std::size_t translation_separator(const std::string& line)
{
    if (line.empty() || line.front() == '#') return std::string::npos;
    const auto separator = line.find('\t');
    return separator != std::string::npos && separator > 0 && separator + 1 < line.size()
               ? separator
               : std::string::npos;
}

template <class ReadLines>
bool count_translation_rows(ReadLines read_lines, std::size_t& rows)
{
    rows = 0;
    bool overflow = false;
    const bool read_ok = read_lines([&](std::string& line)
                                    {
        if (translation_separator(line) != std::string::npos)
        {
            if (rows == std::numeric_limits<std::size_t>::max())
            {
                overflow = true;
                return false;
            }
            ++rows;
        }
        return true; });
    if (!read_ok || overflow || !rows)
    {
        rows = 0;
        return false;
    }
    return true;
}

// Only activation calls this loader. The count pass trades a
// second sequential storage read for one final-sized table allocation, avoiding
// geometric vector growth and its overlapping allocations on small heaps.
template <class ReadLines, class Decode>
bool load_translation_table(TranslationTable& out, ReadLines read_lines, Decode decode)
{
    out.clear();
    const auto fail = [&out]
    {
        TranslationTable{}.swap(out);
        return false;
    };
    std::size_t rows = 0;
    if (!count_translation_rows(read_lines, rows) || rows > out.max_size()) return fail();
    if (out.capacity() != rows)
    {
        TranslationTable{}.swap(out);
        out.reserve(rows);
    }
    bool changed = false;
    const bool loaded = read_lines([&](std::string& line)
                                   {
        const auto separator = translation_separator(line);
        if (separator == std::string::npos) return true;
        if (out.size() == rows)
        {
            changed = true;
            return false;
        }
        const std::string_view text(line);
        out.emplace_back(decode(text.substr(0, separator)), decode(text.substr(separator + 1)));
        return true; });
    if (!loaded || changed || out.size() != rows) return fail();
    std::sort(out.begin(), out.end(), [](const auto& left, const auto& right)
              { return left.first < right.first; });
    return true;
}
} // namespace ui::i18n::detail
