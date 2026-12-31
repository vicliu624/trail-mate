#pragma once

// Signed removable library. The immutable factory and release trust anchor
// come from the board build. No SD path or SD digest is compiled into it.
#include "chat/infra/meshcore/crypto/ed25519/ed_25519.h"
#include "theme_io.h"
#include "ui/theme/selection.h"
#if defined(ARDUINO_T_LORA_PAGER)
#include "platform/memory/psram_ptr.h"
#include "ui/theme/pager_directory.h"
#endif
#include <memory>
#include <new>

namespace ui::skin::library
{
using store::load;
using store::save;
constexpr unsigned capacity = kPins.profile >= 7 ? 16 : 8;
constexpr unsigned fileBytes = 32 + 256 * capacity;
constexpr const char* root = "/trailmate/packs/themes/";
constexpr Digest zero{};

inline bool same(const Digest& lhs, const Digest& rhs)
{
    return std::memcmp(lhs.bytes, rhs.bytes, 32) == 0;
}

inline unsigned word(const uint8_t* bytes)
{
    return bytes[0] | uint16_t(bytes[1]) << 8;
}

inline unsigned crc(const void* data, unsigned size, unsigned previous = 0)
{
    auto bytes = static_cast<const uint8_t*>(data);
    unsigned value = ~previous;
    while (size--)
    {
        value ^= *bytes++;
        for (unsigned bit = 0; bit < 8; ++bit)
            value = (value >> 1) ^ ((value & 1) ? 0xedb88320u : 0u);
    }
    return ~value;
}

// Canonical text fields have no separators other than dots and hyphens.
// Validate padding before treating a wire field as a C string.
inline bool spelling(const char* text, unsigned width, bool version)
{
    if (!version && ((*text < 'a' || *text > 'z') || !std::strncmp(text, "builtin.", 8))) return false;
    bool start = true;
    unsigned dots = 0;
    for (unsigned i = 0; i < width; ++i)
    {
        const char c = text[i];
        if (!c)
        {
            if (start || (version && dots != 2)) return false;
            while (++i < width)
                if (text[i]) return false;
            return true;
        }
        if (c == '.' || (!version && c == '-'))
        {
            if (start) return false;
            start = true;
            ++dots;
            continue;
        }
        if (!(c >= '0' && c <= '9') && (version || c < 'a' || c > 'z')) return false;
        if (version && start && c == '0' && i + 1 < width && text[i + 1] && text[i + 1] != '.') return false;
        start = false;
    }
    return false;
}

struct State
{
    uint8_t magic[4], version, profile, mode, previous_mode, generation[4];
    Digest current, previous;
    uint8_t pending, failures, reason, unused, checksum[4];

    bool valid() const
    {
        return !std::memcmp(magic, "TMTS", 4) && version == 2 && profile == kPins.profile && mode <= 2 && previous_mode <= 2 &&
               bool(mode) != same(current, zero) && bool(previous_mode) != same(previous, zero) &&
               load(generation) && pending <= 1 && !unused && load(checksum) == crc(this, sizeof(*this) - 4);
    }
};
static_assert(sizeof(State) == 84);

struct Entry
{
    char id[48], version[24];
    Digest archive, layout, assets;
    uint8_t profile[2], flags[2], major[2], minor[2], installed[4], size[4];
    Digest contract;
    uint8_t timestamp[8], generation[4], title[24], checksum[4];

    // Bind the exact immutable id, version, archive, layout and icon index.
    // A CRC-correct catalog rewrite must not redirect an approved selection.
    bool reference(Digest& out) const
    {
        media::Hash hash;
        return hash.add(this, 168) && hash.digest(out);
    }

    bool offered() const { return word(flags) == 3; }

    bool valid(bool browsing = false) const
    {
        return spelling(id, sizeof(id), false) && spelling(version, sizeof(version), true) &&
               !same(archive, zero) && word(profile) == kPins.profile && (word(flags) == 1 || (browsing && offered())) &&
               word(major) == 3 && word(minor) <= (custom_profile(kPins.profile) ? 2u : 1u) &&
               load(installed) && load(installed) <= 768 * 1024 &&
               load(size) && load(size) <= 512 * 1024 && same(contract, kSdkContract) &&
               load(generation) && load(checksum) == crc(this, 252);
    }

