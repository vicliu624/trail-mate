// The agenda source returns one sorted page starting at the requested day.
// Date controls only change that request. No second event table is built.
void agenda_activated(lv_event_t* event)
{
    const auto item = lv_buttonmatrix_get_selected_button(lv_event_get_target_obj(event));
    if (item == 0) runtime::request(Action::PreviousPeriod);
    else if (item == 8) runtime::request(Action::NextPeriod);
    else if (item <= 7) runtime::request(Action::Weekday, item - 1);
}

void agenda_row_focus(lv_event_t* event)
{
    auto* row = lv_event_get_target_obj(event);
    state()->selected_row = reinterpret_cast<uintptr_t>(lv_obj_get_user_data(row)) - 1;
}

void agenda_strip(int width, int height, int weekday)
{
    static constexpr const char* days[] = {LV_SYMBOL_LEFT, "Mo", "Tu", "We", "Th", "Fr", "Sa", "Su", LV_SYMBOL_RIGHT, ""};
    auto* bar = lv_buttonmatrix_create(state()->body);
    lv_obj_set_size(bar, width - 4, height);
    lv_obj_set_pos(bar, 2, 0);
    lv_obj_set_style_pad_all(bar, 0, 0);
    lv_obj_set_style_pad_gap(bar, 2, 0);
    lv_obj_set_style_text_font(bar, ::ui::page_profile::resolve_caption_font(), LV_PART_ITEMS);
    lv_buttonmatrix_set_map(bar, days);
    lv_buttonmatrix_set_button_ctrl_all(bar, LV_BUTTONMATRIX_CTRL_CLICK_TRIG);
    lv_buttonmatrix_set_button_ctrl_all(bar, LV_BUTTONMATRIX_CTRL_NO_REPEAT);
    lv_buttonmatrix_set_button_ctrl(bar, weekday + 1, LV_BUTTONMATRIX_CTRL_CHECKED);
    if (const auto* d = ::ui::skin::design())
    {
        ::ui::skin::style_surface(bar, d->panel);
        ::ui::skin::style_surface(bar, d->card, LV_PART_ITEMS);
        ::ui::skin::style_surface(bar, d->focus, LV_PART_ITEMS | LV_STATE_CHECKED);
        ::ui::skin::style_surface(bar, d->pressed, LV_PART_ITEMS | LV_STATE_PRESSED);
    }
    // Touch and 1..7 select a weekday. Keep wheel traversal on actual events.
    if (lv_obj_get_group(bar)) lv_group_remove_obj(bar);
    lv_obj_remove_flag(bar, LV_OBJ_FLAG_CLICK_FOCUSABLE);
    lv_obj_add_event_cb(bar, agenda_activated, LV_EVENT_VALUE_CHANGED, nullptr);
}

