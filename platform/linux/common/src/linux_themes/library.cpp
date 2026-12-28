#include "linux_themes/library.h"

#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/sha.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <sstream>
#include <utility>

namespace trail::themes
{
namespace
{
namespace fs = std::filesystem;
using Bytes = std::vector<uint8_t>;
constexpr char builtin[] = "builtin.default";
constexpr unsigned header = 72, signature = 64, maxLayout = 16384;
constexpr unsigned geometry[][2] = {
    {64, 64}, {32, 32}, {64, 64}, {48, 41}, {48, 48}, {24, 24}, {64, 64}, {64, 64}, {64, 64}, {64, 64}, {64, 64}, {34, 24}, {64, 64}, {48, 48}, {64, 64}, {24, 24}, {64, 64}, {90, 59}, {40, 24}, {24, 24}, {64, 64}, {64, 64}, {64, 64}, {64, 64}, {48, 48}, {64, 64}, {24, 24}, {24, 24}, {64, 64}, {64, 64}, {64, 64}, {48, 48}, {64, 64}, {64, 64}, {24, 24}, {64, 64}, {24, 24}, {24, 24}, {64, 64}, {24, 24}};
constexpr unsigned artBytes = []
{
    unsigned size = 0;
    for (const auto& dimensions : geometry) size += 12 + 3 * dimensions[0] * dimensions[1];
    return size;
}();

const char* profileName(Target target)
{
    switch (target)
    {
    case Target::Display:
        return "linux_t_display_cm0";
    case Target::UConsole:
        return "linux_uconsole";
    case Target::Zero:
        return "linux_cardputer_zero";
    }
    return nullptr;
}

fs::path rootPath()
{
    const auto* overridePath = std::getenv("TRAIL_MATE_THEME_HOME");
    if (overridePath && *overridePath) return fs::path(overridePath).is_absolute() ? fs::path(overridePath) : fs::path{};
    if (const auto* xdg = std::getenv("XDG_DATA_HOME"); xdg && fs::path(xdg).is_absolute())
        return fs::path(xdg) / "trailmate/themes";
    if (const auto* home = std::getenv("HOME"); home && fs::path(home).is_absolute())
        return fs::path(home) / ".local/share/trailmate/themes";
    return {};
}

bool validateName(const std::string& id, const std::string& version)
{
    if (id.empty() || id.size() >= 48 || id[0] < 'a' || id[0] > 'z' ||
        id.find("builtin.") == 0 || version.size() >= 16) return false;
    bool separator = false;
    for (const char c : id)
    {
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) separator = false;
        else if (!separator && (c == '.' || c == '-')) separator = true;
        else return false;
    }
    if (separator) return false;
    size_t start = 0;
    for (unsigned part = 0; part < 3; ++part)
    {
        size_t end = start;
        while (end < version.size() && version[end] >= '0' && version[end] <= '9') ++end;
        if (end == start || (end > start + 1 && version[start] == '0')) return false;
        if (part == 2) return end == version.size();
        if (end == version.size() || version[end] != '.') return false;
        start = end + 1;
    }
    return false;
}

std::string keyName(const Release& item) { return item.id + "@" + item.version; }

struct Locked
{
    int fd;
    explicit Locked(const fs::path& file, int mode = LOCK_SH)
        : fd(::open(file.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK))
    {
        if (fd >= 0 && flock(fd, mode | LOCK_NB) != 0)
        {
            close(fd);
            fd = -1;
        }
    }
    ~Locked()
    {
        if (fd >= 0) close(fd);
    }
    Locked(const Locked&) = delete;
    Locked& operator=(const Locked&) = delete;
};

bool readFile(const Locked& file, Bytes& out, size_t limit)
{
    struct stat info
    {
    };
    if (file.fd < 0 || fstat(file.fd, &info) || !S_ISREG(info.st_mode) || info.st_size <= 0 ||
        static_cast<size_t>(info.st_size) > limit) return false;
    out.resize(info.st_size);
    size_t done = 0;
    while (done < out.size())
    {
        auto count = ::read(file.fd, out.data() + done, out.size() - done);
        if (count <= 0) return false;
        done += count;
    }
    return true;
}

// New releases are immutable. Only the small selection record can be replaced.
bool atomicWrite(const fs::path& file, const Bytes& bytes, bool replace = false)
{
    auto temp = file.string() + ".tmp.XXXXXX";
    const int fd = mkstemp(temp.data());
    if (fd < 0) return false;
    size_t done = 0;
    while (done < bytes.size())
    {
        const auto n = ::write(fd, bytes.data() + done, bytes.size() - done);
        if (n <= 0) break;
        done += n;
    }
    const bool ok = done == bytes.size() && fsync(fd) == 0;
    const bool wrote = close(fd) == 0 && ok &&
                       (replace ? rename(temp.c_str(), file.c_str()) : link(temp.c_str(), file.c_str())) == 0;
    if (!replace || !wrote) unlink(temp.c_str());
    return wrote;
}

using PublicKey = std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)>;
PublicKey loadTrust(const fs::path& path)
{
    Bytes pem;
    PublicKey key(nullptr, EVP_PKEY_free);
    if (!readFile(Locked(path), pem, 4096)) return key;
    auto* bio = BIO_new_mem_buf(pem.data(), static_cast<int>(pem.size()));
    if (bio)
    {
        key.reset(PEM_read_bio_PUBKEY(bio, nullptr, nullptr, nullptr));
        BIO_free(bio);
        if (key && EVP_PKEY_base_id(key.get()) != EVP_PKEY_ED25519) key.reset();
    }
    return key;
}