    bool directory(char* path, unsigned bytes) const
    {
        const auto* a = archive.bytes;
        const int n = std::snprintf(path, bytes, "%s%s/versions/%s-%02x%02x%02x%02x",
                                    root, id, version, a[0], a[1], a[2], a[3]);
        return n > 0 && unsigned(n) < bytes;
    }
};
static_assert(sizeof(Entry) == 256);

struct Receipt
{
    uint8_t magic[4], version[2], profile[2];
    char id[48], release[24];
    Digest contract;
    uint8_t sizes[4][4];
    Digest hashes[4];
    uint8_t signature[64];

    bool verify(const Entry& entry) const
    {
        return !std::memcmp(magic, "TMRA", 4) && word(version) == 1u + word(entry.minor) && word(profile) == kPins.profile &&
               !std::memcmp(id, entry.id, 48) && !std::memcmp(release, entry.version, 24) &&
               same(contract, kSdkContract) && same(hashes[2], entry.layout) && same(hashes[3], entry.assets) &&
               load(sizes[0]) && load(sizes[0]) <= 4096 && load(sizes[1]) && load(sizes[1]) <= 4096 &&
               load(sizes[2]) >= 80 && load(sizes[2]) <= 32768 && load(sizes[3]) == 1936 &&
               ed25519_verify(signature, reinterpret_cast<const uint8_t*>(this), 256, kReleaseKey.bytes) == 1;
    }
};
static_assert(sizeof(Receipt) == 320);

struct Active
{
    char prefix[120]{};
    Digest assets{};
    Digest layout{};
    bool native = false;
};
inline Active provider{};

inline bool join(char* path, unsigned capacity, const char* dir, const char* name)
{
    const int n = std::snprintf(path, capacity, "%s/%s", dir, name);
    return n > 0 && unsigned(n) < capacity;
}

struct AssetRow
{
    uint8_t id[2], width[2], height[2], stride[2], size[4], checksum[4];
    Digest hash;
};
static_assert(sizeof(AssetRow) == 48);

// The 40 file hashes stay on the card. Streaming the signed TMAI on a
// decoder cache miss avoids reserving a second asset table in RAM.
struct AssetReader
{
    char path[160];
    AssetRow row;
    media::File file;
    media::Hash hash;

