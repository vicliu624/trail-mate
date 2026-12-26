#pragma once
namespace platform::linux_runtime
{
class LinuxAprsRuntime;
void bind_aprs_ui(void* owner, LinuxAprsRuntime* runtime);
void unbind_aprs_ui(void* owner);
} // namespace platform::linux_runtime
