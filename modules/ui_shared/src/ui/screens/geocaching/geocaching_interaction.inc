// The service already projects at most four records at a time. The browse
// controls reuse ListWidgets and detail_index, never a second record cache.
uint8_t cacheMode()
{
    return ::ui::skin::layout(::ui::skin::Route::Geocaching).interaction();
}
size_t cacheAnchor(size_t index)
{
    return cacheMode() == 2 ? index - index % 4 : index;
}
lv_obj_t* cacheSlot(PageState& p, size_t slot)
{
    return slot ? p.browse.summary[slot - 1] : p.browse.row;
}

void cacheOpen(size_t index, bool hint)
{
    auto& p = *page;
    if (!source || !p.valid || source != p.rendered_source || index < p.offset || index - p.offset >= p.row_count) return;
    ::ui::geocaching::Item item;
    // Each tile is an index in this exact generation. Never open the new
    // occupant of the same position while the backend is replacing a page.
    if (!source->item(p.section, index, p.snapshot.generation, item) ||
        (cacheMode() != 2 && (p.selected_id != item.id || p.detail_hash != item.revision_hash)))
    {
        p.valid = false;
        refreshView();
        return;
    }
    if (hint && item.is_draft) return;
    p.detail_index = index;
    source->open(item, p.snapshot.generation);
    if (page) showDetails(item, index, hint);
}

void cacheMove(size_t index)
{
    auto& p = *page;
    if (index >= p.snapshot.count) return;
    p.detail_index = index;
    const auto anchor = cacheAnchor(index);
    if (anchor != p.offset)
    {
        p.offset = anchor;
        refreshView();
    }
    else if (p.group && index - anchor < p.row_count)
        lv_group_focus_obj(cacheSlot(p, index - anchor));
}

void cacheStep(bool forward)
{
    auto& p = *page;
    const size_t rows = cacheMode() == 2 ? 4 : 1;
    if (!forward)
    {
        if (p.offset >= rows) cacheMove(p.detail_index - rows);
    }
    else if (p.offset + p.row_count < p.snapshot.count)
        cacheMove(std::min(p.detail_index + rows, p.snapshot.count - 1));
    else if (p.snapshot.has_more && source && source->loadMore())
    {
        p.offset = p.detail_index = 0;
        p.valid = false;
        refreshView();
    }
}

bool cacheKeys(lv_event_t* event, uint32_t key)
{
    const auto mode = cacheMode();
    if (!mode) return false;
    auto& p = *page;
    lv_obj_t* action = nullptr;
    if (mode == 3 && key >= '1' && key <= '3') action = p.tabs[key - '1'];
    else if (mode == 3 && key >= '4' && key <= '7') action = cacheSlot(p, key - '4');
    else if (mode == 1 && (key == 'c' || key == 'C')) action = p.browse.summary[2];
    else if (key == LV_KEY_HOME || key == LV_KEY_END)
    {
        lv_event_stop_processing(event);
        if (p.snapshot.count) cacheMove(key == LV_KEY_HOME ? 0 : p.snapshot.count - 1);
        return true;
    }
    else
    {
        auto* obj = lv_event_get_target_obj(event);
        if (lv_obj_get_parent(obj) != p.list || !p.row_count) return false;
        if (key != LV_KEY_LEFT && key != LV_KEY_RIGHT && key != LV_KEY_DOWN && key != LV_KEY_UP) return false;
        lv_event_stop_processing(event);
        const bool forward = key == LV_KEY_RIGHT || key == LV_KEY_DOWN;
        const size_t stride = mode == 2 && (key == LV_KEY_DOWN || key == LV_KEY_UP) ? 2 : 1;
        if (forward && p.detail_index + 1 >= p.snapshot.count)
            cacheStep(true);
        else if (forward)
            cacheMove(std::min(p.detail_index + stride, p.snapshot.count - 1));
        else if (p.detail_index)
            cacheMove(p.detail_index >= stride ? p.detail_index - stride : 0);
        return true;
    }
    lv_event_stop_processing(event);
    if (action && !lv_obj_has_flag(action, LV_OBJ_FLAG_HIDDEN) && !lv_obj_has_state(action, LV_STATE_DISABLED))
        lv_obj_send_event(action, LV_EVENT_CLICKED, nullptr);
    return true;
}

