#include "agenda_fixture.h"
#include "ui/screens/agenda/agenda_page_runtime.h"
#include <cassert>
#include <cstdio>
#include <iterator>

namespace
{
// Local civil time, Wednesday 2024-01-31. Include an empty Thursday, a
// following week and a leap day, with enough same-day rows for pagination.
constexpr int64_t epoch = 1706659200;
constexpr struct AgendaEntrySample
{
    int day;
    int hour;
    const char* title;
} samples[] = {
    {0, 9, "Ridge check"},
    {0, 10, "Water stop"},
    {0, 11, "Radio net"},
    {0, 12, "Lunch"},
    {0, 13, "Lake camp"},
    {0, 14, "Crew call"},
    {0, 15, "Pass report"},
    {0, 16, "Resupply"},
    {0, 17, "Sunset"},
    {2, 9, "Hill climb"},
    {2, 12, "Meet Sam"},
    {7, 10, "Pack check"},
    {7, 16, "Battery swap"},
    {9, 11, "Valley walk"},
    {29, 14, "Leap day"},
};

class AgendaFixture final : public ui::agenda::IAgendaSource
{
  public:
    agenda::ClockSample currentTime() const override
    {
        agenda::ClockSample now{};
        now.valid = true;
        now.calendar_seconds = epoch + 8 * 3600;
        return now;
    }
    void snapshot(const ui::agenda::AgendaRequest& request, ui::agenda::AgendaSnapshot& out) override
    {
        out = {};
        out.storage_ready = out.clock_valid = true;
        out.today_start = epoch;
        for (unsigned i = 0; i < std::size(samples); ++i)
        {
            const auto& event = samples[i];
            const auto start = epoch + event.day * 86400 + event.hour * 3600;
            if (start < request.day_start) continue;
            const auto& cursor = request.after;
            if (cursor.valid && (start < cursor.start || (start == cursor.start && i + 1 <= cursor.event_id))) continue;
            if (out.page.count == request.visible_rows)
            {
                out.page.has_more = true;
                break;
            }
            auto& row = out.page.rows[out.page.count++];
            row.occurrence = {start, start, i + 1, false};
            std::snprintf(row.title, sizeof(row.title), "%s", event.title);
        }
    }
    agenda::AgendaResult detail(uint32_t id, agenda::EventRecord& out) override
    {
        if (!id || id > std::size(samples)) return agenda::AgendaResult::NotFound;
        const auto& event = samples[id - 1];
        out = {};
        out.state = agenda::RecordState::Active;
        out.id = id;
        out.start_time = epoch + event.day * 86400 + event.hour * 3600;
        std::snprintf(out.title, sizeof(out.title), "%s", event.title);
        return agenda::AgendaResult::Ok;
    }
    bool newDraft(ui::agenda::AgendaEditorModel&) const override { return false; }
    void month(uint16_t year, uint8_t month, ui::agenda::MonthSnapshot& out) override
    {
        out = {};
        out.year = year;
        out.month = month;
        for (const auto& event : samples)
        {
            agenda::CivilTime date{};
            assert(agenda::fromCalendarSeconds(epoch + event.day * 86400, date));
            if (date.year == year && date.month == month) out.occupied_days |= 1u << (date.day - 1);
        }
    }
    ui::agenda::CommandResult commandResult() const override { return {}; }
};
} // namespace

void agenda_fixture()
{
    using namespace ui::agenda::page;
    auto* s = state();
    assert(s && s->host && s->view == View::Agenda);
    static AgendaFixture source;
    static Host host;
    host = *s->host;
    host.source = &source;
    s->host = &host;
    runtime::request(Action::Today);
}

int agenda_probe(int field)
{
    using namespace ui::agenda::page;
    const auto& s = *state();
    if (field == 1) return int((s.request.day_start - epoch) / 86400);
    if (field == 2) return s.view == View::Agenda ? 0 : s.view == View::Detail   ? 1
                                                    : s.view == View::DatePicker ? 2
                                                                                 : -1;
    if (field == 5)
    {
        assert(s.view == View::Detail && s.draft.event.id == s.detail_occurrence.event_id);
        return int(s.detail_occurrence.event_id);
    }
    assert(s.view == View::Agenda && !s.awaiting_command && !s.error);
    int count = 0;
    int selected = -1;
    for (unsigned i = 0; i < lv_obj_get_child_count(s.body); ++i)
    {
        auto* item = lv_obj_get_child(s.body, i);
        const auto id = reinterpret_cast<uintptr_t>(lv_obj_get_user_data(item));
        if (!id || id > s.snapshot.page.count || !lv_obj_check_type(item, &lv_button_class)) continue;
        assert(id == unsigned(count + 1) && lv_obj_is_visible(item));
        if (lv_group_get_focused(s.group) == item) selected = count;
        ++count;
    }
    if (field == 3) return count;
    if (field == 4)
    {
        assert(selected >= 0 && s.selected_row == selected);
        return int(s.snapshot.page.rows[selected].occurrence.event_id);
    }
    return selected;
}

lv_point_t agenda_tap(int target)
{
    const auto& s = *ui::agenda::page::state();
    auto* obj = lv_obj_get_child(s.body, target ? 0 : -1);
    assert(lv_obj_is_visible(obj) && !lv_obj_has_state(obj, LV_STATE_DISABLED));
    lv_area_t box{};
    lv_obj_get_content_coords(obj, &box);
    // On the week strip Friday follows the previous-week key and Mo..Th.
    if (target == 1) assert(lv_obj_check_type(obj, &lv_buttonmatrix_class));
    return {box.x1 + lv_area_get_width(&box) * (target == 1 ? 11 : 9) / 18, (box.y1 + box.y2) / 2};
}
