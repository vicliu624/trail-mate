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

} // namespace

lv_obj_t* SystemNotification::container_ = nullptr;
lv_obj_t* SystemNotification::icon_ = nullptr;
lv_obj_t* SystemNotification::label_ = nullptr;
lv_timer_t* SystemNotification::hide_timer_ = nullptr;
bool SystemNotification::visible_ = false;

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

void SystemNotification::show(const char* text, uint32_t duration_ms)
{
    init();
    if (!container_ || !label_) return;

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
    const char* localized = ::ui::i18n::tr(text ? text : "");

    // Toasts can contain translated strings or runtime content, so use the
    // content fallback chain and keep truncation on UTF-8 unit boundaries.
    char truncated[96];
    const size_t max_chars = ::ui::page_profile::current().large_touch_hitbox ? 30 : 15;
    copy_notice_text(truncated, sizeof(truncated), localized, max_chars);

    lv_label_set_text(label_, truncated);
    ::ui::fonts::apply_content_font(label_, truncated, ::ui::fonts::ui_chrome_font());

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

    hide_timer_ = lv_timer_create(hideTimerCallback, duration_ms, nullptr);
    if (!hide_timer_)
    {
        lv_obj_add_flag(container_, LV_OBJ_FLAG_HIDDEN);
        visible_ = false;
        return;
    }
    lv_timer_set_repeat_count(hide_timer_, 1);

    // Set initial position (above screen)
    lv_obj_set_y(container_, ::ui::page_profile::current().large_touch_hitbox ? -73 : -49);

    // Show container
    lv_obj_clear_flag(container_, LV_OBJ_FLAG_HIDDEN);
    visible_ = true;

    // Animate from top (y = -60) to visible position (y = 0, tight to top edge)
    lv_anim_t anim;
    lv_anim_init(&anim);
    lv_anim_set_var(&anim, container_);
    lv_anim_set_values(&anim, ::ui::page_profile::current().large_touch_hitbox ? -73 : -49, 0);
    lv_anim_set_time(&anim, 300);
    lv_anim_set_exec_cb(&anim, (lv_anim_exec_xcb_t)lv_obj_set_y);
    lv_anim_set_ready_cb(&anim, animReadyCallback);
    lv_anim_start(&anim);
}

void SystemNotification::hide()
{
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

    // Animate out (move to y = -60)
    lv_anim_t anim;
    lv_anim_init(&anim);
    lv_anim_set_var(&anim, container_);
    lv_anim_set_values(&anim, lv_obj_get_y(container_), ::ui::page_profile::current().large_touch_hitbox ? -73 : -49);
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
