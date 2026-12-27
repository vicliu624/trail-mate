// Build the ESP-IDF implementation and exercise its public entry points.
// Wi-Fi, RTOS scheduling and storage are host fakes. No real network traffic.
#include <cassert>
#include <cstdlib>
#include <fstream>
#include <string>

using UBaseType_t = unsigned;
using BaseType_t = int;
using SemaphoreHandle_t = void*;
using TaskHandle_t = void*;
constexpr int pdPASS = 1, portMAX_DELAY = 0, MALLOC_CAP_SPIRAM = 1, MALLOC_CAP_INTERNAL = 2, MALLOC_CAP_8BIT = 4;
SemaphoreHandle_t xSemaphoreCreateMutex() { std::abort(); }
void xSemaphoreTake(void*, int) { std::abort(); }
void xSemaphoreGive(void*) { std::abort(); }
void vTaskDelete(void*) { std::abort(); }
int xTaskCreate(...) { std::abort(); }
int heap_caps_get_total_size(int) { return 0; }
void* heap_caps_malloc(size_t n, unsigned) { return std::malloc(n); }
void heap_caps_free(void* data) { std::free(data); }
using mz_uint32 = unsigned;
using mz_uint8 = unsigned char;
struct tinfl_decompressor
{
};
using tinfl_status = int;
constexpr int TINFL_LZ_DICT_SIZE = 32768, TINFL_FLAG_HAS_MORE_INPUT = 1, TINFL_STATUS_DONE = 0, TINFL_STATUS_NEEDS_MORE_INPUT = 1;
void tinfl_init(tinfl_decompressor*) { std::abort(); }
int tinfl_decompress(...) { std::abort(); }
namespace ui::i18n
{
void reload_language() { std::abort(); }
} // namespace ui::i18n

#define ESP_PLATFORM 1
#include "pack_repository.cpp"

namespace platform::ui::wifi
{
unsigned calls = 0;
Status status()
{
    ++calls;
    Status s{};
    s.supported = s.connected = true;
    return s;
}
} // namespace platform::ui::wifi
namespace platform::ui::http_client
{
bool get_text(const Request&, std::string& text, std::string&, TransferStats*)
{
    std::ifstream input("packs.json");
    text.assign(std::istreambuf_iterator<char>(input), {});
    return true;
}
bool download(const Request&, WriteCallback, void*, std::string&, TransferStats*) { std::abort(); }
} // namespace platform::ui::http_client
namespace platform::esp::idf_common::flash_storage_runtime
{
bool ensure_ready(bool) { return true; }
const char* mount_point() { return "."; }
} // namespace platform::esp::idf_common::flash_storage_runtime
const char* platform::ui::device::firmware_version() { return "9.0.0"; }
const ui::runtime::MemoryProfile& ui::runtime::current_memory_profile()
{
    static const MemoryProfile profile{};
    return profile;
}

int main(int argc, char** argv)
{
    using namespace ui::runtime::packs;
    assert(argc == 3);
    std::string error;
    std::vector<PackageRecord> catalog;
    assert(fetch_catalog(catalog, error));
    assert(catalog.size() == std::stoul(argv[1]));
    for (const auto& record : catalog)
    {
        assert(!starts_with(record.id, "hidden-"));
        assert(validate_ordinary_package(record, error));
    }
    auto refused = [&](PackageRecord p)
    {
        assert(!start_install_package(p, error) && !error.empty());
        assert(!install_package(p, error) && !error.empty());
        assert(!uninstall_package(p, error) && !error.empty());
        assert(platform::ui::wifi::calls == 1);
    };
    PackageRecord item{};
    item.id = "ordinary";
    item.version = "1.0.0";
    item.package_type = "theme-bundle";
    item.download_url = "https://example.invalid/other.zip";
    refused(item);
    item.package_type = "locale-bundle";
    item.archive_path = "data/other.TMT#1";
    refused(item);
    item.archive_path.clear();
    item.download_url = "https://example.invalid/other.tmt?lang=en";
    refused(item);
    item.download_url = "ordinary.zip";
    item.provided_font_ids = {"../themes"};
    refused(item);
    item.provided_font_ids.clear();
    item.id = "../themes";
    refused(item);
    for (int i = 0; i < std::stoi(argv[2]); ++i)
    {
        RandomAccessFile zip;
        assert(zip.open("/" + std::to_string(i) + ".zip"));
        std::vector<ZipEntry> entries;
        assert(enumerate_zip_entries(zip, entries, error) == (i == 0));
        assert(i == 0 ? entries.size() == 3 : error == "Unsupported package payload");
        zip.close();
    }
    std::puts("Ordinary catalog preserved. Signed theme routes isolated.");
}
