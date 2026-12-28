#pragma once

// Included by theme_library.h. A staged, signed SD release can change
// installation state without copying its payload or modifying selection.
namespace ui::skin::library
{
inline bool catalog_target(ThemeIO& io, const CatalogSource& source)
{
    const char* path = kCatalogFiles[source.slot ^ 1u];
    uint8_t marker = 1;
    const auto status = io.read(Root::SD, path, &marker, 1);
    if (status == Read::Missing) return true;
    if (status == Read::Ok) return marker == 0;
    if (status != Read::Invalid || !io.current()) return false;

    // Never truncate an unknown file or a newer snapshot. A recognizable
    // short inactive snapshot can be retried after a power interruption.
    media::sd::SdRuntimeFile file;
    Header old;
    if (!file.open(path, "rb", io.session())) return false;
    const auto bytes = file.size();
    const bool valid = bytes <= fileBytes && bytes >= sizeof(old) &&
                       file.read(&old, sizeof(old)) == sizeof(old) && old.valid();
    file.close();
    if (!valid || !io.current()) return false;
    const auto generation = load(source.header.generation);
    if (bytes < fileBytes) return load(old.generation) <= generation + 1;
    return load(old.generation) < generation || !std::memcmp(&old, &source.header, sizeof(old));
}

inline bool Session::change_installation(const Digest& chosen, bool installed)
{
    CatalogSource source;
    Record scratch;
    if (!recover() || !find(&chosen, 0, true, &source) || selected.offered() != installed ||
        protected_release(chosen) || load(source.header.generation) == UINT32_MAX ||
        !verify(scratch, nullptr, false) || !catalog_target(io_, source)) return false;

    // Re-read the exact selected snapshot after verifying all signed files.
    // Reuse the two Session rows for both passes and readback. Even a 16-row
    // catalog never needs a second directory in RAM.
    media::File file;
    Header header;
    if (!io_.openSd(file, kCatalogFiles[source.slot], fileBytes) ||
        file.read(&header, sizeof(header)) != sizeof(header) ||
        std::memcmp(&header, &source.header, sizeof(header))) return false;
    const unsigned generation = load(header.generation) + 1;
    unsigned original = 0, updated = 0, matches = 0;
    auto next = [&](unsigned i) -> const Entry*
    {
        if (file.read(&entry_, sizeof(entry_)) != sizeof(entry_)) return nullptr;
        original = crc(&entry_, sizeof(entry_), original);
        if (i < word(header.count) && !std::memcmp(&entry_, &selected, sizeof(entry_)))
        {
            ++matches;
            entry_.flags[0] = installed ? 1 : 3;
            save(entry_.generation, generation);
            save(entry_.checksum, crc(&entry_, 252));
        }
        updated = crc(&entry_, sizeof(entry_), updated);
        if (i + 1 == capacity && (original != load(source.header.body) || matches != 1)) return nullptr;
        return &entry_;
    };
    for (unsigned i = 0; i < capacity; ++i)
        if (!next(i)) return false;
    save(header.generation, generation);
    save(header.body, updated);
    save(header.sum, crc(&header, 28));
    if (!file.seek(sizeof(header))) return false;
    original = updated = matches = 0;
    const unsigned target = source.slot ^ 1u;
    const bool written = io_.writeCatalog(target, &header, next);
    const auto confirmed = [&]()
    {
        if (updated != load(header.body) || !file.seek(sizeof(header))) return false;
        media::File check;
        Header result;
        if (!io_.openSd(check, kCatalogFiles[target], fileBytes) ||
            check.read(&result, sizeof(result)) != sizeof(result) ||
            std::memcmp(&result, &header, sizeof(header))) return false;
        original = updated = matches = 0;
        for (unsigned i = 0; i < capacity; ++i)
        {
            if (!next(i) || check.read(&candidate_, sizeof(candidate_)) != sizeof(candidate_) ||
                std::memcmp(&candidate_, &entry_, sizeof(entry_))) return false;
        }
        return !io_.busy() && io_.current();
    };
    if (written && confirmed()) return true;
    // A failed flush can leave a complete higher generation. Retire only
    // the target of this attempt, and only while the same card is owned.
    if (!io_.busy() && io_.current()) io_.writeCatalog(target, nullptr, next);
    return false;
}

inline bool set_installed(ThemeIO& io, const Digest& chosen, bool installed)
{
    std::unique_ptr<Session> session(new (std::nothrow) Session(io));
    return session && session->change_installation(chosen, installed);
}
} // namespace ui::skin::library
