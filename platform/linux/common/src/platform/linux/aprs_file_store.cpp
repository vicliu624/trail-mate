#include "platform/linux/aprs_file_store.h"
#include <algorithm>
#include <array>
#include <cerrno>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <type_traits>
#include <vector>
#if defined(_WIN32)
#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace platform::linux_runtime
{
using radio_link::Error;
namespace
{
struct Writer
{
    std::vector<std::uint8_t> bytes;
    bool ok = true;
    template <class T>
    void field(const T& value)
    {
        if constexpr (std::is_enum_v<T>) field(static_cast<std::underlying_type_t<T>>(value));
        else if constexpr (std::is_same_v<T, double>)
        {
            std::uint64_t bits;
            std::memcpy(&bits, &value, 8);
            field(bits);
        }
        else
        {
            const auto v = static_cast<std::uint64_t>(value);
            for (std::size_t i = 0; i < sizeof(T); ++i) bytes.push_back(static_cast<std::uint8_t>(v >> (i * 8)));
        }
    }
    template <std::size_t N>
    void field(const communication::Text<N>& value)
    {
        if (value.size > N)
        {
            ok = false;
            return;
        }
        field(value.size);
        for (std::size_t i = 0; i < value.size && i < N; ++i) bytes.push_back(static_cast<std::uint8_t>(value.bytes[i]));
    }
    template <class T, std::size_t N>
    void field(const std::array<T, N>& value)
    {
        for (const auto& v : value) field(v);
    }
};
struct Reader
{
    const std::vector<std::uint8_t>& bytes;
    std::size_t at = 0;
    bool ok = true;
    template <class T>
    void field(T& value)
    {
        if constexpr (std::is_enum_v<T>)
        {
            std::underlying_type_t<T> v{};
            field(v);
            value = static_cast<T>(v);
        }
        else if constexpr (std::is_same_v<T, double>)
        {
            std::uint64_t bits = 0;
            field(bits);
            std::memcpy(&value, &bits, 8);
        }
        else
        {
            if (at + sizeof(T) > bytes.size())
            {
                ok = false;
                return;
            }
            std::uint64_t v = 0;
            for (std::size_t i = 0; i < sizeof(T); ++i) v |= std::uint64_t(bytes[at++]) << (8 * i);
            if constexpr (std::is_same_v<T, bool>)
            {
                if (v > 1) ok = false;
            }
            value = static_cast<T>(v);
        }
    }
    template <std::size_t N>
    void field(communication::Text<N>& value)
    {
        value = {};
        field(value.size);
        if (value.size > N || at + value.size > bytes.size())
        {
            ok = false;
            return;
        }
        for (unsigned i = 0; i < value.size; ++i) value.bytes[i] = static_cast<char>(bytes[at++]);
    }
    template <class T, std::size_t N>
    void field(std::array<T, N>& value)
    {
        for (auto& v : value) field(v);
    }
};
template <class V, class S>
void station(V& v, S& s)
{
    v.field(s.callsign);
    v.field(s.ssid);
}
template <class V, class P>
void path(V& v, P& p)
{
    v.field(p.count);
    for (auto& s : p.via) station(v, s);
}
template <class V, class L>
void location(V& v, L& l)
{
    v.field(l.configured);
    v.field(l.latitude);
    v.field(l.longitude);
    v.field(l.has_altitude);
    v.field(l.altitude_meters);
}
template <class V, class C>
void settings(V& v, C& c)
{
    v.field(c.schema_version);
    v.field(c.enabled);
    v.field(c.radio_tx_permitted);
    station(v, c.local_station);
    v.field(c.symbols);
    v.field(c.selected_symbol);
    auto& p = c.position;
    v.field(p.source);
    v.field(p.saved_slot);
    location(v, p.manual);
    for (auto& s : p.saved)
    {
        v.field(s.name);
        location(v, s.location);
    }
    v.field(p.maximum_fix_age_ms);
    auto& b = c.beacon;
    v.field(b.automatic_enabled);
    v.field(b.mode);
    v.field(b.route);
    path(v, b.path);
    v.field(b.interval_ms);
    v.field(b.minimum_gap_ms);
    for (auto& s : b.smart_profiles)
    {
        v.field(s.slow_knots);
        v.field(s.fast_knots);
        v.field(s.turn_minimum_knots);
        v.field(s.turn_angle_degrees);
        v.field(s.turn_slope);
        v.field(s.slow_interval_ms);
        v.field(s.fast_interval_ms);
        v.field(s.turn_minimum_gap_ms);
    }
    v.field(b.smart_profile);
    v.field(b.status);
    v.field(b.status_slot);
    v.field(b.status_every);
    v.field(b.ambiguity);
    v.field(b.include_motion);
    v.field(b.include_altitude);
    v.field(b.advertise_messaging);
    auto& m = c.messages;
    v.field(m.default_route);
    path(v, m.path);
    v.field(m.request_ack);
    v.field(m.maximum_attempts);
    v.field(m.group_addressees);
    v.field(m.group_count);
    v.field(m.bulletin_groups);
    v.field(m.bulletin_group_count);
    auto& i = c.internet;
    v.field(i.enabled);
    v.field(i.host);
    v.field(i.port);
    v.field(i.passcode);
    v.field(i.filter);
    v.field(i.gateway_rx);
    v.field(i.gateway_tx);
    auto& d = c.presentation;
    v.field(d.show_age);
    v.field(d.show_path);
    v.field(d.show_distance);
    v.field(d.aprs_map_layer);
    v.field(d.station_category_mask);
    v.field(d.destination_filter);
    auto& n = c.notifications;
    v.field(n.private_messages);
    v.field(n.groups);
    v.field(n.bulletins);
    v.field(n.wake_screen);
    v.field(n.alert_seconds);
    v.field(n.sound_mask);
    v.field(n.report_popup_mask);
    v.field(n.report_sound_mask);
}
template <class V, class C>
void radioSettings(V& v, C& c)
{
    v.field(c.schema_version);
    v.field(c.enabled);
    v.field(c.reconnect_selected_peer);
    v.field(c.peer.adapter_id);
    v.field(c.peer.address);
    v.field(c.peer.address_type);
    v.field(c.peer.selected);
}
template <class V>
void identity(V& v, communication::Address& a)
{
    v.field(a.protocol);
    std::uint8_t kind = 0;
    if constexpr (std::is_same_v<V, Writer>) kind = std::holds_alternative<communication::AprsStationId>(a.value) ? 1 : std::holds_alternative<communication::AprsGroupAddress>(a.value) ? 2
                                                                                                                                                                                         : 0;
    v.field(kind);
    if (kind == 1)
    {
        communication::AprsStationId s;
        if constexpr (std::is_same_v<V, Writer>) s = std::get<communication::AprsStationId>(a.value);
        station(v, s);
        if constexpr (std::is_same_v<V, Reader>) a.value = s;
    }
    else if (kind == 2)
    {
        communication::AprsGroupAddress s;
        if constexpr (std::is_same_v<V, Writer>) s = std::get<communication::AprsGroupAddress>(a.value);
        v.field(s.addressee);
        if constexpr (std::is_same_v<V, Reader>) a.value = s;
    }
    else if constexpr (std::is_same_v<V, Reader>) v.ok = false;
    else v.ok = false;
}
template <class V>
void contact(V& v, communication::ContactView& c)
{
    identity(v, c.address);
    v.field(c.display_name);
    v.field(c.favorite);
    v.field(c.ignored);
    auto& s = c.last_heard;
    v.field(s.protocol);
    v.field(s.domain);
    v.field(s.bearer);
    v.field(s.session);
    v.field(s.boot_id);
    v.field(s.observed_at_ms);
    v.field(s.has_epoch);
    v.field(s.epoch_seconds);
    v.field(c.has_symbol);
    v.field(c.symbol_table);
    v.field(c.symbol_code);
}
template <class V>
void message(V& v, aprs::MessageView& m)
{
    v.field(m.local_id);
    identity(v, m.conversation.local);
    identity(v, m.conversation.peer);
    identity(v, m.sender);
    auto& s = m.source;
    v.field(s.protocol);
    v.field(s.domain);
    v.field(s.bearer);
    v.field(s.session);
    v.field(s.boot_id);
    v.field(s.observed_at_ms);
    v.field(s.has_epoch);
    v.field(s.epoch_seconds);
    v.field(m.text);
    v.field(m.aprs_message_id);
    v.field(m.state);
    v.field(m.outgoing);
    v.field(m.unread);
}
std::uint32_t crc(const std::vector<std::uint8_t>& bytes)
{
    std::uint32_t value = 0xffffffff;
    for (auto b : bytes)
    {
        value ^= b;
        for (unsigned i = 0; i < 8; ++i) value = (value >> 1) ^ ((value & 1) ? 0xedb88320 : 0);
    }
    return ~value;
}
Error read(const std::filesystem::path& path, std::vector<std::uint8_t>& payload)
{
    std::error_code error;
    if (!std::filesystem::exists(path, error)) return error ? Error::StorageUnavailable : Error::None;
    const auto size = std::filesystem::file_size(path, error);
    if (error || size < 16 || size > 4 * 1024 * 1024) return Error::StorageUnavailable;
    std::ifstream file(path, std::ios::binary);
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    if (!file.read(reinterpret_cast<char*>(bytes.data()), size)) return Error::StorageUnavailable;
    if (std::memcmp(bytes.data(), "TMAPRS01", 8)) return Error::StorageUnavailable;
    Reader r{bytes, 8};
    std::uint32_t length = 0, checksum = 0;
    r.field(length);
    r.field(checksum);
    if (!r.ok || length != size - 16) return Error::StorageUnavailable;
    payload.assign(bytes.begin() + 16, bytes.end());
    return crc(payload) == checksum ? Error::None : Error::StorageUnavailable;
}
Error commit(const std::filesystem::path& path, const std::vector<std::uint8_t>& payload)
{
    Writer header;
    for (char c : std::string_view("TMAPRS01")) header.bytes.push_back(static_cast<std::uint8_t>(c));
    header.field(static_cast<std::uint32_t>(payload.size()));
    header.field(crc(payload));
    auto bytes = std::move(header.bytes);
    bytes.insert(bytes.end(), payload.begin(), payload.end());
    const auto temp = std::filesystem::path(path.string() + ".pending");
#if defined(_WIN32)
    const int fd = _wopen(temp.c_str(), _O_WRONLY | _O_CREAT | _O_TRUNC | _O_BINARY, _S_IREAD | _S_IWRITE);
    if (fd < 0) return Error::StorageUnavailable;
    std::size_t offset = 0;
    while (offset < bytes.size())
    {
        const auto n = _write(fd, bytes.data() + offset, static_cast<unsigned>(bytes.size() - offset));
        if (n <= 0)
        {
            _close(fd);
            return Error::StorageUnavailable;
        }
        offset += n;
    }
    const bool synced = _commit(fd) == 0;
    _close(fd);
    if (!synced || !MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return Error::StorageUnavailable;
#else
    const int fd = ::open(temp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0) return Error::StorageUnavailable;
    std::size_t offset = 0;
    while (offset < bytes.size())
    {
        const auto n = ::write(fd, bytes.data() + offset, bytes.size() - offset);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0)
        {
            ::close(fd);
            return Error::StorageUnavailable;
        }
        offset += n;
    }
    const bool synced = ::fsync(fd) == 0;
    ::close(fd);
    if (!synced || ::rename(temp.c_str(), path.c_str()) != 0) return Error::StorageUnavailable;
    const int directory = ::open(path.parent_path().c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (directory < 0) return Error::StorageUnavailable;
    const bool durable = ::fsync(directory) == 0;
    ::close(directory);
    if (!durable) return Error::StorageUnavailable;
#endif
    return Error::None;
}
} // namespace
struct AprsFileStore::Impl
{
    std::filesystem::path directory;
    bool ready = false;
#if defined(_WIN32)
    HANDLE lock = INVALID_HANDLE_VALUE;
#else
    int lock = -1;
#endif
    std::vector<aprs::MessageView> messages;
    std::vector<communication::ContactView> contacts;
    std::uint64_t next_id = 1;
    explicit Impl(std::string path) : directory(std::move(path)) {}
    Error writeMessages(std::vector<aprs::MessageView>& values, std::uint64_t next)
    {
        Writer w;
        w.field(next);
        w.field(static_cast<std::uint32_t>(values.size()));
        for (auto& m : values) message(w, m);
        if (!w.ok) return Error::InvalidInput;
        return commit(directory / "messages.bin", w.bytes);
    }
};
AprsFileStore::AprsFileStore(std::string directory) : impl_(std::make_unique<Impl>(std::move(directory))) {}
AprsFileStore::~AprsFileStore()
{
#if defined(_WIN32)
    if (impl_->lock != INVALID_HANDLE_VALUE) CloseHandle(impl_->lock);
#else
    if (impl_->lock >= 0) ::close(impl_->lock);
#endif
}
Error AprsFileStore::initialize()
{
    auto& p = *impl_;
    if (p.ready) return Error::None;
    std::error_code error;
    std::filesystem::create_directories(p.directory, error);
    if (error) return Error::StorageUnavailable;
    const auto lock = p.directory / "writer.lock";
#if defined(_WIN32)
    p.lock = CreateFileW(lock.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (p.lock == INVALID_HANDLE_VALUE) return Error::Busy;
#else
    p.lock = ::open(lock.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (p.lock < 0 || ::flock(p.lock, LOCK_EX | LOCK_NB) != 0) return Error::Busy;
#endif
    std::vector<std::uint8_t> bytes;
    auto result = read(p.directory / "messages.bin", bytes);
    if (result != Error::None) return result;
    if (!bytes.empty())
    {
        Reader r{bytes};
        std::uint32_t count = 0;
        r.field(p.next_id);
        r.field(count);
        if (!r.ok || !p.next_id || count > 4096) return Error::StorageUnavailable;
        p.messages.resize(count);
        for (auto& m : p.messages)
        {
            message(r, m);
            if (!m.local_id || m.local_id >= p.next_id) r.ok = false;
        }
        if (!r.ok || r.at != bytes.size()) return Error::StorageUnavailable;
    }
    bytes.clear();
    result = read(p.directory / "contacts.bin", bytes);
    if (result != Error::None) return result;
    if (!bytes.empty())
    {
        Reader r{bytes};
        std::uint32_t count = 0;
        r.field(count);
        if (!r.ok || count > 256) return Error::StorageUnavailable;
        p.contacts.resize(count);
        for (auto& c : p.contacts) contact(r, c);
        if (!r.ok || r.at != bytes.size()) return Error::StorageUnavailable;
    }
    p.ready = true;
    return Error::None;
}
Error AprsFileStore::applyFactoryReset(const std::array<std::uint8_t, 16>& token)
{
    auto& p = *impl_;
    if (!p.ready) return Error::StorageUnavailable;
    if (std::all_of(token.begin(), token.end(), [](auto byte)
                    { return byte == 0; })) return Error::None;
    std::vector<std::uint8_t> receipt;
    const auto previous = read(p.directory / "reset-token.bin", receipt);
    if (previous != Error::None) return previous;
    if (receipt.size() == token.size() && std::equal(receipt.begin(), receipt.end(), token.begin())) return Error::None;
    Writer config;
    config.field(std::uint64_t{1});
    const aprs::Settings defaults;
    settings(config, defaults);
    auto result = commit(p.directory / "settings.bin", config.bytes);
    if (result != Error::None) return result;
    Writer radio;
    radio.field(std::uint64_t{1});
    const radio_link::RadioLinkSettings disabled;
    radioSettings(radio, disabled);
    result = commit(p.directory / "radio.bin", radio.bytes);
    if (result != Error::None) return result;
    return commit(p.directory / "reset-token.bin", {token.begin(), token.end()});
}
Error AprsFileStore::load(aprs::Settings& out, std::uint64_t& revision) const
{
    if (!impl_->ready) return Error::StorageUnavailable;
    std::vector<std::uint8_t> bytes;
    const auto error = read(impl_->directory / "settings.bin", bytes);
    if (error != Error::None) return error;
    aprs::Settings candidate;
    std::uint64_t version = 0;
    if (!bytes.empty())
    {
        Reader r{bytes};
        r.field(version);
        settings(r, candidate);
        if (!r.ok || r.at != bytes.size() || candidate.schema_version != 1) return Error::StorageUnavailable;
    }
    out = candidate;
    revision = version;
    return Error::None;
}
Error AprsFileStore::load(radio_link::RadioLinkSettings& out, std::uint64_t& revision) const
{
    if (!impl_->ready) return Error::StorageUnavailable;
    std::vector<std::uint8_t> bytes;
    const auto error = read(impl_->directory / "radio.bin", bytes);
    if (error != Error::None) return error;
    radio_link::RadioLinkSettings candidate;
    std::uint64_t version = 0;
    if (!bytes.empty())
    {
        Reader r{bytes};
        r.field(version);
        radioSettings(r, candidate);
        if (!r.ok || r.at != bytes.size() || candidate.schema_version != 1) return Error::StorageUnavailable;
    }
    out = candidate;
    revision = version;
    return Error::None;
}
Error AprsFileStore::compareExchange(std::uint64_t expected, const aprs::Settings& candidate, std::uint64_t& revision)
{
    aprs::Settings current;
    std::uint64_t actual = 0;
    const auto error = load(current, actual);
    if (error != Error::None) return error;
    if (actual != expected) return Error::RevisionConflict;
    if (actual == UINT64_MAX) return Error::NoCapacity;
    Writer w;
    w.field(actual + 1);
    settings(w, candidate);
    if (!w.ok) return Error::InvalidInput;
    const auto result = commit(impl_->directory / "settings.bin", w.bytes);
    if (result == Error::None) revision = actual + 1;
    return result;
}
Error AprsFileStore::compareExchange(std::uint64_t expected, const radio_link::RadioLinkSettings& candidate, std::uint64_t& revision)
{
    radio_link::RadioLinkSettings current;
    std::uint64_t actual = 0;
    const auto error = load(current, actual);
    if (error != Error::None) return error;
    if (actual != expected) return Error::RevisionConflict;
    if (actual == UINT64_MAX) return Error::NoCapacity;
    Writer w;
    w.field(actual + 1);
    radioSettings(w, candidate);
    if (!w.ok) return Error::InvalidInput;
    const auto result = commit(impl_->directory / "radio.bin", w.bytes);
    if (result == Error::None) revision = actual + 1;
    return result;
}
Error AprsFileStore::append(aprs::MessageView& value, bool allocate_aprs_id)
{
    auto& p = *impl_;
    if (!p.ready) return Error::StorageUnavailable;
    if (p.next_id == UINT64_MAX) return Error::NoCapacity;
    auto candidate = value;
    const auto prepared = prepareAppend(candidate, p.next_id, allocate_aprs_id);
    if (prepared != Error::None) return prepared;
    auto all = p.messages;
    if (all.size() == 4096) all.erase(all.begin());
    all.push_back(candidate);
    const auto error = p.writeMessages(all, p.next_id + 1);
    if (error != Error::None) return error;
    p.messages = std::move(all);
    ++p.next_id;
    value = candidate;
    return Error::None;
}
Error AprsFileStore::replace(const aprs::MessageView& value)
{
    auto& p = *impl_;
    if (!p.ready) return Error::StorageUnavailable;
    auto all = p.messages;
    auto it = std::find_if(all.begin(), all.end(), [&](const auto& m)
                           { return m.local_id == value.local_id; });
    if (it == all.end()) return Error::InvalidInput;
    *it = value;
    const auto error = p.writeMessages(all, p.next_id);
    if (error == Error::None) p.messages = std::move(all);
    return error;
}
Error AprsFileStore::recent(aprs::MessageView* out, std::size_t capacity, std::size_t& written) const
{
    if (!impl_->ready) return Error::StorageUnavailable;
    if (capacity && !out) return Error::InvalidInput;
    written = std::min(capacity, impl_->messages.size());
    if (written) std::copy_n(impl_->messages.data() + impl_->messages.size() - written, written, out);
    return Error::None;
}
Error AprsFileStore::sizes(std::size_t& messages, std::size_t& contacts) const
{
    messages = contacts = 0;
    if (!impl_->ready) return Error::StorageUnavailable;
    messages = impl_->messages.size();
    contacts = impl_->contacts.size();
    return Error::None;
}
Error AprsFileStore::contacts(communication::ContactView* out, std::size_t capacity, std::size_t& written) const
{
    if (!impl_->ready) return Error::StorageUnavailable;
    if (capacity && !out) return Error::InvalidInput;
    written = std::min(capacity, impl_->contacts.size());
    if (written) std::copy_n(impl_->contacts.data(), written, out);
    return Error::None;
}
Error AprsFileStore::saveContact(const communication::ContactView& value)
{
    auto& p = *impl_;
    if (!p.ready) return Error::StorageUnavailable;
    const auto* id = std::get_if<communication::AprsStationId>(&value.address.value);
    if (!id || value.address.protocol != communication::Protocol::Aprs) return Error::InvalidInput;
    auto all = p.contacts;
    auto found = std::find_if(all.begin(), all.end(), [&](const auto& c)
                              {const auto* peer=std::get_if<communication::AprsStationId>(&c.address.value);return peer&&peer->ssid==id->ssid&&peer->callsign.size==id->callsign.size&&peer->callsign.size<=6&&std::equal(peer->callsign.bytes.begin(),peer->callsign.bytes.begin()+peer->callsign.size,id->callsign.bytes.begin()); });
    if (found != all.end()) *found = value;
    else
    {
        if (all.size() == 256) return Error::NoCapacity;
        all.push_back(value);
    }
    Writer w;
    w.field(static_cast<std::uint32_t>(all.size()));
    for (auto& c : all) contact(w, c);
    if (!w.ok) return Error::InvalidInput;
    const auto error = commit(p.directory / "contacts.bin", w.bytes);
    if (error == Error::None) p.contacts = std::move(all);
    return error;
}
} // namespace platform::linux_runtime