bool verifyPackage(const Bytes& bytes, EVP_PKEY* key)
{
    std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> ctx(EVP_MD_CTX_new(), EVP_MD_CTX_free);
    const size_t n = bytes.size() - signature;
    return key && ctx && EVP_DigestVerifyInit(ctx.get(), nullptr, nullptr, nullptr, key) == 1 &&
           EVP_DigestVerify(ctx.get(), bytes.data() + n, signature, bytes.data(), n) == 1;
}

// The complete TMLX envelope is authenticated before any TMTB reads.
// Ensure the shared decoder consumes exactly the signed layout slice.
struct Reader
{
    const uint8_t* cursor;
    size_t left;
    size_t covered = 0;
    size_t read(void* dest, size_t count)
    {
        if (count > left) return 0;
        std::memcpy(dest, cursor, count);
        cursor += count;
        left -= count;
        return count;
    }
    bool add(const void* p, size_t count)
    {
        covered += count;
        return std::memcmp(cursor - count, p, count) == 0;
    }
    bool finish(unsigned size) const { return !left && covered == size; }
};

struct Package
{
    Bytes bytes;
    Release release;
    ui::skin::Record record{};
    ui::skin::Design visual{};
    ui::skin::LayoutDirectory directory{};
    std::array<Image, 42> images{};
    std::unique_ptr<Locked> running;
};

bool parseImages(Package& package, const uint8_t* p)
{
    unsigned slot = 0;
    for (const auto& size : geometry)
    {
        const auto w = size[0], h = size[1];
        const uint16_t tag[] = {0x1419, 0, uint16_t(w), uint16_t(h), uint16_t(2 * w), 0};
        if (std::memcmp(p, tag, sizeof(tag))) return false;
        package.images[++slot] = {p + 12, w, h};
        p += 12 + 3 * w * h;
    }
    return true;
}

bool parseFile(const Locked& file, EVP_PKEY* key, Target target, bool alternate, Package& package)
{
    auto& bytes = package.bytes;
    constexpr unsigned overhead = header + signature + artBytes;
    if (!readFile(file, bytes, overhead + maxLayout) || bytes.size() < overhead + sizeof(ui::skin::Record)) return false;
    const auto* p = bytes.data();
    const unsigned size = p[6] | (unsigned(p[7]) << 8);
    if (std::memcmp(p, "TMLX\1", 5) || p[5] != static_cast<unsigned>(target) ||
        bytes.size() != overhead + size || !verifyPackage(bytes, key)) return false;
    auto& item = package.release;
    const auto field = [](const uint8_t* first, const uint8_t* last)
    {
        while (last > first && !last[-1]) --last;
        return std::string(first, last);
    };
    item.id = field(p + 8, p + 56);
    item.version = field(p + 56, p + 72);
    if (!validateName(item.id, item.version)) return false;
    Reader stream{p + header, size};
    package.directory.visual = &package.visual;
    const unsigned family = target == Target::Zero ? 1 : 8;
    if (!ui::skin::wire::decode(stream, stream, size, size, family, true, package.record, &package.directory, alternate) ||
        !parseImages(package, p + header + size)) return false;
    if (package.visual.hero)
        package.images[41] = {p + header + size - ui::skin::kHeroBytes + 12, 64, 64};
    const auto menu = package.directory.get(ui::skin::Route::Dashboard);
    item.columns = menu.columns();
    item.rows = menu.rows();
    item.routes = package.record.count;
    uint8_t hash[SHA256_DIGEST_LENGTH];
    SHA256(p, bytes.size(), hash);
    constexpr char hex[] = "0123456789abcdef";
    for (const auto b : hash)
    {
        item.digest += hex[b >> 4];
        item.digest += hex[b & 15];
    }
    return true;
}

