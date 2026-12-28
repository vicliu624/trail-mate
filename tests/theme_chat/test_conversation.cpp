#include "ui/screens/chat/chat_conversation_components.h"
#include "ui/theme/design_style.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>

namespace ui::chat_voice
{
extern unsigned played;
}
namespace ui::skin
{
static Design sheet{};
static Record record{};
static bool enabled = false;
static bool legacy = false;
bool console() { return enabled || legacy; }
const Design* design() { return enabled ? &sheet : nullptr; }
const Record* active_console() { return console() ? &record : nullptr; }
} // namespace ui::skin

using Screen = chat::ui::ChatConversationScreen;
using Delivery = ui::chat::MessageDeliveryState;

static lv_obj_t* find(lv_obj_t* parent, const char* text)
{
    if (lv_obj_check_type(parent, &lv_label_class) && !std::strcmp(lv_label_get_text(parent), text)) return parent;
    for (uint32_t i = 0; i < lv_obj_get_child_count(parent); ++i)
        if (auto* label = find(lv_obj_get_child(parent, i), text)) return label;
    return nullptr;
}

static void add(Screen& screen, const char* body, uint32_t id, bool outgoing, bool unverified = false,
                Delivery delivery = Delivery::Queued, bool retry = false)
{
    ui::chat::MessageRow row{};
    row.ref.local_id = (UINT64_C(1) << 40) + id;
    row.ref.protocol_id = id;
    row.ref.protocol = static_cast<uint8_t>(chat::MeshProtocol::Meshtastic);
    row.ref.origin = outgoing ? ui::chat::MessageOrigin::LocalStored : ui::chat::MessageOrigin::RemoteStored;
    row.outgoing = outgoing;
    row.delivery = outgoing ? delivery : Delivery::Received;
    row.retry_allowed = retry;
    row.source_unverified = unverified;
    ui::copyText(row.sender_label, outgoing ? "Self" : "Robin");
    ui::copyText(row.time_label, "1768499940");
    ui::copyText(row.text, body);
    screen.addMessage(row);
}

static void tick()
{
    lv_tick_inc(40);
    lv_timer_handler();
    lv_refr_now(nullptr);
}

static uint16_t pixel(int x, int y)
{
    const auto* buf = lv_display_get_buf_active(lv_display_get_default());
    assert(x >= 0 && y >= 0 && x < int(buf->header.w) && y < int(buf->header.h));
    return reinterpret_cast<const uint16_t*>(buf->data + y * buf->header.stride)[x];
}

static void check_edges(lv_obj_t* text, bool self)
{
    using namespace ui::skin;
    auto* bubble = lv_obj_get_parent(text);
    lv_area_t box;
    lv_obj_get_coords(bubble, &box);
    const auto canvas = lv_color_to_u16(pigment(0));
    const auto stroke = lv_color_to_u16(pigment(self ? sheet.outgoing.stroke : sheet.incoming.stroke));
    if (sheet.chat.shape == 1)
    {
        assert(pixel(box.x1 + 1, box.y1 + 1) == canvas);
        assert(pixel(box.x1 + 6, box.y1) == stroke);
    }
    if (sheet.chat.shape == 2)
    {
        const int y = (box.y1 + box.y2) / 2 + 2;
        assert(pixel(box.x1 - 2, y) == (self ? canvas : stroke));
        assert(pixel(box.x2 + 2, y) == (self ? stroke : canvas));
    }
}