    bool verify(const Active& dir, uint32_t session, unsigned wanted, Digest* result, ThemeIO* io = nullptr)
    {
        if (!join(path, sizeof(path), dir.prefix, "assets.index") ||
            !(io ? io->openSd(file, path, 1936) : file.openExact(Root::SD, path, session, 1936))) return false;
        uint8_t header[16];
        if (file.read(header, 16) != 16 || std::memcmp(header, "TMAI", 4) || word(header + 4) != 1 ||
            word(header + 6) != 16 || word(header + 8) != 48 || word(header + 10) != 40 || !hash.add(header, 16)) return false;
        unsigned sum = 0;
        for (unsigned i = 1; i <= 40; ++i)
        {
            const bool tiled = i == 18 && dir.native;
            const auto& pin = kAssets[!tiled][i - 1];
            const unsigned bytes = tiled ? logo::tiles * logo::bytes : 12 + 3u * pin.w * pin.h;
            if (file.read(&row, 48) != 48 || !hash.add(&row, 48) || word(row.id) != i ||
                word(row.width) != pin.w || word(row.height) != pin.h || word(row.stride) != pin.w * 2 ||
                load(row.size) != bytes || (!tiled && bytes > 16384)) return false;
            sum = crc(&row, 48, sum);
            if (!wanted)
            {
                if (tiled)
                {
                    if (!io || io->session() != session || !io->verifyLogo(path, sizeof(path), dir.prefix, row.hash)) return false;
                    continue;
                }
                if (!join(path, sizeof(path), dir.prefix, "assets")) return false;
                auto end = std::strlen(path);
                auto n = std::snprintf(path + end, sizeof(path) - end, "/%u.bin", i);
                if (n <= 0 || unsigned(n) >= sizeof(path) - end) return false;
                if (!io || io->session() != session || !io->verify(Root::SD, path, load(row.size), row.hash)) return false;
            }
            else if (wanted == i && result) *result = row.hash;
        }
        return load(header + 12) == sum && hash.finish(dir.assets) && media::current(session);
    }
};

inline bool asset_hash(uint32_t session, unsigned id, Digest& expected)
{
    std::unique_ptr<AssetReader> reader(new (std::nothrow) AssetReader);
    return id && id <= 40 && reader && reader->verify(provider, session, id, &expected);
}

struct Header
{
    uint8_t magic[4], major[2], minor[2], stride[2], slots[2], count[2], reserved[2], generation[8], body[4], sum[4];
    bool valid() const
    {
        return !std::memcmp(magic, "TMIX", 4) && word(major) == 2 && !word(minor) && word(stride) == 256 &&
               word(slots) == capacity && word(count) <= capacity && !word(reserved) &&
               load(generation) && !load(generation + 4) && load(sum) == crc(this, 28);
    }
};
static_assert(sizeof(Header) == 32);

struct CatalogSource
{
    Header header;
    unsigned slot;
};

// One workspace per boot or explicit library operation. No multi-kilobyte
// automatic directory or expandable container on the UI stack.
class Session
{
  public:
    explicit Session(ThemeIO& io) : io_(io) {}
    State state{};
    Entry selected{};
    unsigned count = 0;
    unsigned position = 0;
#if defined(ARDUINO_T_LORA_PAGER)
    PagerThemeDirectory* directory = nullptr;
#endif

    bool recover()
    {
        for (unsigned i = 0; i < 2; ++i)
        {
            auto result = io_.read(Root::SD, kSelectionFiles[i], &check_, sizeof(check_));
            if (result == Read::Error) return false;
            if (result != Read::Ok || !check_.valid()) continue;
            if (load(check_.generation) == load(state.generation) && std::memcmp(&state, &check_, sizeof(state))) return false;
            if (load(check_.generation) > load(state.generation))
            {
                state = check_;
                slot_ = i;
            }
        }
        return io_.current();
    }

