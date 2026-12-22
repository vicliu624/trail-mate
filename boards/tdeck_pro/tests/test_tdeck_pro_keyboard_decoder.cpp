#include <array>
#include <cassert>
#include <cstdint>

#include "boards/tdeck_pro/tdeck_pro_keyboard.h"

namespace
{
using boards::tdeck_pro::keyboard::Decoder;

void expect_event(Decoder& decoder, std::uint8_t event, char expected_key,
                  bool expected_pressed)
{
    char key = '\0';
    bool pressed = !expected_pressed;
    assert(decoder.decode(event, &key, &pressed));
    assert(key == expected_key);
    assert(pressed == expected_pressed);
}

void expect_ignored(Decoder& decoder, std::uint8_t event)
{
    char key = '\0';
    bool pressed = false;
    assert(!decoder.decode(event, &key, &pressed));
}
} // namespace

int main()
{
    Decoder decoder;

    // TCA8418 raw codes run in electrical order, so these are the exact
    // physical keys that drive the T-Deck Pro menu and saver contracts.
    // TCA8418 events have clear polarity: an unflagged code is a press and
    // bit 7 set is the corresponding release.  These are the inputs the
    // text menu, help overlay, and SPACE saver-resume path rely on.
    expect_event(decoder, 9U, 'w', true);
    expect_event(decoder, 0x80U | 9U, 'w', false);
    expect_event(decoder, 19U, 's', true);
    expect_event(decoder, 0x80U | 19U, 's', false);
    expect_event(decoder, 15U, 'h', true);
    expect_event(decoder, 0x80U | 15U, 'h', false);
    expect_event(decoder, 21U, '\n', true);
    expect_event(decoder, 0x80U | 21U, '\n', false);
    expect_event(decoder, 33U, ' ', true);
    expect_event(decoder, 0x80U | 33U, ' ', false);
    expect_event(decoder, 11U, '\b', true);
    expect_event(decoder, 0x80U | 11U, '\b', false);

    constexpr std::array<char, Decoder::kKeyCount> kExpectedBase = {
        'p',
        'o',
        'i',
        'u',
        'y',
        't',
        'r',
        'e',
        'w',
        'q',
        '\b',
        'l',
        'k',
        'j',
        'h',
        'g',
        'f',
        'd',
        's',
        'a',
        '\n',
        '$',
        'm',
        'n',
        'b',
        'v',
        'c',
        'x',
        'z',
        '\0',
        '\0',
        '\0',
        ' ',
        '\0',
        '\0',
    };
    for (std::uint8_t raw = 1U; raw <= Decoder::kKeyCount; ++raw)
    {
        const char expected = kExpectedBase[raw - 1U];
        if (expected == '\0')
        {
            expect_ignored(decoder, raw);
            expect_ignored(decoder, static_cast<std::uint8_t>(0x80U | raw));
            continue;
        }
        expect_event(decoder, raw, expected, true);
        expect_event(decoder, static_cast<std::uint8_t>(0x80U | raw), expected,
                     false);
    }

    // Shift, Sym, and Alt stay board-local.  Their following key event is
    // still one standard character event for the shared input adapter.
    expect_ignored(decoder, 35U);         // Left Shift press
    expect_ignored(decoder, 0x80U | 35U); // Left Shift release
    expect_event(decoder, 15U, 'H', true);
    expect_event(decoder, 0x80U | 15U, 'H', false);

    expect_ignored(decoder, 32U);         // Sym press
    expect_ignored(decoder, 0x80U | 32U); // Sym release
    expect_event(decoder, 9U, '1', true);
    expect_event(decoder, 0x80U | 9U, '1', false);

    expect_ignored(decoder, 30U);         // Alt press
    expect_ignored(decoder, 0x80U | 30U); // Alt release
    expect_event(decoder, 15U, ':', true);
    expect_event(decoder, 0x80U | 15U, ':', false);

    expect_ignored(decoder, 32U); // Sym + Mic = 0
    expect_event(decoder, 34U, '0', true);
    expect_event(decoder, 0x80U | 34U, '0', false);

    expect_ignored(decoder, 0U);
    expect_ignored(decoder, 36U);
    expect_ignored(decoder, 0x80U | 36U);
    expect_ignored(decoder, 0x80U | 1U); // Release without a recorded press.

    Decoder numbers;
    auto number_event = [&](std::uint8_t event, char expected, bool down)
    {
        char key = '\0';
        bool pressed = !down;
        assert(numbers.decode(event, &key, &pressed, true));
        assert(pressed == down);
        assert(key == expected);
    };
    // Physical rows are W E R, S D F, Z X C and Mic. A, Q and O
    // carry the remaining dial symbols. M must still open the menu.
    constexpr std::uint8_t keys[] = {9, 8, 7, 19, 18, 17, 29, 28, 27, 34, 20, 10, 2, 23, 15, 11, 21, 33};
    constexpr char dial[] = "1234567890*#+mh\b\n ";
    static_assert(sizeof(keys) == sizeof(dial) - 1);
    for (std::size_t index = 0; index < sizeof(keys); ++index)
    {
        number_event(keys[index], dial[index], true);
        number_event(0x80U | keys[index], dial[index], false);
    }

    // Menus and overlays can take focus before a key is released.
    number_event(9, '1', true);
    number_event(34, '0', true);
    expect_event(numbers, 0x80U | 9U, '1', false);
    expect_event(numbers, 0x80U | 34U, '0', false);
    expect_event(numbers, 19, 's', true);
    number_event(0x80U | 19U, 's', false);
    expect_ignored(numbers, 34); // Unmodified Mic outside number entry.
    expect_ignored(numbers, 0x80U | 34U);

    expect_ignored(numbers, 35); // Shift + W still uses the printed digit.
    number_event(9, '1', true);
    number_event(0x80U | 9U, '1', false);
    expect_ignored(numbers, 32); // Explicit Sym still applies for one key.
    number_event(23, '.', true);
    number_event(0x80U | 23U, '.', false);
    number_event(23, 'm', true);
    number_event(0x80U | 23U, 'm', false);
    expect_event(numbers, 9, 'w', true);
    expect_event(numbers, 0x80U | 9U, 'w', false);
    return 0;
}
