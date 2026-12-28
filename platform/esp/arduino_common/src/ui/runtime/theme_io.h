#pragma once

#include "ui/theme/packed_assets.h"

// clang-format off
#include "ui/theme/store.h"
#include <theme_pair.h>
// clang-format on

#include "platform/esp/arduino_common/storage/sd_card_runtime.h"
#if defined(ARDUINO)
#include "ui/support/lvgl_fs_utils.h"
#else
#include "platform/esp/idf_common/flash_storage_runtime.h"
#endif

#include <cstdio>
#include <fcntl.h>
#include <mbedtls/sha256.h>
#include <mbedtls/version.h>
#include <optional>
#include <unistd.h>

namespace ui::skin
{
namespace media
{
namespace sd = ::platform::esp::arduino_common::storage;

inline bool current(uint32_t session)
{
    return sd::sd_card_ready() && !sd::sd_external_block_owner_active() &&
           session == sd::sd_media_session();
}

class File
{
  public:
    File() = default;
    File(const File&) = delete;
    File& operator=(const File&) = delete;

    ~File()
    {
        close();
    }

    void close()
    {
        card_.reset();
        if (fd_ >= 0)
        {
            ::close(fd_);
            fd_ = -1;
        }
        size_ = position_ = 0;
    }

    bool openExact(Root root, const char* path, uint32_t session, unsigned bytes, bool* busy = nullptr)
    {
        close();
        busy_ = busy;
        if (root == Root::SD)
        {
            if (!current(session))
            {
                if (busy_) *busy_ = true;
                return false;
            }
            session_ = session;
            card_.emplace();
            if (!card_->open(path, "rb", session_) || card_->size() != bytes ||
                !current(session_))
            {
                if (busy_ && (card_->read_busy() || !card_->has_backing_storage() || !current(session_))) *busy_ = true;
                close();
                return false;
            }
        }
        else
        {
            char full[96];
            const int n = std::snprintf(full, sizeof(full), "/fs%s", path);
            if (n <= 0 || unsigned(n) >= sizeof(full)) return false;
            fd_ = ::open(full, O_RDONLY);
            if (fd_ < 0 || ::lseek(fd_, 0, SEEK_END) != static_cast<off_t>(bytes) ||
                ::lseek(fd_, 0, SEEK_SET) != 0)
            {
                close();
                return false;
            }
        }
        size_ = bytes;
        return true;
    }

    unsigned read(void* data, unsigned bytes)
    {
        if (!data || !bytes || position_ >= size_) return 0;
        if (bytes > size_ - position_) bytes = size_ - position_;
        if (card_ && !current(session_))
        {
            if (busy_) *busy_ = true;
            return 0;
        }
        const int count = card_ ? card_->read(data, bytes) : ::read(fd_, data, bytes);
        // A later SD slice can lose the bus after a positive partial read.
        // Record that status before another operation clears read_busy().
        if (card_ && (!current(session_) || (busy_ && (card_->read_busy() || count < 0))))
        {
            if (busy_) *busy_ = true;
            return 0;
        }
        if (count <= 0 || unsigned(count) > bytes) return 0;
        position_ += unsigned(count);
        return unsigned(count);
    }

    bool seek(unsigned offset)
    {
        if (offset > size_) return false;
        if (card_)
        {
            if (!current(session_) || !card_->seek(offset) || !current(session_)) return false;
        }
        else if (fd_ < 0 || ::lseek(fd_, offset, SEEK_SET) != static_cast<off_t>(offset))
            return false;
        position_ = offset;
        return true;
    }

    unsigned size() const { return size_; }
    unsigned position() const { return position_; }

  private:
    std::optional<sd::SdRuntimeFile> card_;
    bool* busy_ = nullptr; // Borrowed from the enclosing verification operation.
    int fd_ = -1;
    uint32_t session_ = 0;
    unsigned size_ = 0;
    unsigned position_ = 0;
};

class Hash
{
  public:
    Hash()
    {
        mbedtls_sha256_init(&context_);
#if MBEDTLS_VERSION_MAJOR >= 3
        started_ = mbedtls_sha256_starts(&context_, 0) == 0;
#else
        started_ = mbedtls_sha256_starts_ret(&context_, 0) == 0;
#endif
    }

    ~Hash() { mbedtls_sha256_free(&context_); }
    Hash(const Hash&) = delete;
    Hash& operator=(const Hash&) = delete;

    bool add(const void* data, std::size_t bytes)
    {
        const auto* input = static_cast<const unsigned char*>(data);
#if MBEDTLS_VERSION_MAJOR >= 3
        return started_ && mbedtls_sha256_update(&context_, input, bytes) == 0;
#else
        return started_ && mbedtls_sha256_update_ret(&context_, input, bytes) == 0;
#endif
    }

    bool finish(const Digest& expected)
    {
        Digest actual;
        return digest(actual) && std::memcmp(actual.bytes, expected.bytes, sizeof(actual.bytes)) == 0;
    }

