// Retain the same real screen call sequence and deterministic modem port.
// Start the signed runtime after display setup and intercept only captures.
#include "display_fixture.h"
#include "lvgl.h"
#include "parity.h"
#include <string_view>

static lv_display_t* begin_case()
{
    auto* display = init_display(0, nullptr);
    parity::start();
    return display;
}

static void record_case(const char* state)
{
    const auto id = std::string_view(state);
    const char* route = "CellularPhone";
    if (id == "mail") route = "CellularEmail";
    if (id == "mail-account") route = "CellularMailSettings";
    for (const auto s : {"compose", "messages-empty", "sms-settings", "submitted", "notification", "messages", "message"})
        if (id == s) route = "CellularSms";
    if (id == "advanced") route = "CellularRadioSettings";
    for (const auto s : {"wireless", "mobile-settings", "data-off", "data-wait", "time-synced", "wireless-off", "voicemail-default", "voicemail", "airplane",
                         "wireless-airplane", "airplane-restore"})
        if (id == s) route = "CellularStatus";
    parity::frame(route, state);
}

#define init_display(argc, argv) begin_case()
#define capture(state) record_case(state)
#include "test_cellular_ui.cpp"
