// Throwaway visual review: fixtures only, no product routes or radio access.
#include "lvgl.h"
#include "symbol_art_review.h"
#include "ui/components/two_pane_styles.h"
#include "ui/screens/contacts/contacts_node_card_view.h"
#define LODEPNG_NO_COMPILE_CPP
#include "src/libs/lodepng/lodepng.h"
#include <array>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace
{
using namespace ui::components::two_pane_styles;
constexpr int W = 320;
constexpr int H = 170;
std::array<unsigned char, W * H * 3> pixels{};
std::array<unsigned char, W * H * 3> draw_buffer{};
int contact_fixture = 0;
int symbol_fixture = 0;
std::array<lv_image_dsc_t, 189> symbol_descriptors{};

void flush(lv_display_t* display, const lv_area_t* area, unsigned char* data)
{
    const int width = area->x2 - area->x1 + 1;
    const int stride = lv_draw_buf_width_to_stride(width, LV_COLOR_FORMAT_RGB888);
    for (int y = area->y1; y <= area->y2; ++y)
        for (int x = area->x1; x <= area->x2; ++x)
        {
            auto* src = data + (y - area->y1) * stride + (x - area->x1) * 3;
            auto* dst = pixels.data() + (y * W + x) * 3;
            dst[0] = src[2];
            dst[1] = src[1];
            dst[2] = src[0];
        }
    lv_display_flush_ready(display);
}

lv_obj_t* box(lv_obj_t* parent, int x, int y, int w, int h,
              unsigned color, int radius = 0, bool border = false)
{
    auto* obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_size(obj, w, h);
    lv_obj_set_style_bg_color(obj, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(obj, radius, 0);
    lv_obj_set_style_border_color(obj, lv_color_hex(kBorder), 0);
    lv_obj_set_style_border_width(obj, border ? 1 : 0, 0);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    return obj;
}

lv_obj_t* text(lv_obj_t* parent, int x, int y, int w, const char* value,
               bool tiny = false, bool right = false, unsigned color = kTextPrimary)
{
    auto* obj = lv_label_create(parent);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_width(obj, w);
    lv_obj_set_style_text_font(obj, tiny ? &lv_font_montserrat_10 : &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(obj, lv_color_hex(color), 0);
    lv_obj_set_style_text_align(obj, right ? LV_TEXT_ALIGN_RIGHT : LV_TEXT_ALIGN_LEFT, 0);
    lv_label_set_long_mode(obj, LV_LABEL_LONG_DOT);
    lv_label_set_text(obj, value);
    return obj;
}

void button(lv_obj_t* parent, int x, int y, int w, int h, const char* title, bool selected = false)
{
    auto* obj = box(parent, x, y, w, h, selected ? kAccent : kMainPanelBg, 4, true);
    auto* label = text(obj, 0, 0, w - 2, title);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(label, LV_ALIGN_CENTER, 0, 0);
}

lv_obj_t* page(const char* title, const char* status, const char* footer)
{
    auto* root = lv_screen_active();
    lv_obj_clean(root);
    lv_obj_set_style_bg_color(root, lv_color_hex(0xFFF3DF), 0);
    lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
    box(root, 0, 0, W, 24, kAccent);
    button(root, 4, 2, 32, 20, LV_SYMBOL_LEFT);
    auto* heading = text(root, 40, 4, 183, title);
    lv_obj_set_style_text_align(heading, LV_TEXT_ALIGN_CENTER, 0);
    text(root, 229, 5, 26, "H ?", true);
    text(root, 258, 5, 57, status, true, true);
    box(root, 0, 146, W, 24, kSidePanelBg);
    text(root, 5, 153, 247, footer, true);
    button(root, 260, 149, 55, 19, "Menu");
    return root;
}

void row(lv_obj_t* root, int y, const char* label, const char* value, bool selected = false)
{
    auto* obj = box(root, 0, y, W, 28, selected ? kAccent : 0xFFF3DF, 4, true);
    text(obj, 6, 6, 156, label);
    text(obj, 164, 6, 148, value, false, true, kTextMuted);
}

void symbol_image(lv_obj_t* parent, int x, int y, char table, char code, char overlay = 0)
{
    const int index = table == 'Y' && code == 'Y' ? 188 : (table == '/' ? 0 : 94) + code - 33;
    if (index < 0 || index >= 189) return;
    const auto& art = review_symbols::entries[index];
    if (!art.alpha)
    {
        text(parent, x, y + 5, 24, "?", true);
        return;
    }
    auto& dsc = symbol_descriptors[index];
    dsc = {};
    dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    dsc.header.cf = LV_COLOR_FORMAT_A8;
    dsc.header.w = dsc.header.h = dsc.header.stride = 24;
    dsc.data_size = 576;
    dsc.data = art.alpha;
    auto* image = lv_image_create(parent);
    lv_obj_add_flag(image, LV_OBJ_FLAG_FLOATING);
    lv_obj_set_pos(image, x, y);
    lv_image_set_src(image, &dsc);
    lv_obj_set_style_image_recolor(image, lv_color_hex(0x245B50), 0);
    lv_obj_set_style_image_recolor_opa(image, LV_OPA_COVER, 0);
    if (overlay)
    {
        auto* badge = box(parent, x + 16, y + 12, 8, 12, 0x245B50, 1);
        lv_obj_add_flag(badge, LV_OBJ_FLAG_FLOATING);
        auto* label = text(badge, 0, 0, 8, std::string(1, overlay).c_str(), true, false, 0xFFFFFF);
        lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    }
}

void symbol_presets()
{
    auto* r = page("APRS / Symbol presets", "1/1", "Enter: browse   Esc: back");
    const char* names[] = {"Person", "Bicycle", "Car", "Yaesu radio"};
    const char* codes[] = {"/[", "/b", "/>", "YY"};
    for (int i = 0; i < 4; ++i)
    {
        auto* line = box(r, 0, 26 + i * 30, 320, 28, i == 0 ? kAccent : 0xFFF3DF, 4, true);
        symbol_image(line, 5, 1, codes[i][0], codes[i][1]);
        text(line, 36, 6, 170, names[i]);
        text(line, 212, 7, 100, codes[i], true, true);
    }
}

void symbol_detail()
{
    auto* r = page("APRS / Symbol", "Sample", "Enter: activate   Esc: cancel");
    auto* tile = box(r, 7, 30, 40, 40, 0xE4EFEB, 6, true);
    symbol_image(tile, 7, 7, '\\', '>', 'A');
    text(r, 57, 34, 255, "Alt. vehicle / overlay A");
    text(r, 57, 54, 255, "Wire: A>  /  Alternate table", true);
    row(r, 77, "Overlay", "A  (0-9 / A-Z)", true);
    button(r, 5, 111, 150, 28, "Save & use", true);
    button(r, 164, 111, 150, 28, "Cancel");
}

void extensions()
{
    auto* r = page("Extensions", "13:18", "Enter: open   Up/Down: select");
    auto* a = box(r, 0, 27, W, 30, kMainPanelBg, 8, true);
    text(a, 7, 8, 200, "Radio adapters");
    text(a, 230, 9, 80, "1 available", true, true);
    auto* b = box(r, 0, 59, W, 52, kAccent, 8, true);
    text(b, 7, 6, 200, "UV-K10 Pro");
    text(b, 211, 8, 99, "Disabled", true, true);
    text(b, 7, 30, 302, "Bluetooth radio  /  APRS", true);
    text(r, 7, 121, 300, "Resource packages remain in Menu.", true);
}

void radio(bool ready)
{
    auto* r = page("UV-K10 Pro", ready ? "RX ready" : "Disabled", "Enter: select   Esc: back");
    row(r, 26, "Radio adapter", ready ? "ON" : "OFF", true);
    row(r, 56, "Device", ready ? "K10 Pro ...A4:7C" : "Select device >");
    row(r, 86, "Connection", ready ? "Receiving" : "Not connected");
    button(r, 5, 118, 150, 24, ready ? "Disconnect" : "Connect");
    button(r, 163, 118, 150, 24, "Diagnostics");
}

void messages()
{
    auto* r = page("MESSAGES", "13:18", "All sources   1 unread");
    auto* a = box(r, 3, 28, 314, 55, kAccent, 5, true);
    text(a, 5, 6, 43, "APRS", true);
    text(a, 51, 5, 166, "N0CALL-7");
    text(a, 222, 7, 82, "13:17  *", true, true);
    text(a, 51, 30, 253, "At the trail junction.");
    auto* b = box(r, 3, 86, 314, 55, kMainPanelBg, 5, true);
    text(b, 5, 7, 43, "MT", true);
    text(b, 51, 5, 166, "Hiker 02");
    text(b, 222, 7, 82, "13:12", true, true);
    text(b, 51, 30, 253, "Meet at the next checkpoint.");
}

void conversation()
{
    auto* r = page("N0CALL-7", "APRS", "RF TX off   Menu: enable in Settings");
    auto* a = box(r, 5, 29, 256, 43, kMainPanelBg, 7, true);
    text(a, 6, 5, 242, "At the trail junction.");
    text(a, 6, 26, 242, "13:17  APRS / RF via UV-K10 Pro", true);
    auto* b = box(r, 63, 78, 252, 39, kSidePanelBg, 7, true);
    text(b, 6, 5, 238, "On my way.");
    text(b, 6, 23, 238, "13:18  Draft - not sent", true, true);
    button(r, 5, 120, 310, 23, "Configure callsign to send");
}

void contacts()
{
    auto* r = page("Contacts", "13:18", "");
    auto* host = box(r, 3, 27, 314, 116, 0xFFF3DF);
    lv_obj_set_flex_flow(host, LV_FLEX_FLOW_COLUMN);
    auto* actions = box(r, 0, 146, 257, 24, kSidePanelBg);
    lv_obj_set_flex_flow(actions, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(actions, 3, 0);
    const auto view = contacts::ui::card_view::create(host, &lv_font_montserrat_12,
                                                      &lv_font_montserrat_10,
                                                      &lv_font_montserrat_12, actions);
    const char* names[] = {"N0CALL-7", "Hiker 02", "Base camp"};
    const char* identities[] = {"APRS / RF", "Meshtastic", "MeshCore"};
    const char* statuses[] = {"Heard 2 min ago / UV-K10 Pro", "Last seen 5 min ago", "Last seen 1 h ago"};
    lv_label_set_text(view.name, names[contact_fixture]);
    lv_label_set_text(view.identity, identities[contact_fixture]);
    lv_label_set_text(view.distance, "My position unknown");
    lv_label_set_text(view.region, "Position unknown");
    lv_label_set_text(view.status, statuses[contact_fixture]);
    if (contact_fixture == 0)
    {
        auto* location = lv_obj_get_parent(view.distance);
        lv_obj_set_style_pad_left(location, 34, 0);
        const char* codes[] = {"/[", "/b", "/>", "YY", "A>"};
        symbol_image(location, -30, 9, codes[symbol_fixture][0], codes[symbol_fixture][1], symbol_fixture == 4 ? 'A' : 0);
        lv_label_set_text_fmt(view.status, "Heard 2 min / %s / UV-K10 Pro", codes[symbol_fixture]);
    }
    lv_label_set_text_fmt(view.counter, "%d / 3", contact_fixture + 1);
    const char* titles[] = {"Prev", "Next", "Info"};
    lv_obj_t* buttons[] = {view.previous, view.next, view.details};
    for (int i = 0; i < 3; ++i)
    {
        lv_obj_set_size(buttons[i], 48, 22);
        lv_label_set_text(lv_obj_get_child(buttons[i], 0), titles[i]);
    }
    if (contact_fixture == 0) lv_obj_add_state(view.previous, LV_STATE_DISABLED);
    if (contact_fixture == 2) lv_obj_add_state(view.next, LV_STATE_DISABLED);
}

constexpr auto contact_scene = &contacts;

void save_capture(const std::filesystem::path& output, const std::string& name, lv_display_t* display)
{
    lv_obj_update_layout(lv_screen_active());
    lv_refr_now(display);
    const auto path = output / (name + ".png");
    unsigned char* encoded = nullptr;
    std::size_t encoded_size = 0;
    const auto error = lodepng_encode24(&encoded, &encoded_size, pixels.data(), W, H);
    if (error)
    {
        std::fprintf(stderr, "PNG error %u\n", error);
        std::exit(1);
    }
    std::ofstream file(path, std::ios::binary);
    file.write(reinterpret_cast<const char*>(encoded), encoded_size);
    lv_free(encoded);
    if (!file) std::exit(1);
}

void map()
{
    auto* r = page("Map", "13:18", "");
    box(r, 0, 24, W, 122, 0xE8D8C3);
    // Illustrative topology only. No mock coordinates enter a product service.
    box(r, 72, 24, 3, 122, 0xC7B091);
    box(r, 0, 107, W, 3, 0xC7B091);
    box(r, 213, 24, 3, 122, 0xC7B091);
    auto* note = box(r, 4, 28, 120, 17, 0x675A45, 3);
    text(note, 4, 3, 112, "Sample positions", true, false, 0xFFFFFF);
    const int xs[] = {12, 173, 12, 173};
    const int ys[] = {51, 51, 99, 99};
    const char* codes[] = {"/[", "/b", "/>", "A>"};
    for (int i = 0; i < 4; ++i)
    {
        auto* tile = box(r, xs[i], ys[i], 30, 30, 0xFFFCF5, 5, true);
        if (i == 0)
        {
            lv_obj_set_style_border_color(tile, lv_color_hex(kAccent), 0);
            lv_obj_set_style_border_width(tile, 2, 0);
        }
        symbol_image(tile, 2, 2, codes[i][0], codes[i][1], i == 3 ? 'A' : 0);
    }
    button(r, 4, 149, 25, 20, "-");
    text(r, 35, 154, 28, "Z12", true);
    button(r, 66, 149, 25, 20, "+");
    button(r, 184, 149, 36, 20, "Pos");
    button(r, 224, 149, 34, 20, "Info");
}

void symbol_node_info()
{
    auto* r = page("Node info", "APRS", "Esc: return to map / Contacts");
    auto* identity = box(r, 4, 27, 312, 39, 0xF6E6C8, 6, true);
    symbol_image(identity, 6, 6, '/', '[');
    text(identity, 39, 4, 265, "N0CALL-7");
    text(identity, 39, 22, 265, "Person /[   |   APRS / RF", true);
    const char* labels[] = {"Last heard", "Received via", "Position"};
    const char* values[] = {"2 min ago", "UV-K10 Pro", "Unknown"};
    for (int i = 0; i < 3; ++i)
    {
        auto* line = box(r, 4, 70 + i * 25, 312, 23, 0xFAF0D8, 4, true);
        text(line, 5, 4, 130, labels[i]);
        text(line, 138, 4, 166, values[i], false, true);
    }
}

void diagnostics()
{
    auto* r = page("Radio diagnostics", "Sample", "Menu: capture / export   RX only");
    text(r, 6, 30, 307, "UV-K10 Pro / v8.01.49", true);
    text(r, 6, 48, 307, "Handshake OK   Forwarding requested", true);
    text(r, 6, 66, 307, "RX frames 12    Capture loss 0", true);
    auto* a = box(r, 4, 85, 312, 55, kMainPanelBg, 4, true);
    text(a, 5, 6, 301, "13:17:42.031  FFF3 notify", true);
    text(a, 5, 23, 301, "02E1   payload 132 B   AX.25 54 B", true);
    text(a, 5, 39, 301, "Raw notifications available for export", true);
}
} // namespace

int main(int argc, char** argv)
{
    if (argc != 2) return 2;
    const std::filesystem::path output(argv[1]);
    std::filesystem::create_directories(output);
    lv_init();
    auto* display = lv_display_create(W, H);
    lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB888);
    lv_display_set_buffers(display, draw_buffer.data(), nullptr, draw_buffer.size(), LV_DISPLAY_RENDER_MODE_FULL);
    lv_display_set_flush_cb(display, flush);
    struct Scene
    {
        const char* name;
        void (*render)();
    };
    const Scene scenes[] = {
        {"01-extensions", extensions},
        {"02-radio-disabled", []
         { radio(false); }},
        {"03-radio-receiving", []
         { radio(true); }},
        {"05-messages", messages},
        {"06-conversation", conversation},
        {"07-contacts", contact_scene},
        {"symbols-contact-bike", []
         { symbol_fixture = 1; contact_scene(); }},
        {"symbols-contact-car", []
         { symbol_fixture = 2; contact_scene(); }},
        {"symbols-contact-radio", []
         { symbol_fixture = 3; contact_scene(); }},
        {"symbols-contact-overlay", []
         { symbol_fixture = 4; contact_scene(); }},
        {"symbols-presets", symbol_presets},
        {"symbols-overlay-detail", symbol_detail},
        {"symbols-node-info", symbol_node_info},
        {"contacts-mt", []
         { contact_fixture = 1; contact_scene(); }},
        {"contacts-mc", []
         { contact_fixture = 2; contact_scene(); }},
        {"08-map", map},
        {"09-diagnostics", diagnostics},
    };
    for (const auto& scene : scenes)
    {
        scene.render();
        save_capture(output, scene.name, display);
    }
    std::ifstream catalog(output / "settings.tsv");
    std::string line;
    while (std::getline(catalog, line))
    {
        std::vector<std::string> cells;
        std::istringstream stream(line);
        std::string cell;
        while (std::getline(stream, cell, '\t')) cells.push_back(cell);
        if (cells.size() < 6) continue;
        auto* root = page(cells[1].c_str(), cells[2].c_str(), cells[3].c_str());
        for (std::size_t i = 4; i + 1 < cells.size(); i += 2)
            row(root, 26 + static_cast<int>((i - 4) / 2) * 30, cells[i].c_str(), cells[i + 1].c_str(), i == 4);
        save_capture(output, cells[0], display);
    }
    if (!catalog.eof()) return 1;
    symbol_presets();
    save_capture(output, "settings-symbols-0", display);
    for (int table = 0; table < 2; ++table)
    {
        for (int first = 0; first < 94; first += 4)
        {
            const auto name = std::string("symbols-") + (table ? "alternate-" : "primary-") + std::to_string(first / 4);
            const auto status = std::to_string(first / 4 + 1) + "/24";
            auto* root = page(table ? "Symbols / Alternate" : "Symbols / Primary", status.c_str(), "Enter: preview   Menu: table / filter");
            for (int i = 0; i < 4 && first + i < 94; ++i)
            {
                const auto& art = review_symbols::entries[table * 94 + first + i];
                auto* line = box(root, 0, 26 + i * 30, 320, 28, i == 0 ? kAccent : 0xFFF3DF, 4, true);
                symbol_image(line, 5, 1, art.table, art.code);
                text(line, 36, 6, 227, art.name);
                const char code[] = {art.table, art.code, 0};
                text(line, 268, 7, 44, code, true, true);
            }
            save_capture(output, name, display);
        }
    }
    std::printf("Rendered scenes and complete settings catalog.\n");
    return 0;
}