static size_t exercise(const ui::skin::ChatStyle& options, bool old_term = false)
{
    using namespace ui::skin;
    enabled = options.width != 0;
    legacy = old_term;
    sheet.chat = options;
    lv_mem_monitor_t start{}, end{};
    lv_mem_monitor(&start);
    Screen screen(lv_screen_active(), {});
    auto* list = screen.getMsgList();
    lv_obj_update_layout(list);
    add(screen, "Reached the river", 11, false);
    add(screen, "Bring the map", 12, true);
    tick();
    if (enabled)
    {
        check_edges(find(list, "Reached the river"), false);
        check_edges(find(list, "Bring the map"), true);
    }
    add(screen, "Waiting", 13, false, true);
    tick();
    lv_mem_monitor(&end);
    auto* body = find(list, "Bring the map");
    auto* incoming = find(list, "Reached the river");
    auto* alert = find(list, "Waiting");
    auto* sender = find(list, "Self");
    assert(body && incoming && alert && sender && find(list, "1 min ago"));
    auto* bubble = lv_obj_get_parent(body);
    if (enabled)
    {
        assert(lv_color_eq(lv_obj_get_style_bg_color(bubble, LV_PART_MAIN), pigment(sheet.outgoing.fill)));
        assert(lv_color_eq(lv_obj_get_style_bg_color(lv_obj_get_parent(incoming), LV_PART_MAIN), pigment(sheet.incoming.fill)));
        assert(lv_color_eq(lv_obj_get_style_bg_color(lv_obj_get_parent(alert), LV_PART_MAIN), pigment(sheet.unverified.fill)));
        assert(find(list, "! Robin"));
        assert((find(list, "R") != nullptr) == (options.avatar != 0));
        assert(lv_obj_get_style_pad_left(bubble, LV_PART_MAIN) == options.padding_x);
        assert(lv_obj_get_style_pad_top(bubble, LV_PART_MAIN) == options.padding_y);
        assert(lv_obj_get_width(bubble) <= lv_obj_get_content_width(list) * options.width / 100);
        assert((lv_obj_get_y(lv_obj_get_parent(sender)) > lv_obj_get_y(body)) == (options.meta == 2));
        assert(lv_obj_has_flag(body, kDataColor) && lv_obj_has_flag(bubble, kDataColor));
        if (options.sender == 1) assert(lv_color_eq(lv_obj_get_style_text_color(sender, LV_PART_MAIN), pigment(sheet.panel.fill)));
        if (options.align == 3) assert(lv_obj_get_style_text_align(body, LV_PART_MAIN) == LV_TEXT_ALIGN_CENTER);
    }
    else
    {
        assert(!lv_obj_has_flag(body, kDataColor) && !lv_obj_has_flag(bubble, kDataColor));
        assert(lv_color_eq(lv_obj_get_style_bg_color(bubble, LV_PART_MAIN), lv_color_hex(0xDDF3EA)));
    }

    unsigned retries = 0;
    screen.setMessageActionCallback([](Screen::MessageActionIntent intent, ui::chat::MessageRef ref, void* user)
                                    {
                                        assert(intent == Screen::MessageActionIntent::Retry && ref.protocol_id == 12);
                                        assert(ref.local_id == (UINT64_C(1) << 40) + 12);
                                        assert(ref.protocol == static_cast<uint8_t>(chat::MeshProtocol::Meshtastic));
                                        ++*static_cast<unsigned*>(user); },
                                    &retries);
    // Delivery changes are projected from a fresh page. Reacquire the
    // controls after each redraw so a stale reference cannot affect it.
    const auto redraw = [&](Delivery delivery, bool retry = false)
    {
        screen.clearMessages();
        add(screen, "Reached the river", 11, false);
        add(screen, "Bring the map", 12, true, false, delivery, retry);
        add(screen, "Waiting", 13, false, true);
        tick();
        body = find(list, "Bring the map");
        sender = find(list, "Self");
        assert(body && sender);
        bubble = lv_obj_get_parent(body);
    };
    redraw(Delivery::Failed);
    assert(!lv_obj_has_flag(bubble, LV_OBJ_FLAG_CLICKABLE));
    redraw(Delivery::Failed, true);
    redraw(Delivery::Failed, true);
    assert(find(bubble, "Failed"));
    if (enabled)
    {
        assert(lv_color_eq(lv_obj_get_style_bg_color(bubble, LV_PART_MAIN), pigment(sheet.failed.fill)));
        assert(lv_color_eq(lv_obj_get_style_text_color(body, LV_PART_MAIN), pigment(sheet.failed.ink)));
    }
    lv_obj_send_event(bubble, LV_EVENT_CLICKED, nullptr);
    tick();
    assert(retries == 1);
    redraw(Delivery::Delivered);
    assert(find(bubble, "Delivered") && !lv_obj_has_flag(bubble, LV_OBJ_FLAG_CLICKABLE));
    if (enabled) assert(lv_color_eq(lv_obj_get_style_bg_color(bubble, LV_PART_MAIN), pigment(sheet.outgoing.fill)));

    ui::chat_voice::MessageSummary summary{};
    summary.local_id = 42;
    summary.presentation_protocol = static_cast<uint8_t>(chat::MeshProtocol::Meshtastic);
    summary.presentation_channel = 1;
    summary.read = false;
    summary.duration_ms = 1500;
    summary.source_unverified = true;
    screen.addVoiceMessage(summary);
    tick();
    assert(find(list, "VMP broadcast (unverified)"));
    ui::chat_voice::VisibleClips clips;
    screen.collectVisibleVoice({UINT32_MAX, summary.presentation_protocol, 0}, clips);
    assert(!clips.count);
    screen.collectVisibleVoice({UINT32_MAX, summary.presentation_protocol, 1}, clips);
    assert(clips.count == 1 && clips.contains(42));
    assert(screen.selectPreviousMessage());
    assert(screen.activateSelectedMessage());
    assert(find(list, "Voice 1.5s playing"));
    assert(!screen.activateSelectedMessage() && screen.selectPreviousMessage());
    assert(screen.selectPreviousMessage() && !screen.activateSelectedMessage());
    assert(screen.selectNextMessage());
    summary.outgoing = true;
    summary.source_unverified = false;
    summary.local_id = 43;
    summary.delivery = ui::chat_voice::DeliveryState::Failed;
    screen.addVoiceMessage(summary);
    tick();
    auto* voice = find(list, "Voice 1.5s Enter plays");
    assert(voice && find(lv_obj_get_parent(voice), "Failed"));
    if (enabled)
    {
        assert(lv_color_eq(lv_obj_get_style_bg_color(lv_obj_get_parent(voice), LV_PART_MAIN), pigment(sheet.failed.fill)));
        assert(lv_color_eq(lv_obj_get_style_text_color(voice, LV_PART_MAIN), pigment(sheet.failed.ink)));
    }
    // Retiring a card must leave the sender visible on both the existing
    // page and the next projection without a delivery chip.
    enabled = false;
    tick();
    assert(!lv_obj_has_flag(lv_obj_get_parent(sender), LV_OBJ_FLAG_HIDDEN));
    redraw(Delivery::Unknown);
    assert(!lv_obj_has_flag(lv_obj_get_parent(sender), LV_OBJ_FLAG_HIDDEN));
    redraw(Delivery::Sent);
    assert(find(bubble, "Sent"));
    screen.clearMessages();
    assert(lv_obj_get_child_count(list) == 0);
    return start.free_size - end.free_size;
}