void cachePick(lv_event_t* event)
{
    if (!page || page->details || page->editor || !page->row_count) return;
    const auto slot = reinterpret_cast<uintptr_t>(lv_event_get_user_data(event));
    if (cacheMode() == 2) cacheOpen(page->offset + slot, false);
    else if (cacheMode() == 3 && slot >= 2) cacheMove(slot == 2 ? 0 : page->snapshot.count - 1);
    else cacheOpen(page->offset, slot != 0);
}

void cacheGesture(lv_event_t*)
{
    if (!page || page->details || page->editor || !lv_indev_active()) return;
    const auto dir = lv_indev_get_gesture_dir(lv_indev_active());
    if (dir == LV_DIR_TOP || dir == LV_DIR_LEFT || dir == LV_DIR_BOTTOM || dir == LV_DIR_RIGHT)
    {
        auto* action = dir == LV_DIR_TOP || dir == LV_DIR_LEFT ? page->next : page->previous;
        if (!lv_obj_has_state(action, LV_STATE_DISABLED)) lv_obj_send_event(action, LV_EVENT_CLICKED, nullptr);
    }
}

void cacheFocus(lv_event_t* event)
{
    if (!page || !page->valid || page->editor || page->details) return;
    const auto slot = reinterpret_cast<uintptr_t>(lv_event_get_user_data(event));
    if (slot < page->row_count) page->detail_index = page->offset + slot;
}

