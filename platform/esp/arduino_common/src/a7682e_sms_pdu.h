#pragma once

#include <cstddef>
#include <cstdint>

namespace platform::ui::a7682e::pdu
{
namespace detail
{

// 3GPP TS 23.038, sections 6.2.1 and 6.2.1.1. Index 0x1B starts an escape.
inline constexpr char16_t kAlphabet[] =
    u"@\u00a3$\u00a5\u00e8\u00e9\u00f9\u00ec\u00f2\u00c7\n\u00d8\u00f8\r\u00c5\u00e5"
    u"\u0394_\u03a6\u0393\u039b\u03a9\u03a0\u03a8\u03a3\u0398\u039e\033\u00c6\u00e6\u00df\u00c9"
    u" !\"#\u00a4%&'()*+,-./0123456789:;<=>?"
    u"\u00a1ABCDEFGHIJKLMNOPQRSTUVWXYZ\u00c4\u00d6\u00d1\u00dc\u00a7"
    u"\u00bfabcdefghijklmnopqrstuvwxyz\u00e4\u00f6\u00f1\u00fc\u00e0";
static_assert(sizeof(kAlphabet) / sizeof(kAlphabet[0]) == 129);

inline constexpr struct Extension
{
    uint8_t code;
    char16_t character;
} kExtensions[] = {
    {0x0A, '\f'}, {0x14, '^'}, {0x28, '{'}, {0x29, '}'}, {0x2F, '\\'}, {0x3C, '['}, {0x3D, '~'}, {0x3E, ']'}, {0x40, '|'}, {0x65, 0x20AC}};

inline int gsm_code(uint16_t character)
{
    for (int i = 0; i < 128; ++i)
        if (i != 0x1B && kAlphabet[i] == character) return i;
    for (const auto& entry : kExtensions)
        if (entry.character == character) return 0x100 | entry.code;
    return -1;
}

inline bool valid_ucs2(uint16_t value)
{
    return (value < 0xD800 || value > 0xDFFF) && value < 0xFFFE;
}

// A single UCS-2 code unit is the largest character supported on the wire.
inline uint16_t next_character(const char*& text)
{
    const auto lead = static_cast<uint8_t>(*text++);
    if (lead < 0x80) return lead;
    if (lead < 0xC2 || lead >= 0xF0) return 0;
    const auto second = static_cast<uint8_t>(*text++);
    if ((second & 0xC0) != 0x80) return 0;
    if (lead < 0xE0) return ((lead & 31) << 6) | (second & 63);
    const auto third = static_cast<uint8_t>(*text++);
    if ((third & 0xC0) != 0x80) return 0;
    const uint16_t value = ((lead & 15) << 12) | ((second & 63) << 6) | (third & 63);
    return value >= 0x800 && valid_ucs2(value) ? value : 0;
}

struct HexWriter
{
    char* out;
    unsigned pending = 0;
    unsigned bits = 0;

    void octet(unsigned value)
    {
        static constexpr char digits[] = "0123456789ABCDEF";
        *out++ = digits[(value >> 4) & 15];
        *out++ = digits[value & 15];
    }