static void narrow_message()
{
    using namespace ui::skin;
    enabled = true;
    sheet.chat = {8, 4, 2, 0, 2, 2, 0, 1, 55};
    Screen screen(lv_screen_active(), {});
    auto* list = screen.getMsgList();
    ui::chat::MessageRow row{};
    row.ref.protocol = static_cast<uint8_t>(chat::MeshProtocol::Reticulum);
    row.ref.protocol_id = 123;
    row.delivery = Delivery::Failed;
    row.outgoing = true;
    row.local_storage_volatile = true;
    row.source_unverified = true;
    ui::copyText(row.sender_label, u8"\u96ea Long Mountain Name");
    ui::copyText(row.text, "Long text wraps without losing its sender, status or volatile-storage warning.");
    screen.addMessage(row);
    tick();
    auto* body = find(list, row.text.c_str());
    auto* sender = find(list, u8"! \u96ea Long Mountain Name");
    auto* warning = find(list, "Volatile: lost on restart");
    assert(body && sender && warning && find(list, u8"\u96ea") && find(list, "Failed"));
    const auto maximum = lv_obj_get_content_width(list) * sheet.chat.width / 100;
    assert(lv_obj_get_width(lv_obj_get_parent(body)) <= maximum);
    assert(lv_obj_get_height(body) > lv_font_get_line_height(lv_obj_get_style_text_font(body, LV_PART_MAIN)));
    assert(lv_obj_get_style_text_align(body, LV_PART_MAIN) == LV_TEXT_ALIGN_RIGHT);
    assert(lv_obj_get_width(sender) <= lv_obj_get_content_width(lv_obj_get_parent(sender)));
    assert(lv_obj_get_width(warning) <= lv_obj_get_content_width(lv_obj_get_parent(warning)));
    auto other = row;
    other.ref.protocol = static_cast<uint8_t>(chat::MeshProtocol::MeshCore);
    other.delivery = Delivery::Delivered;
    ui::copyText(other.text, "Same packet number on a different network");
    screen.addMessage(other);
    assert(find(lv_obj_get_parent(body), "Failed"));
    const auto* other_body = find(list, other.text.c_str());
    assert(other_body && find(lv_obj_get_parent(other_body), "Delivered"));
    screen.clearMessages();
    row.delivery = Delivery::Delivered;
    row.receiver_acknowledgment = true;
    screen.addMessage(row);
    tick();
    body = find(list, row.text.c_str());
    warning = find(list, "Volatile: lost on restart");
    assert(body && warning);
    assert(find(list, "Received") && !find(list, "Delivered"));
    assert(lv_color_eq(lv_obj_get_style_bg_color(lv_obj_get_parent(body), LV_PART_MAIN), pigment(sheet.unverified.fill)));
    assert(lv_color_eq(lv_obj_get_style_bg_color(warning, LV_PART_MAIN), pigment(sheet.unverified.fill)));
}

