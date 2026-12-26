#include "platform/linux/detail/aprs_notification_capture.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

using platform::linux_runtime::detail::Capture;
int main(int argc, char** argv)
{
    if (argc != 3) return 2;
    const std::string mode(argv[1]);
    const auto root = std::filesystem::path(argv[2]) / (mode + "-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root);
    auto path = mode == "io_failure" ? root / "absent" / "notifications.jsonl" : root / "notifications.jsonl";
#if defined(__linux__)
    if (mode == "write_failure") path = "/dev/full";
#endif
    if (mode == "maximum_chunk")
    {
        Capture capture(path.string());
        std::array<std::uint8_t, 512> bytes;
        bytes.fill(0xaa);
        radio_link::DiagnosticChunkView chunk;
        chunk.session = chunk.sequence = chunk.captured_at_us = UINT64_MAX;
        chunk.bytes = {bytes.data(), bytes.size()};
        if (!capture.tryRecord(chunk)) return 1;
        bytes.fill(0x55);
        capture.finish();
        std::ifstream stream(path);
        std::string line;
        if (!std::getline(stream, line) || capture.lost() != 0 ||
            line.find("\"hex\":\"" + std::string(1024, 'a') + "\"") == std::string::npos ||
            line.find("\"session\":18446744073709551615,") == std::string::npos ||
            std::filesystem::file_size(path) != line.size() + 1) return 1;
        std::cout << "Maximum chunk and metadata retained exactly\n";
        return 0;
    }
    Capture capture(path.string(), mode == "limit" ? 300 : 8 * 1024 * 1024);
    std::array<std::uint8_t, 4> data{0, 1, 2, 255};
    radio_link::DiagnosticChunkView chunk;
    chunk.session = 17;
    chunk.captured_at_us = 123000;
    chunk.bytes = {data.data(), data.size()};
    for (unsigned i = 1; i <= 10; ++i)
    {
        chunk.sequence = i;
        if (!capture.tryRecord(chunk)) return 3;
    }
    data.fill(0x77); // Evidence must own the admitted bytes.
    capture.drain(); // One ordinary worker tick, then shutdown.
    capture.finish();
    std::vector<std::string> lines;
    if (mode != "write_failure")
    {
        std::ifstream stream(path);
        for (std::string line; std::getline(stream, line);) lines.push_back(line);
    }
    if (mode == "shutdown")
    {
        if (lines.size() != 10 || capture.lost() != 0)
        {
            std::cerr << "Shutdown retained " << lines.size() << "/10 admitted notifications\n";
            return 1;
        }
        for (std::size_t i = 0; i < lines.size(); ++i)
            if (lines[i].find("\"hex\":\"000102ff\"") == std::string::npos ||
                lines[i].find("\"sequence\":" + std::to_string(i + 1) + ",") == std::string::npos) return 1;
    }
    else if (mode == "io_failure" || mode == "write_failure")
    {
        if (capture.lost() != 10 || capture.tryRecord(chunk))
        {
            std::cerr << "IO failure accounted for " << capture.lost() << "/10 admitted notifications\n";
            return 1;
        }
    }
    else if (mode == "limit")
    {
        if (std::filesystem::file_size(path) > 300 || lines.size() + capture.lost() != 10)
        {
            std::cerr << "Capture exceeded byte budget or lost admitted evidence without accounting\n";
            return 1;
        }
    }
    else return 2;
    std::cout << "Capture " << mode << " passed\n";
}
