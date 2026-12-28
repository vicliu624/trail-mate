#include "platform/linux/detail/aprs_sleep_monitor.h"
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#if defined(TRAIL_MATE_RADIO_BLUEZ_GIO)
#include <gio/gio.h>
#include <gio/gunixfdlist.h>
#include <unistd.h>
#endif

namespace platform::linux_runtime::detail
{
struct AprsSleepMonitor::Impl
{
    bool sleeping = false;
#if defined(TRAIL_MATE_RADIO_BLUEZ_GIO)
    GMainContext* context = g_main_context_new();
    GDBusConnection* bus = nullptr;
    GDBusProxy* proxy = nullptr;
    std::string owner;
    bool owner_dirty = true;
    int inhibitor = -1;
    std::int64_t retry_at = 0, release_at = 0;
    std::uint64_t delay_limit = 5000000;
    static constexpr const char* path = "/org/freedesktop/login1";
    static constexpr const char* interface = "org.freedesktop.login1.Manager";
    static std::int64_t now() { return g_get_monotonic_time(); }
    void release()
    {
        if (inhibitor >= 0) ::close(inhibitor);
        inhibitor = -1;
    }
    void setSleeping(bool value)
    {
        if (value && !sleeping)
        {
            // Leave headroom for logind's own deadline. Duplicate signals must
            // not extend our allowance; the suspension hold survives release.
            release_at = now() + static_cast<std::int64_t>(std::min<std::uint64_t>(5000000, delay_limit) * 4 / 5);
        }
        if (!value && sleeping)
        {
            release();
            retry_at = 0;
        }
        sleeping = value;
    }
    void acquire()
    {
        if (inhibitor >= 0 || owner.empty()) return;
        GError* error = nullptr;
        GUnixFDList* descriptors = nullptr;
        auto* reply = g_dbus_connection_call_with_unix_fd_list_sync(
            bus, owner.c_str(), path, interface, "Inhibit",
            g_variant_new("(ssss)", "sleep", "Trail Mate APRS", "Stop radio and persist pending APRS state", "delay"),
            G_VARIANT_TYPE("(h)"), G_DBUS_CALL_FLAGS_NONE, 1000, nullptr, &descriptors, nullptr, &error);
        if (reply && descriptors)
        {
            gint handle = -1;
            g_variant_get(reply, "(h)", &handle);
            inhibitor = g_unix_fd_list_get(descriptors, handle, &error);
        }
        if (inhibitor < 0)
            std::fprintf(stderr, "[APRS][Sleep] delay inhibitor unavailable: %s\n", error ? error->message : "missing descriptor");
        if (error) g_error_free(error);
        if (reply) g_variant_unref(reply);
        if (descriptors) g_object_unref(descriptors);
        retry_at = now() + 5000000;
    }
    void refreshOwner()
    {
        owner_dirty = false;
        release();
        auto* name = g_dbus_proxy_get_name_owner(proxy);
        owner = name ? name : "";
        g_free(name);
        // A vanished daemon is not a resume event. Retain an existing hold
        // until the replacement owner reports its current preparing state.
        if (owner.empty()) return;
        acquire();
        GError* error = nullptr;
        auto* reply = g_dbus_connection_call_sync(
            bus, owner.c_str(), path, "org.freedesktop.DBus.Properties", "GetAll",
            g_variant_new("(s)", interface), G_VARIANT_TYPE("(a{sv})"),
            G_DBUS_CALL_FLAGS_NONE, 1000, nullptr, &error);
        if (reply)
        {
            auto* properties = g_variant_get_child_value(reply, 0);
            g_variant_lookup(properties, "InhibitDelayMaxUSec", "t", &delay_limit);
            gboolean active = false;
            if (g_variant_lookup(properties, "PreparingForSleep", "b", &active)) setSleeping(active);
            g_variant_unref(properties);
            g_variant_unref(reply);
        }
        if (error) g_error_free(error);
    }
    void clear()
    {
        release();
        if (proxy)
        {
            g_signal_handlers_disconnect_by_data(proxy, this);
            g_object_unref(proxy);
            proxy = nullptr;
        }
        if (bus) g_object_unref(bus);
        bus = nullptr;
        owner.clear();
        owner_dirty = true;
    }
    void poll()
    {
        g_main_context_push_thread_default(context);
        if (bus && g_dbus_connection_is_closed(bus)) clear();
        if (!proxy && now() >= retry_at)
        {
            clear();
            GError* error = nullptr;
            bus = g_bus_get_sync(G_BUS_TYPE_SYSTEM, nullptr, &error);
            if (bus)
                proxy = g_dbus_proxy_new_sync(bus, static_cast<GDBusProxyFlags>(G_DBUS_PROXY_FLAGS_DO_NOT_AUTO_START | G_DBUS_PROXY_FLAGS_DO_NOT_LOAD_PROPERTIES),
                                              nullptr, "org.freedesktop.login1", path, interface, nullptr, &error);
            if (error) g_error_free(error);
            if (proxy)
            {
                g_signal_connect(proxy, "notify::g-name-owner", G_CALLBACK(+[](GObject*, GParamSpec*, gpointer data)
                                                                           { static_cast<Impl*>(data)->owner_dirty = true; }),
                                 this);
                g_signal_connect(proxy, "g-signal", G_CALLBACK(+[](GDBusProxy*, gchar*, gchar* name, GVariant* args, gpointer data)
                                                               {
                    if (std::strcmp(name, "PrepareForSleep") == 0 && g_variant_is_of_type(args, G_VARIANT_TYPE("(b)")))
                    {
                        gboolean active = false;
                        g_variant_get(args, "(b)", &active);
                        static_cast<Impl*>(data)->setSleeping(active);
                    } }),
                                 this);
            }
            retry_at = now() + 5000000;
        }
        for (unsigned budget = 0; budget < 32 && g_main_context_pending(context); ++budget)
            g_main_context_iteration(context, false);
        if (proxy && owner_dirty) refreshOwner();
        if (proxy && !sleeping && inhibitor < 0 && now() >= retry_at) acquire();
        g_main_context_pop_thread_default(context);
    }
    ~Impl()
    {
        clear();
        // Both handlers using this instance are disconnected. GIO defers
        // disposal of proxy subscriptions to this private context. Dispatch
        // only ready work with the same nonblocking budget as poll().
        for (unsigned budget = 0; budget < 32 && g_main_context_pending(context); ++budget)
            g_main_context_iteration(context, false);
        g_main_context_unref(context);
    }
#endif
};
AprsSleepMonitor::AprsSleepMonitor() : impl_(std::make_unique<Impl>()) {}
AprsSleepMonitor::~AprsSleepMonitor() = default;
void AprsSleepMonitor::poll()
{
#if defined(TRAIL_MATE_RADIO_BLUEZ_GIO)
    impl_->poll();
#endif
}
bool AprsSleepMonitor::preparing() const { return impl_->sleeping; }
bool AprsSleepMonitor::protectedByInhibitor() const
{
#if defined(TRAIL_MATE_RADIO_BLUEZ_GIO)
    return impl_->inhibitor >= 0;
#else
    return false;
#endif
}
void AprsSleepMonitor::complete(bool quiescent)
{
#if defined(TRAIL_MATE_RADIO_BLUEZ_GIO)
    if (impl_->sleeping && (quiescent || Impl::now() >= impl_->release_at))
        impl_->release();
#else
    (void)quiescent;
#endif
}
} // namespace platform::linux_runtime::detail
