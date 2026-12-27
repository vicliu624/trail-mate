#pragma once

#include "ui/app_runtime.h"
#include "ui/assets/fonts/font_utils.h"
#include "ui/components/bottom_bar.h"
#include "ui/theme/selection.h"

#include <cstddef>
#include <cstdint>
#include <initializer_list>

namespace ui::mono::screens::screen_240x320
{

// The shared menu owns placement, scrolling, outside taps and Back. This
// adapter owns only the monochrome rows and temporary keyboard focus.
class ActionMenu
{
  public:
    using Callback = void (*)(void*);

    void init(lv_obj_t* root, lv_obj_t* anchor)
    {
        reset();
        if (!root || !anchor) return;
        lv_obj_remove_flag(anchor, LV_OBJ_FLAG_CLICK_FOCUSABLE);
        lv_group_remove_obj(anchor);
        group_ = lv_group_create();
        auto* panel = lv_obj_create(root);
        lv_obj_remove_style_all(panel);
        menu_.init(root, anchor, panel, changed, this);
    }

    bool add(const char* label, char shortcut, Callback callback, void* context)
    {
        if (!menu_.content() || !callback || !label || count_ == kCapacity || isOpen()) return false;
        auto* button = lv_button_create(menu_.content());
        lv_obj_remove_style_all(button);
        // Seven rows must fit below the title tab on a 320-pixel display.
        lv_obj_set_height(button, 29);
        auto& item = items_[count_++];
        item = {this, button, callback, context, upper(static_cast<uint8_t>(shortcut))};
        // Keep the title visible above long menus. Let the shared panel
        // scroll once the minimum legible row height is reached.
        if (count_ >= 8)
        {
            const int height = count_ == 8 ? 26 : 24;
            for (size_t i = 0; i < count_; ++i) lv_obj_set_height(items_[i].button, height);
        }
        lv_obj_add_event_cb(button, rowEvent, LV_EVENT_ALL, &item);

        auto* caption = lv_label_create(button);
        lv_obj_set_user_data(button, caption);
        lv_label_set_text(caption, label);
        ::ui::fonts::apply_localized_font(caption, label, LV_FONT_DEFAULT);
        if (shortcut)
        {
            // Reserve a trailing accelerator column before Menu measures the
            // caption of each row. This keeps translated captions intact.
            lv_obj_set_style_pad_right(button, 32, LV_STATE_USER_1);
            lv_obj_add_state(button, LV_STATE_USER_1);
            auto* key = lv_label_create(button);
            lv_obj_set_style_text_font(key, LV_FONT_DEFAULT, LV_PART_MAIN);
            const bool term = ::ui::skin::console();
            lv_obj_set_size(key, term ? 24 : 17, 18);
            lv_obj_set_style_text_align(key, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
            lv_obj_set_style_bg_color(key, lv_color_white(), LV_PART_MAIN);
            lv_obj_set_style_bg_opa(key, LV_OPA_COVER, LV_PART_MAIN);
            lv_obj_set_style_text_color(key, lv_color_black(), LV_PART_MAIN);
            lv_obj_set_style_border_color(key, lv_color_black(), LV_PART_MAIN);
            lv_obj_set_style_border_width(key, term ? 0 : 1, LV_PART_MAIN);
            lv_obj_set_style_radius(key, term ? 0 : 3, LV_PART_MAIN);
            lv_label_set_text_fmt(key, term ? "[%c]" : "%c", static_cast<int>(item.shortcut));
            lv_obj_align(key, LV_ALIGN_RIGHT_MID, term ? 28 : 24, 0);
        }
        lv_group_add_obj(group_, button);
        return true;
    }

    void open()
    {
        if (count_ && !isOpen()) menu_.open();
    }

    void close() { menu_.close(); }
    bool isOpen() const { return menu_.is_open(); }

    bool handleKey(uint32_t key)
    {
        if (!count_ || (isOpen() && lv_group_get_default() != group_)) return false;
        const uint32_t normalized = upper(key);
        if (normalized == 'M' || key == '$')
        {
            menu_.toggle();
            return true;
        }
        if (isOpen())
        {
            if (key == LV_KEY_ESC || key == LV_KEY_BACKSPACE || key == LV_KEY_LEFT) return menu_.back();
            if (normalized == 'W' || key == LV_KEY_UP || normalized == 'S' || key == LV_KEY_DOWN)
            {
                if (normalized == 'W' || key == LV_KEY_UP) lv_group_focus_prev(group_);
                else lv_group_focus_next(group_);
                if (auto* row = lv_group_get_focused(group_)) lv_obj_scroll_to_view(row, LV_ANIM_OFF);
                return true;
            }
        }
        if (!normalized) return false;
        for (size_t i = 0; i < count_; ++i)
        {
            if (items_[i].shortcut != normalized) continue;
            activate(items_[i]);
            return true;
        }
        return false;
    }

    // Call before rebuilding a route or deleting its root.
    void reset()
    {
        close();
        auto* panel = menu_.content();
        menu_.reset();
        if (panel && lv_obj_is_valid(panel)) lv_obj_delete(panel);
        if (group_) lv_group_delete(group_);
        group_ = previous_ = nullptr;
        count_ = 0;
    }

  private:
    struct Item
    {
        ActionMenu* owner;
        lv_obj_t* button;
        Callback callback;
        void* context;
        uint32_t shortcut;
    };

    static constexpr size_t kCapacity = 12;
    ::ui::components::bottom_bar::Menu menu_{};
    Item items_[kCapacity]{};
    size_t count_ = 0;
    lv_group_t* group_ = nullptr;
    lv_group_t* previous_ = nullptr;
    bool editing_ = false;

    static uint32_t upper(uint32_t key)
    {
        return key >= 'a' && key <= 'z' ? key - 'a' + 'A' : key;
    }

    static void activate(const Item& item)
    {
        // The callback may immediately rebuild or leave the current page.
        const auto callback = item.callback;
        void* const context = item.context;
        item.owner->close();
        callback(context);
    }

    static void changed(void* context, bool open)
    {
        auto& self = *static_cast<ActionMenu*>(context);
        if (!open)
        {
            // A call alert or a new page can take the keyboard while our
            // panel is open. Never replace the newer owner's group.
            if (lv_group_get_default() != self.group_) return;
            lv_group_t* previous = nullptr;
            for (uint32_t i = 0; i < lv_group_get_count(); ++i)
                if (lv_group_by_index(i) == self.previous_) previous = self.previous_;
            set_default_group(previous);
            if (previous) lv_group_set_editing(previous, self.editing_);
            return;
        }
        if (!self.count_)
        {
            self.close();
            return;
        }
        auto* panel = self.menu_.content();
        // A category selector on the top strip unfolds below its anchor.
        auto* anchor = self.menu_.button();
        lv_area_t layer_area{}, anchor_area{};
        auto* layer = lv_obj_get_parent(panel);
#if defined(TRAIL_MATE_THEME_RUNTIME) || defined(TRAIL_MATE_LAYOUT_TEST)
        // The modal must catch taps over a top action bar, too. Its initial
        // 100% height covers only the page's padded content area.
        auto* root = lv_obj_get_parent(layer);
        const int inset = lv_obj_get_style_pad_top(root, LV_PART_MAIN);
        if (inset > 0)
        {
            lv_obj_set_y(layer, -inset);
            lv_obj_set_height(layer, lv_obj_get_height(root));
            lv_obj_update_layout(layer);
        }
#endif
        lv_obj_get_coords(layer, &layer_area);
        if (anchor) lv_obj_get_coords(anchor, &anchor_area);
        if (anchor && anchor_area.y1 - layer_area.y1 < 64)
        {
            const auto top = anchor_area.y2 - layer_area.y1 + 2;
            lv_obj_set_style_max_height(panel, lv_obj_get_height(lv_obj_get_parent(panel)) - top - 2, 0);
            lv_obj_set_y(panel, top);
        }
        lv_obj_set_style_bg_color(panel, lv_color_white(), LV_PART_MAIN);
        lv_obj_set_style_border_color(panel, lv_color_black(), LV_PART_MAIN);
        lv_obj_set_style_radius(panel, 0, LV_PART_MAIN);
        // A sharp offset edge separates the popup from the page on e-paper.
        lv_obj_set_style_shadow_width(panel, ::ui::skin::console() ? 0 : 1, LV_PART_MAIN);
        lv_obj_set_style_shadow_offset_x(panel, 2, LV_PART_MAIN);
        lv_obj_set_style_shadow_offset_y(panel, 2, LV_PART_MAIN);
        lv_obj_set_style_shadow_color(panel, lv_color_black(), LV_PART_MAIN);
        lv_obj_set_style_shadow_opa(panel, LV_OPA_COVER, LV_PART_MAIN);
        lv_obj_set_scrollbar_mode(panel, LV_SCROLLBAR_MODE_OFF);
        for (size_t i = 0; i < self.count_; ++i)
        {
            auto* row = self.items_[i].button;
            auto* label = static_cast<lv_obj_t*>(lv_obj_get_user_data(row));
            ::ui::fonts::apply_localized_font(label, lv_label_get_text(label), LV_FONT_DEFAULT);
            lv_obj_set_style_text_color(row, lv_color_black(), LV_PART_MAIN);
            if ((i + 1) % 3 == 0 && i + 1 < self.count_)
            {
                lv_obj_set_style_border_side(row, LV_BORDER_SIDE_BOTTOM, LV_PART_MAIN);
                lv_obj_set_style_border_width(row, 1, LV_PART_MAIN);
                lv_obj_set_style_border_color(row, lv_color_black(), LV_PART_MAIN);
            }
            for (auto state : {LV_STATE_FOCUSED, LV_STATE_PRESSED})
            {
                lv_obj_set_style_bg_color(row, lv_color_black(), state);
                lv_obj_set_style_text_color(row, lv_color_white(), state);
            }
        }
        self.previous_ = lv_group_get_default();
        self.editing_ = self.previous_ && lv_group_get_editing(self.previous_);
        set_default_group(self.group_);
        lv_group_focus_obj(self.items_[0].button);
        lv_obj_scroll_to_view(self.items_[0].button, LV_ANIM_OFF);
    }

    static void rowEvent(lv_event_t* event)
    {
        const auto& item = *static_cast<Item*>(lv_event_get_user_data(event));
        if (lv_event_get_code(event) == LV_EVENT_CLICKED)
        {
            activate(item);
        }
        else if (lv_event_get_code(event) == LV_EVENT_KEY && item.owner->handleKey(lv_event_get_key(event)))
        {
            lv_event_stop_processing(event);
            lv_event_stop_bubbling(event);
        }
    }
};

} // namespace ui::mono::screens::screen_240x320
