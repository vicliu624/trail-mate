// Included by ime_widget.cpp. The chooser exists only while expanded. Its
// buttons never receive the draft, credentials, or a copy of the composition.
enum class InputInteraction : uint8_t
{
    Default,
    Inline,
    Palette,
    Shortcuts
};

InputInteraction input_interaction()
{
    return InputInteraction(::ui::skin::layout(::ui::skin::Route::Input).interaction());
}

const char* input_hint(lv_obj_t* toggle, lv_obj_t* field, bool full = false)
{
    if (!field || lv_obj_get_user_data(toggle) != field || lv_textarea_get_password_mode(field)) return nullptr;
    const int width = lv_obj_get_width(lv_obj_get_parent(toggle));
    const bool narrow = !full && width > 0 && width < 274;
    switch (input_interaction())
    {
    case InputInteraction::Inline:
        return narrow ? "IME" : "Mode tools";
    case InputInteraction::Palette:
        return narrow ? "Grid" : "Mode grid";
    case InputInteraction::Shortcuts:
        return narrow ? "1-4" : "Mode > 1-4";
    default:
        return nullptr;
    }
}

#if defined(TRAIL_MATE_THEME_RUNTIME) || defined(TRAIL_MATE_LAYOUT_TEST)
// Compose attaches the symbol and emoji controls after IME initialization.
// On a side-by-side editor their default widths can leave only a few pixels
// for the candidate strip. Constrain the existing controls after flex layout.
void fit_ime_toolbar(lv_event_t* event)
{
    auto* bar = lv_event_get_target_obj(event);
    auto* toggle = static_cast<lv_obj_t*>(lv_event_get_user_data(event));
    if (lv_obj_get_width(bar) >= 274 || !lv_obj_is_valid(toggle)) return;
    auto* field = static_cast<lv_obj_t*>(lv_obj_get_user_data(toggle));
    if (!field || !lv_obj_is_valid(field)) return;
    const char* full = input_hint(toggle, field, true);
    const char* hint = input_hint(toggle, field);
    if (!full || !hint) return;
    if (lv_obj_get_style_pad_column(bar, LV_PART_MAIN) > 3) lv_obj_set_style_pad_column(bar, 3, 0);
    for (uint32_t i = 0; i < lv_obj_get_child_count(bar); ++i)
    {
        auto* item = lv_obj_get_child(bar, i);
        if (item != toggle && lv_obj_get_user_data(item) == field && lv_obj_check_type(item, &lv_button_class))
        {
            const int limit = lv_obj_get_style_width(item, LV_PART_MAIN) >= 76 ? 56 : 44;
            if (lv_obj_get_style_max_width(item, LV_PART_MAIN) > limit) lv_obj_set_style_max_width(item, limit, 0);
        }
        // Do not replace a live composition or a list of candidates.
        if (lv_obj_check_type(item, &lv_label_class) && !std::strcmp(lv_label_get_text(item), full) &&
            std::strcmp(full, hint))
            set_candidates_label_text(item, hint);
    }
}

struct ImeTools
{
    ImeWidget* owner;
    lv_obj_t* field;
    lv_obj_t* proxy;
    lv_group_t* previous;
    lv_group_t* group;
    lv_obj_t* layer;
    lv_obj_t* matrix;
    InputInteraction view;
    bool scripts;

    static ImeTools* current(lv_obj_t* proxy)
    {
        if (!proxy || !lv_obj_is_valid(proxy)) return nullptr;
        for (uint32_t i = 0; i < lv_obj_get_event_count(proxy); ++i)
        {
            auto* descriptor = lv_obj_get_event_dsc(proxy, i);
            if (descriptor && lv_event_dsc_get_cb(descriptor) == owner_deleted)
                return static_cast<ImeTools*>(lv_event_dsc_get_user_data(descriptor));
        }
        return nullptr;
    }

    void close(bool restore, bool deleting = false)
    {
        if (!owner) return;
        owner = nullptr;
        lv_obj_remove_event_cb_with_user_data(proxy, owner_deleted, this);
        lv_obj_remove_event_cb_with_user_data(field, owner_deleted, this);
        if (lv_group_get_default() == group)
        {
            lv_group_t* target = nullptr;
            for (uint32_t i = 0; i < lv_group_get_count(); ++i)
                if (lv_group_by_index(i) == previous) target = previous;
            set_default_group(target);
            if (restore && target && lv_obj_get_group(field) == target)
            {
                lv_group_focus_obj(field);
                lv_group_set_editing(target, false);
            }
        }
        // Encoder RELEASED can still send ENTER to its original group.
        // Empty it now and destroy it with the layer after dispatch.
        lv_group_remove_all_objs(group);
        if (!deleting)
        {
            lv_obj_add_flag(layer, LV_OBJ_FLAG_HIDDEN);
            lv_obj_delete_async(layer);
        }
    }

