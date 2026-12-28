#include "lvgl.h"
#include "ui/widgets/foreground_operation_overlay.h"
#include <cassert>
#include <cstdio>
#include <cstring>

namespace ui::i18n
{
const char* tr(const char* text)
{
    if (!std::strcmp(text, "Pinging")) return "正在探测";
    if (!std::strcmp(text, "Waiting for response")) return "等待响应";
    if (!std::strcmp(text, "Reachable")) return "可达";
    if (!std::strcmp(text, "Latency: %lu ms | Hops: %u")) return "延迟 %lu 毫秒，%u 跳";
    if (!std::strcmp(text, "Timeout after %lu s")) return "%lu 秒未响应";
    if (!std::strcmp(text, "Radio offline")) return "电台离线";
    return text;
}
} // namespace ui::i18n

static bool fail;
static int allocations;
static lv_timer_t* create_timer(lv_timer_cb_t cb, uint32_t delay, void* data)
{
    ++allocations;
    return fail ? nullptr : lv_timer_create(cb, delay, data);
}
#define lv_timer_create create_timer
#include "widgets/reticulum_ping_overlay.cpp"
#include "widgets/route_image_operation_presenter.cpp"
#undef lv_timer_create

namespace platform::ui::route_storage
{
RouteImageDownloadStatus download;
RouteImageDownloadStatus route_image_download_status() { return download; }
} // namespace platform::ui::route_storage

namespace sys
{
uint32_t millis_now() { return lv_tick_get(); }
} // namespace sys

namespace ui::widgets::foreground_operation
{
Snapshot current;
Snapshot make_snapshot(Slot slot, Policy, Priority, const char* title, const char* detail, int progress, const char*, uint32_t generation)
{
    Snapshot result{};
    std::snprintf(result.title, sizeof(result.title), "%s", title ? title : "");
    std::snprintf(result.detail, sizeof(result.detail), "%s", detail ? detail : "");
    result.slot = slot;
    result.active = true;
    result.progress_percent = progress;
    result.generation = generation;
    return result;
}
void publish(const Snapshot& snapshot) { current = snapshot; }
void clear(Slot slot, uint32_t generation)
{
    if (slot == current.slot && generation == current.generation) current = {};
}
} // namespace ui::widgets::foreground_operation

int main()
{
    using namespace ui::widgets::reticulum_ping;
    using ui::widgets::foreground_operation::current;
    lv_init();
    uint8_t a[chat::kReticulumPeerHashSize] = {1}, b[chat::kReticulumPeerHashSize] = {2};
    show_loading(a, nullptr);
    assert(!std::strcmp(current.title, "正在探测") && !std::strcmp(current.detail, "等待响应"));
    show_loading(a, "Pinging"); // A caller-supplied name is never translated.
    assert(!std::strcmp(current.detail, "Pinging"));
    show_delivered(a, UINT32_MAX, UINT8_MAX);
    assert(!std::strcmp(current.title, "可达") && !std::strcmp(current.detail, "延迟 4294967295 毫秒，255 跳"));
    show_loading(a, "peer");
    show_timeout(a, UINT32_MAX);
    assert(!std::strcmp(current.detail, "4294968 秒未响应"));
    show_loading(a, "peer");
    show_send_failure("Radio offline");
    assert(!std::strcmp(current.detail, "电台离线"));
    dismiss();
    auto advance = [](uint32_t ms)
    { lv_tick_inc(ms); lv_timer_handler(); };
    for (int i = 0; i < 100; ++i)
    {
        fail = true;
        show_loading(a, nullptr);
        assert(!current.active && !active_for(a));
        fail = false;
        show_loading(a, nullptr);
        show_loading(b, "B");
        const int count = allocations;
        fail = true;
        show_delivered(a, 1, 1);
        assert(active_for(b) && current.progress_percent < 100);
        switch (i % 4)
        {
        case 0:
            show_send_failure(nullptr);
            break;
        case 1:
            show_delivered(b, 1, 1);
            break;
        case 2:
            show_timeout(b, 30000);
            break;
        default:
            advance(31000);
            break;
        }
        assert(allocations == count && current.progress_percent == 100);
        advance(3199);
        assert(active_for(b) && current.active);
        advance(1);
        assert(!active_for(b) && !current.active);
    }
    dismiss();
    namespace route = ui::widgets::route_image_operation;
    using namespace platform::ui::route_storage;
    download.presentation = RouteImageTaskPresentation::UserVisible;
    for (int i = 0; i < 100; ++i)
    {
        download.busy = true;
        fail = true;
        route::refresh();
        assert(!current.active);
        fail = false;
        route::refresh();
        const int count = allocations;
        route::refresh();
        assert(current.active && allocations == count);
        download.busy = false;
        advance(350);
        assert(!current.active && !route::s_poll_timer);
    }
    lv_deinit();
}
