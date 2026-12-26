#include "ui/i18n/translation_table.h"
#include <cassert>
#include <string>
#include <vector>

int main()
{
    using ui::i18n::detail::load_translation_table;
    using ui::i18n::detail::TranslationTable;
    const auto decode = ui::i18n::detail::decode_translation_text;
    assert(decode(R"(A\nB\tC\r\\\q\)") == "A\nB\tC\r\\q\\");
    TranslationTable table;
    std::vector<std::string> lines{"# comment", "", "bad", "\tempty key", "empty value\t", "Zulu\t末尾", "Alpha\t开头"};
    unsigned passes = 0;
    const auto read = [&](auto visit)
    {
        ++passes;
        for (auto& line : lines)
            if (!visit(line)) return false;
        return true;
    };
    assert(load_translation_table(table, read, decode));
    assert(passes == 2 && table.size() == 2 && table.capacity() == 2);
    std::size_t counted_rows = 99;
    assert(ui::i18n::detail::count_translation_rows(read, counted_rows) && counted_rows == 2);
    assert(table[0].first == "Alpha" && table[0].second == "开头" && table[1].first == "Zulu");
    lines.clear();
    assert(!ui::i18n::detail::count_translation_rows(read, counted_rows) && counted_rows == 0);
    assert(!load_translation_table(table, read, decode));
    assert(table.empty() && table.capacity() == 0);
    lines = {"One\tUno"};
    passes = 0;
    const auto grows = [&](auto visit)
    {
        ++passes;
        for (auto& line : lines)
            if (!visit(line)) return false;
        if (passes == 2)
        {
            std::string extra = "Two\tDos";
            if (!visit(extra)) return false;
        }
        return true;
    };
    assert(!load_translation_table(table, grows, decode));
    assert(table.empty() && table.capacity() == 0);
    passes = 0;
    const auto shrinks = [&](auto visit)
    {
        return ++passes == 1 ? visit(lines.front()) : true;
    };
    assert(!load_translation_table(table, shrinks, decode));
    assert(table.empty() && table.capacity() == 0);
    const auto fails = [&](auto visit)
    {
        visit(lines.front());
        return false;
    };
    assert(!load_translation_table(table, fails, decode));
    assert(table.empty() && table.capacity() == 0);
    assert(!ui::i18n::detail::count_translation_rows(fails, counted_rows) && counted_rows == 0);
    lines.clear();
    for (unsigned i = 0; i < 1330; ++i) lines.push_back("Key " + std::to_string(i) + "\tValue " + std::to_string(i));
    assert(load_translation_table(table, read, decode));
    assert(table.size() == 1330 && table.capacity() == 1330);
    // Reusing a larger previous allocation must not retain its slack slots.
    lines.resize(3);
    assert(load_translation_table(table, read, decode));
    assert(table.size() == 3 && table.capacity() == 3);
    lines = {"Key\\nline\tValue\\tTabbed", "Zulu\t尾部"};
    assert(load_translation_table(table, read, decode));
    assert(table[0].first == "Key\nline" && table[0].second == "Value\tTabbed");
}