    static void owner_deleted(lv_event_t* event)
    {
        static_cast<ImeTools*>(lv_event_get_user_data(event))->close(false);
    }

    static void destroyed(lv_event_t* event)
    {
        auto* self = static_cast<ImeTools*>(lv_event_get_user_data(event));
        self->close(false, true);
        lv_group_delete(self->group);
        delete self;
    }

    void choose(uint32_t index)
    {
        if (lv_buttonmatrix_has_button_ctrl(matrix, index, LV_BUTTONMATRIX_CTRL_DISABLED)) return;
        auto* editor = owner;
        close(true);
        if (index < 2)
            editor->setMode(index == 0 ? ImeWidget::Mode::EN : ImeWidget::Mode::NUM);
        else if (index == 2 || index == 3)
        {
            using Set = text_candidates::CandidateSet;
            open_text_candidate_picker(field, index == 2 ? Set::Symbols : Set::Emoji);
        }
        else if (scripts && index == 4)
        {
            if (editor->mode() == ImeWidget::Mode::SCRIPT) editor->cycleMode();
            else editor->setMode(ImeWidget::Mode::SCRIPT);
        }
    }

    static void handle(lv_event_t* event)
    {
        auto* self = static_cast<ImeTools*>(lv_event_get_user_data(event));
        if (!self->owner) return;
        const auto code = lv_event_get_code(event);
        if (code == LV_EVENT_KEY)
        {
            const auto key = lv_event_get_key(event);
            if (key == LV_KEY_ESC || key == LV_KEY_BACKSPACE)
                self->close(true);
            else if (self->view == InputInteraction::Shortcuts && key >= '1' && key <= (self->scripts ? '5' : '4'))
                self->choose(key - '1');
            else
                return;
        }
        else if (code == LV_EVENT_VALUE_CHANGED)
        {
            const auto id = lv_buttonmatrix_get_selected_button(self->matrix);
            if (id != LV_BUTTONMATRIX_BUTTON_NONE) self->choose(id);
        }
        else if (lv_event_get_target_obj(event) == self->layer)
            self->close(true);
        else
            return;
        lv_event_stop_bubbling(event);
        lv_event_stop_processing(event);
    }