uint8_t agenda_home(int width, int height, uint8_t mode, bool& next_date)
{
    auto& s = *state();
    const auto& page = s.snapshot.page;
    const bool week = mode == 2;
    const bool timeline = mode == 3;
    const int control = ::ui::page_profile::resolve_control_button_height();
    const int weekday = (s.request.day_start / 86400 + 3) % 7;
    const int rail = timeline ? std::min(72, width / 5) : 0;
    char date[16]{};
    date_text(s.request.day_start, date, sizeof(date), false);
    int top = 0;
    if (week)
    {
        agenda_strip(width, control, weekday);
        auto* heading = label(s.body, "", false, true);
        lv_label_set_text_fmt(heading, "%s     1-7  Day     <  Week  >", date);
        lv_obj_set_width(heading, width - 8);
        lv_obj_set_style_text_align(heading, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_pos(heading, 4, control + 2);
        top = control + lv_font_get_line_height(::ui::page_profile::resolve_caption_font()) + 6;
    }
    else
    {
        auto* prev = button(s.body, timeline ? "-1 mo" : "- Day", Action::PreviousPeriod);
        auto* next = button(s.body, timeline ? "+1 mo" : "+ Day", Action::NextPeriod);
        const int span = timeline ? rail - 4 : width / 5;
        lv_obj_set_size(prev, span, control);
        lv_obj_set_size(next, span, control);
        lv_obj_set_pos(prev, 2, 0);
        lv_obj_set_pos(next, timeline ? 2 : width - span - 2, timeline ? height - control : 0);
        auto* heading = label(s.body, "", false, true);
        lv_obj_set_style_text_align(heading, LV_TEXT_ALIGN_CENTER, 0);
        if (timeline)
        {
            date[4] = '\0';
            lv_label_set_text_fmt(heading, "%s\n%s", date, date + 5);
            lv_obj_set_width(heading, span);
            lv_obj_set_pos(heading, 2, height / 2 - lv_font_get_line_height(::ui::page_profile::resolve_caption_font()));
        }
        else
        {
            static constexpr const char* names[] = {"Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};
            lv_label_set_text_fmt(heading, "%s   %s", names[weekday], date);
            lv_obj_set_width(heading, width - 2 * span - 8);
            lv_obj_set_pos(heading, span + 4, (control - lv_font_get_line_height(::ui::page_profile::resolve_caption_font())) / 2);
            top = control + 4;
        }
    }

    const int gap = 2;
    const int region = height - top + gap;
    const int minimum = std::max(control, lv_font_get_line_height(::ui::page_profile::resolve_body_font()) + 6);
    const int tracks = std::max(1, std::min<int>(s.request.visible_rows, region / (minimum + gap)));
    const auto now = s.host->source->currentTime();
    uint8_t shown = 0;
    for (; shown < page.count; ++shown)
    {
        const auto& entry = page.rows[shown];
        if (!timeline && entry.occurrence.start >= s.request.day_start + 86400)
        {
            next_date = true;
            break;
        }
        if (shown >= tracks) break;
        auto* row = button(s.body, nullptr, Action::OpenRow, shown);
        ::ui::skin::mark_card(row);
        lv_obj_set_pos(row, rail + 2, top + region * shown / tracks);
        lv_obj_set_size(row, width - rail - 4, region * (shown + 1) / tracks - region * shown / tracks - gap);
        lv_obj_set_user_data(row, reinterpret_cast<void*>(uintptr_t(shown + 1)));
        lv_obj_add_event_cb(row, agenda_row_focus, LV_EVENT_FOCUSED, nullptr);
        if (shown == s.selected_row || !s.editor_widgets.focus) s.editor_widgets.focus = row;
        char clock[8]{};
        date_text(entry.occurrence.start, clock, sizeof(clock), true);
        auto* when = label(row, clock, false, timeline);
        const int time_width = timeline ? 90 : 50;
        if (timeline)
        {
            date_text(entry.occurrence.start, date, sizeof(date), false);
            lv_label_set_text_fmt(when, "%u %s %s", unsigned(shown + 1), date + 5, clock);
            lv_obj_set_style_text_font(when, ::ui::page_profile::resolve_tiny_font(), 0);
        }
        lv_obj_set_width(when, time_width);
        lv_obj_align(when, LV_ALIGN_LEFT_MID, 1, 0);
        const int countdown_width = timeline ? 61 : 81;
        auto* title = label(row, entry.title, false, timeline);
        lv_obj_set_width(title, width - rail - time_width - countdown_width - 18);
        lv_obj_set_height(title, lv_font_get_line_height(lv_obj_get_style_text_font(title, LV_PART_MAIN)));
        lv_obj_align(title, LV_ALIGN_LEFT_MID, time_width + 3, 0);
        char text[32];
        formatCountdown(entry.occurrence.start, now.calendar_seconds, now.valid, text, sizeof(text));
        auto* countdown = label(row, text, false, true);
        lv_obj_set_user_data(countdown, row);
        lv_obj_set_width(countdown, countdown_width);
        lv_obj_set_style_text_align(countdown, LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_align(countdown, LV_ALIGN_RIGHT_MID, -1, 0);
    }
    if (!shown)
    {
        auto* empty = label(s.body, timeline ? "No upcoming events" : "No events on this day");
        lv_obj_set_pos(empty, rail + 6, top + 5);
        lv_obj_set_width(empty, width - rail - 12);
        if (next_date)
        {
            date_text(page.rows[0].occurrence.start, date, sizeof(date), false);
            auto* upcoming = label(s.body, "", false, true);
            lv_label_set_text_fmt(upcoming, "Next   %s", date);
            lv_obj_set_pos(upcoming, rail + 6, top + 29);
        }
    }
    return shown;
}
