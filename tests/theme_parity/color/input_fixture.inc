#include "ui/input/keyboard_shortcuts.h"
#include "ui/widgets/ime/ime_widget.h"
#include "ui/widgets/text_candidate_data.h"

static chat::ui::ChatComposeScreen* draft_editor;
static unsigned draft_sent, draft_other;

// The simulator's bare composer omits the IME. Bind the same controls as
// UiController::prepareComposeScreen. Count intents without radio traffic.
lv_obj_t* input_fixture(int route)
{
    assert(route == 39 || route == 40 || route == 5 || route == 46);
    preview_exit_page();
    static ui::widgets::ImeWidget ime;
    const bool team = route == 46;
    static chat::ui::ChatComposeScreen editor(lv_screen_active(), chat::ConversationId(team ? chat::ChannelId::TEAM : chat::ChannelId::PRIMARY));
    editor.setHeaderText(team ? "Ridgeline" : "Primary");
    assert(editor.getContent() && editor.getTextarea());
    ime.init(editor.getContent(), editor.getTextarea());
    editor.attachImeWidget(&ime);
    if (route == 5 || team)
    {
        draft_editor = &editor;
        editor.setActionCallback([](chat::ui::ChatComposeScreen::ActionIntent intent, void*)
                                 {
            if (intent == chat::ui::ChatComposeScreen::ActionIntent::Send) ++draft_sent;
            else ++draft_other; },
                                 nullptr);
        editor.setBackCallback([](void*)
                               { ++draft_other; },
                               nullptr);
        if (team) editor.setPositionButton("Position", true);
        ime.setText("Meet at the trailhead.\nTake the east fork.\nWait by the creek.\nCheck the bridge.\nStay on the ridge.\nLook for the cairn.\nBring water.\nReturn by sunset.\nRadio check at 18:00.");
        return editor.getTextarea();
    }
    constexpr char draft[] = "Meet at the trailhead";
    ime.setText(draft);
    lv_obj_update_layout(editor.getObj());
    assert(editor.getText() == draft && ime.mode() == ui::widgets::ImeWidget::Mode::EN);
    assert(ime.toggle_btn() && lv_obj_is_visible(ime.toggle_btn()));
    assert(owner(ime.toggle_btn(), "EN") == ime.toggle_btn());

    namespace candidates = ui::widgets::text_candidates;
    constexpr auto symbols = candidates::CandidateSet::Symbols;
    auto* button = owner(ime.action_toolbar(), candidates::button_label(symbols));
    assert(button && lv_obj_is_visible(button));
    if (route == 39) return editor.getTextarea();

    lv_obj_send_event(button, LV_EVENT_CLICKED, nullptr);
    auto* group = lv_group_get_default();
    assert(group && lv_group_get_obj_count(group) > 1);
    auto* first = lv_group_get_focused(group);
    assert(first && lv_obj_is_visible(first));
    assert(owner(first, candidates::at(symbols, 0)) == first);
    assert(editor.getText() == draft);
    return editor.getTextarea();
}