    // Load one selected record while validating every fixed slot. Ignore
    // torn inactive snapshots. Never enumerate directories to guess a version.
    bool find(const Digest* wanted, unsigned ordinal = 0, bool browsing = false, CatalogSource* source = nullptr,
              ThemeScope scope = ThemeScope::All)
    {
        count = position = 0;
        unsigned latest = 0, checksum = 0;
        bool found = false;
#if defined(ARDUINO_T_LORA_PAGER)
        // Never publish a torn newer slot over the last complete directory.
        // The scratch copy only exists during an explicit directory read.
        static_assert(capacity == PagerThemeDirectory::capacity);
        platform::memory::PsramPtr<PagerThemeDirectory> candidate;
        if (directory)
        {
            candidate.reset(platform::memory::createPsram<PagerThemeDirectory>());
            if (!candidate || !browsing) return false;
        }
#endif
        for (unsigned slot = 0; slot < 2; ++slot)
        {
            media::File file;
            Header header;
            if (!io_.openSd(file, kCatalogFiles[slot], fileBytes) ||
                file.read(&header, sizeof(header)) != sizeof(header) || !header.valid()) continue;
            const unsigned gen = load(header.generation);
            if (gen < latest) continue;
            unsigned sum = 0, match = 0, visible = 0;
            bool valid = true;
            for (unsigned i = 0; i < capacity; ++i)
            {
                if (file.read(&entry_, 256) != 256)
                {
                    valid = false;
                    break;
                }
                sum = crc(&entry_, 256, sum);
                if (i >= word(header.count))
                {
                    const auto bytes = reinterpret_cast<const uint8_t*>(&entry_);
                    for (unsigned j = 0; j < 256; ++j)
                        if (bytes[j]) valid = false;
                    continue;
                }
                if (load(entry_.checksum) != crc(&entry_, 252))
                {
                    valid = false;
                    break;
                }
                // A foreign row is never a page, even if it was copied into
                // our namespace. Verify its signed target before exposing any
                // metadata. Boot verifies only the exact saved selection.
                if (!entry_.valid(browsing)) continue;
                if (browsing && scope != ThemeScope::All && entry_.offered() != (scope == ThemeScope::Uninstalled)) continue;
                if (browsing && !read_receipt(entry_)) continue;
                ++visible;
                Digest key;
#if defined(ARDUINO_T_LORA_PAGER)
                if ((candidate || wanted) && !entry_.reference(key)) return false;
                if (candidate)
                {
                    auto& row = candidate->rows[visible - 1];
                    std::memcpy(row.id, entry_.id, sizeof(row.id));
                    std::memcpy(row.version, entry_.version, sizeof(row.version));
                    std::memcpy(row.reference, key.bytes, sizeof(row.reference));
                    row.selected = state.mode && same(key, state.current);
                }
#else
                if (wanted && !entry_.reference(key)) return false;
#endif
                if (wanted ? same(key, *wanted) : visible - 1 == ordinal)
                {
                    if (match)
                    {
                        valid = false;
                        break;
                    }
                    match = visible;
                    candidate_ = entry_;
                }
            }
            if (!valid || sum != load(header.body)) continue;
            if (gen == latest && checksum != load(header.sum)) return false;
            latest = gen;
            checksum = load(header.sum);
            if (source) *source = {header, slot};
#if defined(ARDUINO_T_LORA_PAGER)
            if (candidate)
            {
                directory->count = visible;
                std::memcpy(directory->rows, candidate->rows, sizeof(candidate->rows[0]) * visible);
            }
#endif
            count = visible;
            position = match ? match - 1 : 0;
            found = match != 0;
            if (found) selected = candidate_;
        }
        return found && !io_.busy() && io_.current();
    }

    bool read_receipt(const Entry& item)
    {
        auto& dir = next_;
        return item.directory(dir.prefix, sizeof(dir.prefix)) && path("release.bin") &&
               io_.read(Root::SD, path_, &proof_, sizeof(proof_)) == Read::Ok && proof_.verify(item);
    }

    // Call after find() with the selected row's reference. Restoring factory
    // clears both pins. A mounted release stays protected until restart.
    bool protected_release(const Digest& chosen)
    {
        return same(state.current, chosen) || same(state.previous, chosen) ||
               !selected.directory(path_, sizeof(path_)) || !std::strcmp(provider.prefix, path_);
    }

    bool change_installation(const Digest& chosen, bool installed);

    bool verify(Record& record, LayoutDirectory* layouts, bool alternate)
    {
        auto& dir = next_;
        if (!read_receipt(selected)) return false;
        if (!path("package.ini") || !io_.verify(Root::SD, path_, load(proof_.sizes[0]), proof_.hashes[0]) ||
            !path("theme.ini") || !io_.verify(Root::SD, path_, load(proof_.sizes[1]), proof_.hashes[1])) return false;
        dir.assets = proof_.hashes[3];
        dir.layout = proof_.hashes[2];
        if (!path("theme.tmb")) return false;
        const FilePin pin{path_, load(proof_.sizes[2]), dir.layout};
        if (!io_.readTheme(Root::SD, pin, kPins.profile, record, layouts, alternate) ||
            record.version != 2u + word(selected.minor) || !io_.current()) return false;
        dir.native = !record.console;
        {
            std::unique_ptr<AssetReader> reader(new (std::nothrow) AssetReader);
            if (!reader || !reader->verify(dir, io_.session(), 0, nullptr, &io_)) return false;
        }
        return io_.current();
    }

