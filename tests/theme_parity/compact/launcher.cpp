#include "display_fixture.h"
#include "lvgl.h"
#include "parity.h"
#include <cstring>

static lv_display_t* begin_case()
{
    auto* display = init_display(0, nullptr);
    parity::start();
    return display;
}

#define init_display(argc, argv) begin_case()
#define capture(state) parity::frame(!std::strcmp(state, "home-menu") ? "Navigation" : "Dashboard", state)
#include "test_launcher_ui.cpp"
