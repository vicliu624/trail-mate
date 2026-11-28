#include CALL_RUNTIME_IMPLEMENTATION
#include <cstdio>
int main()
{
    namespace call = platform::ui::reticulum_call;
    std::printf("{\"snapshot\":%zu,\"runtime\":%zu,\"link_offset\":%zu,\"updated_offset\":%zu}\n",
                sizeof(call::Snapshot), sizeof(call::RuntimeState),
                offsetof(call::Snapshot, link_id), offsetof(call::Snapshot, updated_ms));
}