    bool write(uint8_t mode, const Digest& current, uint8_t previous_mode, const Digest& previous, bool pending, unsigned failure = 0)
    {
        if (io_.busy() || load(state.generation) == UINT32_MAX) return false;
        State& next = check_;
        next = {{'T', 'M', 'T', 'S'}, 2, kPins.profile, mode, previous_mode, {}, current, previous, uint8_t(pending), uint8_t(failure ? state.failures + (state.failures != 255) : 0), uint8_t(failure), 0, {}};
        save(next.generation, load(state.generation) + 1);
        save(next.checksum, crc(&next, 80));
        const char* target = kSelectionFiles[slot_ ^ 1u];
        State readback;
        const bool written = io_.write(Root::SD, target, &next, sizeof(next));
        if (!written && io_.busy()) return false;
        if (!written ||
            io_.read(Root::SD, target, &readback, sizeof(readback)) != Read::Ok ||
            std::memcmp(&readback, &next, sizeof(next)))
        {
            // A failed flush may still have written a complete higher
            // generation. Retire only that slot and only on the same card.
            constexpr uint8_t invalid = 0;
            if (io_.current()) io_.write(Root::SD, target, &invalid, 1);
            return false;
        }
        state = next;
        slot_ ^= 1;
        return true;
    }

    bool schedule(uint8_t mode)
    {
        if (!mode) return write(0, zero, 0, zero, false);
        Record scratch;
        if (mode > 2 || selected.offered() || !verify(scratch, nullptr, mode == 2)) return false;
        const bool pending = state.pending != 0;
        Digest key;
        return selected.reference(key) && write(mode, key, pending ? state.previous_mode : state.mode,
                                                pending ? state.previous : state.current, true);
    }

    Choice restore(Record& record, LayoutDirectory& layouts, bool& alternate)
    {
        if (!recover() || !state.mode) return Choice::Default;
        const auto load_release = [&](const Digest& digest, unsigned mode)
        {
            return find(&digest) && verify(record, &layouts, mode == 2);
        };
        if (load_release(state.current, state.mode))
        {
            const bool grid = state.mode == 2;
            if (!state.pending || write(state.mode, state.current, state.previous_mode, state.previous, false))
            {
                provider = next_;
                alternate = grid;
                return Choice::Term;
            }
        }
        // Contention is inconclusive. Fall back to FFat for this boot only,
        // keeping the selection and rollback slots for the next startup.
        if (!io_.busy() && state.previous_mode && load_release(state.previous, state.previous_mode))
        {
            alternate = state.previous_mode == 2;
            provider = next_;
            write(state.previous_mode, state.previous, 0, zero, false, 1);
            return Choice::Term;
        }
        if (!io_.busy()) write(0, zero, 0, zero, false, 2);
        alternate = false;
        // A late SD read can fail after some layout words have been copied.
        return io_.readTheme(Root::FFat, kPins.factory.theme_tmb, kPins.profile, record, &layouts, false) ? Choice::Default : Choice::Rescue;
    }

  private:
    bool path(const char* name) { return join(path_, sizeof(path_), next_.prefix, name); }
    ThemeIO& io_;
    uint8_t slot_ = 1;
    State check_{};
    Entry entry_, candidate_;
    Receipt proof_;
    Active next_;
    char path_[160];
};

inline Choice restore(ThemeIO& io, Record& record, LayoutDirectory& layouts, bool& alternate)
{
    if (!io.current()) return Choice::Default;
    std::unique_ptr<Session> session(new (std::nothrow) Session(io));
    return session ? session->restore(record, layouts, alternate) : Choice::Default;
}

inline bool select(ThemeIO& io, unsigned mode, const Digest* chosen = nullptr)
{
    std::unique_ptr<Session> session(new (std::nothrow) Session(io));
    if (!session || !session->recover()) return false;
    if (mode)
    {
        if (!session->find(chosen ? chosen : session->state.mode ? &session->state.current
                                                                 : nullptr)) return false;
    }
    return session->schedule(mode);
}
} // namespace ui::skin::library

#include "theme_offers.h"
