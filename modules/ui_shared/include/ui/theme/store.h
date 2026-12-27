#pragma once

#include "ui/theme/layout_reader.h"

#include <cstddef>
#include <cstring>

namespace ui::skin
{

enum class Root : uint8_t
{
    FFat,
    SD
};
enum class Choice : uint8_t
{
    Rescue,
    Default,
    Term
};
enum class Read : uint8_t
{
    Ok,
    Missing,
    Invalid, // known length mismatch
    Error    // unknown state, e.g. lost media or transient I/O failure
};

struct Digest
{
    uint8_t bytes[32];
};

struct FilePin
{
    const char* path;
    uint32_t size;
    Digest hash;
};

struct BundlePins
{
    FilePin package_ini, theme_ini, assets_index, theme_tmb;
};

// Stored in flash. An offline build accepts exactly one factory and one Term
// revision for its own board. No filenames or lengths come from the card.
struct Pins
{
    uint8_t profile;
    FilePin factory_header;
    BundlePins factory;
    Digest index;
    BundlePins term;
};

namespace store
{

inline constexpr const char* kState[] = {
    "/trailmate/packs/index/theme-state.a",
    "/trailmate/packs/index/theme-state.b",
};

// Only committed choices exist in this two-bundle ABI. The TMIX digest pins
// ID, version, profile, archive and payload in one field. Old revisions cannot
// silently activate a replacement. All multi-byte integers are little-endian.
struct State
{
    uint8_t magic[4];
    uint8_t version, profile, current, previous;
    uint8_t generation[4];
    Digest index;
    uint8_t crc[4];
};
static_assert(sizeof(State) == 48, "TMTS wire layout");

inline uint32_t load(const uint8_t* bytes)
{
    return bytes[0] | (uint32_t(bytes[1]) << 8) | (uint32_t(bytes[2]) << 16) | (uint32_t(bytes[3]) << 24);
}

inline void save(uint8_t* bytes, uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i)
        bytes[i] = static_cast<uint8_t>(value >> (8 * i));
}

inline uint32_t checksum(const State& state)
{
    const auto* bytes = reinterpret_cast<const uint8_t*>(&state);
    uint32_t crc = ~0u;
    for (std::size_t i = 0; i < offsetof(State, crc); ++i)
    {
        crc ^= bytes[i];
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320u : 0u);
    }
    return ~crc;
}

struct Snapshot
{
    uint32_t generation = 0;
    uint8_t slot = 1;
    bool term = false;
    bool alternate = false;
};

template <class IO>
bool recover(IO& io, const Pins& pins, Snapshot& latest)
{
    State state;
    for (uint8_t slot = 0; slot < 2; ++slot)
    {
        const Read result = io.read(Root::SD, kState[slot], &state, sizeof(state));
        if (result == Read::Error)
            return false; // Do not overwrite a possibly newer valid slot.
        if (result != Read::Ok || std::memcmp(state.magic, "TMTS", 4) || state.version != 1 ||
            state.profile != pins.profile || state.current > 2 || state.previous > 2 ||
            std::memcmp(&state.index, &pins.index, sizeof(Digest)) || load(state.crc) != checksum(state))
            continue;
        const auto generation = load(state.generation);
        if (generation && generation == latest.generation &&
            (latest.term != bool(state.current) || latest.alternate != (state.current == 2)))
            return false;
        if (generation > latest.generation)
            latest = {generation, slot, bool(state.current), state.current == 2};
    }
    return true;
}

template <class IO>
bool bundle(IO& io, const Pins& pins, bool term, Record& out, LayoutDirectory* layouts = nullptr, bool alternate = false)
{
    const Root root = term ? Root::SD : Root::FFat;
    const auto& files = term ? pins.term : pins.factory;
    const auto verify = [&](const FilePin& file)
    {
        return io.verify(root, file.path, file.size, file.hash);
    };
    if (term)
    {
        if (!io.verify(root, "/trailmate/packs/index/theme-index.a", 288, pins.index) &&
            !io.verify(root, "/trailmate/packs/index/theme-index.b", 288, pins.index))
            return false;
    }
    else if (pins.factory_header.size != 256 || !verify(pins.factory_header))
        return false;

    // Verify the actual bytes that enter the renderer, not a prior open.
    const FilePin& record = files.theme_tmb;
    return record.size >= sizeof(out) && files.assets_index.size == 1936 &&
           files.package_ini.size && files.package_ini.size <= 4096 &&
           files.theme_ini.size && files.theme_ini.size <= 4096 &&
           verify(files.package_ini) && verify(files.theme_ini) &&
           verify(files.assets_index) &&
           io.readTheme(root, record, pins.profile, out, layouts, alternate);
}

} // namespace store

// IO owns one stable media session per call. read and verify enforce exact
// length. verify streams SHA-256 and validates the assets referenced by TMAI.
template <class IO>
Choice boot(IO& io, const Pins& pins, Record& out, LayoutDirectory* layouts = nullptr, bool* alternate = nullptr)
{
    if (alternate) *alternate = false;
    if (!store::bundle(io, pins, false, out, layouts))
    {
        out = {};
        return Choice::Rescue;
    }
    store::Snapshot current;
    Record candidate;
    if (store::recover(io, pins, current) && current.term)
    {
        if (store::bundle(io, pins, true, candidate, layouts, current.alternate))
        {
            out = candidate;
            if (alternate) *alternate = current.alternate;
            return Choice::Term;
        }
        // Only the LVGL owner can enter here. Never publish a partially
        // populated directory if the card failed halfway through its read.
        if (layouts && !io.readTheme(Root::FFat, pins.factory.theme_tmb, pins.profile, out, layouts, false))
        {
            out = {};
            return Choice::Rescue;
        }
    }
    return Choice::Default;
}

// Explicit next-boot selection. Restore is independent of Term availability.
// write truncates, writes exactly, flushes and closes. No writes to FFat.
template <class IO>
bool select(IO& io, const Pins& pins, bool term, bool alternate = false)
{
    if (!term && alternate) return false;
    store::Snapshot current;
    if (!store::recover(io, pins, current))
        return false;
    {
        Record scratch;
        if (!store::bundle(io, pins, false, scratch) || (term && !store::bundle(io, pins, true, scratch)))
            return false;
    }
    if (current.term == term && current.alternate == alternate)
        return true;
    if (current.generation == UINT32_MAX)
        return false;

    store::State next{{'T', 'M', 'T', 'S'}, 1, pins.profile, uint8_t(term + alternate), uint8_t(current.term + current.alternate), {}, pins.index, {}};
    store::save(next.generation, current.generation + 1);
    store::save(next.crc, store::checksum(next));
    const char* path = store::kState[current.slot ^ 1u];
    store::State check;
    if (io.write(Root::SD, path, &next, sizeof(next)) &&
        io.read(Root::SD, path, &check, sizeof(check)) == Read::Ok &&
        !std::memcmp(&next, &check, sizeof(next)))
        return true;

    // Best effort quarantine on failed flush or readback. If media is gone,
    // boot accepts only complete CRC-valid choices. Never touch the old slot.
    constexpr uint8_t invalid = 0;
    io.write(Root::SD, path, &invalid, 1);
    return false;
}

} // namespace ui::skin
