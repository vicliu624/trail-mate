#include "prepared_capture.h"
#include "chat/linux_reticulum_links.h"
#include "prepared_symbol.h"
#include <mutex>
#include <sstream>
using Links = trailmate::linux_app::LinuxReticulumLinks;
using Buffer = chat::lxmf::runtime::ResourcePayloadBuffer;
using Span = chat::lxmf::ByteSpan;
namespace
{
std::mutex mutex;
unsigned calls = 0;
bool succeeded = false;
std::string selected = "-", prepared = "-", message = "-", encrypted = "-", transient_id = "-";
std::string hex(const uint8_t* bytes, size_t size)
{
    const char* digits = "0123456789abcdef";
    std::string value(size * 2, '0');
    for (size_t i = 0; i < size; ++i)
    {
        value[2 * i] = digits[bytes[i] >> 4];
        value[2 * i + 1] = digits[bytes[i] & 15];
    }
    return value;
}
} // namespace
extern "C" bool actualPrepared(const Links*, const uint8_t*, const uint8_t*, Span, const uint8_t*, Buffer&, uint8_t*, const uint8_t*) asm("__real_" PREPARED_SYMBOL);
extern "C" bool observedPrepared(const Links*, const uint8_t*, const uint8_t*, Span, const uint8_t*, Buffer&, uint8_t*, const uint8_t*) asm("__wrap_" PREPARED_SYMBOL);
extern "C" bool observedPrepared(const Links* links, const uint8_t* destination, const uint8_t* key, Span envelope,
                                 const uint8_t* hash, Buffer& output, uint8_t* transient, const uint8_t* ratchet)
{
    const bool ok = actualPrepared(links, destination, key, envelope, hash, output, transient, ratchet);
    std::lock_guard<std::mutex> lock(mutex);
    ++calls;
    succeeded = ok;
    selected = ratchet ? hex(ratchet, 32) : "-";
    prepared = hex(envelope.data, envelope.size);
    message = hex(hash, 32);
    encrypted = ok ? hex(output.data(), output.size()) : "-";
    transient_id = ok ? hex(transient, 32) : "-";
    return ok;
}
std::string preparedCapture()
{
    std::lock_guard<std::mutex> lock(mutex);
    std::ostringstream output;
    output << "TAP " << calls << ' ' << succeeded << ' ' << selected << ' ' << prepared << ' ' << message << ' ' << encrypted << ' ' << transient_id;
    return output.str();
}
void clearPreparedCapture()
{
    std::lock_guard<std::mutex> lock(mutex);
    calls = 0;
    succeeded = false;
    selected = prepared = message = encrypted = transient_id = "-";
}
