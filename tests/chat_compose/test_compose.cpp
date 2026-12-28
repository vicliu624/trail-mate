#include "ui/input/keyboard_shortcuts.h"
#include "ui/localization.h"
#include "ui/page/page_profile.h"
#include "ui/screens/chat/chat_compose_components.h"
#include "ui/screens/chat/chat_conversation_layout.h"
#include "ui/theme/layout.h"
#include "ui/widgets/ime/ime_widget.h"
#include "ui/widgets/text_candidate_picker.h"
#include "ui/widgets/top_bar_power_presenter.h"
#if defined(TRAIL_MATE_CARDPUTER_ZERO_LINUX)
#include "zero_controls.h"
#endif
#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

namespace ui::skin
{
Layout conversation, editor;
Route editor_route = Route::ChatCompose;
Layout layout(Route route)
{
    if (route == editor_route) return editor;
    if (route == Route::ChatConversation) return conversation;
    return {};
}
} // namespace ui::skin

#if defined(__linux__)
namespace ui::input::pager
{
bool open_help(lv_obj_t*, lv_group_t*) { return false; }
} // namespace ui::input::pager
#endif

namespace ui::i18n
{
void set_label_text_raw(lv_obj_t* label, const char* text) { lv_label_set_text(label, text); }
void set_label_text_fmt(lv_obj_t* label, const char* format, ...)
{
    char text[64]{};
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    lv_label_set_text(label, text);
}
} // namespace ui::i18n
namespace ui::widgets
{
namespace top_bar_power
{
void bind(TopBar&) {}
void unbind(TopBar&) {}
} // namespace top_bar_power
} // namespace ui::widgets

void set_default_group(lv_group_t* group) { lv_group_set_default(group); }

namespace fixture
{
using chat::ui::ChatComposeScreen;
struct UiController
{
    lv_obj_t* parent_ = lv_screen_active();
    chat::ConversationId current_conv_{};
    struct Selection
    {
        ui::chat::ConversationId selected;
        ui::chat::ConversationId selectedConversation() const { return selected; }
    } chat_model_;
    std::unique_ptr<ChatComposeScreen> compose_;
    std::unique_ptr<ui::widgets::ImeWidget> compose_ime_;
    unsigned actions = 0, backs = 0;
    void cleanupComposeIme();
    void prepareComposeScreen(bool);
};
auto handle_compose_action = [](ChatComposeScreen::ActionIntent, void* context)
{ ++static_cast<UiController*>(context)->actions; };
auto handle_compose_back = [](void* context)
{ ++static_cast<UiController*>(context)->backs; };
#include "compose_owner.inc"
} // namespace fixture

