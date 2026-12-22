#include "platform/esp/arduino_common/app_runtime_bootstrap_support.h"

#include "app/app_context.h"
#include "app/app_facade_access.h"
#include "ble/ble_manager.h"
#include "platform/esp/arduino_common/app_context_platform_bindings.h"
#include "platform/esp/arduino_common/app_event_runtime_support.h"
#include "platform/esp/arduino_common/memory_diag.h"
#include "platform/esp/arduino_common/storage/storage_runtime.h"
#if defined(ARDUINO_T_DECK_PRO) && defined(TRAIL_MATE_TDECK_PRO_A7682E)
#include "board/TLoRaPagerTypes.h"
#include "platform/radio/radio_power.h"
#include "platform/ui/airplane_mode.h"
#endif
#include "ui/ui_boot.h"

#include <cstdio>

namespace platform::esp::arduino_common
{

bool bootstrapAppContext(app::AppContext& app_context,
                         const platform::esp::boards::AppContextInitHandles& handles,
                         bool use_mock,
                         AppContextBootstrapResult* out_result)
{
    AppContextBootstrapResult result{};

    app_context.configurePlatformBindings(platform::esp::arduino_common::makeAppContextPlatformBindings());

#if defined(ARDUINO_T_DECK_PRO) && defined(TRAIL_MATE_TDECK_PRO_A7682E)
    const bool airplane = ::platform::ui::airplane_mode::active();
    if (airplane)
    {
        // The board has already held both rails low. No radio worker will
        // start to acknowledge this state. Keep the saved preferences intact.
        auto& power = ::platform::radio::power_policy();
        power.request(false);
        power.acknowledge(false);
    }
    const bool initialized = app_context.init(*handles.board, handles.lora_board, handles.gps_board,
                                              handles.motion_board, use_mock, airplane ? NO_HW_GPS : 0U);
#else
    const bool initialized = app_context.init(*handles.board, handles.lora_board, handles.gps_board, handles.motion_board, use_mock);
#endif
    if (!initialized)
    {
        app::unbindAppFacade();
        if (out_result)
        {
            *out_result = result;
        }
        return false;
    }

    memory_diag::logHeapSnapshot("bootstrap.after_app_context_init");
    app::bindAppFacade(app_context);
    // Reserve the blocked storage worker before BLE, radio and UI consume the
    // remaining internal heap. Recovery is still armed after shell startup.
    (void)storage::prepare_deferred_storage();
    memory_diag::logHeapSnapshot("bootstrap.after_storage_reservation");
    ::ui::boot::set_log_line("Preparing mesh services...");
    app_context.attachBleManager(platform::esp::arduino_common::createBleManager(app_context));
    memory_diag::logHeapSnapshot("bootstrap.after_mesh_services");
    app_context.attachEventRuntimeHooks(platform::esp::arduino_common::makeAppEventRuntimeHooks());
    memory_diag::logHeapSnapshot("bootstrap.after_event_hooks");
    result.app_context_bound = true;
    ::ui::boot::set_log_line("Starting radio tasks...");
    result.background_tasks = platform::esp::arduino_common::startBackgroundTasks(handles.lora_board,
                                                                                  app_context.getMeshAdapter());
    memory_diag::logHeapSnapshot("bootstrap.after_background_tasks");
    memory_diag::logTaskSnapshot("bootstrap.after_background_tasks");
    if (result.background_tasks == BackgroundTaskStartResult::Started)
    {
        std::printf("[APP] Startup self identity broadcast requested\n");
        app_context.broadcastNodeInfo();
    }

    if (out_result)
    {
        *out_result = result;
    }
    return true;
}

} // namespace platform::esp::arduino_common