#if defined(TRAIL_MATE_LINUX_APRS)
static void aprs_delivery()
{
    using namespace ui::skin;
    for (bool active : {false, true})
    {
        enabled = active;
        Screen screen(lv_screen_active(), {});
        auto* list = screen.getMsgList();
        ui::chat::MessageRow row{};
        row.sender_explicit = true;
        row.ingress_transport = ui::chat::MessageIngressTransport::AprsRf;
        row.ref.protocol = static_cast<uint8_t>(ui::chat::ChatProtocolKind::Aprs);
        row.ref.local_id = UINT64_C(1) << 40;
        ui::copyText(row.sender_label, "N0CALL-7");
        ui::copyText(row.text, "APRS text");
        screen.addMessage(row);
        assert(find(list, "APRS / RF") && find(list, "N0CALL-7"));
        row.outgoing = true;
        const auto display = [&](Delivery status, const char* label)
        {
            screen.clearMessages();
            row.delivery = status;
            screen.addMessage(row);
            tick();
            auto* chip = find(list, label);
            assert(chip && lv_label_get_long_mode(chip) == LV_LABEL_LONG_WRAP);
            assert(!lv_obj_has_flag(lv_obj_get_parent(find(list, "APRS text")), LV_OBJ_FLAG_CLICKABLE));
            if (active && status == Delivery::Failed)
                assert(lv_color_eq(lv_obj_get_style_bg_color(chip, LV_PART_MAIN), pigment(sheet.failed.fill)));
        };
        display(Delivery::RadioAccepted, "Radio accepted");
        display(Delivery::WaitingAprsAck, "Waiting APRS ACK");
        display(Delivery::AprsAcked, "APRS ACK received");
        display(Delivery::Paused, "Paused");
        display(Delivery::Canceled, "Canceled");
        display(Delivery::OutcomeUnknown, "Outcome unknown");
        row.failure = ui::chat::MessageFailureKind::Rejected;
        display(Delivery::Failed, "Failed / rejected");
    }
}
#endif

int main()
{
    using namespace ui::skin;
    lv_init();
    auto* display = lv_display_create(320, 240);
    std::vector<uint16_t> pixels(320 * 240);
    lv_display_set_buffers(display, pixels.data(), nullptr, pixels.size() * 2, LV_DISPLAY_RENDER_MODE_FULL);
    lv_display_set_flush_cb(display, [](lv_display_t* d, const lv_area_t*, uint8_t*)
                            { lv_display_flush_ready(d); });
    record.colors = {{12, 25, 33}, {24, 36, 50}, {22, 86, 75}, {144, 175, 188}, {255, 255, 255}, {210, 211, 212}, {104, 255, 223}, {255, 195, 71}, {195, 10, 50}, {83, 175, 255}};
    sheet.panel = {1, 4, 3, 4, 1, 15};
    sheet.focus = {6, 0, 6, 3, 1, 15};
    sheet.bar = sheet.panel;
    sheet.incoming = {1, 4, 3, 9, 1, 15};
    sheet.outgoing = {2, 4, 6, 9, 2, 15};
    sheet.unverified = {7, 0, 4, 3, 2, 15};
    sheet.failed = {8, 4, 4, 3, 2, 15};
    exercise({}); // Warm shared LVGL styles first.
    const auto native = exercise({});
    exercise({}, true);
    const auto stepped = exercise({5, 3, 2, 1, 1, 1, 1, 0, 75});
    const auto tail = exercise({7, 4, 3, 2, 2, 3, 2, 1, 69});
    assert(ui::chat_voice::played == 5);
    assert(stepped <= native && tail <= native);
    std::printf("Three-row LVGL allocation delta: native=%zu stepped=%zu tail+initial=%zu bytes\n", native, stepped, tail);
    lv_display_set_resolution(display, 240, 135);
    narrow_message();
#if defined(TRAIL_MATE_LINUX_APRS)
    aprs_delivery();
#endif
    lv_display_delete(display);
    lv_deinit();
}