int main()
{
    using Compose = chat::ui::ChatComposeScreen;
    using Intent = Compose::ActionIntent;
    lv_init();
    auto* display = lv_display_create(480, 320);
    std::vector<uint16_t> pixels(480 * 320);
    lv_display_set_buffers(display, pixels.data(), nullptr, pixels.size() * 2, LV_DISPLAY_RENDER_MODE_FULL);
    lv_display_set_flush_cb(display, [](lv_display_t* d, const lv_area_t*, uint8_t*)
                            { lv_display_flush_ready(d); });
    auto* group = lv_group_create();
    lv_group_set_default(group);
#if defined(TRAIL_MATE_CARDPUTER_ZERO_LINUX)
    checkZeroControls<fixture::UiController>(display, group);
#else
    const auto tick = []
    { lv_tick_inc(25); lv_timer_handler(); };
    using namespace ui::widgets::text_candidates;
    auto* input = lv_textarea_create(lv_screen_active());
    lv_group_add_obj(group, input);
    lv_textarea_set_text(input, "");
    ui::widgets::open_text_candidate_picker(input, CandidateSet::Symbols);
    auto* picker = lv_group_get_default();
    assert(picker && picker != group);
    auto* first = lv_group_get_focused(picker);
    auto* badge = lv_label_create(first);
    lv_label_set_text(badge, "badge");
    lv_obj_move_to_index(badge, 0);
    uint32_t page_key = 'n';
    lv_obj_send_event(first, LV_EVENT_KEY, &page_key);
    page_key = 'b';
    lv_obj_send_event(lv_group_get_focused(picker), LV_EVENT_KEY, &page_key);
    assert(!std::strcmp(lv_label_get_text(badge), "badge"));
    lv_group_focus_next(picker);
    lv_obj_send_event(lv_group_get_focused(picker), LV_EVENT_CLICKED, nullptr);
    tick();
    assert(lv_group_get_default() == group);
    assert(!std::strcmp(lv_textarea_get_text(input), at(CandidateSet::Symbols, 1)));
    ui::widgets::open_text_candidate_picker(input, CandidateSet::Emoji);
    assert(lv_group_get_default() != group);
    auto* focused = lv_group_get_focused(lv_group_get_default());
    auto* icon = lv_label_create(focused);
    lv_label_set_text(icon, "icon");
    lv_obj_move_to_index(icon, 0);
    page_key = 'c';
    lv_obj_send_event(focused, LV_EVENT_KEY, &page_key);
    assert(!std::strcmp(lv_label_get_text(icon), "icon") && !lv_obj_has_flag(icon, LV_OBJ_FLAG_HIDDEN));
    auto* root = focused;
    while (lv_obj_get_parent(root) != lv_screen_active()) root = lv_obj_get_parent(root);
    lv_obj_delete(root);
    assert(lv_group_get_default() == group);
    ui::widgets::open_text_candidate_picker(input, CandidateSet::Symbols);
    ui::widgets::open_text_candidate_picker(input, CandidateSet::Emoji);
    tick();
    assert(lv_group_get_default() != group);
    lv_obj_delete(input);
    tick();
    assert(lv_group_get_default() == group);
    using ui::skin::Layout;
    const auto deck = ui::page_profile::make_tdeck_profile();
    ui::page_profile::set_active_profile(&deck);
    const Layout plans[] = {{}, Layout::flow(0, true), Layout::flow(8, false, 1, true), Layout::flow(8, true, 1, true)};
    for (auto plan : plans)
    {
        ui::skin::conversation = plan;
        auto view = chat::ui::layout::create_conversation_base(lv_screen_active());
        lv_obj_update_layout(view.root);
        assert(lv_obj_get_child_count(view.right_column) == 2);
        auto* first = plan.reverse() ? view.action_bar : view.msg_list;
        auto* second = plan.reverse() ? view.msg_list : view.action_bar;
        assert(lv_obj_get_y(second) == lv_obj_get_y(first) + lv_obj_get_height(first) + plan.gap());
        assert(lv_obj_get_height(view.msg_list) > 0 && lv_obj_get_height(view.action_bar) > 0);
        lv_obj_delete(view.root);
    }
    for (int cycle = 0; cycle < 100; ++cycle)
    {
        const auto plan = plans[cycle % 4];
        ui::skin::editor = plan;
        const bool team = cycle % 8 >= 4;
        ui::skin::editor_route = team ? ui::skin::Route::TeamCompose : ui::skin::Route::ChatCompose;
        std::vector<Intent> actions;
        int backs = 0;
        Compose screen(lv_screen_active(), chat::ConversationId(team ? chat::ChannelId::TEAM : chat::ChannelId::PRIMARY));
        lv_obj_set_size(screen.getObj(), 320, 240);
        screen.setActionCallback([](Intent intent, void* ctx)
                                 { static_cast<std::vector<Intent>*>(ctx)->push_back(intent); },
                                 &actions);
        screen.setBackCallback([](void* ctx)
                               { ++*static_cast<int*>(ctx); },
                               &backs);
        auto* bar = screen.getActionBar();
        auto find = [bar](const char* text)
        {
            for (uint32_t i = 0; i < lv_obj_get_child_count(bar); ++i)
            {
                auto* child = lv_obj_get_child(bar, i);
                if (!lv_obj_check_type(child, &lv_button_class)) continue;
                auto* label = lv_obj_get_child(child, 0);
                if (!std::strcmp(lv_label_get_text(label), text)) return label;
            }
            return static_cast<lv_obj_t*>(nullptr);
        };
        auto* send = find("Send");
        auto* cancel = find("Cancel");
        auto* auxiliary = find("Position");
        assert(send && cancel && auxiliary);
        lv_obj_update_layout(screen.getObj());
        auto* first = plan.reverse() ? bar : screen.getContent();
        auto* second = plan.reverse() ? screen.getContent() : bar;
        assert(lv_obj_get_y(second) == lv_obj_get_y(first) + lv_obj_get_height(first) + plan.gap());
        const auto editor_height = lv_obj_get_height(screen.getTextarea());
        assert(editor_height > 0);
        assert((lv_obj_get_x(lv_obj_get_parent(send)) > lv_obj_get_x(lv_obj_get_parent(cancel))) ==
               (plan.rank(2) > plan.rank(3)));
        assert(lv_obj_get_index(lv_obj_get_parent(auxiliary)) == 1);
        for (auto* label : {send, cancel, auxiliary})
        {
            auto* icon = lv_label_create(lv_obj_get_parent(label));
            lv_label_set_text(icon, "icon");
            lv_obj_move_to_index(icon, 0);
        }
        auto* button = lv_obj_get_parent(auxiliary);
        lv_obj_move_to_index(button, 0);
        screen.setActionLabels("Post", "Return");
        screen.setPositionButton("Locate", true);
        if (!plan.native())
        {
            lv_obj_update_layout(screen.getObj());
            assert(lv_obj_get_height(screen.getTextarea()) == editor_height);
            assert(lv_obj_get_child_count(bar) == 4);
            for (uint32_t i = 0; i < lv_obj_get_child_count(bar); ++i)
            {
                auto* child = lv_obj_get_child(bar, i);
                assert(lv_obj_get_x(child) >= 0 && lv_obj_get_y(child) >= 0);
                assert(lv_obj_get_x(child) + lv_obj_get_width(child) <= lv_obj_get_content_width(bar));
                assert(lv_obj_get_y(child) + lv_obj_get_height(child) <= lv_obj_get_content_height(bar));
            }
        }
        assert(!std::strcmp(lv_label_get_text(send), "Post") && !std::strcmp(lv_label_get_text(cancel), "Return"));
        assert(!std::strcmp(lv_label_get_text(auxiliary), "Locate"));
        lv_obj_send_event(button, LV_EVENT_CLICKED, nullptr);
        tick();
        assert(actions.size() == 1 && actions.back() == Intent::Position);
        screen.setVoiceButton("Voice", true);
        lv_group_focus_obj(button);
        lv_obj_send_event(button, LV_EVENT_PRESSED, nullptr);
        assert(actions.size() == 2 && actions.back() == Intent::VoiceStart);
        screen.setVoiceButton("Release", true);
        assert(lv_group_get_focused(group) == button && !std::strcmp(lv_label_get_text(auxiliary), "Release"));
        lv_obj_send_event(button, cycle % 2 ? LV_EVENT_RELEASED : LV_EVENT_PRESS_LOST, nullptr);
        lv_obj_send_event(button, LV_EVENT_CLICKED, nullptr);
        tick();
        assert(actions.size() == 3 && actions.back() == Intent::VoiceStop);
        uint32_t key = ui::input::kControlEnter;
        lv_obj_send_event(screen.getTextarea(), LV_EVENT_KEY, &key);
        tick();
        assert(actions.size() == 4 && actions.back() == Intent::Send);
        key = LV_KEY_ESC;
        lv_obj_send_event(screen.getTextarea(), LV_EVENT_KEY, &key);
        tick();
        assert(backs == 1);
        lv_obj_send_event(lv_obj_get_parent(cancel), LV_EVENT_CLICKED, nullptr);
        lv_obj_send_event(screen.getTextarea(), LV_EVENT_KEY, &key);
        lv_obj_delete(screen.getObj());
        tick();
        assert(!screen.getObj() && actions.size() == 4 && backs == 1);
        assert(!lv_group_get_obj_count(group));
    }
    const auto pager = ui::page_profile::make_pager_profile();
    const auto touch = ui::page_profile::make_t_display_p4_profile();
    for (auto* profile : {&pager, &touch})
    {
        ui::page_profile::set_active_profile(profile);
        fixture::UiController owner;
        auto open = [&](const chat::ConversationId& conv)
        {
            const bool same = owner.current_conv_ == conv;
            owner.current_conv_ = conv;
            owner.prepareComposeScreen(same);
        };
        chat::ConversationId first(chat::ChannelId::PRIMARY, 1), second(chat::ChannelId::PRIMARY, 2);
        open(first);
        auto* area = owner.compose_->getTextarea();
        auto* toolbar = owner.compose_ime_->action_toolbar();
        assert(toolbar && lv_obj_get_parent(owner.compose_ime_->toggle_btn()) == toolbar);
        const auto count = lv_obj_get_child_count(toolbar);
        const auto events = lv_obj_get_event_count(owner.compose_ime_->toggle_btn());
        lv_textarea_set_text(area, "private draft");
        for (int i = 0; i < 20; ++i)
        {
            open(first);
            owner.compose_->attachImeWidget(owner.compose_ime_.get());
            assert(owner.compose_->getTextarea() == area && owner.compose_->getText() == "private draft");
            assert(owner.compose_ime_->action_toolbar() == toolbar && lv_obj_get_child_count(toolbar) == count);
            assert(lv_obj_get_event_count(owner.compose_ime_->toggle_btn()) == events);
        }
        uint32_t key = ui::input::kControlEnter;
        lv_obj_send_event(area, LV_EVENT_KEY, &key);
        key = LV_KEY_ESC;
        lv_obj_send_event(area, LV_EVENT_KEY, &key);
        open(second);
        tick();
        assert(!owner.actions && !owner.backs && owner.compose_->getText().empty());
        key = ui::input::kControlEnter;
        lv_obj_send_event(owner.compose_->getTextarea(), LV_EVENT_KEY, &key);
        tick();
        assert(owner.actions == 1 && !owner.backs);
        owner.cleanupComposeIme();
        owner.compose_.reset();
        tick();
        assert(!lv_group_get_obj_count(group));
    }
#endif
    ui::page_profile::set_active_profile(nullptr);
    lv_group_delete(group);
    lv_display_delete(display);
    lv_deinit();
}