    bool digest(Digest& actual)
    {
#if MBEDTLS_VERSION_MAJOR >= 3
        return started_ && mbedtls_sha256_finish(&context_, actual.bytes) == 0;
#else
        return started_ && mbedtls_sha256_finish_ret(&context_, actual.bytes) == 0;
#endif
    }

  private:
    mbedtls_sha256_context context_;
    bool started_;
};
} // namespace media
} // namespace ui::skin

#include "theme_logo.h"

namespace ui::skin
{
class AssetFile : public media::File
{
  public:
    bool open_logo(uint32_t session, const char* prefix)
    {
        close();
        cursor_.reset(new (std::nothrow) logo::Cursor);
        if (!cursor_) return false;
        cursor_->session = session;
        cursor_->prefix = prefix;
        return cursor_->select(*this, 0);
    }

    // Validate the fixed RGB565A8 header even after initial bundle verification.
    // No style, decoder or buffer dimensions come from the removable medium.
    bool open(Root root, unsigned id, uint32_t session, const char* sd_prefix = nullptr)
    {
        close();
        if (!id || id > 40) return false;
        const auto& pin = kAssets[root == Root::SD][id - 1];
        if (root == Root::FFat)
        {
            if (openExact(root, kPackedFactory.path, session, kPackedFactory.size) &&
                packed_.open(static_cast<media::File&>(*this), id, pin.w, pin.h))
                return true;
            close();
            return false;
        }
        const char* index = sd_prefix ? sd_prefix : kPins.term.assets_index.path;
        if (!index) return false;
        const char* end = sd_prefix ? index + std::strlen(index) : std::strrchr(index, '/');
        if (!end || end == index) return false;
        constexpr unsigned capacity = 160;
        std::unique_ptr<char[]> path(new (std::nothrow) char[capacity]);
        if (!path) return false;
        const int n = std::snprintf(path.get(), capacity, "%.*s/assets/%u.bin", int(end - index), index, id);
        if (n <= 0 || unsigned(n) >= capacity) return false;
        const uint16_t expected[] = {0x1419, 0, pin.w, pin.h, uint16_t(2 * pin.w), 0};
        uint16_t header[6];
        if (!openExact(root, path.get(), session, sizeof(header) + 3u * pin.w * pin.h) ||
            read(header, sizeof(header)) != sizeof(header) ||
            std::memcmp(header, expected, sizeof(header)) != 0 || !seek(0))
        {
            close();
            return false;
        }
        return true;
    }

    void close()
    {
        cursor_.reset();
        packed_ = {};
        media::File::close();
    }
    unsigned size() const { return cursor_ ? logo::size : packed_.active() ? packed_.size()
                                                                           : media::File::size(); }
    unsigned position() const { return cursor_ ? cursor_->position : packed_.active() ? packed_.position()
                                                                                      : media::File::position(); }
    bool seek(unsigned offset)
    {
        if (!cursor_) return packed_.active() ? packed_.seek(offset) : media::File::seek(offset);
        if (offset > logo::size) return false;
        cursor_->position = offset;
        return true;
    }
    unsigned read(void* dest, unsigned count)
    {
        if (cursor_) return cursor_->read(*this, dest, count);
        return packed_.active() ? packed_.read(static_cast<media::File&>(*this), dest, count)
                                : media::File::read(dest, count);
    }

  private:
    packed::Image packed_;
    std::unique_ptr<logo::Cursor> cursor_;
};

class ThemeIO
{
  public:
    ThemeIO() : session_(media::sd::sd_media_session())
    {
#if defined(ARDUINO)
        mounted_ = ::ui::fs::ensure_flash_storage_ready(false);
#else
        mounted_ = ::platform::esp::idf_common::flash_storage_runtime::ensure_ready(false);
#endif
    }

    uint32_t session() const { return session_; }
    bool current() const { return media::current(session_); }
    bool busy() const { return busy_; }
    bool openSd(media::File& file, const char* path, unsigned bytes)
    {
        return !busy_ && file.openExact(Root::SD, path, session_, bytes, &busy_);
    }

    bool verifyLogo(char* path, unsigned capacity, const char* prefix, const Digest& expected)
    {
        media::Hash hash;
        for (unsigned i = 0; i < logo::tiles; ++i)
        {
            media::File file;
            if (!logo::path(path, capacity, prefix, i) || !openSd(file, path, logo::bytes)) return false;
            while (file.position() < file.size())
            {
                const bool first = !file.position();
                const auto n = file.read(chunk_, sizeof(chunk_));
                if (!n || (first && (n < sizeof(logo::strip) || std::memcmp(chunk_, logo::strip, sizeof(logo::strip)))) ||
                    !hash.add(chunk_, n)) return false;
            }
        }
        return hash.finish(expected);
    }

