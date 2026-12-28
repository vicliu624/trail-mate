#include "ui/shell_ui_runner.h"
#include "ui/incoming_notice_selection.h"
#include "ui/presentation_sources/recent_inbox.h"
#include "ui/runtime/ui_feedback.h"
#include "ui/widgets/system_notification.h"
#if defined(TRAIL_MATE_LINUX_APRS)
#include "ui_aprs_runtime/pages.h"
#endif
#include "platform/linux/tmap_creation.h"
#include "ui/app_runtime.h"
#include "ui/assets/fonts/bundled_font_root.h"
#include "ui/input/keyboard_shortcuts.h"
#include "ui/input/pager_navigation.h"

#include <chrono>
#include <cstdint>
#include <deque>
#include <stdexcept>
#include <thread>
#include <vector>

#include "lvgl.h"

#include "app/input_event.h"
#include "app/linux_app_facade.h"
#include "core/canvas.h"
#include "core/display_profile.h"
#include "platform/linux/application_lifecycle.h"
#include "platform/linux/packet_radio.h"
#include "platform/linux/resource_pack_policy.h"
#include "platform/linux/runtime_paths.h"
#if defined(TRAIL_MATE_CARDPUTER_ZERO_LINUX)
#include "platform/linux/backlight_screen.h"
#include "platform/linux/cardputer_cap.h"
#include "platform/linux/iio_sensors.h"
#include "platform/ui/gps_runtime.h"
#include "ui/components/screen_saver_overlay.h"
#endif
#include "platform/ui/device_runtime.h"
#include "platform/ui/quick_controls_runtime.h"
#include "platform/ui/settings_store.h"
#include "ui/agenda_runtime_binding.h"
#include "ui/localization.h"
#include "ui/lvgl_text_input.h"
#include "ui/runtime/memory_profile.h"
#include "ui/screens/geocaching/geocaching_page_shell.h"
#include "ui/screens/team/team_page_activity_sink.h"
#include "ui/screens/team/team_page_shell.h"
#include "ui/shared_ui_shell.h"
#include "ui/voice_runtime_binding.h"

namespace trailmate::cardputer_zero::linux_ui
{
namespace
{

using clock = std::chrono::steady_clock;

constexpr auto kFrameTime = std::chrono::milliseconds(16);
constexpr std::uint32_t kLvglFunctionKeyF1 = 0x110001U;

std::chrono::steady_clock::time_point g_lvgl_start_time = clock::now();

// ---------------------------------------------------------------------------
// Shared helpers
// ---------------------------------------------------------------------------

[[nodiscard]] std::uint32_t mapInputEvent(const app::InputEvent& event) noexcept
{
    switch (event.key)
    {
    case app::InputKey::Character:
        return event.text == '\0' ? 0U
                                  : static_cast<std::uint8_t>(event.text);
    case app::InputKey::Backspace:
        return LV_KEY_BACKSPACE;
    case app::InputKey::Enter:
        return event.control ? ::ui::input::kControlEnter : static_cast<uint32_t>(LV_KEY_ENTER);
    case app::InputKey::Tab:
        return event.shift ? LV_KEY_PREV : LV_KEY_NEXT;
    case app::InputKey::Home:
        return LV_KEY_ESC;
    case app::InputKey::CursorHome:
        return LV_KEY_HOME;
    case app::InputKey::CursorEnd:
        return LV_KEY_END;
    case app::InputKey::Next:
        return LV_KEY_NEXT;
    case app::InputKey::Power:
        return LV_KEY_ESC;
    case app::InputKey::Left:
        return LV_KEY_LEFT;
    case app::InputKey::Right:
        return LV_KEY_RIGHT;
    case app::InputKey::Up:
        return LV_KEY_UP;
    case app::InputKey::Down:
        return LV_KEY_DOWN;
    case app::InputKey::F1:
        return kLvglFunctionKeyF1;
    case app::InputKey::Unknown:
    case app::InputKey::TextEdit:
    case app::InputKey::Fn:
    case app::InputKey::Ctrl:
    case app::InputKey::Alt:
    case app::InputKey::Shift:
        return 0U;
    }
    return 0U;
}

[[nodiscard]] std::uint8_t expand5(std::uint16_t value) noexcept
{
    return static_cast<std::uint8_t>((value * 255U) / 31U);
}

[[nodiscard]] std::uint8_t expand6(std::uint16_t value) noexcept
{
    return static_cast<std::uint8_t>((value * 255U) / 63U);
}

[[nodiscard]] core::Color rgb565ToColor(std::uint16_t pixel) noexcept
{
    const auto red = static_cast<std::uint16_t>((pixel >> 11U) & 0x1FU);
    const auto green = static_cast<std::uint16_t>((pixel >> 5U) & 0x3FU);
    const auto blue = static_cast<std::uint16_t>(pixel & 0x1FU);
    return core::rgba(expand5(red), expand6(green), expand5(blue));
}

[[nodiscard]] std::uint32_t tickNow() noexcept
{
    return static_cast<std::uint32_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            clock::now() - g_lvgl_start_time)
            .count());
}