struct Choice
{
    std::string name = builtin;
    std::string digest = "-";
    bool alternate = false;
};

bool validChoice(const Choice& choice)
{
    if (choice.name == builtin) return !choice.alternate && choice.digest == "-";
    auto at = choice.name.find('@');
    return at != std::string::npos && validateName(choice.name.substr(0, at), choice.name.substr(at + 1)) &&
           choice.digest.size() == 64 && choice.digest.find_first_not_of("0123456789abcdef") == std::string::npos;
}
} // namespace

struct Library::Impl
{
    Target target;
    fs::path home = rootPath();
    fs::path root;
    std::string message;
    Choice current, next, previous;
    std::unique_ptr<Package> live = std::make_unique<Package>();

    explicit Impl(Target t) : target(t)
    {
        if (!home.empty() && profileName(t)) root = home / profileName(t);
    }

    bool error(const char* why)
    {
        message = why;
        return false;
    }

    fs::path packagePath(std::string key, bool installed) const
    {
        key[key.find('@')] = '-';
        return root / (installed ? "installed" : "available") / (key + "-" + profileName(target) + ".tmtl");
    }

    bool readState()
    {
        next = {};
        previous = {};
        message.clear();
        if (root.empty()) return error("Invalid theme home or profile");
        const auto file = root / "selection";
        std::error_code ec;
        if (fs::symlink_status(file, ec).type() == fs::file_type::not_found) return true;
        Bytes data;
        if (!readFile(Locked(file), data, 320)) return error("Unreadable theme selection");
        std::istringstream in(std::string(data.begin(), data.end()));
        Choice a, b;
        std::string extra;
        if (!(in >> a.name >> a.digest >> a.alternate >> b.name >> b.digest >> b.alternate) ||
            in >> extra || !validChoice(a) || !validChoice(b)) return error("Invalid theme selection");
        next = a;
        previous = b;
        return true;
    }

    bool writeState(const Choice& a, const Choice& b)
    {
        std::ostringstream out;
        for (const auto* c : {&a, &b}) out << c->name << ' ' << c->digest << ' ' << c->alternate << '\n';
        const auto text = out.str();
        if (!atomicWrite(root / "selection", Bytes(text.begin(), text.end()), true)) return error("Cannot save theme selection");
        next = a;
        previous = b;
        message.clear();
        return true;
    }

    std::unique_ptr<Locked> openState(bool restoring = false)
    {
        message.clear();
        std::error_code ec;
        if (root.empty())
        {
            error("Invalid theme home or profile");
            return {};
        }
        fs::create_directories(root, ec);
        for (const fs::path& path : {root, root / "installed", root / "available"})
        {
            if (!ec) fs::create_directory(path, ec);
            if (ec || !fs::is_directory(fs::symlink_status(path, ec)))
            {
                error("Invalid theme directory");
                return {};
            }
        }
        auto guard = std::make_unique<Locked>(root, LOCK_EX);
        if (guard->fd < 0)
        {
            error("Theme catalog busy");
            return {};
        }
        if (!restoring && !readState()) return {};
        return guard;
    }

    bool mutate(const Release& item, bool removing, bool alternate)
    {
        auto guard = openState();
        if (!guard) return false;
        if (!validateName(item.id, item.version) || (removing && !item.installed)) return error("Invalid release");
        const auto name = keyName(item);
        const auto path = packagePath(name, item.installed);
        if (removing && (name == current.name || name == next.name || name == previous.name))
            return error("Restore default and restart before removing this theme");
        Locked file(path, removing ? LOCK_EX : LOCK_SH);
        Package checked;
        if (!parseFile(file, loadTrust(home / "trusted.pem").get(), target, alternate, checked) ||
            keyName(checked.release) != name || checked.release.digest != item.digest)
            return error("Release changed, busy or invalid");
        if (removing) return unlink(path.c_str()) == 0 || error("Cannot remove release");
        if (!item.installed)
            return atomicWrite(packagePath(name, true), checked.bytes) || error("Already installed or not writable");
        return writeState({name, item.digest, alternate}, name == next.name ? previous : next);
    }
};