    static void open(ImeWidget* editor, lv_obj_t* field)
    {
        auto* proxy = editor->focus_obj();
        if (current(proxy)) return;
        auto* previous = lv_group_get_default();
        if (lv_obj_get_group(field) && lv_obj_get_group(field) != previous) return;
        const auto view = input_interaction();
        auto* group = lv_group_create();
        if (!group) return;
        auto* self = new (std::nothrow) ImeTools{editor, field, proxy, previous, group, nullptr, nullptr,
                                                 view, !available_script_inputs().empty()};
        if (!self)
        {
            lv_group_delete(group);
            return;
        }
        lv_obj_add_event_cb(proxy, owner_deleted, LV_EVENT_DELETE, self);
        lv_obj_add_event_cb(field, owner_deleted, LV_EVENT_DELETE, self);
        // The compact touch editor lives on the top layer. Keep its tools
        // above that editor and ordinary tools on the active screen.
        auto* layer = self->layer = lv_obj_create(lv_obj_get_screen(field));
        lv_obj_remove_style_all(layer);
        lv_obj_set_size(layer, LV_PCT(100), LV_PCT(100));
        lv_obj_clear_flag(layer, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(layer, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_FLOATING | LV_OBJ_FLAG_CLICKABLE));
        ::ui::skin::mark_data_color(layer);
        lv_obj_set_style_bg_color(layer, lv_color_black(), 0);
        const auto shade = view == InputInteraction::Palette ? LV_OPA_40 : LV_OPA_30;
        lv_obj_set_style_bg_opa(layer, shade, 0);
        lv_obj_add_event_cb(layer, destroyed, LV_EVENT_DELETE, self);
        lv_obj_add_event_cb(layer, handle, LV_EVENT_CLICKED, self);

        static constexpr const char* row[] = {"EN", "123", "Sym", "Emoji", LV_SYMBOL_CLOSE, ""};
        static constexpr const char* row_ime[] = {"EN", "123", "Sym", "Emoji", "IM+", LV_SYMBOL_CLOSE, ""};
        static constexpr const char* grid[] = {"EN", "123", "\n", "Symbols", "Emoji", "\n", "Back", ""};
        static constexpr const char* grid_ime[] = {"EN", "123", "\n", "Symbols", "Emoji", "\n", "IM+", "Back", ""};
        static constexpr const char* keys[] = {"[1] EN", "[2] 123", "[3] Sym", "\n", "[4] Emoji", "Esc", ""};
        static constexpr const char* keys_ime[] = {"[1] EN", "[2] 123", "[3] Sym", "\n", "[4] Emoji", "[5] IM+", "Esc", ""};
        set_default_group(group);
        auto* matrix = self->matrix = lv_buttonmatrix_create(layer);
        // The LVGL default theme draws its own red editing ring on both
        // the matrix and the selected item. The authored focus surface owns it.
        if (::ui::skin::design()) lv_obj_remove_style_all(matrix);
        const bool compact = view == InputInteraction::Inline;
        const bool palette = view == InputInteraction::Palette;
        const auto* map = compact   ? (self->scripts ? row_ime : row)
                          : palette ? (self->scripts ? grid_ime : grid)
                                    : (self->scripts ? keys_ime : keys);
        lv_buttonmatrix_set_map(matrix, map);
        lv_buttonmatrix_set_button_ctrl_all(matrix, LV_BUTTONMATRIX_CTRL_CLICK_TRIG);
        lv_buttonmatrix_set_button_ctrl_all(matrix, LV_BUTTONMATRIX_CTRL_NO_REPEAT);
        // A script may own the textarea's accepted-character policy.
        // Leave that mode before opening a direct-insertion picker.
        if (lv_textarea_get_accepted_chars(field))
        {
            lv_buttonmatrix_set_button_ctrl(matrix, 2, LV_BUTTONMATRIX_CTRL_DISABLED);
            lv_buttonmatrix_set_button_ctrl(matrix, 3, LV_BUTTONMATRIX_CTRL_DISABLED);
            lv_obj_set_style_opa(matrix, LV_OPA_40, LV_PART_ITEMS | LV_STATE_DISABLED);
        }
        lv_obj_clear_flag(matrix, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_style_pad_all(matrix, 4, LV_PART_MAIN);
        lv_obj_set_style_pad_gap(matrix, 3, LV_PART_MAIN);
        lv_obj_set_style_text_font(matrix, ::ui::page_profile::resolve_caption_font(), LV_PART_ITEMS);
        if (const auto* d = ::ui::skin::design())
        {
            ::ui::skin::style_surface(matrix, d->panel);
            ::ui::skin::style_surface(matrix, d->card, LV_PART_ITEMS);
            ::ui::skin::style_surface(matrix, d->focus, LV_PART_ITEMS | LV_STATE_FOCUSED);
            ::ui::skin::style_surface(matrix, d->pressed, LV_PART_ITEMS | LV_STATE_PRESSED);
        }
        lv_obj_update_layout(layer);
        const auto width = lv_obj_get_width(layer);
        const auto height = lv_obj_get_height(layer);
        const bool touch = ::ui::page_profile::current().large_touch_hitbox;
        const int line = touch ? 56 : (palette ? 34 : 30);
        const int rows = compact ? 1 : (palette ? 3 : 2);
        int h = rows * line + 8 + (rows - 1) * 3;
        lv_area_t bounds;
        lv_obj_get_coords(field, &bounds);
        if (compact)
        {
            const int below = height - h - 4;
            const int y = bounds.y2 > below && bounds.y1 > h + 4 ? bounds.y1 - h - 4 : std::min<int>(below, bounds.y2 + 4);
            lv_obj_align(matrix, LV_ALIGN_TOP_MID, 0, y);
        }
        else if (palette)
        {
            // Leave the first draft line above the grid and the original
            // action row below it on the short keyboard displays.
            const auto first_line = lv_font_get_line_height(lv_obj_get_style_text_font(field, LV_PART_MAIN));
            const int top = bounds.y1 + lv_obj_get_style_pad_top(field, LV_PART_MAIN) + first_line + 8;
            if (!touch) h = std::min<int>(h, std::max<int>(86, height - top - 36));
            const int y = std::min<int>(height - h - 4, std::max<int>(top, (height - h) / 2));
            lv_obj_align(matrix, LV_ALIGN_TOP_MID, 0, std::max(4, y));
        }
        else
            lv_obj_align(matrix, LV_ALIGN_BOTTOM_MID, 0, -4);

        lv_obj_set_size(matrix, std::min<int>(width - 8, palette ? 288 : 480), h);
        lv_obj_add_event_cb(matrix, handle, LV_EVENT_KEY, self);
        lv_obj_add_event_cb(matrix, handle, LV_EVENT_VALUE_CHANGED, self);
        if (lv_obj_get_group(matrix) != group) lv_group_add_obj(group, matrix);
        lv_group_focus_obj(matrix);
        lv_group_set_editing(group, true);
        const auto mode = editor->mode();
        const auto selected = mode == ImeWidget::Mode::EN ? 0 : (mode == ImeWidget::Mode::NUM ? 1 : 4);
        lv_buttonmatrix_set_selected_button(matrix, selected);
    }
};
#endif