    Read read(Root root, const char* path, void* out, std::size_t bytes)
    {
        if (root == Root::FFat)
        {
            media::File file;
            return mounted_ && file.openExact(root, path, session_, bytes) &&
                           file.read(out, bytes) == bytes
                       ? Read::Ok
                       : Read::Error;
        }
        if (!current() || busy_)
        {
            busy_ = true;
            return Read::Error;
        }
        const auto result = media::sd::sd_read_file(path, static_cast<uint8_t*>(out), bytes);
        using Status = media::sd::SdFileReadStatus;
        if (!current() || result.status == Status::Busy || result.status == Status::Unavailable || result.status == Status::IoError)
        {
            busy_ = true;
            return Read::Error;
        }
        if (result.status == Status::Missing) return Read::Missing;
        if (result.status == Status::Invalid) return Read::Invalid;
        if (result.status != Status::Ready) return Read::Error;
        if (result.file_size != bytes) return Read::Invalid;
        return result.bytes_read == bytes ? Read::Ok : Read::Error;
    }

    bool write(Root root, const char* path, const void* data, std::size_t bytes)
    {
        if (root != Root::SD || !current() ||
            (std::strcmp(path, kSelectionFiles[0]) && std::strcmp(path, kSelectionFiles[1])))
            return false;
        media::sd::SdRuntimeFile file;
        if (!file.open(path, "wb", session_))
        {
            if (file.read_busy() || !file.has_backing_storage()) busy_ = true;
            return false;
        }
        const bool ok = file.write(data, bytes) == bytes && file.flush();
        file.close();
        return ok && current();
    }

#if TM_SIGNED_LIBRARY
    // Only the two profile-local catalog paths are writable here. Stream
    // exactly one fixed-size snapshot or retire the failed inactive slot.
    template <class NextRow>
    bool writeCatalog(unsigned slot, const void* header, NextRow next)
    {
        if (slot > 1 || !current() || busy_) return false;
        media::sd::SdRuntimeFile file;
        if (!file.open(kCatalogFiles[slot], "wb", session_))
        {
            if (file.read_busy() || !file.has_backing_storage()) busy_ = true;
            return false;
        }
        constexpr unsigned slots = kPins.profile >= 7 ? 16 : 8;
        const uint8_t invalid = 0;
        bool ok = header ? file.write(header, 32) == 32 : file.write(&invalid, 1) == 1;
        for (unsigned i = 0; ok && header && i < slots; ++i)
        {
            const auto* row = next(i);
            ok = row && !busy_ && current() && file.write(row, 256) == 256;
        }
        ok = ok && file.flush();
        if (!ok && file.read_busy()) busy_ = true;
        file.close();
        return ok && current();
    }
#endif

    bool readTheme(Root root, const FilePin& pin, unsigned profile, Record& out,
                   LayoutDirectory* layouts, bool alternate)
    {
        media::File file;
        media::Hash hash;
        return (root == Root::SD ? openSd(file, pin.path, pin.size)
                                 : mounted_ && file.openExact(root, pin.path, session_, pin.size)) &&
               wire::decode(file, hash, pin.hash, pin.size, profile, root == Root::SD, out, layouts, alternate);
    }

    bool match(const void* data, std::size_t bytes, const Digest& hash)
    {
        media::Hash sha;
        return sha.add(data, bytes) && sha.finish(hash);
    }

    bool verify(Root root, const char* path, std::size_t bytes, const Digest& hash)
    {
        if (root == Root::FFat && !mounted_) return false;
        {
            media::File file;
            if (!(root == Root::SD ? openSd(file, path, bytes) : file.openExact(root, path, session_, bytes)) || !check(file, hash))
                return false;
        }

        const auto& bundle = root == Root::SD ? kPins.term : kPins.factory;
        if (!bundle.assets_index.path || std::strcmp(path, bundle.assets_index.path) != 0) return true;
        if (root == Root::FFat)
        {
            // The header pins the raw index. Check the single physical file
            // before any rows are decoded. Icons retain per-draw raw hashes.
            media::File file;
            return kPackedFactory.size <= packed::Image::kPackLimit &&
                   file.openExact(root, kPackedFactory.path, session_, kPackedFactory.size) &&
                   check(file, kPackedFactory.hash);
        }
        for (unsigned id = 1; id <= 40; ++id)
        {
            AssetFile asset;
            if (!asset.open(root, id, session_) ||
                !check(asset, kAssets[root == Root::SD][id - 1].hash))
                return false;
        }
        return root != Root::SD || current();
    }

  private:
    bool check(media::File& file, const Digest& hash)
    {
        media::Hash sha;
        while (file.position() < file.size())
        {
            const unsigned count = file.read(chunk_, sizeof(chunk_));
            if (!count || !sha.add(chunk_, count)) return false;
        }
        return sha.finish(hash);
    }

    uint32_t session_;
    bool mounted_;
    bool busy_ = false;
    uint8_t chunk_[128];
};
} // namespace ui::skin
