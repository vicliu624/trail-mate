#include "a7682e_network_clock.h"

#include <cstdio>
#include <cstdlib>
#include <string>

namespace
{
using platform::ui::a7682e::clock::parse;
using platform::ui::a7682e::clock::plausible;
using platform::ui::a7682e::clock::detail::fitsClock;

void check(bool result, int line, const char* expression)
{
    if (result) return;
    std::fprintf(stderr, "Line %d failed: %s\n", line, expression);
    std::exit(EXIT_FAILURE);
}
#define CHECK(expr) check((expr), __LINE__, #expr)

void accept(const char* text, uint32_t epoch, int minutes)
{
    uint32_t utc = 0;
    int offset = 0;
    CHECK(parse(text, utc, offset));
    CHECK(utc == epoch);
    CHECK(offset == minutes);
}

void reject(const char* text)
{
    uint32_t utc = 1;
    int offset = 100;
    CHECK(!parse(text, utc, offset));
    CHECK(utc == 0 && offset == 0);
}

void test_reports()
{
    // All four inputs describe the same instant. The network already sent UTC.
    accept("+CCLK: \"26/12/18,20:40:00+32\"", 1797597600U, 480);
    accept("+CTZV: 32,26/12/18,12:40:00,0", 1797597600U, 480);
    accept("+CTZV: +32,26/12/18,12:40:00,1", 1797597600U, 480);
    accept("+CTZV:-14,26/12/18,12:40:00,2", 1797597600U, -210);
    accept("+CTZV: 0,26/12/18,12:40:00", 1797597600U, 0);
    accept("+CCLK:\"26/12/18,12:40:00-14\"", 1797610200U, -210);
    accept("+CCLK: \"26/12/18,00:00:00+23\"", 1797531300U, 345);
    accept("+CCLK: \"24/01/01,00:05:00+56\"", 1704017100U, 840);
    accept("+CCLK: \"24/12/31,23:59:59-48\"", 1735732799U, -720);
    accept("+CCLK: \"24/02/29,23:30:00-08\"", 1709256600U, -120);
    accept("+CTZV: 00,24/02/29,23:59:59", 1709251199U, 0);
    accept("+CCLK: \"20/01/01,08:00:00+32\"", 1577836800U, 480);
    accept("+CCLK: \"38/01/19,03:14:07+00\"", 2147483647U, 0);
    accept("+CCLK: \"38/01/19,03:14:08+00\"", 2147483648U, 0);
    accept("+CTZV: 00,99/12/31,23:59:59", 4102444799U, 0);
}

void test_invalid_reports()
{
    reject(nullptr);
    for (const std::string line : {"+CCLK: \"26/12/18,20:40:00+32\"", "+CTZV: 32,26/12/18,12:40:00"})
    {
        for (size_t size = 0; size < line.size(); ++size) reject(line.substr(0, size).c_str());
        reject((line + "X").c_str());
    }
    for (const char* input : {
             "+CCLK: \"19/12/31,23:59:59+00\"",
             "+CCLK: \"20/01/01,00:00:00+01\"",
             "+CCLK: \"23/02/29,23:59:59+00\"",
             "+CCLK: \"24/04/31,00:00:00+00\"",
             "+CCLK: \"26/00/18,12:40:00+32\"",
             "+CCLK: \"26/13/18,12:40:00+32\"",
             "+CCLK: \"26/12/00,12:40:00+32\"",
             "+CCLK: \"26/12/18,24:00:00+32\"",
             "+CCLK: \"26/12/18,00:60:00+32\"",
             "+CCLK: \"26/12/18,00:00:60+32\"",
             "+CCLK: \"26/12/18,12:40:00\"",
             "+CCLK: 26/12/18,12:40:00+32",
             "+CCLK: \"26/12/18,12:40:00+3\"",
             "+CCLK: \"26/12/18,12:40:00+57\"",
             "+CCLK: \"26/12/18,12:40:00-49\"",
             "+CCLK: \"26/12/18,12:40:00032\"",
             "+CCLK: \"26/12/18,12:40:00+0x\"",
             "+CTZV: 32", "+CTZV: 32,1",
             "+CTZV: 32,26/12/18,12:40:00,3",
             "+CTZV: 32,26/12/18,12:40:00,1,0",
             "+CTZV: 32,26/12/18,12:40:00,",
             "+CTZV: 32,26-12-18,12:40:00",
             "+CTZV: +32,26/12/18,12:4A:00",
             "+CTZV: -49,26/12/18,12:40:00",
             "+CTZV: +57,26/12/18,12:40:00",
             "+CTZV: 4294967296,26/12/18,12:40:00",
             "+CTZV: +,26/12/18,12:40:00",
             "+CTZV: ,26/12/18,12:40:00",
             "+CTZV: 32,26/12/18,12:40:00\r\nOK",
             "+CCLKX: \"26/12/18,12:40:00+32\""})
        reject(input);
}

void test_clock_policy()
{
    constexpr uint32_t now = 1797597600U;
    CHECK(!plausible(0, 0, false, true));
    CHECK(!plausible(1577836799U, 0, false, false));
    CHECK(plausible(now, 0, false, false));
    CHECK(plausible(now, 60, false, true));
    CHECK(!plausible(now, now - 5, false, false));
    CHECK(!plausible(now, now + 5, false, false));
    CHECK(!plausible(now, now - 5, true, true));
    CHECK(!plausible(now, now - 5, true, false));
    CHECK(plausible(now, now - 5, false, true));
    CHECK(plausible(now, now + 86400U, false, true));
    CHECK(!plausible(now, now + 86401U, false, true));
    CHECK(!plausible(1577836800U, now, false, true));
    static_assert(fitsClock<int32_t>(2147483647U));
    static_assert(!fitsClock<int32_t>(2147483648U));
    static_assert(fitsClock<int64_t>(4102444799U));
    CHECK(plausible(2147483648U, 0, false, true) == fitsClock<std::time_t>(2147483648U));
}
} // namespace

int main()
{
    test_reports();
    test_invalid_reports();
    test_clock_policy();
    std::puts("A7682E network clock checks passed");
    return 0;
}
