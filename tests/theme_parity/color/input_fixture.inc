#include "ui/widgets/ime/ime_widget.h"
#include "ui/widgets/text_candidate_data.h"

// The simulator's bare composer omits the IME. Bind the same controls as
// UiController::prepareComposeScreen, with no send callback or radio traffic.
void input_fixture(int route)
{
    assert(route == 39 || route == 40);
    preview_exit_page();
    static ui::widgets::ImeWidget ime;
    static chat::ui::ChatComposeScreen editor(lv_screen_active(), chat::ConversationId(chat::ChannelId::PRIMARY));
    editor.setHeaderText("Primary");
    assert(editor.getContent() && editor.getTextarea());
    ime.init(editor.getContent(), editor.getTextarea());
    editor.attachImeWidget(&ime);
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
    if (route == 39) return;

    lv_obj_send_event(button, LV_EVENT_CLICKED, nullptr);
    auto* group = lv_group_get_default();
    assert(group && lv_group_get_obj_count(group) > 1);
    auto* first = lv_group_get_focused(group);
    assert(first && lv_obj_is_visible(first));
    assert(owner(first, candidates::at(symbols, 0)) == first);
    assert(editor.getText() == draft);
}
