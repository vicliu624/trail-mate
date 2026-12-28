#if !defined(ARDUINO_T_WATCH_S3)
#include "ui/screens/chat/chat_conversation_styles.h"
#include "chat_interaction.h"
#include "ui/assets/fonts/font_utils.h"
#include "ui/page/page_profile.h"
#include "ui/theme/design_style.h"
#include <algorithm>

namespace chat::ui::conversation::styles
{

static bool inited = false;

static lv_style_t s_root;
static lv_style_t s_msg_list;
static lv_style_t s_action_bar;

static lv_style_t s_reply_btn;
static lv_style_t s_reply_btn_focused;
static lv_style_t s_reply_label;

static lv_style_t s_row;

static lv_style_t s_bubble_base;
static lv_style_t s_bubble_base_selected;
static lv_style_t s_bubble_self;
static lv_style_t s_bubble_other;
static lv_style_t s_bubble_unverified;
static lv_style_t s_bubble_text;
static lv_style_t s_bubble_time;

static constexpr lv_coord_t kPadX = 8;
static constexpr lv_coord_t kPadY = 6;
static constexpr lv_coord_t kGapY = 6;
static constexpr lv_coord_t kBubblePadX = 10;
static constexpr lv_coord_t kBubblePadY = 6;
static constexpr lv_coord_t kBubbleRadius = 12;

static const lv_color_t kBubbleOther = lv_color_hex(0xFFF8E8);
static const lv_color_t kBubbleSelf = lv_color_hex(0xDDF3EA);
static const lv_color_t kTextColor = lv_color_hex(0x3A2A1A);

void init_once()
{
    if (inited) return;
    inited = true;
    const bool dense = ::ui::page_profile::is_dense();
    const lv_coord_t pad_x = dense ? 4 : kPadX;
    const lv_coord_t pad_y = dense ? 3 : kPadY;
    const lv_coord_t gap_y = dense ? 2 : kGapY;
    const lv_coord_t bubble_pad_x = dense ? 6 : kBubblePadX;
    const lv_coord_t bubble_pad_y = dense ? 3 : kBubblePadY;
    const lv_coord_t bubble_radius = dense ? 7 : kBubbleRadius;
    const lv_font_t* body_font = ::ui::page_profile::resolve_body_font();
    const lv_font_t* meta_font = ::ui::page_profile::resolve_caption_font();

    lv_style_init(&s_root);
    lv_style_set_bg_color(&s_root, lv_color_hex(0xFFF3DF));
    lv_style_set_bg_opa(&s_root, LV_OPA_COVER);
    lv_style_set_border_width(&s_root, 0);
    lv_style_set_pad_all(&s_root, 0);
    lv_style_set_radius(&s_root, 0);

    lv_style_init(&s_msg_list);
    lv_style_set_bg_color(&s_msg_list, lv_color_hex(0xFFF3DF));
    lv_style_set_bg_opa(&s_msg_list, LV_OPA_COVER);
    lv_style_set_border_width(&s_msg_list, 0);
    lv_style_set_pad_left(&s_msg_list, pad_x);
    lv_style_set_pad_right(&s_msg_list, pad_x);
    lv_style_set_pad_top(&s_msg_list, pad_y);
    lv_style_set_pad_bottom(&s_msg_list, pad_y);
    lv_style_set_pad_row(&s_msg_list, gap_y);
    lv_style_set_radius(&s_msg_list, 0);

    lv_style_init(&s_action_bar);
    lv_style_set_bg_color(&s_action_bar, lv_color_hex(0xFFF0D3));
    lv_style_set_bg_opa(&s_action_bar, LV_OPA_COVER);
    lv_style_set_border_width(&s_action_bar, 0);
    lv_style_set_pad_left(&s_action_bar, dense ? 4 : 10);
    lv_style_set_pad_right(&s_action_bar, dense ? 4 : 10);
    lv_style_set_pad_top(&s_action_bar, dense ? 1 : 4);
    lv_style_set_pad_bottom(&s_action_bar, dense ? 1 : 4);

    lv_style_init(&s_reply_btn);
    lv_style_set_bg_color(&s_reply_btn, lv_color_hex(0xFFF7E9));
    lv_style_set_bg_opa(&s_reply_btn, LV_OPA_COVER);
    lv_style_set_border_width(&s_reply_btn, 1);
    lv_style_set_border_color(&s_reply_btn, lv_color_hex(0xD9B06A));
    lv_style_set_radius(&s_reply_btn, 6);
    lv_style_set_text_color(&s_reply_btn, lv_color_hex(0x3A2A1A));

    lv_style_init(&s_reply_btn_focused);
    lv_style_set_bg_color(&s_reply_btn_focused, lv_color_hex(0xEBA341));
    lv_style_set_outline_width(&s_reply_btn_focused, 0);

    lv_style_init(&s_reply_label);
    lv_style_set_text_color(&s_reply_label, lv_color_hex(0x3A2A1A));
    lv_style_set_text_font(&s_reply_label, ::ui::fonts::localized_font(::ui::fonts::ui_chrome_font()));

    lv_style_init(&s_row);
    lv_style_set_bg_opa(&s_row, LV_OPA_TRANSP);
    lv_style_set_border_width(&s_row, 0);
    lv_style_set_pad_top(&s_row, gap_y / 2);
    lv_style_set_pad_bottom(&s_row, gap_y / 2);
    lv_style_set_pad_left(&s_row, 0);
    lv_style_set_pad_right(&s_row, 0);
    lv_style_set_radius(&s_row, 0);
    lv_style_set_pad_column(&s_row, dense ? 3 : 6);

    const auto init_bubble_base = [=](lv_style_t* style)
    {
        lv_style_init(style);
        lv_style_set_bg_opa(style, LV_OPA_COVER);
        lv_style_set_border_width(style, 1);
        lv_style_set_border_color(style, lv_color_hex(0xD7B979));
        lv_style_set_radius(style, bubble_radius);
        lv_style_set_pad_left(style, bubble_pad_x);
        lv_style_set_pad_right(style, bubble_pad_x);
        lv_style_set_pad_top(style, bubble_pad_y);
        lv_style_set_pad_bottom(style, bubble_pad_y);
        lv_style_set_pad_row(style, dense ? 1 : 2);
        lv_style_set_pad_column(style, 0);
        lv_style_set_bg_grad_dir(style, LV_GRAD_DIR_NONE);
    };
    init_bubble_base(&s_bubble_base);
    init_bubble_base(&s_bubble_base_selected);
    lv_style_set_outline_width(&s_bubble_base_selected, dense ? 1 : 2);
    lv_style_set_outline_pad(&s_bubble_base_selected, dense ? 1 : 2);
    lv_style_set_outline_color(&s_bubble_base_selected, lv_color_hex(0xE57B1F));
    lv_style_set_outline_opa(&s_bubble_base_selected, LV_OPA_COVER);

    lv_style_init(&s_bubble_self);
    lv_style_set_bg_color(&s_bubble_self, kBubbleSelf);
    lv_style_set_border_color(&s_bubble_self, lv_color_hex(0x8FCDB9));

    lv_style_init(&s_bubble_other);
    lv_style_set_bg_color(&s_bubble_other, kBubbleOther);
    lv_style_set_border_color(&s_bubble_other, lv_color_hex(0xE2C487));

    lv_style_init(&s_bubble_unverified);
    lv_style_set_bg_color(&s_bubble_unverified, lv_color_hex(0xF4E1DE));
    lv_style_set_border_color(&s_bubble_unverified, lv_color_hex(0xC47D70));

    lv_style_init(&s_bubble_text);
    lv_style_set_text_color(&s_bubble_text, kTextColor);
    lv_style_set_text_align(&s_bubble_text, LV_TEXT_ALIGN_LEFT);
    lv_style_set_text_font(&s_bubble_text, ::ui::fonts::localized_font(body_font));

    lv_style_init(&s_bubble_time);
    lv_style_set_text_color(&s_bubble_time, lv_color_hex(0x6A5646));
    lv_style_set_text_align(&s_bubble_time, LV_TEXT_ALIGN_LEFT);
    lv_style_set_text_font(&s_bubble_time, meta_font);
}

void apply_root(lv_obj_t* root)
{
    init_once();
    lv_obj_add_style(root, &s_root, 0);
}

void apply_msg_list(lv_obj_t* msg_list)
{
    init_once();
    lv_obj_add_style(msg_list, &s_msg_list, 0);
    if (const auto* style = ::ui::skin::design())
    {
        ::ui::skin::mark_data_color(msg_list);
        lv_obj_set_style_bg_color(msg_list, ::ui::skin::pigment(0), 0);
        lv_obj_set_style_pad_row(msg_list, style->chat.gap, 0);
    }
    const auto mode = interaction::conversation();
    if (mode == interaction::Conversation::Cards || mode == interaction::Conversation::Log)
    {
        lv_obj_set_style_pad_row(msg_list, 0, 0);
        lv_obj_set_style_pad_ver(msg_list, 0, 0);
    }
}

void apply_action_bar(lv_obj_t* action_bar)
{
    init_once();
    lv_obj_add_style(action_bar, &s_action_bar, 0);
    if (const auto* style = ::ui::skin::design())
        ::ui::skin::style_surface(action_bar, style->bar);
}

void apply_reply_btn(lv_obj_t* btn)
{
    init_once();
    lv_obj_add_style(btn, &s_reply_btn, LV_PART_MAIN);
    lv_obj_add_style(btn, &s_reply_btn_focused, LV_STATE_FOCUSED);
}

void apply_reply_label(lv_obj_t* label)
{
    init_once();
    lv_obj_add_style(label, &s_reply_label, 0);
}

void apply_message_row(lv_obj_t* row)
{
    init_once();
    lv_obj_add_style(row, &s_row, 0);
    if (::ui::skin::design())
    {
        lv_obj_set_style_pad_ver(row, 0, 0);
        lv_obj_add_flag(row, LV_OBJ_FLAG_OVERFLOW_VISIBLE); // Keep keyboard focus visible outside the row.
    }
}

namespace
{
// Decorative pixels never own input, a timer, or a message reference.
void draw_edge(lv_event_t* event)
{
    const auto code = lv_event_get_code(event);
    if (code != LV_EVENT_REFR_EXT_DRAW_SIZE && code != LV_EVENT_DRAW_MAIN_END) return;
    const auto* style = ::ui::skin::design();
    if (!style) return;
    if (code == LV_EVENT_REFR_EXT_DRAW_SIZE)
    {
        if (style->chat.shape == 2) lv_event_set_ext_draw_size(event, kTailWidth);
        return;
    }
    auto* bubble = lv_event_get_current_target_obj(event);
    auto* layer = lv_event_get_layer(event);
    lv_area_t box;
    lv_obj_get_coords(bubble, &box);
    if (style->chat.shape == 2)
    {
        const bool self = lv_event_get_user_data(event) != nullptr;
        const auto edge = self ? box.x2 : box.x1;
        const auto mid = (box.y1 + box.y2) / 2;
        lv_draw_triangle_dsc_t arrow;
        lv_draw_triangle_dsc_init(&arrow);
        arrow.color = lv_obj_get_style_border_width(bubble, LV_PART_MAIN) ? lv_obj_get_style_border_color(bubble, LV_PART_MAIN)
                                                                          : lv_obj_get_style_bg_color(bubble, LV_PART_MAIN);
        arrow.p[0].x = arrow.p[2].x = edge;
        arrow.p[0].y = mid - 5;
        arrow.p[2].y = mid + 5;
        arrow.p[1].x = edge + (self ? kTailWidth : -kTailWidth);
        arrow.p[1].y = mid + 4;
        lv_draw_triangle(layer, &arrow);
        return;
    }
    lv_draw_fill_dsc_t cut;
    lv_draw_fill_dsc_init(&cut);
    cut.color = ::ui::skin::pigment(0);
    for (int dx : {-1, 1})
    {
        for (int dy : {-1, 1})
        {
            const auto x = dx > 0 ? box.x1 : box.x2;
            const auto y = dy > 0 ? box.y1 : box.y2;
            lv_area_t nib{std::min(x, x + dx * 2), std::min(y, y + dy * 2),
                          std::max(x, x + dx * 2), std::max(y, y + dy * 2)};
            lv_draw_fill(layer, &cut, &nib);
        }
    }
}

void bubble_finish(lv_obj_t* bubble, const ::ui::skin::Design& style, const ::ui::skin::Surface& surface)
{
    ::ui::skin::style_surface(bubble, surface);
    if (style.chat.shape == 1) lv_obj_set_style_radius(bubble, 0, 0);
    lv_obj_set_style_outline_color(bubble, ::ui::skin::pigment(style.focus.stroke), 0);
}

void style_text(lv_obj_t* label)
{
    if (const auto* style = ::ui::skin::design())
    {
        ::ui::skin::mark_data_color(label);
        lv_obj_set_style_text_color(label, lv_obj_get_style_text_color(lv_obj_get_parent(label), LV_PART_MAIN), 0);
        if (style->chat.align)
        {
            const auto align = style->chat.align == 3 ? LV_TEXT_ALIGN_CENTER : style->chat.align == 2 ? LV_TEXT_ALIGN_RIGHT
                                                                                                      : LV_TEXT_ALIGN_LEFT;
            lv_obj_set_style_text_align(label, align, 0);
        }
    }
}
} // namespace

void apply_bubble(lv_obj_t* bubble, bool is_self, bool source_unverified)
{
    init_once();
    lv_obj_add_style(bubble, &s_bubble_base, LV_PART_MAIN);
    lv_style_t* message_style =
        is_self ? &s_bubble_self
                : (source_unverified ? &s_bubble_unverified : &s_bubble_other);
    lv_obj_add_style(bubble, message_style, LV_PART_MAIN);
    if (const auto* style = ::ui::skin::design())
    {
        bubble_finish(bubble, *style, source_unverified ? style->unverified : is_self ? style->outgoing
                                                                                      : style->incoming);
        lv_obj_set_style_pad_hor(bubble, style->chat.padding_x, 0);
        lv_obj_set_style_pad_ver(bubble, style->chat.padding_y, 0);
        lv_obj_set_style_pad_row(bubble, style->chat.gap, 0);
        if (style->chat.shape)
        {
            // LVGL's post border would paint over the stepped cutouts.
            lv_obj_set_style_border_post(bubble, false, 0);
            if (style->chat.shape == 2)
                lv_obj_set_style_pad_hor(lv_obj_get_parent(bubble), kTailWidth, 0);
            lv_obj_add_event_cb(bubble, draw_edge, LV_EVENT_ALL, is_self ? bubble : nullptr);
            lv_obj_refresh_ext_draw_size(bubble);
        }
    }
}

void set_delivery_failed(lv_obj_t* bubble, bool failed, bool source_unverified)
{
    if (const auto* style = ::ui::skin::design(); style && bubble)
    {
        // Status changes also recolor existing rich-payload titles and badges.
        // Metadata is a separate row with independently styled chips.
        bubble_finish(bubble, *style, failed ? style->failed : source_unverified ? style->unverified
                                                                                 : style->outgoing);
        const auto count = lv_obj_get_child_count(bubble);
        for (uint32_t i = 0; i < count; ++i)
        {
            auto* child = lv_obj_get_child(bubble, i);
            if (lv_obj_check_type(child, &lv_label_class)) style_text(child);
        }
    }
}

void set_bubble_selected(lv_obj_t* bubble, bool selected)
{
    if (!bubble || !lv_obj_is_valid(bubble))
    {
        return;
    }
    init_once();
    (void)lv_obj_replace_style(bubble,
                               selected ? &s_bubble_base : &s_bubble_base_selected,
                               selected ? &s_bubble_base_selected : &s_bubble_base,
                               LV_PART_MAIN);
}

void apply_bubble_text(lv_obj_t* label)
{
    init_once();
    lv_obj_add_style(label, &s_bubble_text, 0);
    style_text(label);
}

void apply_bubble_time(lv_obj_t* label)
{
    init_once();
    lv_obj_add_style(label, &s_bubble_time, 0);
    style_text(label);
}

} // namespace chat::ui::conversation::styles

#endif
