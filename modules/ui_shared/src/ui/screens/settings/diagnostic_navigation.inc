// Keep the diagnostics snapshot owned by the existing refresh callback.
// Browsing never starts another receiver query or changes the GPS configuration.
static void diagnostic_numbered(lv_obj_t* display, const char* snapshot, int selected)
{
    // Four fields leave room for a wrapped counter on a compact screen.
    const int first = selected / 4 * 4;
    const char* lines[4]{};
    int lengths[4]{};
    const char* start = snapshot;
    for (int i = 0; i < first + 4; ++i)
    {
        const char* end = std::strchr(start, '\n');
        if (!end && i != first + 3) return;
        if (i >= first)
        {
            lines[i - first] = start;
            lengths[i - first] = end ? static_cast<int>(end - start) : static_cast<int>(std::strlen(start));
        }
        if (end) start = end + 1;
    }
    const int row = selected - first;
    lv_label_set_text_fmt(display, "%c%d  %.*s\n%c%d  %.*s\n%c%d  %.*s\n%c%d  %.*s",
                          row == 0 ? '>' : ' ', first + 1, lengths[0], lines[0],
                          row == 1 ? '>' : ' ', first + 2, lengths[1], lines[1],
                          row == 2 ? '>' : ' ', first + 3, lengths[2], lines[2],
                          row == 3 ? '>' : ' ', first + 4, lengths[3], lines[3]);
}

static void diagnostic_fields(lv_obj_t* display, const char* start, const char* end)
{
    // A page contains up to five key/value pairs. Keep both columns from
    // the same snapshot and fall back to raw text for an unknown pattern.
    auto* values = lv_obj_get_child_by_type(display, 0, &lv_label_class);
    const char* original = start;
    const char* keys[5]{};
    const char* data[5]{};
    int lengths[5]{};
    for (int i = 0; i < 5; ++i)
    {
        const char* separator = std::strstr(start, ": ");
        if (!separator || separator >= end) break;
        keys[i] = start;
        data[i] = separator + 2;
        const char* split = std::strstr(data[i], "  ");
        const char* line = std::strchr(data[i], '\n');
        if (split && split < end && (!line || split < line))
        {
            lengths[i] = static_cast<int>(split - data[i]);
            start = split + 2;
        }
        else
        {
            lengths[i] = static_cast<int>((line && line < end ? line : end) - data[i]);
            if (!line || line >= end) break;
            start = line + 1;
        }
    }
    if (!keys[3])
    {
        lv_label_set_text_fmt(display, "%.*s", static_cast<int>(end - original), original);
        lv_label_set_text(values, "");
        return;
    }
    lv_label_set_text_fmt(display, "%.*s\n%.*s\n%.*s\n%.*s%s%.*s",
                          static_cast<int>(data[0] - keys[0]) - 1, keys[0],
                          static_cast<int>(data[1] - keys[1]) - 1, keys[1],
                          static_cast<int>(data[2] - keys[2]) - 1, keys[2],
                          static_cast<int>(data[3] - keys[3]) - 1, keys[3],
                          keys[4] ? "\n" : "", keys[4] ? static_cast<int>(data[4] - keys[4]) - 1 : 0, keys[4] ? keys[4] : "");
    lv_label_set_text_fmt(values, "%.*s\n%.*s\n%.*s\n%.*s%s%.*s",
                          lengths[0], data[0], lengths[1], data[1], lengths[2], data[2], lengths[3], data[3],
                          keys[4] ? "\n" : "", lengths[4], data[4] ? data[4] : "");
}

