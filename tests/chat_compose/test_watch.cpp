#include "lvgl.h"
#include <cassert>
#include <cstring>
#include <vector>
static bool reject_timer, reject_actions;
static int rejected, notices;
static lv_timer_t* test_timer(lv_timer_cb_t cb, uint32_t period, void* user)
{
    return reject_timer ? nullptr : lv_timer_create(cb, period, user);
}
static lv_result_t test_async(lv_async_cb_t cb, void* user)
{
    if (reject_actions)
    {
        ++rejected;
        return LV_RESULT_INVALID;
    }
    return lv_async_call(cb, user);
}
// Inject only at the two LVGL admission points in the production pages.
#define lv_async_call test_async
#define lv_timer_create test_timer
#define lv_font_montserrat_18 lv_font_montserrat_16
#include "chat_compose_components_watch.cpp"
#include "chat_conversation_components_watch.cpp"
#include "chat_message_list_components_watch.cpp"
#undef lv_async_call
#undef lv_timer_create
#include "ui/presentation_sources/team_identity.h"

static ui::skin::Layout plan;
static ui::skin::Route route{};
ui::skin::Layout ui::skin::layout(Route requested)
{
    return requested == route ? plan : Layout{};
}
namespace chat::ui::support
{
chat::MeshProtocol active_mesh_protocol() { return chat::MeshProtocol::Meshtastic; }
} // namespace chat::ui::support
namespace ui::feedback
{
bool show_notice(const char*, uint32_t)
{
    ++notices;
    return true;
}
} // namespace ui::feedback
namespace chat::infra
{
const char* meshProtocolShortName(MeshProtocol) { return "MT"; }
} // namespace chat::infra
lv_obj_t* button_for(lv_obj_t* root, const char* text)
{
    if (lv_obj_check_type(root, &lv_label_class) && !std::strcmp(lv_label_get_text(root), text))
        return lv_obj_get_parent(root);
    for (uint32_t i = 0; i < lv_obj_get_child_count(root); ++i)
        if (auto* found = button_for(lv_obj_get_child(root, i), text)) return found;
    return nullptr;
}
void click(lv_obj_t* root, const char* text)
{
    auto* button = button_for(root, text);
    assert(button);
    lv_obj_send_event(button, LV_EVENT_CLICKED, nullptr);
}
void pump()
{
    lv_tick_inc(100);
    lv_timer_handler();
}
static lv_indev_data_t sample{};
static void tap(lv_indev_t* pointer, lv_obj_t* button)
{
    assert(button);
    lv_obj_update_layout(button);
    lv_area_t area{};
    lv_obj_get_coords(button, &area);
    if (area.x1 < 0 || area.x2 >= 240 || area.y1 < 0 || area.y2 >= 240)
        std::fprintf(stderr, "Offscreen %s route=%d reverse=%d [%d,%d..%d,%d]\n",
                     lv_label_get_text(lv_obj_get_child_by_type(button, 0, &lv_label_class)),
                     int(route), plan.reverse(), int(area.x1), int(area.y1), int(area.x2), int(area.y2));
    assert(area.x1 >= 0 && area.x2 < 240 && area.y1 >= 0 && area.y2 < 240);
    sample.point = {(area.x1 + area.x2) / 2, (area.y1 + area.y2) / 2};
    sample.state = LV_INDEV_STATE_PRESSED;
    lv_indev_read(pointer);
    sample.state = LV_INDEV_STATE_RELEASED;
    lv_indev_read(pointer);
    pump();
}
static void check_chat_layouts(lv_indev_t* pointer)
{
    using namespace chat::ui;
    using ui::skin::Layout;
    using ui::skin::Route;
    for (auto variant : {Layout::flow(4, true, 1, true), Layout::flow(2, false),
                         Layout::flow(0, true), Layout::flow(8, false, 1, true)})
    {
        plan = variant;
        route = Route::ChatInbox;
        {
            ChatMessageListScreen list(lv_screen_active());
            chat::ConversationMeta direct{};
            direct.id.peer = 42;
            direct.name = "Field";
            list.setConversations({direct});
            auto* direct_btn = button_for(list.getObj(), "Direct");
            auto* back = button_for(list.getObj(), "Back");
            lv_obj_update_layout(list.getObj());
            assert((lv_obj_get_y(back) > lv_obj_get_y(direct_btn)) == plan.reverse());
            tap(pointer, direct_btn);
            list.setConversations({direct});
            assert(list.getItemCount() == 2);
            auto* item = list.getItemButton(0);
            assert(lv_obj_get_child_count(lv_obj_get_parent(item)) == 2);
            back = button_for(list.getObj(), "Back");
            lv_obj_update_layout(item);
            assert((lv_obj_get_y(back) > lv_obj_get_y(item)) == plan.reverse());
            tap(pointer, back);
            assert(button_for(list.getObj(), "Direct"));
        }
        route = Route::ChatConversation;
        {
            ChatConversationScreen conversation(lv_screen_active(), {});
            auto* bar = lv_obj_get_parent(conversation.getReplyBtn());
            auto* messages = conversation.getMsgList();
            lv_obj_update_layout(bar);
            auto* top = plan.reverse() ? bar : messages;
            auto* bottom = plan.reverse() ? messages : bar;
            assert(lv_obj_get_y(bottom) - lv_obj_get_y(top) - lv_obj_get_height(top) == plan.gap());
            int replies = 0;
            conversation.setReplyEnabled(true);
            conversation.setActionCallback([](ChatConversationScreen::ActionIntent action, void* user)
                                           {
                                               assert(action == ChatConversationScreen::ActionIntent::Reply);
                                               ++*static_cast<int*>(user); },
                                           &replies);
            tap(pointer, conversation.getReplyBtn());
            assert(replies == 1);
        }
        for (auto composer : {Route::ChatCompose, Route::TeamCompose})
        {
            route = composer;
            const auto channel = route == Route::TeamCompose ? chat::ChannelId::TEAM : chat::ChannelId::PRIMARY;
            ChatComposeScreen editor(lv_screen_active(), chat::ConversationId(channel));
            int sent = 0;
            editor.setActionCallback([](ChatComposeScreen::ActionIntent action, void* user)
                                     {
                                         assert(action == ChatComposeScreen::ActionIntent::Send);
                                         ++*static_cast<int*>(user); },
                                     &sent);
            auto* preset = button_for(editor.getObj(), "Preset");
            auto* back = button_for(editor.getObj(), "Back");
            auto* mic = button_for(editor.getObj(), "Mic");
            lv_obj_update_layout(editor.getObj());
            assert((lv_obj_get_y(preset) < lv_obj_get_y(mic)) == plan.reverse());
            assert(lv_obj_get_y(preset) == lv_obj_get_y(back));
            assert((lv_obj_get_x(back) < lv_obj_get_x(preset)) == (plan.rank(3) < plan.rank(2)));
            tap(pointer, preset);
            assert(!sent);
            tap(pointer, button_for(editor.getObj(), "OK"));
            assert(sent == 1 && editor.getText() == "OK");
            back = button_for(editor.getObj(), "Back");
            lv_obj_scroll_to_view(back, LV_ANIM_OFF);
            tap(pointer, back);
            tap(pointer, button_for(editor.getObj(), "Morse"));
            assert(input::MorseEngine::active == 1);
            tap(pointer, button_for(editor.getObj(), "Back"));
            assert(!input::MorseEngine::active && button_for(editor.getObj(), "Preset"));
        }
    }
    route = Route::Invalid;
    plan = {};
}
static void check_watch_selection()
{
    using Screen = chat::ui::ChatMessageListScreen;
    struct Selection
    {
        team::ui::TeamUiSnapshot current{};
        Screen::ListId clicked{};
        bool accepted = false;
    } state;
    state.current.in_team = state.current.has_team_id = true;
    state.current.team_id[0] = 42;
    state.current.team_id[7] = 1;
    ui::chat::ConversationRow team_row{};
    team_row.id = ui::presentation_sources::teamConversationId(state.current.team_id);
    ui::copyText(team_row.title, "Trail");
    const auto old_team = team_row.id;
    chat::ConversationMeta direct{};
    direct.id.protocol = chat::MeshProtocol::Reticulum;
    uint8_t hash[chat::kReticulumPeerHashSize]{};
    hash[15] = 3;
    direct.id.reticulum_identity = chat::makeReticulumDestinationIdentity(hash);
    direct.name = "Full address";
    Screen list(lv_screen_active());
    list.setActionCallback([](Screen::ActionIntent intent, const Screen::ListId& selected, void* data)
                           {
                               auto& result = *static_cast<Selection*>(data);
                               assert(intent == Screen::ActionIntent::SelectConversation);
                               result.clicked = selected;
                               result.accepted = ui::presentation_sources::isCurrentTeam(selected, result.current); },
                           &state);
    list.setConversations({direct}, {team_row});
    click(list.getObj(), "Direct");
    assert(list.getItemCount() == 2);
    assert(list.getSelectedConversation().kind == ui::chat::ConversationKind::DirectPeer);
    lv_obj_send_event(list.getItemButton(0), LV_EVENT_CLICKED, nullptr);
    pump();
    assert(state.clicked.kind == ui::chat::ConversationKind::DirectPeer);
    assert(state.clicked.has_reticulum_destination_hash && state.clicked.reticulum_destination_hash[15] == 3);
    click(list.getObj(), "Back");
    click(list.getObj(), "Broadcast");
    assert(list.getItemCount() == 2);
    assert(list.getSelectedConversation() == old_team);
    lv_obj_send_event(list.getItemButton(0), LV_EVENT_CLICKED, nullptr);
    state.current.team_id[7] = 2;
    team_row.id = ui::presentation_sources::teamConversationId(state.current.team_id);
    list.setConversations({direct}, {team_row});
    pump();
    assert(state.clicked == old_team && !state.accepted);
    lv_obj_send_event(list.getItemButton(0), LV_EVENT_CLICKED, nullptr);
    pump();
    assert(state.clicked == team_row.id && state.accepted);
}