struct QueuedKeyEvent
{
    std::uint32_t key{};
    lv_indev_state_t state{LV_INDEV_STATE_RELEASED};
};

#if defined(TRAIL_MATE_CARDPUTER_ZERO_LINUX)
struct CardputerSensorBinding
{
    CardputerSensorBinding()
    {
        ::platform::linux_runtime::IioSensorOptions options;
        options.expected = true;
        ::platform::linux_runtime::configure_iio_sensors(options);
    }
    ~CardputerSensorBinding() { ::platform::linux_runtime::shutdown_iio_sensors(); }
};
#endif

bool dispatchTeamUiEvent(sys::Event* event)
{
    return team::ui::shell::handle_event(nullptr, event);
}

// UI thread only. Keep a single preview while navigating; the underlying
// message stores, not the notification, own unread counts and history.
struct IncomingPreview
{
    ::trailmate::linux_ui::IncomingNoticeSelection selection;
    uint32_t count = 0;
    bool pending = false;

    void queue(const linux_app::IncomingNotice& notice)
    {
        if (!pending && !::ui::SystemNotification::isIncomingVisible()) count = 0;
        if (count < UINT32_MAX) ++count;
        selection.replace(notice);
        pending = true;
    }

    bool open() const
    {
        const auto& latest = selection.current();
        return !latest.report && ::ui::presentation_sources::openRecent(latest.target, latest.peer);
    }

    void tick(bool ready)
    {
        if (!pending && !count) return;
        const bool busy = !ready || ui_is_interruption_app_active() || ui_is_transition_pending() || ui_is_overlay_active();
        if (selection.takeRequest() && !busy && !open()) ::ui::feedback::show_notice("Chat destination unavailable", 2000);
        if (busy)
        {
            if (::ui::SystemNotification::dismissIncoming()) pending = true;
            return;
        }
        // Feedback drains on its own timer. Between posting and painting,
        // invisibility does not mean dismissal. Reset the burst only on
        // the next arrival, not on an intervening shell frame.
        if (!pending) return;
        if (::ui::SystemNotification::isVisible() && !::ui::SystemNotification::isIncomingVisible()) return;
        const auto& latest = selection.current();
        std::string preview = latest.title;
        if (count > 1) preview += " (+" + std::to_string(count - 1) + ")";
        preview += '\n';
        if (latest.body.empty()) preview += ::ui::i18n::tr("Message");
        else if (latest.report || latest.voice) preview += ::ui::i18n::tr(latest.body.c_str());
        else preview += latest.body;
        ::ui::feedback::NoticeIntent intent;
        intent.text = preview.c_str();
        intent.incoming = true;
        intent.incoming_id = selection.ticket();
        // Navigate in the shell loop, never in LVGL's pointer callback.
        ::ui::SystemNotification::setIncomingAction([](void* context, uint32_t id)
                                                    { static_cast<IncomingPreview*>(context)->selection.request(id); },
                                                    this);
        if (latest.duration_ms >= 0) intent.duration_ms = static_cast<uint32_t>(latest.duration_ms);
        if (::ui::feedback::show_notice(intent)) pending = false;
    }
};

} // namespace