    void septet(unsigned value)
    {
        pending |= (value & 0x7F) << bits;
        bits += 7;
        if (bits >= 8)
        {
            octet(pending);
            pending >>= 8;
            bits -= 8;
        }
    }
};

inline int nibble(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

// Index the validated ASCII hex in octets, without a second PDU buffer.
struct HexView
{
    const char* text;

    uint8_t operator[](size_t index) const
    {
        return static_cast<uint8_t>((nibble(text[2 * index]) << 4) | nibble(text[2 * index + 1]));
    }
};

struct TextWriter
{
    char* out;
    size_t remaining;

    bool append(uint16_t value)
    {
        if (!valid_ucs2(value)) return false;
        if (value < 32 || (value >= 127 && value <= 159) || value == 0x2028 || value == 0x2029)
            value = ' ';
        const size_t width = value < 0x80 ? 1 : (value < 0x800 ? 2 : 3);
        if (remaining <= width) return false;
        remaining -= width;
        if (width == 3)
        {
            *out++ = static_cast<char>(0xE0 | (value >> 12));
            *out++ = static_cast<char>(0x80 | ((value >> 6) & 63));
        }
        if (width == 2) *out++ = static_cast<char>(0xC0 | (value >> 6));
        *out++ = static_cast<char>(width == 1 ? value : 0x80 | (value & 63));
        *out = '\0';
        return true;
    }
};

inline bool unpack_gsm(HexView data, size_t start, size_t first_septet, size_t count, TextWriter& text)
{
    bool escaped = false;
    for (size_t i = first_septet; i < count; ++i)
    {
        const size_t index = start + i * 7 / 8;
        const unsigned shift = i * 7 % 8;
        unsigned code = data[index] >> shift;
        if (shift > 1) code |= data[index + 1] << (8 - shift);
        code &= 0x7F;
        if (escaped)
        {
            uint16_t character = 0;
            for (const auto& entry : kExtensions)
                if (entry.code == code) character = entry.character;
            if (character == 0 || !text.append(character)) return false;
            escaped = false;
        }
        else if (code == 0x1B)
            escaped = true;
        else if (!text.append(kAlphabet[code]))
            return false;
    }
    return !escaped;
}

inline bool read_sender(HexView data, size_t start, size_t digits, uint8_t type, TextWriter& sender)
{
    if (!(type & 0x80)) return false;
    const unsigned ton = (type >> 4) & 7;
    if (ton == 5)
    {
        // An alphanumeric address length counts useful semi-octets.
        const size_t septets = digits * 4 / 7;
        return (septets * 7 + 3) / 4 == digits && unpack_gsm(data, start, 0, septets, sender);
    }
    if (ton == 1 && !sender.append('+')) return false;
    for (size_t i = 0; i < digits; ++i)
    {
        const unsigned digit = (data[start + i / 2] >> (i % 2 * 4)) & 15;
        if (digit == 15 || !sender.append("0123456789*#abc"[digit])) return false;
    }
    return digits % 2 == 0 || (data[start + digits / 2] >> 4) == 15;
}

inline bool valid_header(HexView data, size_t start, size_t end)
{
    while (start < end)
    {
        if (end - start < 2) return false;
        const uint8_t id = data[start++];
        const uint8_t length = data[start++];
        if (length > end - start) return false;
        // Reject national language overrides instead of displaying the wrong alphabet.
        if (id == 0x24 || id == 0x25) return false;
        if (id == 0 || id == 8)
        {
            if (length != (id == 0 ? 3 : 4)) return false;
            const uint8_t total = data[start + length - 2];
            const uint8_t part = data[start + length - 1];
            if (part == 0 || part > total) return false;
        }
        start += length;
    }
    return true;
}

inline bool read_deliver(HexView data, size_t bytes, TextWriter& sender, TextWriter& body)
{
    if (bytes == 0) return false;
    // SMSC length includes its type octet. TPDU starts with flags, OA length and type.
    const size_t tpdu = 1U + data[0];
    if (tpdu > 12 || tpdu + 3 > bytes) return false;
    if (tpdu != 1 && (tpdu == 2 || !(data[1] & 0x80))) return false;
    const uint8_t flags = data[tpdu];
    const size_t digits = data[tpdu + 1];
    if ((flags & 3) != 0 || digits == 0 || digits > 20) return false;
    const size_t pid = tpdu + 3 + (digits + 1) / 2;
    const size_t start = pid + 10; // PID, DCS, 7-octet timestamp, UDL
    if (start >= bytes || !read_sender(data, tpdu + 3, digits, data[tpdu + 2], sender)) return false;

    // General and automatic deletion groups, message waiting, and class-coded GSM.
    // Compressed data, 8-bit binary and reserved alphabets are unsupported.
    const uint8_t dcs = data[pid + 1];
    const bool general = (dcs & 0xA0) == 0;
    const bool ucs2 = (general && (dcs & 0x0C) == 8) || (dcs & 0xF0) == 0xE0;
    const bool gsm = (general && (dcs & 0x0C) == 0) || (dcs & 0xE0) == 0xC0 || (dcs & 0xFC) == 0xF0;
    if (!ucs2 && !gsm) return false;
    const size_t length = data[start - 1];
    const size_t octets = ucs2 ? length : (length * 7 + 7) / 8;
    if (octets > 140 || octets != bytes - start) return false;

    size_t header = 0;
    if (flags & 0x40)
    {
        header = 1U + data[start];
        if (header >= octets || !valid_header(data, start + 1, start + header)) return false;
    }
    if (gsm)
    {
        // TS 23.040 section 9.2.3.24 pads the UDH up to a septet boundary.
        const size_t skip = (header * 8 + 6) / 7;
        return skip < length && unpack_gsm(data, start, skip, length, body);
    }
    if ((octets - header) % 2 != 0) return false;
    for (size_t i = start + header; i < bytes; i += 2)
        if (!body.append((data[i] << 8) | data[i + 1])) return false;
    return true;
}

inline unsigned address_digits(const char* number)
{
    if (!number) return 0;
    if (*number == '+') ++number;
    unsigned digits = 0;
    while (number[digits])
    {
        if (digits >= 20 || number[digits] < '0' || number[digits] > '9') return 0;
        ++digits;
    }
    return digits;
}

inline void write_address(HexWriter& writer, const char* number, unsigned digits)
{
    const bool international = *number == '+';
    if (international) ++number;
    writer.octet(international ? 0x91 : 0x81);
    for (unsigned i = 0; i < digits; i += 2)
    {
        const unsigned high = i + 1 == digits ? 15 : number[i + 1] - '0';
        writer.octet((high << 4) | (number[i] - '0'));
    }
}

} // namespace detail

// Return the AT+CMGS length in octets, excluding the SMSC field.
// The two passes keep all payload storage in the caller's output buffer.
inline size_t encode_submit(const char* recipient, const char* body, char* hex, size_t capacity, const char* smsc = nullptr)
{
    if (!hex || !capacity) return 0;
    hex[0] = '\0';
    const unsigned digits = detail::address_digits(recipient);
    const unsigned center_digits = detail::address_digits(smsc);
    if (!body || !*body || !digits || (smsc && *smsc && !center_digits)) return 0;

    bool gsm = true;
    size_t septets = 0;
    size_t characters = 0;
    for (const char* text = body; *text;)
    {
        const uint16_t value = detail::next_character(text);
        if (value < 32 && value != '\n' && value != '\r' && value != '\f') return 0;
        if (value >= 0x7F && value < 0xA0) return 0;
        const int code = detail::gsm_code(value);
        if (code < 0) gsm = false;
        septets += code > 127 ? 2 : 1;
        ++characters;
        if (gsm ? septets > 160 : characters > 70) return 0;
    }
    const size_t octets = gsm ? (septets * 7 + 7) / 8 : characters * 2;
    const size_t tpdu = 7 + (digits + 1) / 2 + octets;
    // Unlike the destination length, the SMSC length counts whole octets
    // including the type-of-address. Zero selects the modem default.
    const unsigned center_octets = center_digits ? 1 + (center_digits + 1) / 2 : 0;
    if (capacity <= (tpdu + 1 + center_octets) * 2) return 0;

    detail::HexWriter writer{hex};
    writer.octet(center_octets);
    if (center_digits) detail::write_address(writer, smsc, center_digits);
    writer.octet(1); // SMS-SUBMIT, no validity period
    writer.octet(0); // modem assigns message reference
    writer.octet(digits);
    detail::write_address(writer, recipient, digits);
    writer.octet(0); // PID
    writer.octet(gsm ? 0 : 8);
    writer.octet(static_cast<unsigned>(gsm ? septets : octets));
    while (*body)
    {
        const uint16_t value = detail::next_character(body);
        if (gsm)
        {
            const int code = detail::gsm_code(value);
            if (code > 127) writer.septet(0x1B);
            writer.septet(code);
        }
        else
        {
            writer.octet(value >> 8);
            writer.octet(value);
        }
    }
    if (writer.bits) writer.octet(writer.pending);
    *writer.out = '\0';
    return tpdu;
}

// Decode one complete SMS-DELIVER PDU. Concatenated segments remain independent.
inline bool decode_deliver(const char* hex, char* sender, size_t sender_capacity, char* body, size_t body_capacity)
{
    if (!sender || !sender_capacity || !body || !body_capacity) return false;
    sender[0] = body[0] = '\0';
    if (!hex) return false;
    size_t length = 0;
    while (hex[length])
    {
        if (length >= 2 * 175 || detail::nibble(hex[length]) < 0) return false;
        ++length;
    }
    detail::TextWriter from{sender, sender_capacity};
    detail::TextWriter message{body, body_capacity};
    if (length % 2 == 0 && detail::read_deliver({hex}, length / 2, from, message))
        return true;
    sender[0] = body[0] = '\0';
    return false;
}

} // namespace platform::ui::a7682e::pdu
