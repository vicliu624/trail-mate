#pragma once
// The C++ simulator adapter calls JavaScript only to notify the browser.
#define EMSCRIPTEN_KEEPALIVE
#define EM_JS(result, name, parameters, ...) \
    result name parameters {}