int main()
{
    using namespace chat::ui;
    lv_init();
    auto* display = lv_display_create(240, 240);
    std::vector<uint16_t> pixels(240 * 240);
    lv_display_set_buffers(display, pixels.data(), nullptr, pixels.size() * 2, LV_DISPLAY_RENDER_MODE_FULL);
    lv_display_set_flush_cb(display, [](lv_display_t* d, const lv_area_t*, uint8_t*)
                            { lv_display_flush_ready(d); });
    auto* pointer = lv_indev_create();
    lv_indev_set_type(pointer, LV_INDEV_TYPE_POINTER);
    lv_indev_set_display(pointer, display);
    lv_indev_set_read_cb(pointer, [](lv_indev_t*, lv_indev_data_t* out)
                         { *out = sample; });
    check_chat_layouts(pointer);
    check_watch_selection();
    lv_indev_delete(pointer);
    int calls = 0;
    for (int pass = 0; pass < 100; ++pass)
    {
        auto* parent = lv_obj_create(lv_screen_active());
        ChatConversationScreen conversation(parent, {});
        ChatMessageListScreen list(parent);
        ChatComposeScreen editor(parent, {});
        conversation.setBackCallback([](void* p)
                                     { ++*static_cast<int*>(p); },
                                     &calls);
        list.setActionCallback([](ChatMessageListScreen::ActionIntent, const ChatMessageListScreen::ListId&, void* p)
                               { ++*static_cast<int*>(p); },
                               &calls);
        editor.setActionCallback([](ChatComposeScreen::ActionIntent, void* p)
                                 { ++*static_cast<int*>(p); },
                                 &calls);
        for (int phase = 0; phase < 3; ++phase)
        {
            reject_actions = phase == 0;
            click(conversation.getObj(), "Back");
            click(list.getObj(), "Back");
            click(editor.getObj(), "Back");
            if (phase != 2) pump();
            assert(calls == 3 * pass + (phase == 0 ? 0 : 3));
        }
        reject_timer = true;
        click(editor.getObj(), "Morse");
        assert(notices == pass + 1 && !input::MorseEngine::active);
        reject_timer = false;
        click(editor.getObj(), "Morse");
        assert(input::MorseEngine::active == 1);
        lv_obj_delete(parent);
        assert(!editor.getObj() && !conversation.isAlive() && !list.isAlive());
        assert(!input::MorseEngine::active);
        pump();
        assert(calls == 3 * (pass + 1));
    }
    assert(rejected == 300);
    lv_display_delete(display);
    lv_deinit();
}
