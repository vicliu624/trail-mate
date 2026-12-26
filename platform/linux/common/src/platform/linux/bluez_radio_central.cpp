#include "platform/linux/bluez_radio_central.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <utility>
#if defined(TRAIL_MATE_RADIO_BLUEZ_GIO)
#include <gio/gio.h>
#endif

namespace platform::linux_runtime
{
using namespace radio_link;
namespace
{
constexpr SubmitResult admitted{Admission::Accepted, Error::None};
SubmitResult denied(Error e) { return {Admission::Rejected, e}; }
std::uint64_t monotonicMs() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
[[maybe_unused]] std::string mac(const PeerBinding& p)
{
    char out[18];
    std::snprintf(out, sizeof(out), "%02X:%02X:%02X:%02X:%02X:%02X", p.address[0], p.address[1], p.address[2], p.address[3], p.address[4], p.address[5]);
    return out;
}
} // namespace
struct BluezRadioCentral::Impl
{
    BluezRadioOptions options;
    std::string error = "BlueZ central backend unavailable";
    bool ready = false, scanning = false, connecting = false, discovering = false, disconnecting = false;
    SessionToken session = 0, scan_session = 0;
    RequestId operation = 0, scan_operation = 0;
    std::uint64_t scan_deadline = 0, connect_deadline = 0, discover_deadline = 0;
    PeerBinding peer;
    std::string adapter, device, notification;
    struct OwnedEvent
    {
        BleEventView view;
        std::array<std::uint8_t, 512> data{};
    };
    std::array<OwnedEvent, 32> events{};
    OwnedEvent held;
    std::size_t head = 0, count = 0;
    bool overflow = false;
    std::array<PeerObservation, 32> peers{};
    std::size_t peer_head = 0, peer_count = 0;
    GattEndpoint subscribed;
    explicit Impl(BluezRadioOptions value) : options(std::move(value)) {}
    void emit(BleEventView event, ByteView data = {})
    {
        if (event.kind == BleEventKind::PeerDiscovered)
        {
            for (std::size_t i = 0; i < peer_count; ++i)
                if (peers[(peer_head + i) % peers.size()].peer.address == event.peer.peer.address) return;
            if (peer_count < peers.size())
            {
                peers[(peer_head + peer_count) % peers.size()] = event.peer;
                ++peer_count;
            }
            return;
        }
        if (count == events.size() || data.size > 512)
        {
            overflow = true;
            return;
        }
        auto& slot = events[(head + count) % events.size()];
        slot.view = event;
        if (data.size) std::copy_n(data.data, data.size, slot.data.data());
        slot.view.bytes = {nullptr, data.size};
        ++count;
    }
    BleEventView event(BleEventKind kind, RequestId op = 0, SessionToken token = 0)
    {
        BleEventView e;
        e.session = token ? token : session;
        e.operation = op ? op : operation;
        e.kind = kind;
        e.captured_at_us = monotonicMs() * 1000;
        return e;
    }
#if defined(TRAIL_MATE_RADIO_BLUEZ_GIO)
    GMainContext* context = nullptr;
    GDBusObjectManager* manager = nullptr;
    GDBusConnection* connection = nullptr;
    GCancellable* cancel = nullptr;
    std::uint64_t generation = 0;
    std::uint64_t retry_at = 0, retry_generation = 0;
    bool initial_retry_used = false;
    unsigned pending = 0;
    std::array<std::uint8_t, 512> output{};
    std::size_t output_size = 0, output_offset = 0;
    std::string output_path;
    BleWriteMode output_mode = BleWriteMode::WithResponse;
    std::uint16_t mtu = 23;
    enum class Call
    {
        Scan,
        StopScan,
        Connect,
        Subscribe,
        Write,
        Disconnect
    };
    struct Reply
    {
        Impl* self;
        Call call;
        SessionToken session;
        RequestId operation;
        std::uint64_t generation;
    };
    struct Scope
    {
        GMainContext* c;
        explicit Scope(GMainContext* v) : c(v) { g_main_context_push_thread_default(c); }
        ~Scope() { g_main_context_pop_thread_default(c); }
    };
    static void ownerChanged(GObject*, GParamSpec*, gpointer data)
    {
        auto& p = *static_cast<Impl*>(data);
        if (!p.ready) return;
        // ObjectManager invalidates its proxies when the daemon owner changes.
        // Invalidate our own pending replies and endpoint/session state as well.
        p.ready = false;
        ++p.generation;
        g_cancellable_cancel(p.cancel);
        p.head = p.count = 0;
        p.peer_head = p.peer_count = 0;
        p.overflow = false;
        if (p.scanning)
        {
            auto e = p.event(BleEventKind::Failed, p.scan_operation, p.scan_session);
            e.error = Error::BackendUnavailable;
            p.emit(e);
        }
        p.scanning = p.connecting = p.discovering = p.disconnecting = false;
        p.device.clear();
        p.notification.clear();
        p.output_size = p.output_offset = 0;
        if (p.session) p.emit(p.event(BleEventKind::Disconnected));
        p.error = "BlueZ service owner changed";
    }
    static std::string string(GDBusProxy* p, const char* property)
    {
        auto* v = g_dbus_proxy_get_cached_property(p, property);
        std::string s;
        if (v && g_variant_is_of_type(v, G_VARIANT_TYPE_STRING)) s = g_variant_get_string(v, nullptr);
        if (v) g_variant_unref(v);
        return s;
    }
    static bool boolean(GDBusProxy* p, const char* property)
    {
        auto* v = g_dbus_proxy_get_cached_property(p, property);
        bool b = v && g_variant_is_of_type(v, G_VARIANT_TYPE_BOOLEAN) && g_variant_get_boolean(v);
        if (v) g_variant_unref(v);
        return b;
    }
    static std::array<std::uint8_t, 16> uuid(const std::string& value)
    {
        std::array<std::uint8_t, 16> out{};
        unsigned i = 0, nibble = 0;
        bool half = false;
        for (char c : value)
        {
            if (c == '-') continue;
            unsigned v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10
                                                      : c >= 'A' && c <= 'F'   ? c - 'A' + 10
                                                                               : 99;
            if (v > 15) return {};
            if (!half)
            {
                nibble = v;
                half = true;
            }
            else
            {
                if (i == 16) return {};
                out[i++] = static_cast<std::uint8_t>((nibble << 4) | v);
                half = false;
            }
        }
        return i == 16 && !half ? out : std::array<std::uint8_t, 16>{};
    }
    GDBusProxy* proxy(const std::string& path, const char* interface)
    {
        auto* value = g_dbus_object_manager_get_interface(manager, path.c_str(), interface);
        return value ? G_DBUS_PROXY(value) : nullptr;
    }
    static GVariant* optionsVariant()
    {
        GVariantBuilder b;
        g_variant_builder_init(&b, G_VARIANT_TYPE("a{sv}"));
        return g_variant_builder_end(&b);
    }
    void call(const std::string& path, const char* iface, const char* method, GVariant* parameters, Call kind, SessionToken token, RequestId op)
    {
        Scope scope(context);
        ++pending;
        // Connect includes controller establishment and service resolution. Keep
        // its budget below the adapter's 15-second overall connection deadline.
        const int timeout = kind == Call::Connect ? 12000 : 5000;
        g_dbus_connection_call(connection, "org.bluez", path.c_str(), iface, method, parameters, nullptr, G_DBUS_CALL_FLAGS_NONE, timeout, cancel, replied, new Reply{this, kind, token, op, generation});
    }
    static void replied(GObject* source, GAsyncResult* result, gpointer opaque)
    {
        std::unique_ptr<Reply> reply(static_cast<Reply*>(opaque));
        auto& p = *reply->self;
        --p.pending;
        GError* error = nullptr;
        auto* value = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), result, &error);
        if (reply->generation != p.generation)
        {
            if (value) g_variant_unref(value);
            g_clear_error(&error);
            return;
        }
        if (!value)
        {
            // BlueZ can abort establishment before ATT. Retry only this Connect,
            // with the same session and deadline. Never replay a GATT write.
            if (reply->call == Call::Connect && !p.initial_retry_used && !p.disconnecting &&
                reply->session == p.session && reply->operation == p.operation && error &&
                g_dbus_error_is_remote_error(error) &&
                g_str_has_suffix(error->message, ": le-connection-abort-by-local") &&
                monotonicMs() + 2000 < p.connect_deadline)
            {
                p.initial_retry_used = true;
                p.retry_at = monotonicMs() + 750;
                p.retry_generation = p.generation;
                g_clear_error(&error);
                return;
            }
            p.error = error ? error->message : "BlueZ method failed";
            std::fprintf(stderr, "[Radio][BlueZ] operation=%llu method=%u: %s\n", static_cast<unsigned long long>(reply->operation), static_cast<unsigned>(reply->call), p.error.c_str());
            auto e = p.event(BleEventKind::Failed, reply->operation, reply->session);
            e.error = Error::BackendUnavailable;
            p.emit(e);
            if (reply->call == Call::Disconnect)
            {
                p.disconnecting = false;
                // Disconnect is terminal for this local session even when the
                // peer already vanished. A stale path would reject every retry.
                p.device.clear();
                p.emit(p.event(BleEventKind::Disconnected, reply->operation, reply->session));
            }
            g_clear_error(&error);
            return;
        }
        g_variant_unref(value);
        switch (reply->call)
        {
        case Call::Scan:
            p.scanning = true;
            p.publishDevices();
            break;
        case Call::StopScan:
            p.scanning = false;
            p.emit(p.event(BleEventKind::ScanComplete, reply->operation, reply->session));
            break;
        case Call::Connect:
            p.connecting = false;
            p.emit(p.event(BleEventKind::Connected, reply->operation, reply->session));
            break;
        case Call::Subscribe:
            p.emit(p.event(BleEventKind::SubscriptionComplete, reply->operation, reply->session));
            break;
        case Call::Write:
            p.output_offset += std::min<std::size_t>(p.mtu - 3, p.output_size - p.output_offset);
            if (p.output_offset < p.output_size) p.writeChunk();
            else
            {
                p.output_size = 0;
                p.emit(p.event(BleEventKind::WriteComplete, reply->operation, reply->session));
            }
            break;
        case Call::Disconnect:
            p.disconnecting = false;
            p.device.clear();
            p.emit(p.event(BleEventKind::Disconnected, reply->operation, reply->session));
            break;
        }
    }
    void writeChunk()
    {
        const auto n = std::min<std::size_t>(mtu - 3, output_size - output_offset);
        auto* bytes = g_variant_new_fixed_array(G_VARIANT_TYPE_BYTE, output.data() + output_offset, n, 1);
        GVariantBuilder opts;
        g_variant_builder_init(&opts, G_VARIANT_TYPE("a{sv}"));
        g_variant_builder_add(&opts, "{sv}", "type", g_variant_new_string(output_mode == BleWriteMode::WithResponse ? "request" : "command"));
        call(output_path, "org.bluez.GattCharacteristic1", "WriteValue", g_variant_new("(@ay@a{sv})", bytes, g_variant_builder_end(&opts)), Call::Write, session, operation);
    }
    void observeDevice(GDBusProxy* p)
    {
        const std::string path = g_dbus_proxy_get_object_path(p);
        if (path.rfind(adapter + "/", 0) != 0) return;
        if (scanning)
        {
            const auto address = string(p, "Address");
            unsigned octet[6]{};
            if (std::sscanf(address.c_str(), "%x:%x:%x:%x:%x:%x", &octet[0], &octet[1], &octet[2], &octet[3], &octet[4], &octet[5]) == 6)
            {
                auto e = event(BleEventKind::PeerDiscovered, scan_operation, scan_session);
                e.peer.peer.selected = true;
                for (unsigned i = 0; i < 6; ++i) e.peer.peer.address[i] = static_cast<std::uint8_t>(octet[i]);
                e.peer.peer.address_type = string(p, "AddressType") == "random" ? 1 : 0;
                const auto name = string(p, "Name");
                e.peer.advertised_name.size = static_cast<std::uint16_t>(std::min<std::size_t>(32, name.size()));
                std::copy_n(name.data(), e.peer.advertised_name.size, e.peer.advertised_name.bytes.data());
                emit(e);
            }
        }
        if (connecting && g_ascii_strcasecmp(string(p, "Address").c_str(), mac(peer).c_str()) == 0 && (string(p, "AddressType") == "random" ? 1 : 0) == peer.address_type)
        {
            device = path;
            connecting = false;
            call(device, "org.bluez.Device1", "Connect", nullptr, Call::Connect, session, operation);
        }
    }
    void publishDevices()
    {
        auto* objects = g_dbus_object_manager_get_objects(manager);
        for (auto* it = objects; it; it = it->next)
        {
            auto* value = g_dbus_object_get_interface(G_DBUS_OBJECT(it->data), "org.bluez.Device1");
            if (value)
            {
                observeDevice(G_DBUS_PROXY(value));
                g_object_unref(value);
            }
        }
        g_list_free_full(objects, g_object_unref);
    }
    void discoverNow()
    {
        auto* p = proxy(device, "org.bluez.Device1");
        if (!p) return;
        const bool resolved = boolean(p, "ServicesResolved");
        g_object_unref(p);
        if (!resolved) return;
        auto* objects = g_dbus_object_manager_get_objects(manager);
        for (auto* it = objects; it; it = it->next)
        {
            auto* value = g_dbus_object_get_interface(G_DBUS_OBJECT(it->data), "org.bluez.GattCharacteristic1");
            if (!value) continue;
            auto* ch = G_DBUS_PROXY(value);
            const auto path = std::string(g_dbus_proxy_get_object_path(ch));
            if (path.rfind(device + "/", 0) == 0)
            {
                auto* service_value = g_dbus_proxy_get_cached_property(ch, "Service");
                const std::string service_path = service_value ? g_variant_get_string(service_value, nullptr) : "";
                if (service_value) g_variant_unref(service_value);
                auto* service = proxy(service_path, "org.bluez.GattService1");
                if (service)
                {
                    auto e = event(BleEventKind::EndpointDiscovered);
                    e.endpoint.service_uuid = uuid(string(service, "UUID"));
                    e.endpoint.characteristic_uuid = uuid(string(ch, "UUID"));
                    auto* flags = g_dbus_proxy_get_cached_property(ch, "Flags");
                    if (flags)
                    {
                        GVariantIter iter;
                        g_variant_iter_init(&iter, flags);
                        const char* flag = nullptr;
                        while (g_variant_iter_next(&iter, "&s", &flag))
                        {
                            if (!std::strcmp(flag, "write")) e.properties.write = true;
                            if (!std::strcmp(flag, "write-without-response")) e.properties.write_without_response = true;
                            if (!std::strcmp(flag, "notify")) e.properties.notify = true;
                            if (!std::strcmp(flag, "indicate")) e.properties.indicate = true;
                        }
                        g_variant_unref(flags);
                    }
                    emit(e);
                    g_object_unref(service);
                }
            }
            g_object_unref(value);
        }
        g_list_free_full(objects, g_object_unref);
        discovering = false;
        emit(event(BleEventKind::DiscoveryComplete));
    }
    std::string characteristic(const GattEndpoint& endpoint)
    {
        std::string found;
        auto* objects = g_dbus_object_manager_get_objects(manager);
        for (auto* it = objects; it; it = it->next)
        {
            auto* value = g_dbus_object_get_interface(G_DBUS_OBJECT(it->data), "org.bluez.GattCharacteristic1");
            if (!value) continue;
            auto* p = G_DBUS_PROXY(value);
            const std::string path = g_dbus_proxy_get_object_path(p);
            if (path.rfind(device + "/", 0) == 0 && uuid(string(p, "UUID")) == endpoint.characteristic_uuid)
            {
                auto* service_value = g_dbus_proxy_get_cached_property(p, "Service");
                if (service_value)
                {
                    auto* service = proxy(g_variant_get_string(service_value, nullptr), "org.bluez.GattService1");
                    if (service)
                    {
                        if (uuid(string(service, "UUID")) == endpoint.service_uuid) found = path;
                        g_object_unref(service);
                    }
                    g_variant_unref(service_value);
                }
            }
            g_object_unref(value);
        }
        g_list_free_full(objects, g_object_unref);
        return found;
    }
    static void changed(GDBusObjectManagerClient*, GDBusObjectProxy*, GDBusProxy* proxy, GVariant* changed, const gchar* const*, gpointer data)
    {
        auto& p = *static_cast<Impl*>(data);
        if (p.disconnecting) return;
        const std::string path = g_dbus_proxy_get_object_path(proxy);
        const std::string iface = g_dbus_proxy_get_interface_name(proxy);
        if (iface == "org.bluez.Device1")
        {
            p.observeDevice(proxy);
            if (path == p.device)
            {
                gboolean connected = true;
                if (g_variant_lookup(changed, "Connected", "b", &connected) && !connected)
                {
                    ++p.generation;
                    g_cancellable_cancel(p.cancel);
                    g_object_unref(p.cancel);
                    p.cancel = g_cancellable_new();
                    p.device.clear();
                    p.notification.clear();
                    p.connecting = p.discovering = false;
                    p.output_size = 0;
                    p.emit(p.event(BleEventKind::Disconnected));
                }
                if (p.discovering) p.discoverNow();
            }
        }
        if (path == p.notification && iface == "org.bluez.GattCharacteristic1")
        {
            auto* value = g_variant_lookup_value(changed, "Value", G_VARIANT_TYPE("ay"));
            if (!value) return;
            gsize size = 0;
            const auto* bytes = static_cast<const std::uint8_t*>(g_variant_get_fixed_array(value, &size, 1));
            auto e = p.event(BleEventKind::Notification);
            e.endpoint = p.subscribed;
            p.emit(e, {bytes, size});
            g_variant_unref(value);
        }
    }
    static void added(GDBusObjectManager*, GDBusObject* object, gpointer data)
    {
        auto& p = *static_cast<Impl*>(data);
        auto* v = g_dbus_object_get_interface(object, "org.bluez.Device1");
        if (v)
        {
            p.observeDevice(G_DBUS_PROXY(v));
            g_object_unref(v);
        }
    }