// ===================================================================
// ShellSession
// ===================================================================

struct ShellSession::Impl
{
    IncomingPreview notices;
    bool geocaching_bound = false;
    std::unique_ptr<::trailmate::linux_ui::VoiceRuntimeBinding> voice;
    std::unique_ptr<::trailmate::linux_ui::AgendaRuntimeBinding> agenda;
    SharedUiShellStartup startup{};
    std::deque<QueuedKeyEvent> key_events{};
    LvglTextInput text_input;
};

ShellSession::ShellSession()
    : impl_(std::make_unique<Impl>()),
      app_facade_(linux_app::LinuxAppServicesOptions{
          .demo_broadcast_text = "Broadcast: Cardputer Zero local mesh online.",
          .incoming_notices = incomingNotices()})
{
}

linux_app::IncomingNoticeSink ShellSession::incomingNotices() noexcept
{
    return {&impl_->notices, [](void* context, const linux_app::IncomingNotice& notice)
            { static_cast<IncomingPreview*>(context)->queue(notice); }};
}

ShellSession::~ShellSession()
{
    releaseUiBindings();
    if (initialized_)
    {
        setTeamUiEventDispatcher(nullptr);
        app_facade_.shutdown();
    }
}

void ShellSession::releaseUiBindings()
{
    impl_->text_input.reset();
    ::team::ui::bindTeamChatArrival(nullptr, nullptr);
    ::ui::SystemNotification::setIncomingAction(nullptr, nullptr);
    impl_->notices = {};
    ::ui::SystemNotification::dismissIncoming();
#if defined(TRAIL_MATE_LINUX_APRS)
    ::ui::aprs_runtime::close();
#endif
    // Pages own LVGL timers and borrow binding-owned providers. Close them
    // while both are alive, including direct process exit from a Map modal.
    if (auto* active = ui_get_active_app())
    {
        ui_detach_app(active);
        active->exit(nullptr);
    }
    impl_->voice.reset();
    if (impl_->agenda) impl_->agenda->releaseUi();
    if (!impl_->geocaching_bound) return;
    ::geocaching::ui::shell::exit(nullptr, nullptr);
    ::geocaching::ui::shell::bind(nullptr);
    impl_->geocaching_bound = false;
}

bool ShellSession::begin()
{
    if (initialized_) return true;
    if (!::ui::i18n::configure_external_pack_root(::platform::linux_runtime::resource_pack_root().string()))
        return false;
#ifdef TRAIL_MATE_BUNDLED_FONT_ROOT
    if (!::ui::i18n::configure_bundled_font_root(TRAIL_MATE_BUNDLED_FONT_ROOT))
        return false;
#endif
    if (!::platform::linux_runtime::configure_resource_pack_policy({::platform::ui::device::firmware_version(), ::ui::runtime::current_memory_profile().name}))
        return false;
    if (!::platform::linux_runtime::set_packet_radio_enabled(
            ::platform::ui::settings_store::get_bool("settings", "radio_enabled", true)))
        return false;
    if (!app_facade_.initialize()) return false;
    impl_->voice = std::make_unique<::trailmate::linux_ui::VoiceRuntimeBinding>(app_facade_.voiceSource(), &app_facade_.getContactService());
    impl_->agenda = std::make_unique<::trailmate::linux_ui::AgendaRuntimeBinding>(
        ::platform::linux_runtime::LinuxAgendaOptions{::platform::linux_runtime::sqlite_database_path(), nullptr, {}});
    impl_->startup.setAgenda(impl_->agenda->application(), impl_->agenda->markers());
    ::geocaching::ui::shell::bind(app_facade_.geocachingSource());
    impl_->geocaching_bound = true;
    setTeamUiEventDispatcher(dispatchTeamUiEvent);
    ::team::ui::bindTeamChatArrival([](void* context, const ::team::TeamChatEvent& event)
                                    {
                                       const auto notice = linux_app::IncomingNotice::fromText(
                                           ::ui::presentation_sources::teamConversationId(event.ctx.team_id),
                                           ::ui::i18n::tr("Team"),
                                           {reinterpret_cast<const char*>(event.msg.payload.data()), event.msg.payload.size()});
                                       static_cast<ShellSession*>(context)->incomingNotices().deliver(notice); },
                                    this);
    if (!impl_->startup.begin()) return false;
    initialized_ = true;
    return true;
}

