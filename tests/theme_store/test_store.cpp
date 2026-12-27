#include "ui/theme/store.h"

#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <openssl/sha.h>
#include <string>

namespace
{
using namespace ui::skin;

constexpr const char* kIndexA = "/trailmate/packs/index/theme-index.a";
constexpr const char* kIndexB = "/trailmate/packs/index/theme-index.b";
constexpr const char* kStateA = store::kState[0];
constexpr const char* kStateB = store::kState[1];

Digest digest(const void* data, std::size_t bytes)
{
    Digest hash{};
    assert(SHA256(static_cast<const uint8_t*>(data), bytes, hash.bytes));
    return hash;
}

struct Fixture
{
    // Pins reference stable map keys, all faults mutate only file contents.
    std::map<std::string, std::string> files;
    std::string unreadable;
    bool sd = true;
    bool fail_write = false;
    bool fail_readback = false;
    unsigned writes = 0;

    FilePin pin(const std::string& name)
    {
        const auto& file = *files.find(name);
        return {file.first.c_str(), uint32_t(file.second.size()), digest(file.second.data(), file.second.size())};
    }

    BundlePins bundle(const std::string& prefix)
    {
        return {pin(prefix + "package.ini"), pin(prefix + "theme.ini"), pin(prefix + "assets.index"), pin(prefix + "theme.tmb")};
    }

    Pins setup(uint8_t profile)
    {
        std::string version;
        for (const auto* volume : {"ffat", "sd"})
        {
            for (const auto& item : std::filesystem::recursive_directory_iterator(volume))
            {
                if (!item.is_regular_file())
                    continue;
                const auto& path = item.path();
                auto name = "/" + path.lexically_relative(volume).generic_string();
                std::ifstream stream(path, std::ios::binary);
                files[name] = std::string(std::istreambuf_iterator<char>(stream), {});
                if (path.filename() == "theme.tmb" && name.find("/packs/") != std::string::npos)
                    version = name.substr(0, name.rfind('/') + 1);
            }
        }
        assert(!version.empty());
        return {profile, pin("/trailmate/factory/factory-theme.header"),
                bundle("/trailmate/factory/themes/builtin.default/"), pin(kIndexA).hash, bundle(version)};
    }

    bool available(Root root, const char* name) const
    {
        assert((root == Root::FFat) == (std::strstr(name, "/trailmate/factory/") == name));
        return unreadable != name && (root == Root::FFat || sd);
    }

    Read read(Root root, const char* path, void* out, std::size_t bytes)
    {
        if (!available(root, path) || (fail_readback && writes))
            return Read::Error;
        const auto it = files.find(path);
        if (it == files.end())
            return Read::Missing;
        if (it->second.size() != bytes)
            return Read::Invalid;
        std::memcpy(out, it->second.data(), bytes);
        return Read::Ok;
    }

    bool write(Root root, const char* path, const void* data, std::size_t bytes)
    {
        assert(root == Root::SD && (path == kStateA || path == kStateB));
        ++writes;
        if (!available(root, path) || fail_write)
            return false;
        files[path].assign(static_cast<const char*>(data), bytes);
        return true;
    }

    bool match(const void* data, std::size_t bytes, const Digest& hash)
    {
        const auto actual = digest(data, bytes);
        return !std::memcmp(&actual, &hash, sizeof(hash));
    }

    bool readTheme(Root root, const FilePin& pin, unsigned profile, Record& out,
                   LayoutDirectory* layouts, bool alternate)
    {
        if (!available(root, pin.path) || !files.count(pin.path)) return false;
        const auto& bytes = files.at(pin.path);
        if (bytes.size() != pin.size) return false;
        struct Input
        {
            const std::string& bytes;
            std::size_t pos = 0;
            std::string checked;
            std::size_t read(void* dest, std::size_t size)
            {
                assert(size <= 80);
                if (size > bytes.size() - pos) return 0;
                std::memcpy(dest, bytes.data() + pos, size);
                pos += size;
                return size;
            }
            bool add(const void* src, std::size_t size)
            {
                checked.append(static_cast<const char*>(src), size);
                return true;
            }
            bool finish(const Digest& pin)
            {
                const auto actual = digest(checked.data(), checked.size());
                return !std::memcmp(&actual, &pin, sizeof(pin));
            }
        } input{bytes, 0, {}};
        return wire::decode(input, input, pin.hash, pin.size, profile, root == Root::SD, out, layouts, alternate);
    }