#endif
};

BluezRadioCentral::BluezRadioCentral(BluezRadioOptions options) : impl_(std::make_unique<Impl>(std::move(options))) {}
BluezRadioCentral::~BluezRadioCentral()
{
#if defined(TRAIL_MATE_RADIO_BLUEZ_GIO)
    auto& p = *impl_;
    if (p.cancel) g_cancellable_cancel(p.cancel);
    if (p.context)
        while (p.pending) g_main_context_iteration(p.context, true);
    if (p.manager) g_signal_handlers_disconnect_by_data(p.manager, &p);
    if (p.manager) g_object_unref(p.manager);
    if (p.connection) g_object_unref(p.connection);
    if (p.cancel) g_object_unref(p.cancel);
    if (p.context) g_main_context_unref(p.context);
#endif
}
bool BluezRadioCentral::initialize()
{
#if defined(TRAIL_MATE_RADIO_BLUEZ_GIO)
    auto& p = *impl_;
    if (p.ready) return true;
    // A failed first attempt (for example, no powered controller) must not
    // permanently poison this instance. No operations are admitted until ready.
    if (p.context)
    {
        if (p.cancel) g_cancellable_cancel(p.cancel);
        while (p.pending) g_main_context_iteration(p.context, true);
        if (p.manager) g_signal_handlers_disconnect_by_data(p.manager, &p);
        if (p.manager) g_object_unref(p.manager);
        if (p.connection) g_object_unref(p.connection);
        if (p.cancel) g_object_unref(p.cancel);
        g_main_context_unref(p.context);
        p.manager = nullptr;
        p.connection = nullptr;
        p.cancel = nullptr;
        p.context = nullptr;
        p.adapter.clear();
    }
    p.context = g_main_context_new();
    Impl::Scope scope(p.context);
    p.cancel = g_cancellable_new();
    GError* error = nullptr;
    if (p.options.bus_address.empty()) p.manager = g_dbus_object_manager_client_new_for_bus_sync(G_BUS_TYPE_SYSTEM, G_DBUS_OBJECT_MANAGER_CLIENT_FLAGS_DO_NOT_AUTO_START, "org.bluez", "/", nullptr, nullptr, nullptr, p.cancel, &error);
    else
    {
        p.connection = g_dbus_connection_new_for_address_sync(p.options.bus_address.c_str(), static_cast<GDBusConnectionFlags>(G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT | G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION), nullptr, p.cancel, &error);
        if (p.connection) p.manager = g_dbus_object_manager_client_new_sync(p.connection, G_DBUS_OBJECT_MANAGER_CLIENT_FLAGS_DO_NOT_AUTO_START, "org.bluez", "/", nullptr, nullptr, nullptr, p.cancel, &error);
    }
    if (!p.manager)
    {
        p.error = error ? error->message : "BlueZ ObjectManager unavailable";
        g_clear_error(&error);
        return false;
    }
    if (!p.connection) p.connection = G_DBUS_CONNECTION(g_object_ref(g_dbus_object_manager_client_get_connection(G_DBUS_OBJECT_MANAGER_CLIENT(p.manager))));
    auto* objects = g_dbus_object_manager_get_objects(p.manager);
    unsigned found = 0;
    for (auto* it = objects; it; it = it->next)
    {
        auto* value = g_dbus_object_get_interface(G_DBUS_OBJECT(it->data), "org.bluez.Adapter1");
        if (value)
        {
            auto* proxy = G_DBUS_PROXY(value);
            const std::string path = g_dbus_proxy_get_object_path(proxy);
            if (Impl::boolean(proxy, "Powered") && (p.options.adapter_path.empty() || p.options.adapter_path == path))
            {
                p.adapter = path;
                ++found;
            }
            g_object_unref(value);
        }
    }
    g_list_free_full(objects, g_object_unref);
    if (found != 1)
    {
        p.error = "Select exactly one powered Bluetooth controller";
        return false;
    }
    // This central serves BLE radio adapters. Configure the caller's discovery
    // transport before admitting scans, including scans started by reconnect.
    GVariantBuilder filter;
    g_variant_builder_init(&filter, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_add(&filter, "{sv}", "Transport", g_variant_new_string("le"));
    auto* filtered = g_dbus_connection_call_sync(p.connection, "org.bluez", p.adapter.c_str(), "org.bluez.Adapter1", "SetDiscoveryFilter",
                                                 g_variant_new("(a{sv})", &filter), G_VARIANT_TYPE_UNIT, G_DBUS_CALL_FLAGS_NONE, 5000, p.cancel, &error);
    if (!filtered)
    {
        p.error = error ? error->message : "LE discovery filter unavailable";
        g_clear_error(&error);
        return false;
    }
    g_variant_unref(filtered);
    g_signal_connect(p.manager, "interface-proxy-properties-changed", G_CALLBACK(Impl::changed), &p);
    g_signal_connect(p.manager, "object-added", G_CALLBACK(Impl::added), &p);
    g_signal_connect(p.manager, "notify::name-owner", G_CALLBACK(Impl::ownerChanged), &p);
    p.ready = true;
    p.error.clear();
    return true;
#else
    return false;
#endif
}
const std::string& BluezRadioCentral::error() const { return impl_->error; }
SubmitResult BluezRadioCentral::scan(SessionToken session, RequestId operation, std::uint32_t duration)
{
    auto& p = *impl_;
    if (!p.ready) return denied(Error::BackendUnavailable);
    if (!session || !operation || !duration || duration > 60000) return denied(Error::InvalidInput);
#if defined(TRAIL_MATE_RADIO_BLUEZ_GIO)
    if (p.scanning || p.connecting) return denied(Error::Busy);
    p.scan_session = session;
    p.scan_operation = operation;
    p.scan_deadline = monotonicMs() + duration;
    p.call(p.adapter, "org.bluez.Adapter1", "StartDiscovery", nullptr, Impl::Call::Scan, session, operation);
    return admitted;
#else
    return denied(Error::BackendUnavailable);
#endif
}
void BluezRadioCentral::stopScan(SessionToken session, RequestId operation)
{
#if defined(TRAIL_MATE_RADIO_BLUEZ_GIO)
    auto& p = *impl_;
    if (p.ready && p.scanning && session == p.scan_session) p.call(p.adapter, "org.bluez.Adapter1", "StopDiscovery", nullptr, Impl::Call::StopScan, session, operation);
#else
    (void)session;
    (void)operation;
#endif
}
SubmitResult BluezRadioCentral::connect(const PeerBinding& peer, SessionToken session, RequestId operation)
{
    auto& p = *impl_;
    if (!p.ready) return denied(Error::BackendUnavailable);
    if (!peer.selected || !session || !operation) return denied(Error::InvalidInput);
#if defined(TRAIL_MATE_RADIO_BLUEZ_GIO)
    if (p.connecting || p.disconnecting || !p.device.empty()) return denied(Error::Busy);
    p.peer = peer;
    p.session = session;
    p.operation = operation;
    p.connecting = true;
    p.initial_retry_used = false;
    p.retry_at = 0;
    p.connect_deadline = monotonicMs() + 12000;
    p.publishDevices();
    if (p.connecting && !p.scanning)
    {
        p.scan_session = session;
        p.scan_operation = operation;
        p.scan_deadline = p.connect_deadline;
        p.call(p.adapter, "org.bluez.Adapter1", "StartDiscovery", nullptr, Impl::Call::Scan, session, operation);
    }
    return admitted;
#else
    return denied(Error::BackendUnavailable);
#endif
}
SubmitResult BluezRadioCentral::discover(SessionToken session, RequestId operation)
{
    auto& p = *impl_;
    if (!p.ready) return denied(Error::BackendUnavailable);
    if (session != p.session) return denied(Error::StaleSession);
#if defined(TRAIL_MATE_RADIO_BLUEZ_GIO)
    if (p.device.empty()) return denied(Error::Disconnected);
    p.operation = operation;
    p.discovering = true;
    // Allow cold service/descriptor enumeration before the adapter's 35 s cap.
    p.discover_deadline = monotonicMs() + 30000;
    p.discoverNow();
    return admitted;
#else
    return denied(Error::BackendUnavailable);
#endif
}
SubmitResult BluezRadioCentral::subscribe(SessionToken session, RequestId operation, const GattEndpoint& endpoint)
{
    auto& p = *impl_;
    if (!p.ready) return denied(Error::BackendUnavailable);
    if (session != p.session) return denied(Error::StaleSession);
#if defined(TRAIL_MATE_RADIO_BLUEZ_GIO)
    const auto path = p.characteristic(endpoint);
    if (path.empty()) return denied(Error::Unsupported);
    p.notification = path;
    p.operation = operation;
    p.subscribed = endpoint;
    p.call(path, "org.bluez.GattCharacteristic1", "StartNotify", nullptr, Impl::Call::Subscribe, session, operation);
    return admitted;
#else
    return denied(Error::BackendUnavailable);
#endif
}
SubmitResult BluezRadioCentral::write(SessionToken session, RequestId operation, const GattEndpoint& endpoint, ByteView bytes, BleWriteMode mode)
{
    auto& p = *impl_;
    if (!p.ready) return denied(Error::BackendUnavailable);
    if (session != p.session) return denied(Error::StaleSession);
#if defined(TRAIL_MATE_RADIO_BLUEZ_GIO)
    if (p.output_size) return denied(Error::Busy);
    if (!bytes.data || !bytes.size || bytes.size > p.output.size()) return denied(Error::InvalidInput);
    const auto path = p.characteristic(endpoint);
    if (path.empty()) return denied(Error::Unsupported);
    std::copy_n(bytes.data, bytes.size, p.output.data());
    p.output_size = bytes.size;
    p.output_offset = 0;
    p.output_path = path;
    p.output_mode = mode;
    p.operation = operation;
    auto* proxy = p.proxy(path, "org.bluez.GattCharacteristic1");
    if (proxy)
    {
        auto* value = g_dbus_proxy_get_cached_property(proxy, "MTU");
        if (value)
        {
            const auto mtu = g_variant_get_uint16(value);
            p.mtu = std::max<std::uint16_t>(23, mtu);
            g_variant_unref(value);
        }
        g_object_unref(proxy);
    }
    p.writeChunk();
    return admitted;
#else
    return denied(Error::BackendUnavailable);
#endif
}
void BluezRadioCentral::disconnect(SessionToken session)
{
    auto& p = *impl_;
    if (session != p.session) return;
#if defined(TRAIL_MATE_RADIO_BLUEZ_GIO)
    if (!p.ready)
    {
        p.emit(p.event(BleEventKind::Disconnected));
        return;
    }
    p.disconnecting = true;
    p.retry_at = 0;
    p.connecting = p.discovering = false;
    p.notification.clear();
    ++p.generation;
    g_cancellable_cancel(p.cancel);
    while (p.pending) g_main_context_iteration(p.context, true);
    g_object_unref(p.cancel);
    p.cancel = g_cancellable_new();
    p.output_size = 0;
    if (p.device.empty())
    {
        p.disconnecting = false;
        p.emit(p.event(BleEventKind::Disconnected));
        return;
    }
    p.call(p.device, "org.bluez.Device1", "Disconnect", nullptr, Impl::Call::Disconnect, session, p.operation);
#endif
}
bool BluezRadioCentral::pollEvent(BleEventView& out)
{
    auto& p = *impl_;
#if defined(TRAIL_MATE_RADIO_BLUEZ_GIO)
    if (p.context)
        for (unsigned i = 0; i < 16 && g_main_context_pending(p.context); ++i) g_main_context_iteration(p.context, false);
    if (p.retry_at && monotonicMs() >= p.retry_at)
    {
        p.retry_at = 0;
        if (p.ready && !p.disconnecting && p.retry_generation == p.generation && !p.device.empty())
        {
            if (monotonicMs() < p.connect_deadline)
                p.call(p.device, "org.bluez.Device1", "Connect", nullptr, Impl::Call::Connect, p.session, p.operation);
            else
            {
                auto failed = p.event(BleEventKind::Failed);
                failed.error = Error::Disconnected;
                p.emit(failed);
            }
        }
    }
    if (p.scanning && monotonicMs() >= p.scan_deadline)
    {
        p.scanning = false;
        p.call(p.adapter, "org.bluez.Adapter1", "StopDiscovery", nullptr, Impl::Call::StopScan, p.scan_session, p.scan_operation);
    }
    if (p.connecting && monotonicMs() >= p.connect_deadline)
    {
        p.connecting = false;
        auto e = p.event(BleEventKind::Failed);
        e.error = Error::Disconnected;
        p.emit(e);
    }
    if (p.discovering && monotonicMs() >= p.discover_deadline)
    {
        p.discovering = false;
        auto e = p.event(BleEventKind::Failed);
        e.error = Error::Disconnected;
        p.emit(e);
    }
#endif
    if (p.overflow)
    {
        p.overflow = false;
        out = p.event(BleEventKind::IngressLoss);
        out.error = Error::NoCapacity;
        return true;
    }
    if (!p.count) return false;
    p.held = p.events[p.head];
    p.head = (p.head + 1) % p.events.size();
    --p.count;
    out = p.held.view;
    out.bytes.data = out.bytes.size ? p.held.data.data() : nullptr;
    return true;
}
SubmitResult BluezRadioCentral::requestScan(RequestId operation, std::uint32_t duration)
{
    impl_->peer_head = impl_->peer_count = 0;
    return scan(UINT64_MAX, operation, duration);
}
void BluezRadioCentral::stopScan(RequestId operation) { stopScan(UINT64_MAX, operation); }
bool BluezRadioCentral::pollPeer(PeerObservation& out)
{
    auto& p = *impl_;
    if (!p.peer_count) return false;
    out = p.peers[p.peer_head];
    p.peer_head = (p.peer_head + 1) % p.peers.size();
    --p.peer_count;
    return true;
}
} // namespace platform::linux_runtime