static void diagnostic_select(lv_obj_t* title, int selected)
{
    const auto mode = ::ui::skin::layout(::ui::skin::Route::SettingsDetail).interaction();
    const int pages = mode == 2 ? 3 : 8;
    if (selected < 0 || selected >= pages || !s_gps_diagnostics_label) return;
    auto* display = static_cast<lv_obj_t*>(lv_obj_get_user_data(s_gps_diagnostics_label));
    const char* snapshot = lv_label_get_text(s_gps_diagnostics_label);
    if (!display || !snapshot) return;
    lv_obj_set_user_data(title, reinterpret_cast<void*>(static_cast<uintptr_t>(selected)));
    lv_label_set_text_fmt(title, "<  %s   %d/%d  >", ::ui::i18n::tr("GPS Diagnostics"), selected + 1, pages);
    if (mode == 3) return diagnostic_numbered(display, snapshot, selected);
    // format_gps_diagnostics_text emits receiver state, fix, then transport.
    static constexpr int groups[] = {0, 3, 5, 8};
    const int first = mode == 2 ? groups[selected] : selected;
    const int count = mode == 2 ? groups[selected + 1] - first : 3;
    const char* start = snapshot;
    for (int i = 0; i < first; ++i)
    {
        const char* next = std::strchr(start, '\n');
        if (!next) return;
        start = next + 1;
    }
    const char* end = start;
    for (int i = 0; i < count; ++i)
    {
        end = std::strchr(end, '\n');
        if (!end)
        {
            end = start + std::strlen(start);
            break;
        }
        if (i + 1 < count) ++end;
    }
    if (mode == 1)
    {
        const auto* line = std::strchr(start, '\n');
        if (line) lv_label_set_text_fmt(display, ">  %.*s  <\n\n%.*s", static_cast<int>(line - start), start, static_cast<int>(end - line - 1), line + 1);
        else lv_label_set_text_fmt(display, ">  %s  <", start);
    }
    else diagnostic_fields(display, start, end);
}

static void diagnostic_event(lv_event_t* event)
{
    auto* title = static_cast<lv_obj_t*>(lv_event_get_user_data(event));
    int selected = static_cast<int>(reinterpret_cast<uintptr_t>(lv_obj_get_user_data(title)));
    if (lv_event_get_code(event) == LV_EVENT_KEY)
    {
        const auto key = lv_event_get_key(event);
        const auto mode = ::ui::skin::layout(::ui::skin::Route::SettingsDetail).interaction();
        if (mode == 3 && key >= '1' && key <= '8') selected = key - '1';
        else if (key == LV_KEY_LEFT || key == '[') --selected;
        else if (key == LV_KEY_RIGHT || key == ']') ++selected;
        else if (key == 'r' || key == 'R') refresh_gps_diagnostics_label();
        else return;
        lv_event_stop_processing(event);
        lv_event_stop_bubbling(event);
    }
    else if (lv_event_get_current_target_obj(event) == title)
    {
        auto* device = lv_indev_active();
        if (!device || lv_indev_get_type(device) != LV_INDEV_TYPE_POINTER) return;
        lv_area_t area{};
        lv_point_t point{};
        lv_obj_get_coords(title, &area);
        lv_indev_get_point(device, &point);
        selected += point.x > (area.x1 + area.x2) / 2 ? 1 : -1;
    }
    diagnostic_select(title, selected);
}

static void configure_diagnostic(lv_obj_t* title, lv_obj_t* refresh, lv_obj_t* close)
{
    auto* panel = lv_obj_get_parent(title);
    lv_obj_add_flag(s_gps_diagnostics_label, LV_OBJ_FLAG_HIDDEN);
    auto* display = lv_label_create(panel);
    lv_obj_set_width(display, LV_PCT(100));
    lv_label_set_long_mode(display, LV_LABEL_LONG_WRAP);
    style::apply_label_primary(display);
    const auto mode = ::ui::skin::layout(::ui::skin::Route::SettingsDetail).interaction();
    lv_obj_set_style_text_line_space(display, 4, 0);
    if (mode == 1)
        lv_obj_set_style_text_align(display, LV_TEXT_ALIGN_CENTER, 0);
    if (mode == 2)
    {
        auto* values = lv_label_create(display);
        style::apply_label_primary(values);
        lv_obj_set_style_text_line_space(values, 4, 0);
        lv_obj_set_style_text_align(values, LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_align(values, LV_ALIGN_TOP_RIGHT, 0, 0);
    }
    lv_obj_move_to_index(display, 1);
    lv_obj_set_user_data(s_gps_diagnostics_label, display);
    lv_obj_set_width(title, LV_PCT(100));
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_add_flag(title, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(title, diagnostic_event, LV_EVENT_CLICKED, title);
    lv_obj_add_event_cb(refresh, diagnostic_event, LV_EVENT_CLICKED, title);
    lv_obj_add_event_cb(refresh, diagnostic_event, LV_EVENT_KEY, title);
    lv_obj_add_event_cb(close, diagnostic_event, LV_EVENT_KEY, title);
    diagnostic_select(title, 0);
}