    bool verify(Root root, const char* path, std::size_t bytes, const Digest& hash)
    {
        const auto it = files.find(path);
        return available(root, path) && it != files.end() && it->second.size() == bytes &&
               match(it->second.data(), bytes, hash);
    }
};

void check(uint8_t profile)
{
    Fixture io;
    const auto pins = io.setup(profile);
    Record out;
    LayoutDirectory layouts;
    const auto expect = [&](Choice expected)
    {
        assert(boot(io, pins, out, &layouts) == expected);
        if (expected == Choice::Default) assert(layouts.get(Route::Dashboard).native());
        if (expected == Choice::Term) assert(!layouts.get(Route::Dashboard).native());
        if (expected == Choice::Rescue)
            assert(!out.console && !out.profile);
        else
            assert(valid(out, profile, expected == Choice::Term));
    };

    expect(Choice::Default);
    io.sd = false;
    expect(Choice::Default);
    assert(!select(io, pins, true));
    io.sd = true;
    assert(io.writes == 0);
    assert(select(io, pins, true));
    expect(Choice::Term);
    assert(select(io, pins, true) && io.writes == 1);

    auto wrong = pins;
    ++wrong.profile;
    assert(boot(io, wrong, out) == Choice::Rescue);
    wrong = pins;
    wrong.index.bytes[0] ^= 1;
    assert(boot(io, wrong, out) == Choice::Default);
    assert(!select(io, wrong, true));

    for (const FilePin& file : {pins.factory_header, pins.factory.package_ini, pins.factory.theme_ini,
                                pins.factory.assets_index, pins.factory.theme_tmb})
    {
        auto& bytes = io.files[file.path];
        bytes.back() ^= 1;
        expect(Choice::Rescue);
        assert(!select(io, pins, false));
        bytes.back() ^= 1;
    }
    for (const FilePin& file : {pins.term.package_ini, pins.term.theme_ini,
                                pins.term.assets_index, pins.term.theme_tmb})
    {
        auto& bytes = io.files[file.path];
        bytes.back() ^= 1;
        expect(Choice::Default);
        assert(!select(io, pins, true));
        bytes.back() ^= 1;
        bytes.push_back(0);
        expect(Choice::Default);
        bytes.pop_back();
    }
    io.files[kIndexB] = io.files[kIndexA];
    io.files[kIndexA].back() ^= 1;
    expect(Choice::Term);
    io.files[kIndexB].clear();
    expect(Choice::Default);
    io.files[kIndexA].back() ^= 1;
    expect(Choice::Term);

    const auto slot_a = io.files.at(kStateA);
    io.unreadable = kStateA;
    assert(!select(io, pins, false) && io.writes == 1);
    io.unreadable.clear();
    io.writes = 0;
    io.fail_write = true;
    assert(!select(io, pins, false));
    io.fail_write = false;
    expect(Choice::Term);
    io.writes = 0;
    io.fail_readback = true;
    assert(!select(io, pins, false));
    io.fail_readback = false;
    expect(Choice::Term);
    assert(io.files.at(kStateA) == slot_a);

    io.unreadable = kIndexA;
    assert(select(io, pins, false)); // restoring default cannot require a healthy external package
    io.unreadable.clear();
    expect(Choice::Default);
    const auto slot_b = io.files.at(kStateB);
    for (std::size_t i = 0; i < slot_b.size(); ++i)
    {
        io.files[kStateB] = slot_b.substr(0, i);
        expect(Choice::Term);
        io.files[kStateB] = slot_b;
        io.files[kStateB][i] ^= 1;
        expect(Choice::Term);
    }
    io.files[kStateB] = slot_b;
    assert(select(io, pins, true));
    expect(Choice::Term);
    assert(io.files.at(kStateB) == slot_b && io.files.at(kStateA) != slot_a);
    io.files[kStateA].clear();
    expect(Choice::Default);
    assert(select(io, pins, true, true));
    expect(Choice::Term);
    const auto alternate = layouts.get(Route::Dashboard);
    assert(select(io, pins, true));
    expect(Choice::Term);
    assert(alternate.columns() != layouts.get(Route::Dashboard).columns());
    assert(!select(io, pins, false, true));
    auto& binary = io.files[pins.term.theme_tmb.path];
    const auto good = binary;
    // Even re-pinned malformed metadata must fail before activation.
    for (const auto offset : {80, 81, 82, 83, 84, 85, 86, 87, 88, 89, 90, 91, 92})
    {
        binary = good;
        binary[offset] = char(0xff);
        auto malformed = pins;
        malformed.term.theme_tmb.hash = digest(binary.data(), binary.size());
        assert(boot(io, malformed, out, &layouts) == Choice::Default);
        assert(layouts.get(Route::Dashboard).native());
        assert(!select(io, malformed, true));
    }
    binary = good;
}
} // namespace

int main(int argc, char** argv)
{
    assert(argc == 2);
    check(uint8_t(std::atoi(argv[1])));
}
