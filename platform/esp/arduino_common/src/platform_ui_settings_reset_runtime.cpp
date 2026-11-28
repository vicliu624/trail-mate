#include "platform/ui/settings_reset_runtime.h"

#include "platform/esp/arduino_common/app_config_sd_tms_runtime.h"
#include "platform/ui/reticulum_group_edit.h"
#include "platform/ui/settings_reset_policy.h"

#include <cstring>

namespace
{
constexpr const char* kNamespace = "cfgreset";
constexpr const char* kIntentKey = "factory";
constexpr uint8_t kIntent[] = {'R', 'S', 'T', '1'};
bool quiescent = false;

bool cleanup()
{
    if (!::app::sd_tms::resetWorkingConfig()) return false;
    for (const char* ns : ::platform::ui::settings_reset::kLegacyNamespaces)
        if (::platform::ui::settings_store::clear_namespace_checked(ns) !=
            ::platform::ui::settings_store::ClearResult::Ok) return false;
    return true;
}

void quarantine()
{
    // Retain the mutation gate even when a write returned false: it may have
    // committed. No old RAM projection may repopulate stores before reboot.
    quiescent = true;
    ::app::sd_tms::beginWorkingConfigReset();
}
} // namespace

namespace platform::ui::settings_reset
{

bool begin()
{
    if (quiescent || ::app::sd_tms::webConfigurationRestartPending()) return false;
    if (!::platform::ui::reticulum_group_edits::tryBeginMutation()) return false;
    if (!::platform::ui::reticulum_group_edits::idle())
    {
        ::platform::ui::reticulum_group_edits::endMutation();
        return false;
    }
    quarantine();
    const bool ok = ::platform::ui::settings_store::put_blob(
                        kNamespace, kIntentKey, kIntent, sizeof(kIntent)) &&
                    cleanup();
    if (!ok) ::app::sd_tms::scheduleWebManagementRestart();
    // Keep intent and admission gate until pre-hydration recovery, even after
    // acknowledged cleanup. This closes reset-to-restart stale writer windows.
    return ok;
}

void finish()
{
    ::app::sd_tms::scheduleWebManagementRestart();
}

bool pending() { return quiescent; }

bool recoverBeforeLoad()
{
    uint8_t intent[sizeof(kIntent)]{};
    std::size_t size = 0;
    const auto result = ::platform::ui::settings_store::read_blob_into(
        kNamespace, kIntentKey, intent, sizeof(intent), &size);
    if (result == ::platform::ui::settings_store::BlobReadResult::Missing) return !quiescent;
    if (!::platform::ui::reticulum_group_edits::tryBeginMutation()) return false;
    quarantine();
    if (result != ::platform::ui::settings_store::BlobReadResult::Ok ||
        size != sizeof(kIntent) || std::memcmp(intent, kIntent, sizeof(kIntent)) ||
        !cleanup() ||
        !::platform::ui::settings_store::put_blob(kNamespace, kIntentKey, nullptr, 0))
    {
        ::app::sd_tms::requireWorkingConfigRepair();
        return false;
    }
    ::app::sd_tms::endWorkingConfigReset();
    quiescent = false;
    ::platform::ui::reticulum_group_edits::endMutation();
    return true;
}

} // namespace platform::ui::settings_reset