void cacheBuild(PageState& p, uint8_t mode)
{
    lv_obj_clean(p.list);
    for (uintptr_t slot = 0; slot < 4; ++slot)
    {
        auto* arg = reinterpret_cast<void*>(slot);
        const bool field = mode == 1;
        const bool grid = mode == 2;
        if (field && (slot == 1 || slot == 2))
        {
            auto* line = p.browse.summary[slot - 1] = lv_label_create(p.browse.row);
            lv_obj_set_width(line, LV_PCT(100));
            lv_obj_set_style_text_font(line, ::ui::page_profile::resolve_caption_font(), 0);
            lv_label_set_long_mode(line, slot == 1 ? LV_LABEL_LONG_DOT : LV_LABEL_LONG_SCROLL);
            lv_obj_align(line, LV_ALIGN_BOTTOM_LEFT, 0, slot == 1 ? -20 : -2);
            continue;
        }
        const int width = field ? (slot ? 28 : 71) : grid ? 49
                                                 : slot   ? 32
                                                          : 100;
        auto* control = button(p.list, "", LV_PCT(field ? 100 : grid ? 48
                                                            : slot   ? 38
                                                                     : 59));
        if (slot) p.browse.summary[slot - 1] = control;
        else p.browse.row = control;
        lv_obj_add_flag(control, LV_OBJ_FLAG_IGNORE_LAYOUT);
        lv_obj_remove_flag(control, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_remove_flag(control, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
        lv_obj_set_width(control, LV_PCT(width));
        lv_obj_set_style_pad_hor(control, field ? 8 : 4, 0);
        ::ui::skin::mark_card(control);
        lv_obj_align(control, LV_ALIGN_TOP_LEFT,
                     LV_PCT(field ? (slot ? 72 : 0) : grid ? int(slot % 2) * 51
                                                  : slot   ? int(slot - 1) * 34
                                                           : 0),
                     LV_PCT(field ? 0 : grid ? int(slot / 2) * 52
                                    : slot   ? 62
                                             : 0));
        auto* caption = buttonLabel(control);
        lv_obj_set_width(caption, LV_PCT(100));
        lv_obj_set_style_text_align(caption, field && !slot ? LV_TEXT_ALIGN_LEFT : LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_long_mode(caption, LV_LABEL_LONG_DOT);
        auto* font = grid ? ::ui::page_profile::resolve_caption_font() : ::ui::page_profile::resolve_body_font();
        if (field && !slot) font = ::ui::page_profile::resolve_title_font();
        lv_obj_set_style_text_font(caption, font, 0);
        if (!slot || grid || field)
            lv_obj_set_height(caption, font->line_height * 2 + lv_obj_get_style_text_line_space(caption, LV_PART_MAIN));
        if (field && !slot) lv_obj_align(caption, LV_ALIGN_TOP_LEFT, 0, 4);
        lv_obj_add_event_cb(control, cachePick, LV_EVENT_CLICKED, arg);
        lv_obj_add_event_cb(control, cacheGesture, LV_EVENT_GESTURE, nullptr);
        if (grid) lv_obj_add_event_cb(control, cacheFocus, LV_EVENT_FOCUSED, arg);
    }
    if (mode == 1) lv_label_set_text(buttonLabel(p.browse.summary[2]), "C\nClue");
    if (mode == 3)
    {
        lv_label_set_text(buttonLabel(p.browse.summary[0]), "5 Hint");
        lv_label_set_text(buttonLabel(p.browse.summary[1]), "6 First");
        lv_label_set_text(buttonLabel(p.browse.summary[2]), "7 Last");
    }
}

void cacheLocation(PageState& p, bool valid, double latitude, double longitude)
{
    auto* region = p.browse.summary[1];
    ::ui::support::updateCardLocation(p.location, valid, latitude, longitude, region, p.browse.summary[0]);
    if (p.location && p.location->valid && !p.location->region.path[0])
    {
        // A cache still has a useful field position without a local map.
        char position[40];
        std::snprintf(position, sizeof(position), "%.5f, %.5f", latitude, longitude);
        lv_label_set_text(region, position);
    }
}

void cacheRender(PageState& p, uint8_t mode, lv_obj_t* focused, ::ui::geocaching::Item& item)
{
    const bool initial = !p.browse.row;
    const bool row_focus = !initial && focused && lv_obj_get_parent(focused) == p.list;
    if (initial) cacheBuild(p, mode);
    const size_t count = p.offset < p.snapshot.count ? std::min<size_t>(mode == 2 ? 4 : 1, p.snapshot.count - p.offset) : 0;
    const bool busy = !p.valid;
    p.valid = false; // Do not turn a transient LVGL focus event into a selection.
    p.row_count = 0;
    bool draft = false;
    for (size_t slot = 0; !busy && source && slot < count; ++slot)
    {
        if (!source->item(p.section, p.offset + slot, p.snapshot.generation, item)) break;
        auto* label = buttonLabel(cacheSlot(p, slot));
        const char* status = item.downloaded ? "Saved offline" : "Shared";
        if (item.is_draft)
            status = !item.publication_revision ? "Local draft" : item.publication_confirmed ? "Confirmed"
                                                                                             : "Unconfirmed";
        if (mode == 2)
            lv_label_set_text_fmt(label, "%lu  %s\n%s", static_cast<unsigned long>(p.offset + slot + 1), status, item.name.data());
        else
        {
            p.selected_id = item.id;
            p.detail_hash = item.revision_hash;
            draft = item.is_draft;
            lv_label_set_text_fmt(label, "%s%s\n%s", mode == 3 ? "4 Open   /   " : "", status, item.name.data());
            if (mode == 1) cacheLocation(p, item.has_coordinates, item.latitude_e7 / 10000000.0, item.longitude_e7 / 10000000.0);
        }
        ++p.row_count;
    }
    const bool ready = !busy && p.row_count == count;
    if (!ready) p.row_count = 0;
    if (!p.row_count)
    {
        lv_label_set_text(buttonLabel(p.browse.row), ready ? "No caches in this view" : "Loading caches...");
        if (mode == 1)
        {
            lv_label_set_text(p.browse.summary[0], "");
            lv_label_set_text(p.browse.summary[1], "");
        }
    }
    for (size_t slot = 0; slot < 4; ++slot)
    {
        if (mode == 1 && (slot == 1 || slot == 2)) continue;
        auto* ctrl = cacheSlot(p, slot);
        const bool visible = !slot || (mode == 2 ? slot < p.row_count : p.row_count && (!draft || (mode == 3 && slot >= 2)));
        lv_obj_set_flag(ctrl, LV_OBJ_FLAG_HIDDEN, !visible);
        lv_obj_set_state(ctrl, LV_STATE_DISABLED, !p.row_count);
    }
    if (p.row_count && (p.detail_index < p.offset || p.detail_index - p.offset >= p.row_count))
        p.detail_index = p.offset;
    const auto selected = p.detail_index;
    p.valid = ready;
    updateListControls(p);
    p.detail_index = selected;
    if (!p.group) return;
    if (p.row_count && (initial || row_focus || focused == p.next || focused == p.previous || !focused ||
                        focused == p.tabs[static_cast<size_t>(p.section)]))
        lv_group_focus_obj(cacheSlot(p, p.detail_index - p.offset));
    else if (focused && !initial && !row_focus && !lv_obj_has_state(focused, LV_STATE_DISABLED)) lv_group_focus_obj(focused);
    else lv_group_focus_obj(p.tabs[static_cast<size_t>(p.section)]);
}
