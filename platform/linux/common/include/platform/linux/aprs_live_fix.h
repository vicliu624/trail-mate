#pragma once
#include "aprs_runtime/local_fix.h"
namespace platform::linux_runtime
{
// Only the live configured GNSS transport. Environment/demo positions are
// deliberately excluded from radio beacon inputs.
::aprs::runtime::LocalFix read_aprs_live_fix();
} // namespace platform::linux_runtime