void ShellSession::tick()
{
    if (!initialized_) return;
    if (!impl_->startup.tick())
        throw std::runtime_error("Shared UI startup sequence failed.");
    app_facade_.updateCoreServices();
    app_facade_.tickEventRuntime();
    app_facade_.dispatchPendingEvents();
    ::platform::ui::service_quick_controls();
    if (impl_->agenda) impl_->agenda->tick();
    impl_->notices.tick(ready());
}

bool ShellSession::ready() const noexcept
{
    return initialized_ && impl_->startup.ready();
}

void ShellSession::enqueueInputs(const std::vector<app::InputEvent>& events)
{
    for (const auto& event : events)
    {
        if (event.key == app::InputKey::TextEdit)
        {
            impl_->key_events.push_back(QueuedKeyEvent{0, LV_INDEV_STATE_RELEASED, std::make_shared<app::TextEdit>(event.edit)});
            continue;
        }
        const std::uint32_t mapped = mapInputEvent(event);
        if (mapped == 0U) continue;
        // A persistent preview has no focus group. Never consume text edits
        // or a modal's own keys. A dismissal must not activate the row below.
        if (::ui::SystemNotification::isIncomingVisible() && !ui_is_overlay_active() &&
            !ui_is_interruption_app_active() && (mapped == LV_KEY_ESC || ((mapped == LV_KEY_ENTER || mapped == LV_KEY_BACKSPACE) && !impl_->text_input.state().enabled)))
        {
            if (mapped == LV_KEY_ENTER ? ::ui::SystemNotification::activateIncoming()
                                       : ::ui::SystemNotification::dismissIncoming()) continue;
        }
        impl_->key_events.push_back(
            QueuedKeyEvent{mapped, LV_INDEV_STATE_PRESSED});
        impl_->key_events.push_back(
            QueuedKeyEvent{mapped, LV_INDEV_STATE_RELEASED});
    }
}

bool ShellSession::dequeueKeyEvent(std::uint32_t* key, lv_indev_state_t* state)
{
    while (!impl_->key_events.empty() && impl_->key_events.front().edit)
    {
        const auto edit = impl_->key_events.front().edit;
        impl_->key_events.pop_front();
        impl_->text_input.apply(*edit);
    }
    if (impl_->key_events.empty()) return false;
    const QueuedKeyEvent next = impl_->key_events.front();
    impl_->key_events.pop_front();
    *key = next.key;
    *state = next.state;
    return true;
}

bool ShellSession::hasPendingKeyEvent() const noexcept
{
    return !impl_->key_events.empty();
}
app::TextInputState ShellSession::textInputState() { return impl_->text_input.state(); }

// ===================================================================
// CanvasLvglHost
// ===================================================================