Library::Library(Target target) : impl_(std::make_unique<Impl>(target)) {}
Library::~Library() = default;
const ui::skin::Record& Library::record() const { return impl_->live->record; }
const ui::skin::Design* Library::design() const
{
    return record().version >= 3 && record().console ? &impl_->live->visual : nullptr;
}
ui::skin::Layout Library::layout(ui::skin::Route route) const { return impl_->live->directory.get(route); }
Image Library::image(unsigned slot) const
{
    return slot < impl_->live->images.size() ? impl_->live->images[slot] : Image{};
}
const std::string& Library::active() const { return impl_->current.name; }
const std::string& Library::selected() const { return impl_->next.name; }
bool Library::alternate() const { return impl_->current.alternate; }
bool Library::next_alternate() const { return impl_->next.alternate; }
const std::string& Library::error() const { return impl_->message; }

bool Library::load()
{
    auto& d = *impl_;
    d.current = {};
    d.live = std::make_unique<Package>();
    if (!d.readState()) return false;
    if (d.next.name == builtin) return true;
    auto candidate = std::make_unique<Package>();
    auto key = loadTrust(d.home / "trusted.pem");
    std::error_code ec;
    if (!key || !fs::is_directory(fs::symlink_status(d.root, ec)) ||
        !fs::is_directory(fs::symlink_status(d.root / "installed", ec))) return d.error("Theme trust or directory unavailable");
    candidate->running = std::make_unique<Locked>(d.packagePath(d.next.name, true));
    if (!parseFile(*candidate->running, key.get(), d.target, d.next.alternate, *candidate) ||
        keyName(candidate->release) != d.next.name || candidate->release.digest != d.next.digest)
        return d.error("Selected release unavailable or invalid");
    d.live = std::move(candidate);
    d.current = d.next;
    return true;
}

std::vector<Release> Library::list()
{
    auto& d = *impl_;
    d.readState();
    std::error_code ec;
    if (d.root.empty() || !fs::is_directory(fs::symlink_status(d.root, ec))) return {};
    const auto key = loadTrust(d.home / "trusted.pem");
    if (!key)
    {
        d.error("Missing or invalid trusted.pem");
        return {};
    }
    std::map<std::string, Release> rows;
    for (bool installed : {true, false})
    {
        const auto dir = d.root / (installed ? "installed" : "available");
        if (!fs::is_directory(fs::symlink_status(dir, ec))) continue;
        unsigned visited = 0;
        for (fs::directory_iterator i(dir, ec), end; !ec && i != end && visited < 256; i.increment(ec), ++visited)
        {
            auto path = i->path();
            if (path.extension() != ".tmtl" || !fs::is_regular_file(i->symlink_status(ec))) continue;
            Package candidate;
            if (!parseFile(Locked(path), key.get(), d.target, false, candidate)) continue;
            auto& item = candidate.release;
            const auto name = keyName(item);
            if (path != d.packagePath(name, installed)) continue;
            item.installed = installed;
            item.active = name == d.current.name;
            item.selected = name == d.next.name;
            item.previous = name == d.previous.name;
            rows.emplace(name, std::move(item));
        }
    }
    std::vector<Release> result;
    for (auto& entry : rows) result.push_back(std::move(entry.second));
    return result;
}

bool Library::offer(const std::string& path)
{
    auto& d = *impl_;
    auto guard = d.openState();
    if (!guard) return false;
    Package candidate;
    if (!parseFile(Locked(path), loadTrust(d.home / "trusted.pem").get(), d.target, false, candidate))
        return d.error("Untrusted, incompatible or malformed package");
    const auto dest = d.packagePath(keyName(candidate.release), false);
    if (fs::path(path).filename() != dest.filename()) return d.error("Noncanonical package filename");
    return atomicWrite(dest, candidate.bytes) || d.error("Release already offered or catalog not writable");
}

bool Library::install(const Release& item)
{
    return !item.installed ? impl_->mutate(item, false, false) : impl_->error("Already installed");
}
bool Library::remove(const Release& item) { return impl_->mutate(item, true, false); }
bool Library::select(const Release& item, bool alternate)
{
    return item.installed ? impl_->mutate(item, false, alternate) : impl_->error("Install first");
}
bool Library::restore()
{
    auto guard = impl_->openState(true);
    return guard && impl_->writeState({}, {});
}
} // namespace trail::themes
