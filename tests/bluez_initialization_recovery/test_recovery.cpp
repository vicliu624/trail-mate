#include "platform/linux/bluez_radio_central.h"
#include <chrono>
#include <iostream>
#include <thread>

int main()
{
    platform::linux_runtime::BluezRadioCentral central;
    if (central.initialize()) return 2;
    unsigned failures = 1;
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (std::chrono::steady_clock::now() < end)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
        if (central.initialize())
        {
            std::cout << "RECOVERED initial_failures=" << failures << '\n';
            return 0;
        }
        ++failures;
    }
    std::cerr << central.error() << '\n';
    return 1;
}