CanvasLvglHost::CanvasLvglHost(ShellSession& shell)
    : shell_(shell),
      canvas_(core::kDisplayWidth, core::kDisplayHeight),
      frame_buffer_(
          static_cast<std::size_t>(core::kDisplayWidth * core::kDisplayHeight),
          0)
{
    g_lvgl_start_time = clock::now();
    lv_init();
    lv_tick_set_cb(tickNow);

    display_ = lv_display_create(core::kDisplayWidth, core::kDisplayHeight);
    if (display_ == nullptr)
        throw std::runtime_error(
            "Failed to create LVGL display for the Linux shell.");

    lv_display_set_default(display_);
    lv_display_set_user_data(display_, this);
    lv_display_set_color_format(display_, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(
        display_,
        frame_buffer_.data(),
        nullptr,
        static_cast<std::uint32_t>(frame_buffer_.size() * sizeof(std::uint16_t)),
        LV_DISPLAY_RENDER_MODE_DIRECT);
    lv_display_set_flush_cb(display_, flushCb);

    keypad_ = lv_indev_create();
    if (keypad_ == nullptr)
        throw std::runtime_error(
            "Failed to create LVGL keypad input for the Linux shell.");

    lv_indev_set_type(keypad_, LV_INDEV_TYPE_KEYPAD);
    lv_indev_set_display(keypad_, display_);
    lv_indev_set_user_data(keypad_, this);
    lv_indev_set_read_cb(keypad_, readInputCb);

    // Render the first frame before the main loop starts.
    tick();
}

CanvasLvglHost::~CanvasLvglHost()
{
    shell_.releaseUiBindings();
    if (keypad_ != nullptr)
    {
        lv_indev_delete(keypad_);
        keypad_ = nullptr;
    }
    if (display_ != nullptr)
    {
        lv_display_delete(display_);
        display_ = nullptr;
    }
    ::ui::i18n::shutdown_resource_packs();
    lv_deinit();
}

void CanvasLvglHost::tick()
{
    shell_.tick();
    lv_timer_handler();
    ::ui::i18n::on_lvgl_frame_completed();
    if (dirty_)
    {
        copyFrameBufferToCanvas();
        dirty_ = false;
    }
}

const core::Canvas& CanvasLvglHost::canvas() const noexcept
{
    return canvas_;
}

// ---------------------------------------------------------------------------
// Static LVGL callbacks (cast void* args back to typed pointers)
// ---------------------------------------------------------------------------

void CanvasLvglHost::flushCb(lv_display_t* display,
                             const lv_area_t* /*area*/,
                             uint8_t* /*px_map*/)
{
    auto* host = static_cast<CanvasLvglHost*>(
        lv_display_get_user_data(display));
    if (host != nullptr) host->dirty_ = true;
    lv_display_flush_ready(display);
}

void CanvasLvglHost::readInputCb(lv_indev_t* indev, lv_indev_data_t* d)
{
    auto* host = static_cast<CanvasLvglHost*>(lv_indev_get_user_data(indev));
    if (host == nullptr || d == nullptr) return;

    d->state = LV_INDEV_STATE_RELEASED;
    d->key = 0U;

    std::uint32_t key = 0U;
    lv_indev_state_t state = LV_INDEV_STATE_RELEASED;
    for (;;)
    {
        if (!host->shell_.dequeueKeyEvent(&key, &state)) return;
        auto* group = lv_indev_get_group(indev);
        if (state == LV_INDEV_STATE_PRESSED)
        {
            // A shortcut consumed before LVGL dispatch is still user activity.
            lv_display_trigger_activity(lv_indev_get_display(indev));
            ::ui::input::pager::prepare_group(group);
        }
#if defined(TRAIL_MATE_CARDPUTER_ZERO_LINUX)
        if (::ui::input::cardputer::handle_key(key, state == LV_INDEV_STATE_PRESSED, group, host->keyboard_profile_)) continue;
#endif
        if (!::ui::input::pager::handle_key(key, state == LV_INDEV_STATE_PRESSED, group)) break;
    }

    d->state = state;
    d->key = key;
    // Peek the queue without consuming the next event.
    d->continue_reading = host->shell_.hasPendingKeyEvent();
}

// ---------------------------------------------------------------------------
// Framebuffer -> Canvas copy
// ---------------------------------------------------------------------------

void CanvasLvglHost::copyFrameBufferToCanvas()
{
    for (int y = 0; y < core::kDisplayHeight; ++y)
    {
        for (int x = 0; x < core::kDisplayWidth; ++x)
        {
            const auto index =
                static_cast<std::size_t>((y * core::kDisplayWidth) + x);
            canvas_.setPixel(x, y, rgb565ToColor(frame_buffer_[index]));
        }
    }
}

// ===================================================================
// runShellUi (backward-compatible convenience)
// ===================================================================

void runShellUi(platform::SurfacePresenter& presenter,
                std::chrono::milliseconds auto_exit_after, bool tmap_creation)
{
#if defined(TRAIL_MATE_CARDPUTER_ZERO_LINUX)
    ::platform::linux_runtime::BacklightScreenBinding screen;
    ::platform::linux_runtime::CardputerCap cap;
    cap.begin();
    CardputerSensorBinding sensors;
#endif
    ShellSession shell;
    CanvasLvglHost host{shell};

    if (!shell.begin())
        throw std::runtime_error(
            "Failed to begin ShellSession for the shared UI shell.");
    ::platform::linux_runtime::TmapCreationBinding tmap_creator(tmap_creation);

    auto next_frame = clock::now();
    const auto started_at = next_frame;
    bool presenting = true;
#if defined(TRAIL_MATE_CARDPUTER_ZERO_LINUX)
    bool screen_initialized = false;
#endif
    while ((presenting = presenter.pump()) && !::platform::linux_runtime::application_restart_requested())
    {
        const auto input = presenter.drainInput();
#if defined(TRAIL_MATE_CARDPUTER_ZERO_LINUX)
        for (const auto& event : input)
        {
            const bool confirm = event.key == app::InputKey::Enter ||
                                 (event.key == app::InputKey::Character && event.text == ' ');
            if (!::platform::linux_runtime::BacklightScreenBinding::consumeWakeInput(confirm))
                shell.enqueueInputs({event});
        }
        ::platform::linux_runtime::service_screen_runtime();
#else
        shell.enqueueInputs(input);
#endif

        if (auto_exit_after > std::chrono::milliseconds::zero() &&
            (clock::now() - started_at) >= auto_exit_after)
        {
            ::platform::linux_runtime::request_application_exit();
            break;
        }

        host.tick();
#if defined(TRAIL_MATE_CARDPUTER_ZERO_LINUX)
        if (shell.ready() && !screen_initialized)
        {
            ::platform::ui::screen::Hooks hooks;
            hooks.show_screen_saver = ::ui::components::screen_saver_overlay::show;
            hooks.hide_screen_saver = ::ui::components::screen_saver_overlay::hide;
            hooks.present_screen_saver = ::ui::components::screen_saver_overlay::request_present;
            ::platform::ui::screen::init(hooks);
            screen_initialized = true;
        }
        if (shell.ready() && cap.pending())
        {
            auto& radio = ::platform::linux_runtime::mesh_packet_radio();
            const auto gps = ::platform::ui::gps::diagnostics();
            const char* radio_error = radio.lastError();
            const ::platform::linux_runtime::CardputerCapObservation observation{
                ::platform::linux_runtime::packet_radio_enabled(), radio.isOnline(),
                gps.enabled, gps.chars_total, radio_error ? radio_error : "", radio.hardwareCandidatePresent()};
            const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(clock::now() - started_at).count();
            if (const char* notice = cap.takeNotice(static_cast<uint64_t>(elapsed), observation))
                ::ui::feedback::show_notice(notice, 4500);
        }
#endif
        presenter.setTextInputState(shell.textInputState());
        presenter.present(host.canvas());

        next_frame += kFrameTime;
        std::this_thread::sleep_until(next_frame);

        if (clock::now() > next_frame + std::chrono::milliseconds(250))
            next_frame = clock::now();
    }
    if (!presenting) ::platform::linux_runtime::request_application_exit();
}

} // namespace trailmate::cardputer_zero::linux_ui
