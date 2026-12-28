/**
 * @file system_notification.cpp
 * @brief System-level notification toast component implementation
 */

#include "ui/widgets/system_notification.h"

#include "ui/assets/fonts/font_utils.h"
#include "ui/localization.h"
#include "ui/page/page_profile.h"
#include "ui/theme/layout.h"

#include <cstddef>
#include <cstring>

namespace ui
{
namespace
{

size_t utf8_unit_bytes(const unsigned char* text)
{
    if (text == nullptr || text[0] == 0)
    {
        return 0;
    }

    const unsigned char lead = text[0];
    size_t bytes = 1;
    if ((lead & 0xE0U) == 0xC0U)
    {
        bytes = 2;
    }
    else if ((lead & 0xF0U) == 0xE0U)
    {
        bytes = 3;
    }
    else if ((lead & 0xF8U) == 0xF0U)
    {
        bytes = 4;
    }

    for (size_t index = 1; index < bytes; ++index)
    {
        if (text[index] == 0 || (text[index] & 0xC0U) != 0x80U)
        {
            return 1;
        }
    }
    return bytes;
}

void copy_notice_text(char* out, size_t out_size, const char* text, size_t ascii_max_chars)
{
    if (out == nullptr || out_size == 0)
    {
        return;
    }
    out[0] = '\0';
    if (text == nullptr || text[0] == '\0')
    {
        return;
    }

    const bool has_non_ascii = ::ui::fonts::utf8_has_non_ascii(text);
    const size_t byte_limit = has_non_ascii ? out_size - 1 : ascii_max_chars;
    size_t used = 0;
    const unsigned char* cursor = reinterpret_cast<const unsigned char*>(text);
    while (*cursor != 0)
    {
        const size_t unit = has_non_ascii ? utf8_unit_bytes(cursor) : 1;
        if (unit == 0 || used + unit > byte_limit || used + unit >= out_size)
        {
            break;
        }
        for (size_t index = 0; index < unit; ++index)
        {
            out[used++] = static_cast<char>(cursor[index]);
        }
        cursor += unit;
    }
    out[used] = '\0';
}

// Keep the title and the preview to one line each. Measure with the actual
// content font and flex width, including any change of language or theme.
size_t fit_line(char* line, lv_obj_t* label, int32_t width)
{
    const auto* font = lv_obj_get_style_text_font(label, LV_PART_MAIN);
    const auto spacing = lv_obj_get_style_text_letter_space(label, LV_PART_MAIN);
    const auto fits = [&]()
    {
        lv_point_t size{};
        lv_text_get_size(&size, line, font, spacing, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        return size.x <= width;
    };
    const size_t length = std::strlen(line);
    if (fits()) return length;
    if (length < 3)
    {
        line[0] = '\0';
        return 0;
    }
    size_t low = 0, high = length - 3;
    while (low < high)
    {
        const size_t middle = low + (high - low + 1) / 2;
        size_t end = middle;
        while (end && (static_cast<unsigned char>(line[end]) & 0xC0) == 0x80) --end;
        char saved[4];
        std::memcpy(saved, line + end, sizeof(saved));
        std::memcpy(line + end, "...", sizeof(saved));
        const bool ok = fits();
        std::memcpy(line + end, saved, sizeof(saved));
        if (ok) low = middle;
        else high = middle - 1;
    }
    while (low && (static_cast<unsigned char>(line[low]) & 0xC0) == 0x80) --low;
    std::memcpy(line + low, "...", 4);
    return low + 3;
}

void incoming_text(lv_obj_t* container, lv_obj_t* label, const char* text)
{
    char preview[192];
    copy_notice_text(preview, sizeof(preview), text, sizeof(preview) - 1);
    ::ui::fonts::apply_content_font(label, preview, ::ui::fonts::ui_chrome_font());
    const auto* font = lv_obj_get_style_text_font(label, LV_PART_MAIN);
    const auto height = 2 * lv_font_get_line_height(font) + lv_obj_get_style_text_line_space(label, LV_PART_MAIN);
    lv_obj_set_height(container, height + lv_obj_get_style_pad_top(container, LV_PART_MAIN) + lv_obj_get_style_pad_bottom(container, LV_PART_MAIN));
    lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);
    lv_obj_clear_flag(container, LV_OBJ_FLAG_HIDDEN);
    lv_obj_update_layout(container);
    const auto width = lv_obj_get_content_width(label);
    char* body = std::strchr(preview, '\n');
    if (body) *body++ = '\0';
    const size_t title_length = fit_line(preview, label, width);
    if (body)
    {
        for (char* p = body; *p; ++p)
            if (*p == '\n' || *p == '\r' || *p == '\t') *p = ' ';
        const size_t body_length = fit_line(body, label, width);
        preview[title_length] = '\n';
        std::memmove(preview + title_length + 1, body, body_length + 1);
    }
    lv_label_set_text(label, preview);
}

} // namespace

lv_obj_t* SystemNotification::container_ = nullptr;
lv_obj_t* SystemNotification::icon_ = nullptr;
lv_obj_t* SystemNotification::label_ = nullptr;
lv_timer_t* SystemNotification::hide_timer_ = nullptr;
bool SystemNotification::visible_ = false;
namespace
{
SystemNotification::IncomingAction incoming_action = nullptr;
void* incoming_context = nullptr;
uint32_t shown_notice = 0;
uint32_t pressed_notice = 0;
} // namespace

void SystemNotification::setIncomingAction(IncomingAction action, void* context)
{
    incoming_action = action;
    incoming_context = action ? context : nullptr;
    shown_notice = pressed_notice = 0;
}

extern "C"
{
    extern const lv_image_dsc_t alert;
}

bool SystemNotification::has_container()
{
    // The display owns the top layer. An address may be reused after teardown.
    return container_ && lv_obj_is_valid(container_) && lv_obj_get_user_data(container_) == &container_;
}

void SystemNotification::init()
{
    if (has_container())
    {
        return; // Already initialized
    }

    visible_ = false;
    container_ = icon_ = label_ = nullptr;
    if (hide_timer_)
    {
        lv_timer_del(hide_timer_);
        hide_timer_ = nullptr;
    }
    // Get the active screen (top layer)
    lv_obj_t* top_layer = lv_layer_top();
    if (!top_layer) return;

    // Create container - with 30px margins on left and right
    container_ = lv_obj_create(top_layer);
    if (!container_) return;
    lv_obj_set_user_data(container_, &container_);
    // Get screen width and calculate container width (screen width - 60px for 30px margins on each side)
    lv_coord_t screen_width = lv_display_get_physical_horizontal_resolution(NULL);
    const auto& profile = ::ui::page_profile::current();
    lv_coord_t margin = profile.large_touch_hitbox ? 40 : 30;
    lv_coord_t container_width = screen_width - (margin * 2);
    const lv_coord_t container_height = profile.large_touch_hitbox ? 61 : 39;
    const lv_coord_t hidden_y = profile.large_touch_hitbox ? -73 : -49;
    lv_obj_set_size(container_, container_width, container_height);
    lv_obj_set_pos(container_, margin, hidden_y);
    lv_obj_set_style_bg_color(container_, lv_color_hex(0xFFF0D3), 0);
    lv_obj_set_style_bg_opa(container_, LV_OPA_COVER, 0);
    // Set radius for bottom corners only
    // Since LVGL doesn't support per-corner radius, we'll set a larger radius (20)
    // and position the container at y=0 so top corners are effectively square (clipped by screen edge)
    lv_obj_set_style_radius(container_, 20, 0); // Larger radius for bottom corners (increased from 8 to 20)
    lv_obj_set_style_pad_all(container_, profile.large_touch_hitbox ? 7 : 5, 0);
    lv_obj_set_style_border_width(container_, 0, 0);
    lv_obj_set_style_shadow_width(container_, 10, 0);
    lv_obj_set_style_shadow_color(container_, lv_color_hex(0xD9B06A), 0);
    lv_obj_set_style_shadow_opa(container_, LV_OPA_50, 0);

    // Create flex layout
    lv_obj_set_flex_flow(container_, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(container_, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_gap(container_, 8, 0);

    // Create icon
    icon_ = lv_image_create(container_);
    if (!icon_)
    {
        lv_obj_delete(container_);
        container_ = nullptr;
        return;
    }
    lv_image_set_src(icon_, &alert);
    lv_obj_set_style_width(icon_, profile.large_touch_hitbox ? 24 : 22, 0);
    lv_obj_set_style_height(icon_, profile.large_touch_hitbox ? 24 : 22, 0);

    // Create label with larger font
    label_ = lv_label_create(container_);
    if (!label_)
    {
        lv_obj_delete(container_);
        container_ = icon_ = nullptr;
        return;
    }
    lv_label_set_text(label_, "");
    lv_obj_set_style_text_color(label_, lv_color_hex(0x3A2A1A), 0);
    lv_obj_set_style_text_font(label_, ::ui::fonts::localized_font(::ui::fonts::ui_chrome_font()), 0);
    lv_obj_set_flex_grow(label_, 1);

    // Initially hidden
    lv_obj_add_flag(container_, LV_OBJ_FLAG_HIDDEN);
}

void SystemNotification::show(const char* text, uint32_t duration_ms, bool incoming, uint32_t incoming_id)
{
    init();
    if (!container_ || !label_) return;
    shown_notice = incoming ? incoming_id : 0;
    pressed_notice = 0;

#if defined(TRAIL_MATE_THEME_RUNTIME) || defined(TRAIL_MATE_LAYOUT_TEST)
    // A persistent notice may have been created before the SD handoff,
    // or even before resource mounting on a wake without a splash.
    if (!lv_image_get_src(icon_)) lv_image_set_src(icon_, &alert);
    const auto plan = ::ui::skin::layout(::ui::skin::Route::Feedback);
    const auto flow = plan.reverse() ? LV_FLEX_FLOW_ROW_REVERSE : LV_FLEX_FLOW_ROW;
    const lv_coord_t gap = plan.native() ? 8 : plan.gap();
    if (lv_obj_get_style_pad_column(container_, LV_PART_MAIN) != gap)
        lv_obj_set_style_pad_column(container_, gap, 0);
    if (lv_obj_get_style_flex_flow(container_, LV_PART_MAIN) != flow)
        lv_obj_set_flex_flow(container_, flow);
#endif
    const bool large = ::ui::page_profile::current().large_touch_hitbox;
    lv_coord_t hidden_y = large ? -73 : -49;
    if (incoming)
    {
        // Allocate the click callback only on first use. No additional
        // resident widget, input group or timer is needed for this route.
        if (!lv_obj_has_flag(container_, LV_OBJ_FLAG_USER_2))
        {
            lv_obj_add_event_cb(
                container_, [](lv_event_t* event)
                {
                    const auto type = lv_event_get_code(event);
                    if (type == LV_EVENT_PRESSED) pressed_notice = shown_notice;
                    if (type != LV_EVENT_CLICKED || !SystemNotification::isIncomingVisible()) return;
                    const auto id = shown_notice;
                    if (incoming_action && id && pressed_notice != id) return;
                    SystemNotification::activateIncoming(); },
                LV_EVENT_ALL, nullptr);
            lv_obj_add_flag(container_, LV_OBJ_FLAG_USER_2);
        }
        lv_obj_add_flag(container_, LV_OBJ_FLAG_USER_1);
        lv_obj_clear_flag(container_, LV_OBJ_FLAG_CLICK_FOCUSABLE);
        lv_obj_move_foreground(container_);
        incoming_text(container_, label_, text);
        hidden_y = -lv_obj_get_height(container_) - 10;
    }
    else
    {
        if (lv_obj_has_flag(container_, LV_OBJ_FLAG_USER_2))
        {
            lv_obj_clear_flag(container_, LV_OBJ_FLAG_USER_1);
            lv_obj_add_flag(container_, LV_OBJ_FLAG_CLICK_FOCUSABLE);
            lv_obj_set_height(container_, large ? 61 : 39);
            lv_label_set_long_mode(label_, LV_LABEL_LONG_WRAP);
        }
        const char* localized = ::ui::i18n::tr(text ? text : "");
        char truncated[96];
        copy_notice_text(truncated, sizeof(truncated), localized, large ? 30 : 15);
        lv_label_set_text(label_, truncated);
        ::ui::fonts::apply_content_font(label_, truncated, ::ui::fonts::ui_chrome_font());
    }

    // Cancel existing timer if any
    if (hide_timer_)
    {
        lv_timer_del(hide_timer_);
        hide_timer_ = nullptr;
    }

    // A replacement owns the same animation slot and starts above the screen.
    if (visible_)
    {
        lv_anim_delete(container_, (lv_anim_exec_xcb_t)lv_obj_set_y);
    }

    if (!incoming || duration_ms)
    {
        hide_timer_ = lv_timer_create(hideTimerCallback, duration_ms, nullptr);
        if (!hide_timer_)
        {
            lv_obj_add_flag(container_, LV_OBJ_FLAG_HIDDEN);
            visible_ = false;
            return;
        }
        lv_timer_set_repeat_count(hide_timer_, 1);
    }

    // Set initial position (above screen)
    lv_obj_set_y(container_, hidden_y);

    // Show container
    lv_obj_clear_flag(container_, LV_OBJ_FLAG_HIDDEN);
    visible_ = true;

    // Animate from top (y = -60) to visible position (y = 0, tight to top edge)
    lv_anim_t anim;
    lv_anim_init(&anim);
    lv_anim_set_var(&anim, container_);
    lv_anim_set_values(&anim, hidden_y, 0);
    lv_anim_set_time(&anim, 300);
    lv_anim_set_exec_cb(&anim, (lv_anim_exec_xcb_t)lv_obj_set_y);
    lv_anim_set_ready_cb(&anim, animReadyCallback);
    lv_anim_start(&anim);
}

void SystemNotification::hide()
{
    shown_notice = pressed_notice = 0;
    if (!visible_ || !has_container())
    {
        return;
    }

    // Cancel timer
    if (hide_timer_)
    {
        lv_timer_del(hide_timer_);
        hide_timer_ = nullptr;
    }

    const bool incoming = lv_obj_has_flag(container_, LV_OBJ_FLAG_USER_1);
    if (incoming) lv_obj_clear_flag(container_, LV_OBJ_FLAG_USER_1);
    const auto hidden_y = incoming ? -lv_obj_get_height(container_) - 10 : (::ui::page_profile::current().large_touch_hitbox ? -73 : -49);
    lv_anim_t anim;
    lv_anim_init(&anim);
    lv_anim_set_var(&anim, container_);
    lv_anim_set_values(&anim, lv_obj_get_y(container_), hidden_y);
    lv_anim_set_time(&anim, 300);
    lv_anim_set_exec_cb(&anim, (lv_anim_exec_xcb_t)lv_obj_set_y);
    lv_anim_set_ready_cb(&anim, [](lv_anim_t* a)
                         {
        (void)a;
        lv_obj_add_flag(container_, LV_OBJ_FLAG_HIDDEN);
        visible_ = false; });
    lv_anim_start(&anim);
}

bool SystemNotification::isVisible()
{
    return visible_ && has_container() && !lv_obj_has_flag(container_, LV_OBJ_FLAG_HIDDEN);
}

bool SystemNotification::isIncomingVisible()
{
    return isVisible() && lv_obj_has_flag(container_, LV_OBJ_FLAG_USER_1);
}

bool SystemNotification::activateIncoming()
{
    const auto id = shown_notice;
    if (!dismissIncoming()) return false;
    if (incoming_action && id) incoming_action(incoming_context, id);
    return true;
}

bool SystemNotification::dismissIncoming()
{
    if (!isIncomingVisible()) return false;
    hide();
    return true;
}

void SystemNotification::hideTimerCallback(lv_timer_t* timer)
{
    if (timer != hide_timer_) return;
    hide_timer_ = nullptr; // The one-shot timer releases itself after this callback.
    hide();
}

void SystemNotification::animReadyCallback(lv_anim_t* anim)
{
    (void)anim;
    // Animation completed, notification is now visible
}

} // namespace ui
