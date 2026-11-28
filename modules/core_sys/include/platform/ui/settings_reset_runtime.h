/**
 * @file settings_reset_runtime.h
 * @brief Platform-owned preparation for a complete Settings factory reset.
 */

#pragma once

namespace platform::ui::settings_reset
{

// Starts removal of the platform's authoritative working configuration and
// suppresses configuration synchronization while legacy stores are cleared.
// On ESP the owner also performs checked legacy-store cleanup. On success,
// call finish() and restart. If begin() fails with pending()==true, restart or
// enter repair; do not resume ordinary configuration writes.
// A platform using orderly exec restart may keep a committed reset quiescent
// through teardown; the next process resumes normal persistence.
bool begin();
void finish();
// A failed acknowledgement can follow a durable partial reset. While pending,
// old live configuration must remain quiescent until startup recovery succeeds.
bool pending();
bool recoverBeforeLoad();

} // namespace platform::ui::settings_reset
