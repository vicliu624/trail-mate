#include "ui_map_runtime/map_tiles/tmap_map_tile_source.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#define CHECK(x)                                                       \
    do                                                                 \
    {                                                                  \
        if (!(x))                                                      \
        {                                                              \
            std::fprintf(stderr, "card check %d: %s\n", __LINE__, #x); \
            return 1;                                                  \
        }                                                              \
    } while (false)
using namespace ui::map_tiles;
struct Storage final : TmapStorage
{
    struct File
    {
        std::string name;
        std::vector<uint8_t> bytes;
    };
    std::vector<File> files;
    size_t at = 0, active = 0, allocations = 0;
    bool fail = false, busy = false;
    void add(const std::string& root, const char* name)
    {
        std::ifstream stream(root + '/' + name, std::ios::binary);
        files.push_back({name, {std::istreambuf_iterator<char>(stream), {}}});
    }
    void* allocate(size_t n, size_t) override
    {
        auto* p = fail ? nullptr : std::malloc(n);
        if (p) ++allocations;
        return p;
    }
    void release(void* p) override
    {
        if (p)
        {
            std::free(p);
            --allocations;
        }
    }
    uint32_t session() const override { return 1; }
    tmap::Status nextPackage(char* p, size_t n) override
    {
        if (at == files.size()) return tmap::Status::Missing;
        if (files[at].name.size() >= n) return tmap::Status::Invalid;
        std::strcpy(p, files[at++].name.c_str());
        return tmap::Status::Ok;
    }
    tmap::Status openPackage(const char* p) override
    {
        for (size_t i = 0; i < files.size(); ++i)
            if (files[i].name == p)
            {
                active = i;
                return tmap::Status::Ok;
            }
        return tmap::Status::IoError;
    }
    void closePackage() override {}
    void resetEnumeration() override { at = 0; }
    uint64_t size() const override { return files[active].bytes.size(); }
    tmap::Status readAt(uint64_t pos, uint8_t* p, size_t n) override
    {
        if (busy)
        {
            busy = false;
            return tmap::Status::Busy;
        }
        const auto& b = files[active].bytes;
        if (pos > b.size() || n > b.size() - pos) return tmap::Status::IoError;
        std::memcpy(p, b.data() + pos, n);
        return tmap::Status::Ok;
    }
};
int main(int argc, char** argv)
{
    CHECK(argc == 2 || argc == 3);
    const bool disabled = argc == 3;
    const std::string root = argv[1];
    std::vector<uint8_t> pixels(262144);
    const MapTileRef ref{MapTileLayer::Osm, 2, 2, 0};
    for (auto preferred : {tmap::RasterStorage::Raw, tmap::RasterStorage::Lz4})
        for (bool reverse : {false, true})
        {
            Storage storage;
            storage.add(root, reverse ? "raw.tmap" : "lz4.tmap");
            storage.add(root, reverse ? "lz4.tmap" : "raw.tmap");
            {
                TmapMapTileSource source(storage, preferred);
                CHECK(source.read(ref, pixels.data(), pixels.size()).status == MapTileReadStatus::Ready);
                CHECK(source.packageCount() == 1);
                CHECK(std::string(source.activePackagePath()) == (disabled || preferred == tmap::RasterStorage::Raw ? "raw.tmap" : "lz4.tmap"));
                CHECK(source.lookup(ref).size == 131072);
                storage.busy = true;
                CHECK(source.read(ref, pixels.data(), pixels.size()).status == MapTileReadStatus::RetryLater);
                CHECK(source.read(ref, pixels.data(), pixels.size()).status == MapTileReadStatus::Ready);
            }
            CHECK(storage.allocations == 0);
        }
    {
        Storage storage;
        storage.add(root, "lz4.tmap");
        storage.add(root, "newer.tmap");
        TmapMapTileSource source(storage, tmap::RasterStorage::Lz4);
        CHECK(source.read(ref, pixels.data(), pixels.size()).status == MapTileReadStatus::Ready);
        CHECK(std::string(source.activePackagePath()) == "newer.tmap");
    }
    if (!disabled)
    {
        Storage storage;
        storage.add(root, "lz4.tmap");
        TmapMapTileSource source(storage);
        CHECK(source.prepare() == tmap::Status::Ok);
        storage.fail = true;
        CHECK(source.read(ref, pixels.data(), pixels.size()).status == MapTileReadStatus::Error);
        storage.fail = false;
        CHECK(source.read(ref, pixels.data(), pixels.size()).status == MapTileReadStatus::Ready);
    }
    else
    {
        Storage storage;
        storage.add(root, "lz4.tmap");
        TmapMapTileSource source(storage);
        CHECK(source.prepare() == tmap::Status::Unsupported);
        CHECK(source.prepare() == tmap::Status::Unsupported);
    }
    // Alternate between independently selected raw and compressed packages.
    // Limit the raw package to western tiles; the compressed package supplies
    // the eastern tile. A shared reader must reset its mode on every switch.
    if (!disabled)
    {
        Storage storage;
        storage.add(root, "raw.tmap");
        storage.add(root, "lz4.tmap");
        auto& raw = storage.files[0].bytes;
        const auto write32 = [](std::vector<uint8_t>& bytes, size_t at, uint32_t value)
        { for (unsigned i = 0; i < 4; ++i) bytes[at + i] = static_cast<uint8_t>(value >> (8 * i)); };
        write32(raw, 128, static_cast<uint32_t>(-10000000));
        write32(raw, 160, 0);
        write32(raw, 160, tmap::Reader::crc32c(raw.data(), 256));
        auto& compressed = storage.files[1].bytes;
        write32(compressed, 120, 10000000);
        write32(compressed, 160, 0);
        write32(compressed, 160, tmap::Reader::crc32c(compressed.data(), 256));
        TmapMapTileSource source(storage);
        const MapTileRef western{MapTileLayer::Osm, 2, 0, 0};
        for (unsigned i = 0; i < 3; ++i)
        {
            CHECK(source.read(western, pixels.data(), pixels.size()).status == MapTileReadStatus::Ready);
            CHECK(std::string(source.activePackagePath()) == "raw.tmap");
            CHECK(source.read(ref, pixels.data(), pixels.size()).status == MapTileReadStatus::Ready);
            CHECK(std::string(source.activePackagePath()) == "lz4.tmap");
        }
        CHECK(source.packageCount() == 2);
    }
    std::puts("Mixed-card modes, variant preference, revision, Busy and ownership passed");
    return 0;
}
