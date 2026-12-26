#include "platform/linux/detail/aprs_notification_capture.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace fs = std::filesystem;
using platform::linux_runtime::detail::Capture;

namespace
{
void require(bool condition, const char* message)
{
    if (!condition) throw std::runtime_error(message);
}
void write(const fs::path& path, const std::string& text)
{
    std::ofstream out(path, std::ios::binary);
    out << text;
    require(bool(out), "fixture write failed");
}
std::string read(const fs::path& path)
{
    std::ifstream input(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}
std::size_t regularCaptures(const fs::path& root)
{
    std::size_t count = 0;
    for (const auto& entry : fs::directory_iterator(root))
        if (fs::is_regular_file(entry.symlink_status()) && entry.path().filename().string().find("notifications-") == 0) ++count;
    return count;
}
void admit(Capture& capture, unsigned count)
{
    static constexpr std::array<std::uint8_t, 4> data{0, 1, 2, 255};
    radio_link::DiagnosticChunkView chunk;
    chunk.session = 17;
    chunk.captured_at_us = 123000;
    chunk.bytes = {data.data(), data.size()};
    for (unsigned i = 1; i <= count; ++i)
    {
        chunk.sequence = i;
        require(capture.tryRecord(chunk), "fixture admission failed");
    }
}
void history(const fs::path& root)
{
    fs::create_directory(root);
    const auto base = fs::file_time_type::clock::now() - std::chrono::hours(1);
    for (unsigned i = 0; i < 80; ++i)
    {
        const auto path = root / ("notifications-" + std::to_string(i) + ".jsonl");
        write(path, i == 79 ? std::string(301, 'x') : "old " + std::to_string(i));
        fs::last_write_time(path, base + std::chrono::seconds(i));
    }
    write(root / "settings.bin", "settings sentinel");
    write(root / "notifications-export.jsonl", "export sentinel");
    fs::create_directory(root / "notifications-999.jsonl");
    const auto current = root / "notifications-1000.jsonl";
    Capture capture(current.string(), 300);
    admit(capture, 2);
    require(regularCaptures(root) == 81 && !fs::exists(current), "admission performed retention IO");
    capture.drain();
    require(regularCaptures(root) > 2 && !fs::exists(current), "one tick scanned the entire legacy directory");
    capture.finish();
    require(capture.lost() == 0, "retention lost admitted records");
    require(regularCaptures(root) == 3, "history retained more than one managed previous file");
    require(read(root / "notifications-78.jsonl") == "old 78", "newest eligible history was not preserved");
    require(!fs::exists(root / "notifications-79.jsonl"), "oversized legacy capture survived the budget");
    require(read(root / "settings.bin") == "settings sentinel", "retention touched settings");
    require(read(root / "notifications-export.jsonl") == "export sentinel", "retention touched exported trace");
    require(fs::is_directory(root / "notifications-999.jsonl"), "retention removed a matching directory");
    const auto bytes = read(current);
    require(bytes.find("\"hex\":\"000102ff\"") != std::string::npos && fs::file_size(current) <= 300,
            "current trace changed or exceeded its file budget");
}
void restarts(const fs::path& root)
{
    fs::create_directory(root);
    const auto base = fs::file_time_type::clock::now() - std::chrono::hours(1);
    for (unsigned boot = 0; boot < 20; ++boot)
    {
        const auto current = root / ("notifications-" + std::to_string(boot) + ".jsonl");
        {
            Capture capture(current.string(), 300);
            admit(capture, 10);
            capture.finish();
            const auto content = read(current);
            const auto lines = static_cast<std::size_t>(std::count(content.begin(), content.end(), '\n'));
            require(lines + capture.lost() == 10, "budget loss accounting changed across restarts");
        }
        fs::last_write_time(current, base + std::chrono::seconds(boot));
        std::uintmax_t bytes = 0;
        for (const auto& entry : fs::directory_iterator(root)) bytes += entry.file_size();
        require(regularCaptures(root) <= 2 && bytes <= 600, "aggregate capture budget grew across restarts");
        if (boot) require(fs::exists(root / ("notifications-" + std::to_string(boot - 1) + ".jsonl")), "previous boot was not retained");
    }
}
void failures(const fs::path& root)
{
    Capture missing((root / "missing" / "notifications-1.jsonl").string());
    admit(missing, 10);
    missing.finish();
    require(missing.lost() == 10, "retention IO failure did not account admitted chunks");
    radio_link::DiagnosticChunkView chunk;
    require(!missing.tryRecord(chunk), "failed retention accepted more chunks");
    fs::create_directory(root);
    const auto oversized = root / "notifications-9.jsonl";
    write(oversized, std::string(301, 'x'));
    Capture resumed(oversized.string(), 300);
    admit(resumed, 2);
    resumed.finish();
    require(resumed.lost() == 2 && read(oversized) == std::string(301, 'x'), "oversized current file was appended or destroyed");
#if defined(__linux__)
    const auto target = root / "target.bin";
    write(target, "external target sentinel");
    fs::create_symlink(target, root / "notifications-2.jsonl");
    Capture symlink((root / "notifications-2.jsonl").string());
    admit(symlink, 2);
    symlink.finish();
    require(symlink.lost() == 2 && read(target) == "external target sentinel", "managed symlink was followed");
    Capture regular((root / "notifications-3.jsonl").string());
    admit(regular, 2);
    regular.finish();
    require(regular.lost() == 0 && fs::is_symlink(root / "notifications-2.jsonl") &&
                read(target) == "external target sentinel",
            "legacy symlink was removed or followed");
#endif
}
} // namespace

int main(int argc, char** argv)
{
    if (argc != 2) return 2;
    const auto root = fs::path(argv[1]) / ("retention-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    try
    {
        fs::create_directories(root);
        history(root / "history");
        restarts(root / "restarts");
        failures(root / "failures");
        std::cout << "Capture retention lazy admission, bounded sweep, newest history, exact naming, 20 restarts, aggregate byte limit and failure accounting passed\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
