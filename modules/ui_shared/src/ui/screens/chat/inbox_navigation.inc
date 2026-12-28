// One tool per open inbox. Keep tab selection in the matrix, not in a
// global or persistent filter. Existing channel and text filters run first.
lv_obj_t* ChatMessageListScreen::inbox_strip() const
{
    if (interaction::inbox() == interaction::Inbox::Default) return nullptr;
    for (uint32_t i = 0; i < lv_obj_get_child_count(container_); ++i)
    {
        auto* child = lv_obj_get_child(container_, i);
        if (lv_obj_check_type(child, &lv_buttonmatrix_class)) return child;
    }
    return nullptr;
}

void ChatMessageListScreen::inbox_build_tools()
{
    using interaction::Inbox;
    const auto mode = interaction::inbox();
    if (mode == Inbox::Default) return;
    static constexpr const char* next[] = {LV_SYMBOL_ENVELOPE "   N   Next unread   " LV_SYMBOL_RIGHT, ""};
    static constexpr const char* tabs[] = {"1  All", "2  Unread", "3  Read", ""};
    static constexpr const char* jump[] = {"1  First", "2  Most unread", "3  Last", ""};
    auto* bar = lv_buttonmatrix_create(container_);
    const bool tiles = mode == Inbox::Tiles;
    lv_obj_set_size(bar, LV_PCT(100), ::ui::page_profile::current().large_touch_hitbox ? 48 : 28);
    lv_obj_set_style_pad_all(bar, 0, 0);
    lv_obj_set_style_pad_gap(bar, 2, 0);
    lv_obj_clear_flag(bar, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_text_font(bar, ::ui::page_profile::resolve_caption_font(), LV_PART_ITEMS);
    lv_buttonmatrix_set_map(bar, tiles ? tabs : mode == Inbox::Ledger ? jump
                                                                      : next);
    lv_buttonmatrix_set_button_ctrl_all(bar, LV_BUTTONMATRIX_CTRL_CLICK_TRIG);
    lv_buttonmatrix_set_button_ctrl_all(bar, LV_BUTTONMATRIX_CTRL_NO_REPEAT);
    if (tiles)
    {
        lv_buttonmatrix_set_button_ctrl(bar, 0, LV_BUTTONMATRIX_CTRL_CHECKED);
        // Place the tabs immediately above the conversations in either slot.
        lv_obj_move_to_index(bar, lv_obj_get_index(lv_obj_get_parent(list_panel_)));
    }
    else if (mode == Inbox::Ledger)
    {
        lv_buttonmatrix_set_button_width(bar, 1, 2);
    }
    if (const auto* d = ::ui::skin::design())
    {
        ::ui::skin::style_surface(bar, d->panel);
        ::ui::skin::style_surface(bar, d->card, LV_PART_ITEMS);
        ::ui::skin::style_surface(bar, d->focus, LV_PART_ITEMS | LV_STATE_CHECKED);
        ::ui::skin::style_surface(bar, d->pressed, LV_PART_ITEMS | LV_STATE_PRESSED);
    }
    lv_obj_add_event_cb(bar, inbox_action_cb, LV_EVENT_VALUE_CHANGED, this);
    lv_obj_add_flag(bar, LV_OBJ_FLAG_HIDDEN);
}

void ChatMessageListScreen::inbox_filter(std::vector<const ListRow*>& rows)
{
    unread_end_ = most_unread_ = 0;
    auto* bar = inbox_strip();
    if (!bar) return;
    // The full projection is already sorted. Keep only the two offsets
    // needed by the tools, even when the unread range spans several pages.
    const auto mode = interaction::inbox();
    while (unread_end_ < rows.size() && rows[unread_end_]->display.unread > 0)
    {
        if (mode == interaction::Inbox::Ledger && rows[unread_end_]->display.unread > rows[most_unread_]->display.unread)
            most_unread_ = unread_end_;
        ++unread_end_;
    }
    const auto start_read = rows.begin() + unread_end_;
    const bool tiles = mode == interaction::Inbox::Tiles;
    if (rows.empty() || (!tiles && start_read == rows.begin()))
        lv_obj_add_flag(bar, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_remove_flag(bar, LV_OBJ_FLAG_HIDDEN);
    if (!tiles) return;

    for (unsigned tab : {1U, 2U})
    {
        const bool empty = tab == 1 ? start_read == rows.begin() : start_read == rows.end();
        if (!empty)
        {
            lv_buttonmatrix_clear_button_ctrl(bar, tab, LV_BUTTONMATRIX_CTRL_DISABLED);
            continue;
        }
        lv_buttonmatrix_set_button_ctrl(bar, tab, LV_BUTTONMATRIX_CTRL_DISABLED);
        if (lv_buttonmatrix_has_button_ctrl(bar, tab, LV_BUTTONMATRIX_CTRL_CHECKED))
        {
            // A live update can remove the last unread item. Return to All
            // rather than strand the keyboard on a now-empty projection.
            lv_buttonmatrix_clear_button_ctrl(bar, tab, LV_BUTTONMATRIX_CTRL_CHECKED);
            lv_buttonmatrix_set_button_ctrl(bar, 0, LV_BUTTONMATRIX_CTRL_CHECKED);
        }
    }
    if (lv_buttonmatrix_has_button_ctrl(bar, 1, LV_BUTTONMATRIX_CTRL_CHECKED))
        rows.erase(start_read, rows.end());
    else if (lv_buttonmatrix_has_button_ctrl(bar, 2, LV_BUTTONMATRIX_CTRL_CHECKED))
        rows.erase(rows.begin(), start_read);
}

void ChatMessageListScreen::setInboxMenuOpen(bool open)
{
    auto* bar = inbox_strip();
    if (!bar) return;
    // Keep the row height and active filter while the menu covers the strip.
    // A delivery can change the unread controls before the menu is closed.
    if (open)
        lv_buttonmatrix_set_button_ctrl_all(bar, LV_BUTTONMATRIX_CTRL_HIDDEN);
    else
        lv_buttonmatrix_clear_button_ctrl_all(bar, LV_BUTTONMATRIX_CTRL_HIDDEN);
}

void ChatMessageListScreen::inbox_action(unsigned id)
{
    using interaction::Inbox;
    auto* bar = inbox_strip();
    if (!bar || !lv_obj_is_visible(bar) || items_.empty() || isModalOpen() ||
        ::ui::components::floating_search_box::is_open(search_box_)) return;
    const auto mode = interaction::inbox();
    if (id >= (mode == Inbox::Preview ? 1U : 3U) ||
        lv_buttonmatrix_has_button_ctrl(bar, id, LV_BUTTONMATRIX_CTRL_DISABLED) ||
        lv_buttonmatrix_has_button_ctrl(bar, id, LV_BUTTONMATRIX_CTRL_HIDDEN)) return;
    if (mode == Inbox::Tiles)
    {
        if (lv_buttonmatrix_has_button_ctrl(bar, id, LV_BUTTONMATRIX_CTRL_CHECKED)) return;
        lv_buttonmatrix_clear_button_ctrl_all(bar, LV_BUTTONMATRIX_CTRL_CHECKED);
        lv_buttonmatrix_set_button_ctrl(bar, id, LV_BUTTONMATRIX_CTRL_CHECKED);
        ListId previous{};
        rebuildPage(0, tryGetSelectedConversation(&previous) ? &previous : nullptr);
        chat::ui::message_list::input::focus_list(&input_controller_);
        return;
    }

    if (!unread_end_) return;
    size_t index = 0;
    if (mode == Inbox::Preview)
    {
        if (selected_index_ >= 0 && page_offset_ + size_t(selected_index_) + 1 < unread_end_)
            index = page_offset_ + size_t(selected_index_) + 1;
    }
    else if (id == 1) index = most_unread_;
    else if (id == 2) index = unread_end_ - 1;
    if (index < page_offset_ || index >= page_offset_ + items_.size())
        rebuildPage(index / kPageSize * kPageSize, nullptr);
    if (index < page_offset_ || index >= page_offset_ + items_.size()) return;
    const auto local = index - page_offset_;
    setSelected(static_cast<int>(local));
    auto& item = items_[local];
    lv_group_focus_obj(item.btn);
    if (mode == Inbox::Preview) lv_obj_clear_flag(item.preview_label, LV_OBJ_FLAG_HIDDEN);
    lv_obj_scroll_to_view(item.btn, LV_ANIM_OFF);
}

void ChatMessageListScreen::inbox_action_cb(lv_event_t* e)
{
    auto* screen = static_cast<ChatMessageListScreen*>(lv_event_get_user_data(e));
    if (!screen || !screen->guard_ || !screen->guard_->alive) return;
    screen->inbox_action(lv_buttonmatrix_get_selected_button(lv_event_get_target_obj(e)));
}
