#include "a7682e_sms_pdu.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace
{
using platform::ui::a7682e::pdu::decode_deliver;
using platform::ui::a7682e::pdu::encode_submit;

void check(bool result, int line)
{
    if (!result)
    {
        std::fprintf(stderr, "SMS PDU check failed on line %d\n", line);
        std::exit(EXIT_FAILURE);
    }
}

#define CHECK(expression) check((expression), __LINE__)

constexpr char kSubmit[] = "00010005912143F5000005C8329BFD06";
constexpr char kDeliver[] = "000405912143F500006221812143650005C8329BFD06";
constexpr char kExtended[] = "^{}\\[~]|\xE2\x82\xAC";
constexpr char kChinese[] = "\xE4\xBD\xA0\xE5\xA5\xBD";

void test_submit_vectors()
{
    char out[400]{};
    CHECK(encode_submit("+12345", "Hello", out, sizeof(kSubmit)) == 15);
    CHECK(std::strcmp(out, kSubmit) == 0);
    CHECK(encode_submit("1234", "hellohello", out, sizeof(out)) == 18);
    CHECK(std::strcmp(out, "0001000481214300000AE8329BFD4697D9EC37") == 0);
    CHECK(encode_submit("+12345", kChinese, out, sizeof(out)) == 14);
    CHECK(std::strcmp(out, "00010005912143F50008044F60597D") == 0);
    CHECK(encode_submit("1234", kExtended, out, sizeof(out)) == 25);
    CHECK(std::strcmp(out, "000100048121430000121BCA06B5496D5E1BDEA6B7F16D809B32") == 0);
    CHECK(encode_submit("1234", "RING\nOK\r>", out, sizeof(out)) == 17);
    CHECK(std::strcmp(out, "00010004812143000009D2A4F3A8782E1B3E") == 0);
}

void test_submit_service_center()
{
    char out[400]{};
    constexpr char international[] = "04918967F5010005912143F5000005C8329BFD06";
    CHECK(encode_submit("+12345", "Hello", out, sizeof(international), "+98765") == 15);
    CHECK(std::strcmp(out, international) == 0);
    CHECK(!encode_submit("+12345", "Hello", out, sizeof(international) - 1, "+98765"));
    CHECK(!out[0]);
    CHECK(encode_submit("+12345", "Hello", out, sizeof(out), "1234") == 15);
    CHECK(std::strcmp(out, "03812143010005912143F5000005C8329BFD06") == 0);
    CHECK(encode_submit("+12345", "Hello", out, sizeof(out), "") == 15);
    CHECK(std::strcmp(out, kSubmit) == 0);
    for (const char* invalid : {"+", "123+", "1\rAT", "123456789012345678901"})
        CHECK(!encode_submit("+12345", "Hello", out, sizeof(out), invalid));
    const char* longest = "+12345678901234567890";
    const std::string full(160, 'A');
    CHECK(encode_submit(longest, full.c_str(), out, 339, longest) == 157);
    CHECK(std::strlen(out) == 338);
    CHECK(!encode_submit(longest, full.c_str(), out, 338, longest));
}

void test_submit_limits()
{
    char out[400]{};
    std::string input(160, 'A');
    CHECK(encode_submit("12345678901234567890", input.c_str(), out, sizeof(out)) == 157);
    CHECK(std::strlen(out) == 316);
    input += 'A';
    CHECK(!encode_submit("1", input.c_str(), out, sizeof(out)));
    CHECK(!out[0]);
    input.assign(80, '^');
    CHECK(encode_submit("1", input.c_str(), out, sizeof(out)) == 148);
    input += 'A';
    CHECK(!encode_submit("1", input.c_str(), out, sizeof(out)));
    input.clear();
    for (int i = 0; i < 35; ++i) input += kChinese;
    CHECK(encode_submit("1", input.c_str(), out, sizeof(out)) == 148);
    input += 'A';
    CHECK(!encode_submit("1", input.c_str(), out, sizeof(out)));
    CHECK(!encode_submit("+12345", "Hello", out, sizeof(kSubmit) - 1));
    CHECK(!encode_submit("1", "abc", nullptr, 0));
    CHECK(!encode_submit(nullptr, "abc", out, sizeof(out)));
    CHECK(!encode_submit("1", nullptr, out, sizeof(out)));
    for (const char* number : {"", "+", "1+", "*1", "123-456", "1\rAT", "123456789012345678901"})
        CHECK(!encode_submit(number, "abc", out, sizeof(out)));
    for (const char* body : {"", "\x1A", "\x1B", "\xC0\x80", "\xE0\x80\x80", "\xED\xA0\x80",
                             "\xF0\x9F\x98\x80", "\x80", "\xDF", "\xE4", "\xE4\xBD", "\xE4!X"})
        CHECK(!encode_submit("1", body, out, sizeof(out)));
}

void expect_message(const char* hex, const char* from, const char* message)
{
    char sender[40]{};
    char body[512]{};
    CHECK(decode_deliver(hex, sender, sizeof(sender), body, sizeof(body)));
    CHECK(std::strcmp(sender, from) == 0);
    CHECK(std::strcmp(body, message) == 0);
}

void test_deliver_vectors()
{
    expect_message(kDeliver, "+12345", "Hello");
    expect_message("04912143f50404812143000862218121436500044f60597d", "1234", kChinese);
    expect_message("000407D0C161B30800006221812143650005C8329BFD06", "ACME", "Hello");
    expect_message("000405912143F5001062218121436500121BCA06B5496D5E1BDEA6B7F16D809B32", "+12345", kExtended);
    expect_message("000405912143F50000622181214365000D80806000894C3C1FD216FC07", "+12345",
                   "@\xC2\xA3$\xC2\xA5\xCE\x94_\xCE\x93\xC3\x9F\xC3\x89\xC2\xA4\xC3\x84\xC2\xBF\xC3\xA0");
    expect_message("000405912143F500006221812143650009D2A4F3A8782E1B3E", "+12345", "RING OK >");
    expect_message("000405912143F50008622181214365000A00410000000920280042", "+12345", "A   B");
    // Six-octet UDH occupies seven septets. The first text septet starts at bit 49.
    expect_message("004405912143F50000622181214365000C050003AB0201906536FB0D", "+12345", "Hello");
    expect_message("004405912143F50008622181214365000B06080400AB02024F60597D", "+12345", kChinese);
}

void test_deliver_limits()
{
    char sender[40]{};
    char body[512]{};
    CHECK(decode_deliver(kDeliver, sender, 7, body, 6));
    CHECK(!decode_deliver(kDeliver, sender, 6, body, sizeof(body)));
    CHECK(!decode_deliver(kDeliver, sender, sizeof(sender), body, 5));
    CHECK(!sender[0] && !body[0]);
    CHECK(!decode_deliver(nullptr, sender, sizeof(sender), body, sizeof(body)));
    for (size_t len = 0; len < std::strlen(kDeliver); ++len)
    {
        const std::string partial(kDeliver, len);
        CHECK(!decode_deliver(partial.c_str(), sender, sizeof(sender), body, sizeof(body)));
    }
    for (const char* hex : {kSubmit, "FF", "0099", "0004gg", "000405912143F500006221812143650005C8329BFD0600",
                            "0004059121439500006221812143650005C8329BFD06", // invalid BCD padding
                            "000405912143F500206221812143650005C8329BFD06", // compressed
                            "000405912143F500046221812143650005C8329BFD06", // binary
                            "000405912143F50008622181214365000141",         // odd UCS-2
                            "000405912143F500086221812143650002D800",       // surrogate
                            "000405912143F5000062218121436500011B",         // incomplete escape
                            "000405912143F5000062218121436500021B00",       // unsupported escape
                            "004405912143F50000622181214365000CFF0003AB0201906536FB0D",
                            "004405912143F50000622181214365000C050005AB0201906536FB0D",
                            "004405912143F50000622181214365000C050003AB0203906536FB0D"})
    {
        CHECK(!decode_deliver(hex, sender, sizeof(sender), body, sizeof(body)));
        CHECK(!sender[0] && !body[0]);
    }
    std::string maximum = "000405912143F5000062218121436500A0";
    maximum.append(280, '0');
    expect_message(maximum.c_str(), "+12345", std::string(160, '@').c_str());
    maximum.replace(32, 2, "A1");
    maximum += "00";
    CHECK(!decode_deliver(maximum.c_str(), sender, sizeof(sender), body, sizeof(body)));
}
} // namespace

int main()
{
    test_submit_vectors();
    test_submit_service_center();
    test_submit_limits();
    test_deliver_vectors();
    test_deliver_limits();
    std::puts("A7682E SMS PDU checks passed");
    return EXIT_SUCCESS;
}
