#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace weave::protocol {
enum class Error { None, Short, Overflow, Address, Header, Control, Checksum, Message };
struct Address {
    std::array<char,6> call{};
    std::uint8_t length{}, ssid{};
    bool repeated{};
    bool operator==(const Address&) const = default;
};
bool parse_address(std::string_view text, Address& out);
std::size_t format_address(const Address& address, std::span<char> out);
std::uint16_t fcs(std::span<const std::uint8_t> bytes);
struct Ax25 {
    Address destination{}, source{};
    std::array<Address,8> path{};
    std::uint8_t path_size{};
    std::span<const std::uint8_t> information{};
};
Error decode_ax25(std::span<const std::uint8_t> frame, Ax25& out);
// Caller-owned staging can change on error; publish only on None.
Error decode_ax25_staging(std::span<const std::uint8_t> frame, Ax25& staging);
Error encode_ax25(const Ax25& packet, std::span<std::uint8_t> out, std::size_t& size);
struct Tnc2 {
    std::string_view source{}, destination{}, path{}, information{};
};
// Local-origin RF frame; output belongs in caller PSRAM. No radio/PTT action.
Error encode_rf_frame(const Tnc2& packet,std::span<std::uint8_t> output,std::size_t& size);
Error parse_tnc2(std::string_view line, Tnc2& out);
// Stored/RF packet: strict text header, byte-preserving information field.
// Network line readers continue to use parse_tnc2.
Error parse_tnc2_packet(std::string_view bytes,Tnc2& out);
// CRC-checked RF frame to caller-owned TNC2 views; preserves binary information.
// No CRLF appended. Views expire when storage changes. Storage belongs in PSRAM.
Error ax25_to_tnc2(std::span<const std::uint8_t> frame,std::span<char> storage,Tnc2& out);
// Caller-owned PSRAM decode staging; staging may change on failure.
Error ax25_to_tnc2_staging(std::span<const std::uint8_t>,std::span<char>,Ax25&,Tnc2&);
enum class MessageKind { Text, Ack, Reject, UnsupportedReplyAck };
enum class MessageAudience { Direct, General, Bulletin, GroupBulletin, Announcement };
struct Message {
    std::string_view addressee{}, text{}, id{}, reply_id{};
    MessageKind kind{MessageKind::Text};
    MessageAudience audience{MessageAudience::Direct};
    std::string_view group{};
    char bulletin_id{};
};
Error parse_message(std::string_view information, Message& out,bool group_context=false);
Error encode_message(std::string_view addressee, std::string_view body, std::string_view id,
                     std::span<char> out, std::size_t& size);
enum class LineEvent { None, Ready, Discarded };
// Own this framer in PSRAM on target. Views expire on the next feed call.
class LineFramer {
    std::array<char,510> bytes_{};
    std::size_t length_{};
    bool discarding_{}, cr_{}, completed_{};
public:
    LineEvent feed(std::uint8_t byte);
    std::string_view line() const { return {bytes_.data(),length_}; }
    void reset();
};
enum class Login { Other, Verified, ReadOnly, Invalid };
Login parse_logresp(std::string_view line, std::string_view expected_call);
}
