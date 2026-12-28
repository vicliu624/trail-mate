#include "ui/screens/gnss/gnss_skyplot_page_runtime.h"

#include "platform/ui/device_runtime.h"
#include "platform/ui/gps_runtime.h"
#include "ui/app_runtime.h"
#include "ui/assets/fonts/font_utils.h"
#include "ui/components/bottom_bar.h"
#include "ui/localization.h"
#include "ui/page/page_profile.h"
#include "ui/theme/data_color.h"
#include "ui/theme/design_style.h"
#include "ui/theme/layout.h"
#include "ui/ui_common.h"
#include "ui/widgets/top_bar.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

#if defined(ESP_PLATFORM)
#include <esp_heap_caps.h>
#endif

#if !defined(LV_FONT_MONTSERRAT_12) || !LV_FONT_MONTSERRAT_12
#define lv_font_montserrat_12 lv_font_montserrat_14
#endif
#if !defined(LV_FONT_MONTSERRAT_16) || !LV_FONT_MONTSERRAT_16
#define lv_font_montserrat_16 lv_font_montserrat_14
#endif
#if !defined(LV_FONT_MONTSERRAT_18) || !LV_FONT_MONTSERRAT_18
#define lv_font_montserrat_18 lv_font_montserrat_14
#endif
#if !defined(LV_FONT_MONTSERRAT_20) || !LV_FONT_MONTSERRAT_20
#define lv_font_montserrat_20 lv_font_montserrat_18
#endif

namespace
{
const gnss::ui::shell::Host* s_host = nullptr;

void request_exit()
{
    if (s_host)
    {
        ::ui::page::request_exit(s_host);
        return;
    }
    ui_request_exit_to_menu();
}

constexpr int kClassicScreenW = 480;
constexpr int kClassicScreenH = 222;
constexpr int kCompactMaxWidth = 320;
constexpr int kWide720MinLongSide = 1200;
constexpr int kWide720MinShortSide = 680;
constexpr int kWide720FallbackScreenW = 1280;
constexpr int kWide720FallbackScreenH = 720;
constexpr int kLargeTouchMinLongSide = 900;
constexpr int kLargeTouchMinShortSide = 500;

constexpr int kMaxSats = 32;
constexpr int kTableRows = 7;

struct SkyPlotLayout
{
    bool compact_layout = false;
    bool wide_720_layout = false;
    bool large_touch_layout = false;

    lv_coord_t screen_w = kClassicScreenW;
    lv_coord_t screen_h = kClassicScreenH;

    lv_coord_t root_radius = 8;
    lv_coord_t panel_radius = 10;
    lv_coord_t panel_border_width = 2;

    lv_coord_t sky_panel_x = 8;
    lv_coord_t sky_panel_y = 38;
    lv_coord_t sky_panel_w = 277;
    lv_coord_t sky_panel_h = 176;

    lv_coord_t status_panel_x = 293;
    lv_coord_t status_panel_y = 38;
    lv_coord_t status_panel_w = 179;
    lv_coord_t status_panel_h = 176;
    lv_coord_t status_panel_right_margin = 8;

    lv_coord_t status_header_h = 26;
    lv_coord_t table_header_y = 26;
    lv_coord_t table_header_h = 22;
    lv_coord_t table_row_start_y = 48;
    lv_coord_t table_row_h = 17;
    lv_coord_t table_row_step = 17;

    lv_coord_t status_toggle_btn_w = 82;
    lv_coord_t status_toggle_btn_h = 24;
    lv_coord_t status_toggle_btn_bottom_margin = 6;
    lv_coord_t status_toggle_btn_radius = 6;

    lv_coord_t sky_area_x = 10;
    lv_coord_t sky_area_y = 2;
    lv_coord_t sky_area_size = 170;
    lv_coord_t sky_center = 85;
    lv_coord_t sky_radius = 82;
    lv_coord_t sky_radius60 = 55;
    lv_coord_t sky_radius30 = 27;

    lv_coord_t outer_ring_border_width = 2;
    lv_coord_t inner_ring_border_width = 1;
    lv_coord_t axis_line_width = 1;

    lv_coord_t center_dot_size = 4;
    lv_coord_t center_dot_radius = 2;

    lv_coord_t dot_radius = 10;
    lv_coord_t dot_size = 20;
    lv_coord_t dot_border_width = 2;

    lv_coord_t use_tag_anchor_dx = 12;
    lv_coord_t use_tag_anchor_dy = 12;
    lv_coord_t use_tag_radius = 6;
    lv_coord_t use_tag_pad_h = 4;
    lv_coord_t use_tag_pad_v = 1;

    lv_coord_t label_n_top = 0;
    lv_coord_t label_e_gap = 8;
    lv_coord_t label_e_y_adjust = 10;
    lv_coord_t label_w_x = 2;
    lv_coord_t label_w_y_adjust = 10;
    lv_coord_t horizon_offset_y = 12;

    lv_coord_t legend_sys_x = 190;
    lv_coord_t legend_sys_y = 105;
    lv_coord_t legend_sys_row = 15;
    lv_coord_t legend_snr_x = 190;
    lv_coord_t legend_snr_y = 9;
    lv_coord_t legend_snr_row = 15;
    lv_coord_t legend_block_size = 10;
    lv_coord_t legend_block_radius = 2;
    lv_coord_t legend_block_y_offset = 4;
    lv_coord_t legend_label_x_offset = 14;

    const lv_font_t* top_bar_title_font = &lv_font_montserrat_14;
    const lv_font_t* compass_font = &lv_font_montserrat_18;
    const lv_font_t* ring_label_font = &lv_font_montserrat_16;
    const lv_font_t* horizon_font = &lv_font_montserrat_12;
    const lv_font_t* legend_font = &lv_font_montserrat_12;
    const lv_font_t* status_header_font = &lv_font_montserrat_14;
    const lv_font_t* table_header_font = &lv_font_montserrat_14;
    const lv_font_t* table_row_font = &lv_font_montserrat_16;
    const lv_font_t* sat_dot_font = &lv_font_montserrat_12;
    const lv_font_t* use_tag_font = &lv_font_montserrat_12;
    const lv_font_t* status_toggle_font = &lv_font_montserrat_14;

    int table_col_w[5] = {24, 38, 39, 38, 39};
};

bool is_wide_720_canvas(lv_coord_t width, lv_coord_t height)
{
    const lv_coord_t long_side = std::max(width, height);
    const lv_coord_t short_side = std::min(width, height);
    return long_side >= kWide720MinLongSide && short_side >= kWide720MinShortSide;
}

bool is_large_touch_canvas(lv_coord_t width, lv_coord_t height)
{
    const lv_coord_t long_side = std::max(width, height);
    const lv_coord_t short_side = std::min(width, height);
    return long_side >= kLargeTouchMinLongSide && short_side >= kLargeTouchMinShortSide;
}

SkyPlotLayout make_classic_layout(bool compact, lv_coord_t parent_w, lv_coord_t parent_h)
{
    SkyPlotLayout layout{};
    layout.compact_layout = compact;
    layout.screen_w = compact ? (parent_w > 0 ? parent_w : kCompactMaxWidth) : kClassicScreenW;
    layout.screen_h = compact ? (parent_h > 0 ? parent_h : 240) : kClassicScreenH;
    layout.status_panel_x = compact
                                ? std::max<lv_coord_t>(0, layout.screen_w - layout.status_panel_w - layout.status_panel_right_margin)
                                : 293;
    return layout;
}

SkyPlotLayout make_dense_compact_layout(lv_coord_t parent_w, lv_coord_t parent_h, lv_coord_t top_bar_h)
{
    SkyPlotLayout layout{};
    layout.compact_layout = true;
    layout.screen_w = parent_w > 0 ? parent_w : kCompactMaxWidth;
    layout.screen_h = parent_h > 0 ? parent_h : 170;

    layout.root_radius = 0;
    layout.panel_radius = 6;
    layout.panel_border_width = 1;

    const lv_coord_t side_margin = 4;
    const lv_coord_t content_top = top_bar_h + 3;
    const lv_coord_t content_bottom_margin = 2;
    const lv_coord_t content_w = std::max<lv_coord_t>(240, layout.screen_w - (side_margin * 2));
    const lv_coord_t content_h = std::max<lv_coord_t>(120, layout.screen_h - content_top - content_bottom_margin);

    layout.sky_panel_x = side_margin;
    layout.sky_panel_y = content_top;
    layout.sky_panel_w = content_w;
    layout.sky_panel_h = content_h;

    layout.status_panel_x = side_margin;
    layout.status_panel_y = content_top;
    layout.status_panel_w = content_w;
    layout.status_panel_h = content_h;
    layout.status_panel_right_margin = side_margin;

    layout.status_header_h = 15;
    layout.table_header_y = layout.status_header_h;
    layout.table_header_h = 12;
    layout.table_row_start_y = layout.table_header_y + layout.table_header_h;
    layout.table_row_h = 11;
    layout.table_row_step = 12;

    layout.status_toggle_btn_w = 52;
    layout.status_toggle_btn_h = 17;
    layout.status_toggle_btn_bottom_margin = 2;
    layout.status_toggle_btn_radius = 4;

    layout.sky_area_x = 5;
    layout.sky_area_y = 7;
    layout.sky_area_size = 126;
    layout.sky_center = layout.sky_area_size / 2;
    layout.sky_radius = 59;
    layout.sky_radius60 = 39;
    layout.sky_radius30 = 20;
    layout.outer_ring_border_width = 1;
    layout.inner_ring_border_width = 1;
    layout.axis_line_width = 1;

    layout.center_dot_size = 3;
    layout.center_dot_radius = 2;

    layout.dot_radius = 8;
    layout.dot_size = 16;
    layout.dot_border_width = 1;
    layout.use_tag_anchor_dx = 9;
    layout.use_tag_anchor_dy = 9;
    layout.use_tag_radius = 5;
    layout.use_tag_pad_h = 3;
    layout.use_tag_pad_v = 1;

    layout.label_n_top = 0;
    layout.label_e_gap = 4;
    layout.label_e_y_adjust = 8;
    layout.label_w_x = 1;
    layout.label_w_y_adjust = 8;
    layout.horizon_offset_y = 8;

    layout.legend_snr_x = std::min<lv_coord_t>(layout.sky_panel_w - 110,
                                               layout.sky_area_x + layout.sky_area_size + 68);
    layout.legend_snr_y = 5;
    layout.legend_snr_row = 12;
    layout.legend_sys_x = layout.legend_snr_x;
    layout.legend_sys_y = 66;
    layout.legend_sys_row = 12;
    layout.legend_block_size = 7;
    layout.legend_block_radius = 2;
    layout.legend_block_y_offset = 3;
    layout.legend_label_x_offset = 10;

    const lv_font_t* title_font = ::ui::page_profile::resolve_title_font();
    const lv_font_t* body_font = ::ui::page_profile::resolve_body_font();
    const lv_font_t* tiny_font = ::ui::page_profile::resolve_tiny_font();
    layout.top_bar_title_font = title_font;
    layout.compass_font = body_font;
    layout.ring_label_font = body_font;
    layout.horizon_font = tiny_font;
    layout.legend_font = tiny_font;
    layout.status_header_font = body_font;
    layout.table_header_font = tiny_font;
    layout.table_row_font = tiny_font;
    layout.sat_dot_font = tiny_font;
    layout.use_tag_font = tiny_font;
    layout.status_toggle_font = tiny_font;

    layout.table_col_w[0] = 38;
    layout.table_col_w[1] = 48;
    layout.table_col_w[2] = 62;
    layout.table_col_w[3] = 48;
    layout.table_col_w[4] = std::max<lv_coord_t>(58, layout.status_panel_w - 196);
    return layout;
}

SkyPlotLayout make_wide_720_layout(lv_coord_t parent_w, lv_coord_t parent_h, lv_coord_t top_bar_h)
{
    SkyPlotLayout layout{};
    layout.wide_720_layout = true;
    layout.screen_w = parent_w > 0 ? parent_w : kWide720FallbackScreenW;
    layout.screen_h = parent_h > 0 ? parent_h : kWide720FallbackScreenH;

    layout.root_radius = 0;
    layout.panel_radius = 18;
    layout.panel_border_width = 2;

    const lv_coord_t content_top = top_bar_h + 16;
    const lv_coord_t content_bottom_margin = 20;
    const lv_coord_t side_margin = 20;
    const lv_coord_t panel_gap = 20;

    layout.sky_panel_x = side_margin;
    layout.sky_panel_y = content_top;
    layout.status_panel_w = 440;
    layout.status_panel_x = layout.screen_w - layout.status_panel_w - side_margin;
    layout.status_panel_y = content_top;
    layout.sky_panel_w = layout.status_panel_x - layout.sky_panel_x - panel_gap;
    layout.sky_panel_h = layout.screen_h - content_top - content_bottom_margin;
    layout.status_panel_h = layout.sky_panel_h;
    layout.status_panel_right_margin = side_margin;

    layout.status_header_h = 56;
    layout.table_header_y = layout.status_header_h;
    layout.table_header_h = 44;
    layout.table_row_start_y = layout.table_header_y + layout.table_header_h;
    layout.table_row_h = 74;
    layout.table_row_step = 74;

    layout.sky_area_x = 24;
    layout.sky_area_y = 52;
    layout.sky_area_size = 500;
    layout.sky_center = 250;
    layout.sky_radius = 236;
    layout.sky_radius60 = 157;
    layout.sky_radius30 = 78;
    layout.outer_ring_border_width = 4;
    layout.inner_ring_border_width = 2;
    layout.axis_line_width = 2;

    layout.center_dot_size = 8;
    layout.center_dot_radius = 4;

    layout.dot_radius = 16;
    layout.dot_size = 32;
    layout.dot_border_width = 3;
    layout.use_tag_anchor_dx = 18;
    layout.use_tag_anchor_dy = 18;
    layout.use_tag_radius = 10;
    layout.use_tag_pad_h = 8;
    layout.use_tag_pad_v = 4;

    layout.label_n_top = 12;
    layout.label_e_gap = 20;
    layout.label_e_y_adjust = 14;
    layout.label_w_x = 12;
    layout.label_w_y_adjust = 14;
    layout.horizon_offset_y = 22;

    layout.legend_sys_x = 560;
    layout.legend_sys_y = 352;
    layout.legend_sys_row = 42;
    layout.legend_snr_x = 560;
    layout.legend_snr_y = 128;
    layout.legend_snr_row = 42;
    layout.legend_block_size = 18;
    layout.legend_block_radius = 5;
    layout.legend_block_y_offset = 10;
    layout.legend_label_x_offset = 26;

    layout.top_bar_title_font = &lv_font_montserrat_20;
    layout.compass_font = &lv_font_montserrat_20;
    layout.ring_label_font = &lv_font_montserrat_18;
    layout.horizon_font = &lv_font_montserrat_16;
    layout.legend_font = &lv_font_montserrat_16;
    layout.status_header_font = &lv_font_montserrat_18;
    layout.table_header_font = &lv_font_montserrat_16;
    layout.table_row_font = &lv_font_montserrat_18;
    layout.sat_dot_font = &lv_font_montserrat_14;
    layout.use_tag_font = &lv_font_montserrat_14;

    layout.table_col_w[0] = 56;
    layout.table_col_w[1] = 92;
    layout.table_col_w[2] = 84;
    layout.table_col_w[3] = 76;
    layout.table_col_w[4] = 132;
    return layout;
}

SkyPlotLayout make_large_touch_layout(lv_coord_t parent_w, lv_coord_t parent_h, lv_coord_t top_bar_h)
{
    SkyPlotLayout layout{};
    layout.large_touch_layout = true;
    layout.screen_w = parent_w > 0 ? parent_w : 1168;
    layout.screen_h = parent_h > 0 ? parent_h : 540;

    layout.root_radius = 0;
    layout.panel_radius = 14;
    layout.panel_border_width = 2;

    const bool landscape = layout.screen_w >= layout.screen_h;
    const lv_coord_t side_margin = 14;
    const lv_coord_t panel_gap = 14;
    const lv_coord_t content_top = top_bar_h + 12;
    const lv_coord_t content_bottom_margin = 14;
    const lv_coord_t content_h =
        std::max<lv_coord_t>(360, layout.screen_h - content_top - content_bottom_margin);

    layout.sky_panel_x = side_margin;
    layout.sky_panel_y = content_top;
    layout.status_panel_right_margin = side_margin;

    if (landscape)
    {
        layout.status_panel_w =
            std::min<lv_coord_t>(420, std::max<lv_coord_t>(320, layout.screen_w / 3));
        layout.status_panel_x = layout.screen_w - layout.status_panel_w - side_margin;
        layout.status_panel_y = content_top;
        layout.sky_panel_w = layout.status_panel_x - layout.sky_panel_x - panel_gap;
        layout.sky_panel_h = content_h;
        layout.status_panel_h = content_h;

        layout.sky_area_x = 24;
        layout.sky_area_y = 36;
        layout.sky_area_size = std::min<lv_coord_t>(
            440,
            std::min<lv_coord_t>(layout.sky_panel_h - 72, layout.sky_panel_w - 240));
        layout.legend_snr_x = layout.sky_area_x + layout.sky_area_size + 28;
        layout.legend_snr_y = 58;
        layout.legend_sys_x = layout.legend_snr_x;
        layout.legend_sys_y = 248;
    }
    else
    {
        layout.sky_panel_w = layout.screen_w - (side_margin * 2);
        layout.sky_panel_h = std::min<lv_coord_t>(640, std::max<lv_coord_t>(560, (content_h * 58) / 100));
        layout.status_panel_x = side_margin;
        layout.status_panel_y = layout.sky_panel_y + layout.sky_panel_h + panel_gap;
        layout.status_panel_w = layout.sky_panel_w;
        layout.status_panel_h =
            std::max<lv_coord_t>(360, layout.screen_h - layout.status_panel_y - content_bottom_margin);

        layout.sky_area_x = (layout.sky_panel_w - 440) / 2;
        if (layout.sky_area_x < 18)
        {
            layout.sky_area_x = 18;
        }
        layout.sky_area_y = 26;
        layout.sky_area_size = std::min<lv_coord_t>(
            440,
            std::min<lv_coord_t>(layout.sky_panel_w - 36, layout.sky_panel_h - 156));
        layout.legend_snr_x = 28;
        layout.legend_snr_y = layout.sky_area_y + layout.sky_area_size + 26;
        layout.legend_sys_x = layout.sky_panel_w / 2 + 16;
        layout.legend_sys_y = layout.legend_snr_y;
    }

    layout.sky_center = layout.sky_area_size / 2;
    layout.sky_radius = (layout.sky_area_size / 2) - 12;
    layout.sky_radius60 = (layout.sky_radius * 2) / 3;
    layout.sky_radius30 = layout.sky_radius / 3;
    layout.outer_ring_border_width = 3;
    layout.inner_ring_border_width = 2;
    layout.axis_line_width = 2;

    layout.center_dot_size = 7;
    layout.center_dot_radius = 4;

    layout.dot_radius = 14;
    layout.dot_size = 28;
    layout.dot_border_width = 2;
    layout.use_tag_anchor_dx = 16;
    layout.use_tag_anchor_dy = 16;
    layout.use_tag_radius = 8;
    layout.use_tag_pad_h = 6;
    layout.use_tag_pad_v = 3;

    layout.label_n_top = 8;
    layout.label_e_gap = 16;
    layout.label_e_y_adjust = 13;
    layout.label_w_x = 10;
    layout.label_w_y_adjust = 13;
    layout.horizon_offset_y = 18;

    layout.legend_snr_row = 32;
    layout.legend_sys_row = 32;
    layout.legend_block_size = 15;
    layout.legend_block_radius = 4;
    layout.legend_block_y_offset = 7;
    layout.legend_label_x_offset = 22;

    layout.status_header_h = 50;
    layout.table_header_y = layout.status_header_h;
    layout.table_header_h = 38;
    layout.table_row_start_y = layout.table_header_y + layout.table_header_h;
    layout.table_row_h = std::max<lv_coord_t>(
        36,
        std::min<lv_coord_t>(
            58,
            (layout.status_panel_h - layout.status_header_h - layout.table_header_h - 16) / kTableRows));
    layout.table_row_step = layout.table_row_h;

    layout.top_bar_title_font = ::ui::page_profile::resolve_title_font();
    layout.compass_font = &lv_font_montserrat_20;
    layout.ring_label_font = &lv_font_montserrat_16;
    layout.horizon_font = &lv_font_montserrat_14;
    layout.legend_font = &lv_font_montserrat_14;
    layout.status_header_font = &lv_font_montserrat_18;
    layout.table_header_font = &lv_font_montserrat_14;
    layout.table_row_font = &lv_font_montserrat_16;
    layout.sat_dot_font = &lv_font_montserrat_12;
    layout.use_tag_font = &lv_font_montserrat_12;
    layout.status_toggle_font = &lv_font_montserrat_14;

    layout.table_col_w[0] = (layout.status_panel_w * 14) / 100;
    layout.table_col_w[1] = (layout.status_panel_w * 20) / 100;
    layout.table_col_w[2] = (layout.status_panel_w * 20) / 100;
    layout.table_col_w[3] = (layout.status_panel_w * 16) / 100;
    layout.table_col_w[4] = layout.status_panel_w -
                            layout.table_col_w[0] -
                            layout.table_col_w[1] -
                            layout.table_col_w[2] -
                            layout.table_col_w[3];
    return layout;
}

SkyPlotLayout resolve_layout(lv_coord_t parent_w, lv_coord_t parent_h, lv_coord_t top_bar_h)
{
    if (is_wide_720_canvas(parent_w, parent_h))
    {
        return make_wide_720_layout(parent_w, parent_h, top_bar_h);
    }

    if (
#if !defined(TRAIL_MATE_DISABLE_DASHBOARD_WIDGETS)
        ::ui::page_profile::current().large_touch_hitbox &&
#endif
        is_large_touch_canvas(parent_w, parent_h))
    {
        return make_large_touch_layout(parent_w, parent_h, top_bar_h);
    }

    if (parent_w > 0 && parent_h > parent_w)
    {
        auto layout = make_classic_layout(true, parent_w, parent_h);
        // Stack the plot and two legend columns above the existing status toggle.
        constexpr lv_coord_t margin = 4;
        layout.sky_panel_x = margin;
        layout.sky_panel_y = top_bar_h + margin;
        layout.sky_panel_w = parent_w - 2 * margin;
        layout.sky_panel_h = parent_h - layout.sky_panel_y - layout.status_toggle_btn_h -
                             layout.status_toggle_btn_bottom_margin - margin;
        const lv_coord_t inner_w = layout.sky_panel_w - 2 * layout.panel_border_width;
        const lv_coord_t inner_h = layout.sky_panel_h - 2 * layout.panel_border_width;
        layout.legend_sys_x = margin;
        layout.legend_snr_x = inner_w / 2 + margin;
        layout.legend_sys_y = inner_h - 4 * layout.legend_sys_row - margin;
        layout.legend_snr_y = layout.legend_sys_y;

        // Leave room for compass labels and satellite tags at the horizon.
        const lv_coord_t available = std::min(inner_w / 2 - 24, (layout.legend_sys_y - 36) / 2);
        layout.sky_center = std::max<lv_coord_t>(layout.dot_radius + 3, available);
        layout.sky_area_size = 2 * layout.sky_center;
        layout.sky_area_x = inner_w / 2 - layout.sky_center;
        layout.sky_area_y = 8;
        layout.sky_radius = layout.sky_center - 3;
        layout.sky_radius60 = layout.sky_radius * 2 / 3;
        layout.sky_radius30 = layout.sky_radius / 3;
        layout.status_panel_x = margin;
        layout.status_panel_y = layout.sky_panel_y;
        layout.status_panel_w = layout.sky_panel_w;
        return layout;
    }

    if (::ui::page_profile::is_dense() && parent_w > 0 && parent_w <= kCompactMaxWidth)
    {
        return make_dense_compact_layout(parent_w, parent_h, top_bar_h);
    }

    const bool compact_layout = (parent_w > 0 && parent_w <= kCompactMaxWidth);
    return make_classic_layout(compact_layout, parent_w, parent_h);
}

constexpr uint32_t kColorAmber = 0xEBA341;
constexpr uint32_t kColorAmberDark = 0xC98118;
constexpr uint32_t kColorWarmBg = 0xF6E6C6;
constexpr uint32_t kColorPanelBg = 0xFAF0D8;
constexpr uint32_t kColorLine = 0xE7C98F;
constexpr uint32_t kColorText = 0x6B4A1E;
constexpr uint32_t kColorTextDim = 0x8A6A3A;
constexpr uint32_t kColorWarn = 0xB94A2C;
constexpr uint32_t kColorOk = 0x3E7D3E;

constexpr uint32_t kColorSysGps = 0xE3B11F;
constexpr uint32_t kColorSysGln = 0x2D6FB6;
constexpr uint32_t kColorSysGal = 0x3E7D3E;
constexpr uint32_t kColorSysBd = 0xB94A2C;

constexpr uint32_t kColorSnrGood = 0x3E7D3E;
constexpr uint32_t kColorSnrFair = 0x8FBF4D;
constexpr uint32_t kColorSnrWeak = 0xC18B2C;
constexpr uint32_t kColorSnrNotUsed = 0xB94A2C;
constexpr uint32_t kColorSnrInView = 0x6E6E6E;

struct SatDot
{
    lv_obj_t* dot = nullptr;
    lv_obj_t* label = nullptr;
    lv_obj_t* use_tag = nullptr;
    lv_obj_t* use_label = nullptr;
};

struct TableRow
{
    lv_obj_t* row = nullptr;
    lv_obj_t* cells[5] = {nullptr, nullptr, nullptr, nullptr, nullptr};
};

struct SkyPlotUi
{
    lv_obj_t* root = nullptr;
    lv_obj_t* header = nullptr;
    ::ui::widgets::TopBar top_bar{};
    bool compact_layout = false;
    bool status_overlay_visible = false;
    lv_obj_t* status_toggle_btn = nullptr;
    lv_obj_t* status_toggle_label = nullptr;

    lv_obj_t* panel_sky = nullptr;
    lv_obj_t* sky_area = nullptr;
    lv_obj_t* label_n = nullptr;
    lv_obj_t* label_e = nullptr;
    lv_obj_t* label_w = nullptr;
    lv_obj_t* label_90 = nullptr;
    lv_obj_t* label_60 = nullptr;
    lv_obj_t* label_30 = nullptr;
    lv_obj_t* label_horizon = nullptr;

    lv_obj_t* panel_status = nullptr;
    lv_obj_t* status_header = nullptr;
    lv_obj_t* status_header_label = nullptr;
    lv_obj_t* table_header = nullptr;
    lv_obj_t* table_header_cells[5] = {nullptr, nullptr, nullptr, nullptr, nullptr};
    TableRow table_rows[kTableRows];
    lv_obj_t* empty_state_label = nullptr;

    SatDot sats[kMaxSats];
    lv_point_precise_t ns_points[2]{};
    lv_point_precise_t ew_points[2]{};
};

struct SkyPlotPageState final
{
    SkyPlotUi ui{};
    SkyPlotLayout layout{};
    SatInfo cached_sats[kMaxSats]{};
    int cached_sat_count = 0;
    GnssStatus cached_status{};
    bool cached_status_valid = false;
    uint8_t interaction = 0;
    uint8_t cursor = 0;
};

SkyPlotPageState* s_page_state = nullptr;
bool s_page_state_allocation_failed_logged = false;
lv_timer_t* s_refresh_timer = nullptr;
bool s_gps_power_lease_active = false;

SkyPlotPageState* allocate_page_state()
{
#if defined(ESP_PLATFORM)
    void* const raw = heap_caps_malloc(sizeof(SkyPlotPageState),
                                       MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
    void* const raw = std::malloc(sizeof(SkyPlotPageState));
#endif
    return raw ? new (raw) SkyPlotPageState{} : nullptr;
}

bool ensure_page_state()
{
    if (s_page_state)
    {
        return true;
    }

    s_page_state = allocate_page_state();
    if (s_page_state)
    {
        return true;
    }

    if (!s_page_state_allocation_failed_logged)
    {
        s_page_state_allocation_failed_logged = true;
        std::printf(
            "[UI][GNSS] page enter denied reason=psram_state_alloc bytes=%u\n",
            static_cast<unsigned>(sizeof(SkyPlotPageState)));
    }
    return false;
}

void release_page_state()
{
    if (!s_page_state)
    {
        return;
    }

    s_page_state->~SkyPlotPageState();
#if defined(ESP_PLATFORM)
    heap_caps_free(s_page_state);
#else
    std::free(s_page_state);
#endif
    s_page_state = nullptr;
}

#define s_ui (s_page_state->ui)
#define s_layout (s_page_state->layout)
#define s_cached_sats (s_page_state->cached_sats)
#define s_cached_sat_count (s_page_state->cached_sat_count)
#define s_cached_status (s_page_state->cached_status)
#define s_cached_status_valid (s_page_state->cached_status_valid)

lv_color_t sys_color(SatInfo::Sys sys)
{
    using namespace ::ui::skin;
    switch (sys)
    {
    case SatInfo::GPS:
        return lv_color_hex(data_rgb(kColorSysGps, &Palette::warning));
    case SatInfo::GLN:
        return lv_color_hex(data_rgb(kColorSysGln, &Palette::link));
    case SatInfo::GAL:
        return lv_color_hex(data_rgb(kColorSysGal, &Palette::accent));
    case SatInfo::BD:
    default:
        return lv_color_hex(data_rgb(kColorSysBd, &Palette::error));
    }
}

SatInfo::Sys map_sys(gps::GnssSystem sys)
{
    switch (sys)
    {
    case gps::GnssSystem::GPS:
        return SatInfo::GPS;
    case gps::GnssSystem::GLN:
        return SatInfo::GLN;
    case gps::GnssSystem::GAL:
        return SatInfo::GAL;
    case gps::GnssSystem::BD:
        return SatInfo::BD;
    default:
        return SatInfo::GPS;
    }
}

const char* sys_text(SatInfo::Sys sys)
{
    switch (sys)
    {
    case SatInfo::GPS:
        return "GPS";
    case SatInfo::GLN:
        return "GLN";
    case SatInfo::GAL:
        return "GAL";
    case SatInfo::BD:
    default:
        return "BD";
    }
}

lv_color_t snr_color(SatInfo::SNRState state)
{
    using namespace ::ui::skin;
    switch (state)
    {
    case SatInfo::GOOD:
        return lv_color_hex(data_rgb(kColorSnrGood, &Palette::accent));
    case SatInfo::FAIR:
        return lv_color_hex(data_rgb(kColorSnrFair, &Palette::ink));
    case SatInfo::WEAK:
        return lv_color_hex(data_rgb(kColorSnrWeak, &Palette::warning));
    case SatInfo::NOT_USED:
        return lv_color_hex(data_rgb(kColorSnrNotUsed, &Palette::error));
    case SatInfo::IN_VIEW:
    default:
        return lv_color_hex(data_rgb(kColorSnrInView, &Palette::muted));
    }
}

lv_color_t text_on_color(lv_color_t bg)
{
    const uint8_t lum = lv_color_luminance(bg);
    if (::ui::skin::data_palette()) return lum > 128 ? lv_color_black() : lv_color_white();
    return lum > 160 ? lv_color_hex(kColorText) : lv_color_white();
}

void place_label_center(lv_obj_t* label, int center_x, int center_y)
{
    if (!label)
    {
        return;
    }
    lv_obj_update_layout(label);
    int w = lv_obj_get_width(label);
    int h = lv_obj_get_height(label);
    lv_obj_set_pos(label, center_x - w / 2, center_y - h / 2);
}

void place_label_center_x(lv_obj_t* label, int center_x, int top_y)
{
    if (!label)
    {
        return;
    }
    lv_obj_update_layout(label);
    int w = lv_obj_get_width(label);
    lv_obj_set_pos(label, center_x - w / 2, top_y);
}

void place_label_diagonal_1030(lv_obj_t* label, int center_x, int center_y, int radius)
{
    if (!label)
    {
        return;
    }
    constexpr float kDiag = 0.70710678f;
    int x = static_cast<int>(std::round(center_x - radius * kDiag));
    int y = static_cast<int>(std::round(center_y - radius * kDiag));
    place_label_center(label, x, y);
}

void apply_common_container_style(lv_obj_t* obj, lv_color_t bg, lv_color_t border, int radius, int border_w)
{
    lv_obj_set_style_bg_color(obj, bg, 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(obj, border_w, 0);
    lv_obj_set_style_border_color(obj, border, 0);
    lv_obj_set_style_radius(obj, radius, 0);
    lv_obj_set_style_pad_all(obj, 0, 0);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
}

lv_obj_t* create_ring(lv_obj_t* parent, int radius, int thickness)
{
    lv_obj_t* ring = lv_obj_create(parent);
    const int size = radius * 2;
    lv_obj_set_size(ring, size, size);
    lv_obj_set_style_bg_opa(ring, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(ring, thickness, 0);
    lv_obj_set_style_border_color(ring, lv_color_hex(kColorLine), 0);
    lv_obj_set_style_radius(ring, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_pad_all(ring, 0, 0);
    lv_obj_clear_flag(ring, LV_OBJ_FLAG_SCROLLABLE);
    return ring;
}

lv_obj_t* create_axis_line(lv_obj_t* parent, const lv_point_precise_t* pts, uint16_t count)
{
    lv_obj_t* line = lv_line_create(parent);
    lv_line_set_points(line, pts, count);
    lv_obj_set_style_line_color(line, lv_color_hex(kColorLine), 0);
    lv_obj_set_style_line_width(line, s_layout.axis_line_width, 0);
    lv_obj_set_style_line_rounded(line, false, 0);
    return line;
}

void ensure_sat_dot(int index)
{
    if (index < 0 || index >= kMaxSats)
    {
        return;
    }
    if (s_ui.sats[index].dot)
    {
        return;
    }
    SatDot& dot = s_ui.sats[index];
    dot.dot = lv_obj_create(s_ui.panel_sky);
    ::ui::skin::mark_data_color(dot.dot);
    lv_obj_set_size(dot.dot, s_layout.dot_size, s_layout.dot_size);
    lv_obj_set_style_radius(dot.dot, s_layout.dot_radius, 0);
    lv_obj_set_style_bg_opa(dot.dot, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(dot.dot, s_layout.dot_border_width, 0);
    lv_obj_set_style_pad_all(dot.dot, 0, 0);
    lv_obj_clear_flag(dot.dot, LV_OBJ_FLAG_SCROLLABLE);

    dot.label = lv_label_create(dot.dot);
    ::ui::skin::mark_data_color(dot.label);
    lv_obj_set_style_text_font(dot.label, s_layout.sat_dot_font, 0);
    lv_obj_center(dot.label);

    dot.use_tag = lv_obj_create(s_ui.panel_sky);
    lv_obj_set_size(dot.use_tag, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(dot.use_tag, lv_color_hex(kColorOk), 0);
    lv_obj_set_style_bg_opa(dot.use_tag, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(dot.use_tag, s_layout.use_tag_radius, 0);
    lv_obj_set_style_border_width(dot.use_tag, 0, 0);
    lv_obj_set_style_pad_left(dot.use_tag, s_layout.use_tag_pad_h, 0);
    lv_obj_set_style_pad_right(dot.use_tag, s_layout.use_tag_pad_h, 0);
    lv_obj_set_style_pad_top(dot.use_tag, s_layout.use_tag_pad_v, 0);
    lv_obj_set_style_pad_bottom(dot.use_tag, s_layout.use_tag_pad_v, 0);
    lv_obj_clear_flag(dot.use_tag, LV_OBJ_FLAG_SCROLLABLE);

    dot.use_label = lv_label_create(dot.use_tag);
    ::ui::i18n::set_label_text(dot.use_label, "USE");
    lv_obj_set_style_text_color(dot.use_label, lv_color_white(), 0);
    ::ui::fonts::apply_localized_font(dot.use_label, lv_label_get_text(dot.use_label), s_layout.use_tag_font);
    lv_obj_center(dot.use_label);

    lv_obj_add_flag(dot.use_tag, LV_OBJ_FLAG_HIDDEN);
}

void hide_sat_dot(int index)
{
    if (index < 0 || index >= kMaxSats)
    {
        return;
    }
    SatDot& dot = s_ui.sats[index];
    if (dot.dot)
    {
        lv_obj_add_flag(dot.dot, LV_OBJ_FLAG_HIDDEN);
    }
    if (dot.use_tag)
    {
        lv_obj_add_flag(dot.use_tag, LV_OBJ_FLAG_HIDDEN);
    }
}

void update_sat_dot(int index, const SatInfo& sat)
{
    ensure_sat_dot(index);
    SatDot& dot = s_ui.sats[index];
    if (!dot.dot)
    {
        return;
    }

    float az = std::fmod(sat.azimuth, 360.0f);
    if (az < 0.0f)
    {
        az += 360.0f;
    }
    float el = std::max(0.0f, std::min(90.0f, sat.elevation));
    float r = s_layout.sky_radius * (1.0f - el / 90.0f);
    float rad = az * 3.1415926535f / 180.0f;

    float sx = (s_layout.sky_area_x + s_layout.sky_center) + r * std::sin(rad);
    float sy = (s_layout.sky_area_y + s_layout.sky_center) - r * std::cos(rad);

    int dot_x = static_cast<int>(std::round(sx)) - s_layout.dot_radius;
    int dot_y = static_cast<int>(std::round(sy)) - s_layout.dot_radius;

    lv_obj_set_pos(dot.dot, dot_x, dot_y);
    lv_obj_clear_flag(dot.dot, LV_OBJ_FLAG_HIDDEN);

    lv_color_t fill = sys_color(sat.sys);
    lv_color_t border = snr_color(sat.snr_state);
    lv_obj_set_style_bg_color(dot.dot, fill, 0);
    lv_obj_set_style_border_color(dot.dot, border, 0);

    char id_buf[8];
    snprintf(id_buf, sizeof(id_buf), "%d", sat.id);
    lv_label_set_text(dot.label, id_buf);
    lv_obj_set_style_text_color(dot.label, text_on_color(fill), 0);
    lv_obj_center(dot.label);

    if (dot.use_tag)
    {
        if (sat.used)
        {
            int tag_x = dot_x + s_layout.dot_radius - s_layout.use_tag_anchor_dx;
            int tag_y = dot_y + s_layout.dot_radius + s_layout.use_tag_anchor_dy;
            lv_obj_set_pos(dot.use_tag, tag_x, tag_y);
            lv_obj_clear_flag(dot.use_tag, LV_OBJ_FLAG_HIDDEN);
        }
        else
        {
            lv_obj_add_flag(dot.use_tag, LV_OBJ_FLAG_HIDDEN);
        }
    }
}

void update_table_rows()
{
    const int count_all = std::min(s_cached_sat_count, kMaxSats);
    SatInfo sorted[kMaxSats];
    for (int i = 0; i < count_all; ++i)
    {
        sorted[i] = s_cached_sats[i];
    }
    std::sort(sorted, sorted + count_all, [](const SatInfo& a, const SatInfo& b)
              {
        if (a.used != b.used)
        {
            return a.used > b.used;
        }
        if (a.snr != b.snr)
        {
            return a.snr > b.snr;
        }
        if (a.elevation != b.elevation)
        {
            return a.elevation > b.elevation;
        }
        return a.id < b.id; });
    const int count = std::min(count_all, kTableRows);
    for (int row = 0; row < kTableRows; ++row)
    {
        TableRow& r = s_ui.table_rows[row];
        if (!r.row)
        {
            continue;
        }
        if (row < count)
        {
            const SatInfo& sat = sorted[row];
            char buf[16];
            snprintf(buf, sizeof(buf), "%d", sat.id);
            lv_label_set_text(r.cells[0], buf);
            lv_label_set_text(r.cells[1], sys_text(sat.sys));
            lv_obj_set_style_text_color(r.cells[1], sys_color(sat.sys), 0);
            snprintf(buf, sizeof(buf), "%d", static_cast<int>(std::round(sat.elevation)));
            lv_label_set_text(r.cells[2], buf);
            snprintf(buf, sizeof(buf), "%d", sat.snr);
            lv_label_set_text(r.cells[3], buf);
            ::ui::i18n::set_label_text(r.cells[4], sat.used ? "YES" : "NO");
            lv_obj_set_style_text_color(r.cells[4], lv_color_hex(sat.used ? kColorOk : kColorWarn), 0);
        }
        else
        {
            for (auto* cell : r.cells)
            {
                if (cell)
                {
                    lv_label_set_text(cell, "");
                    lv_obj_set_style_text_color(cell, lv_color_hex(kColorText), 0);
                }
            }
        }
    }
}

void apply_cached_sats()
{
    if (!s_ui.panel_sky)
    {
        return;
    }
    if (s_page_state->interaction)
    {
        if (!s_cached_sat_count) s_ui.status_overlay_visible = false;
        lv_obj_invalidate(s_ui.panel_sky);
        return;
    }
    int count = std::min(s_cached_sat_count, kMaxSats);
    for (int i = 0; i < count; ++i)
    {
        update_sat_dot(i, s_cached_sats[i]);
    }
    for (int i = count; i < kMaxSats; ++i)
    {
        hide_sat_dot(i);
    }
    update_table_rows();
}

void set_empty_state_message(const char* message)
{
    if (!s_ui.empty_state_label)
    {
        return;
    }

    if (message == nullptr || message[0] == '\0')
    {
        lv_obj_add_flag(s_ui.empty_state_label, LV_OBJ_FLAG_HIDDEN);
        return;
    }

    ::ui::i18n::set_label_text(s_ui.empty_state_label, message);
    ::ui::fonts::apply_localized_font(
        s_ui.empty_state_label, lv_label_get_text(s_ui.empty_state_label), s_layout.table_row_font);
    lv_obj_clear_flag(s_ui.empty_state_label, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_ui.empty_state_label);
}

void apply_topbar_summary(const GnssStatus& st)
{
    if (!s_ui.top_bar.title_label)
    {
        return;
    }
    const char* fix_text = "NO FIX";
    if (st.fix == GnssStatus::FIX2D)
    {
        fix_text = "2D";
    }
    else if (st.fix == GnssStatus::FIX3D)
    {
        fix_text = "3D";
    }
    // LVGL applies inline recolor after the title's draw descriptor. On a
    // header with its own ink (e.g. inverted paper), let the normal label
    // renderer use the SDK-validated header pair for every field.
    using namespace ::ui::skin;
    char buf[128];
    const bool short_screen = s_layout.compact_layout && s_layout.screen_h <= 200;
    const auto* recipe = design();
    constexpr uint8_t palette_ink = 4;
    if (recipe && recipe->header.ink != palette_ink)
    {
        const char* plain = short_screen                ? "S:%d/%d H:%.1f %s"
                            : s_page_state->interaction ? "%d/%d   HDOP %.1f   %s"
                                                        : "USE: %d/%d|HDOP: %.1f|FIX: %s";
        snprintf(buf, sizeof(buf), plain, st.sats_in_use, st.sats_in_view, st.hdop, fix_text);
        ::ui::widgets::top_bar_set_title(s_ui.top_bar, buf);
        return;
    }
    const unsigned long use_color = data_rgb(kColorText, &Palette::ink);
    const unsigned long hdop_color = data_rgb(kColorAmberDark, &Palette::warning);
    const unsigned long fix_color = (st.fix == GnssStatus::NOFIX) ? data_rgb(kColorWarn, &Palette::error)
                                                                  : data_rgb(kColorOk, &Palette::accent);

    const char* format = s_page_state->interaction
                             ? "#%06lX %d/%d#   #%06lX HDOP %.1f#   #%06lX %s#"
                             : "#%06lX USE: %d/%d#|#%06lX HDOP: %.1f#|#%06lX FIX: %s#";
    snprintf(buf,
             sizeof(buf),
             short_screen ? "#%06lX S:%d/%d# #%06lX H:%.1f# #%06lX %s#" : format,
             use_color,
             st.sats_in_use,
             st.sats_in_view,
             hdop_color,
             st.hdop,
             fix_color,
             fix_text);
    ::ui::widgets::top_bar_set_title(s_ui.top_bar, buf);
}

void apply_status(const GnssStatus& st)
{
    apply_topbar_summary(st);
}

void set_status_overlay_visible(bool visible)
{
    if (!s_ui.compact_layout || !s_ui.panel_status)
    {
        return;
    }

    s_ui.status_overlay_visible = visible;
    if (visible)
    {
        lv_obj_clear_flag(s_ui.panel_status, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(s_ui.panel_status);
    }
    else
    {
        lv_obj_add_flag(s_ui.panel_status, LV_OBJ_FLAG_HIDDEN);
    }

    if (s_ui.status_toggle_label)
    {
        ::ui::i18n::set_label_text(s_ui.status_toggle_label, visible ? "Hide" : "Status");
        lv_obj_center(s_ui.status_toggle_label);
    }
    if (s_ui.status_toggle_btn)
    {
        lv_obj_move_foreground(s_ui.status_toggle_btn);
    }
}

void on_status_toggle_clicked(lv_event_t* e)
{
    (void)e;
    set_status_overlay_visible(!s_ui.status_overlay_visible);
}

#if defined(TRAIL_MATE_THEME_RUNTIME)
#include "gnss_skyplot_interaction.inc"
#endif

void root_key_event_cb(lv_event_t* e)
{
    uint32_t key = lv_event_get_key(e);
    if (key != LV_KEY_BACKSPACE && key != LV_KEY_ESC)
    {
        return;
    }
    if (s_ui.compact_layout && s_ui.status_overlay_visible)
    {
        set_status_overlay_visible(false);
        return;
    }
    if (s_ui.top_bar.back_cb)
    {
        s_ui.top_bar.back_cb(s_ui.top_bar.back_user_data);
    }
    else
    {
        request_exit();
    }
}

void back_btn_key_event_cb(lv_event_t* e)
{
    uint32_t key = lv_event_get_key(e);
    if (key != LV_KEY_BACKSPACE && key != LV_KEY_ESC)
    {
        return;
    }
    if (s_ui.top_bar.back_btn)
    {
        lv_obj_send_event(s_ui.top_bar.back_btn, LV_EVENT_CLICKED, nullptr);
    }
}

SatInfo::SNRState map_snr_state(int snr, bool used)
{
    if (snr < 0)
    {
        return SatInfo::IN_VIEW;
    }
    if (!used)
    {
        return SatInfo::NOT_USED;
    }
    if (snr >= 35)
    {
        return SatInfo::GOOD;
    }
    if (snr >= 25)
    {
        return SatInfo::FAIR;
    }
    return SatInfo::WEAK;
}

const char* empty_state_message(const gps::GpsDiagnosticsSnapshot& diagnostics,
                                const gps::GpsState& state,
                                bool has_satellite_snapshot,
                                int ui_count)
{
    if (has_satellite_snapshot && ui_count > 0)
    {
        return nullptr;
    }
    if (!diagnostics.supported)
    {
        return "GNSS unsupported";
    }
    if (!diagnostics.enabled)
    {
        return "GPS disabled";
    }
    if (!diagnostics.powered)
    {
        return "Powering GNSS";
    }
    if (!diagnostics.ready)
    {
        return "GNSS receiver starting";
    }
    if (diagnostics.code == gps::GpsDiagnosticCode::NoTraffic)
    {
        return "Waiting for NMEA";
    }
    if (diagnostics.code == gps::GpsDiagnosticCode::TrafficStalled)
    {
        return "NMEA stalled";
    }
    if (!state.valid && !diagnostics.has_fix)
    {
        return "No fix yet";
    }
    return "Waiting for satellite details";
}

GnssStatus::Fix map_fix_status(gps::GnssFix fix,
                               const gps::GpsState& state,
                               const gps::GpsDiagnosticsSnapshot& diagnostics)
{
    switch (fix)
    {
    case gps::GnssFix::FIX2D:
        return GnssStatus::FIX2D;
    case gps::GnssFix::FIX3D:
        return GnssStatus::FIX3D;
    case gps::GnssFix::NOFIX:
    default:
        break;
    }

    if (state.valid || diagnostics.has_fix)
    {
        return state.has_alt ? GnssStatus::FIX3D : GnssStatus::FIX2D;
    }
    return GnssStatus::NOFIX;
}

GnssStatus make_ui_status(const gps::GnssStatus& status,
                          const gps::GpsState& state,
                          const gps::GpsDiagnosticsSnapshot& diagnostics,
                          int ui_count,
                          int used_count)
{
    GnssStatus ui_status{};
    const int snapshot_in_view = status.sats_in_view > 0
                                     ? static_cast<int>(status.sats_in_view)
                                     : ui_count;
    const int diagnostic_in_view = diagnostics.sats_in_view > 0
                                       ? static_cast<int>(diagnostics.sats_in_view)
                                       : static_cast<int>(state.satellites);
    const int snapshot_in_use = status.sats_in_use > 0
                                    ? static_cast<int>(status.sats_in_use)
                                    : used_count;
    const int diagnostic_in_use = diagnostics.sats_in_use > 0
                                      ? static_cast<int>(diagnostics.sats_in_use)
                                      : static_cast<int>(state.satellites);

    ui_status.sats_in_view = snapshot_in_view > 0 ? snapshot_in_view : diagnostic_in_view;
    ui_status.sats_in_use = snapshot_in_use > 0 ? snapshot_in_use : diagnostic_in_use;
    ui_status.hdop = status.hdop;
    ui_status.fix = map_fix_status(status.fix, state, diagnostics);
    return ui_status;
}

void refresh_gnss_data()
{
    gps::GnssSatInfo sats[gps::kMaxGnssSats]{};
    size_t count = 0;
    gps::GnssStatus status{};
    const bool has_satellite_snapshot =
        platform::ui::gps::get_gnss_snapshot(sats, gps::kMaxGnssSats, &count, &status);
    const auto diagnostics = platform::ui::gps::diagnostics();
    const auto state = platform::ui::gps::get_data();

    SatInfo ui_sats[kMaxSats]{};
    int ui_count = 0;
    int used_count = 0;
    if (has_satellite_snapshot)
    {
        for (size_t i = 0; i < count && ui_count < kMaxSats; ++i)
        {
            SatInfo sat{};
            sat.id = static_cast<int>(sats[i].id);
            sat.sys = map_sys(sats[i].sys);
            sat.azimuth = static_cast<float>(sats[i].azimuth);
            sat.elevation = static_cast<float>(sats[i].elevation);
            sat.snr = static_cast<int>(sats[i].snr);
            sat.used = sats[i].used;
            if (sat.used)
            {
                used_count++;
            }
            sat.snr_state = map_snr_state(sat.snr, sat.used);
            ui_sats[ui_count++] = sat;
        }
        ui_gnss_skyplot_set_sats(ui_sats, ui_count);
    }
    else
    {
        ui_gnss_skyplot_set_sats(nullptr, 0);
    }

    set_empty_state_message(empty_state_message(diagnostics, state, has_satellite_snapshot, ui_count));
    ui_gnss_skyplot_set_status(make_ui_status(status, state, diagnostics, ui_count, used_count));
}

void refresh_timer_cb(lv_timer_t* timer)
{
    (void)timer;
    if (!s_ui.root)
    {
        return;
    }
    ui_update_top_bar_battery(s_ui.top_bar);
    refresh_gnss_data();
}
} // namespace

lv_obj_t* ui_gnss_skyplot_create(lv_obj_t* parent)
{
    if (!parent || !ensure_page_state())
    {
        return nullptr;
    }

    s_ui = {};
    s_layout = {};
    lv_obj_update_layout(parent);

    lv_coord_t parent_w = lv_obj_get_width(parent);
    lv_coord_t parent_h = lv_obj_get_height(parent);
    const auto& profile = ::ui::page_profile::current();
    const lv_coord_t top_bar_h = profile.top_bar_height;
    s_layout = resolve_layout(parent_w,
#if defined(TRAIL_MATE_DISABLE_DASHBOARD_WIDGETS)
                              parent_h - ::ui::components::bottom_bar::kHeight,
#else
                              parent_h,
#endif
                              top_bar_h);
    s_ui.compact_layout = s_layout.compact_layout;

    const lv_coord_t screen_w = s_layout.screen_w;
    const lv_coord_t screen_h = s_layout.screen_h;
    const auto plan = ::ui::skin::layout(::ui::skin::Route::SkyPlot);
#if defined(TRAIL_MATE_THEME_RUNTIME)
    s_page_state->interaction = ::ui::skin::design() ? plan.interaction() : 0;
    s_page_state->cursor = 0;
#endif
    if (!plan.native())
    {
        if (s_ui.compact_layout)
        {
            // The satellite list is a dismissible overlay on small displays.
            const auto margin = std::min<lv_coord_t>(plan.gap(), std::max<lv_coord_t>(0, screen_w - s_layout.status_panel_w));
            s_layout.status_panel_x = plan.reverse() ? margin : screen_w - margin - s_layout.status_panel_w;
        }
        else if (s_layout.status_panel_y != s_layout.sky_panel_y)
        {
            const auto start = s_layout.sky_panel_y;
            s_layout.sky_panel_y = start + (plan.reverse() ? s_layout.status_panel_h + plan.gap() : 0);
            s_layout.status_panel_y = start + (plan.reverse() ? 0 : s_layout.sky_panel_h + plan.gap());
        }
        else
        {
            const auto start = (screen_w - s_layout.sky_panel_w - s_layout.status_panel_w - plan.gap()) / 2;
            s_layout.sky_panel_x = start + (plan.reverse() ? s_layout.status_panel_w + plan.gap() : 0);
            s_layout.status_panel_x = start + (plan.reverse() ? 0 : s_layout.sky_panel_w + plan.gap());
        }
    }

    s_ui.root = lv_obj_create(parent);
    lv_obj_set_size(s_ui.root, screen_w, screen_h);
#if defined(TRAIL_MATE_DISABLE_DASHBOARD_WIDGETS)
    lv_obj_set_height(s_ui.root, parent_h);
#endif
    lv_obj_set_style_bg_color(s_ui.root, lv_color_hex(kColorWarmBg), 0);
    lv_obj_set_style_bg_opa(s_ui.root, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_ui.root, 0, 0);
    lv_obj_set_style_pad_all(s_ui.root, 0, 0);
    lv_obj_set_style_radius(s_ui.root, s_layout.root_radius, 0);
    lv_obj_clear_flag(s_ui.root, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_ui.root, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_ui.root, root_key_event_cb, LV_EVENT_KEY, nullptr);

    s_ui.header = lv_obj_create(s_ui.root);
    lv_obj_set_pos(s_ui.header, 0, 0);
    lv_obj_set_size(s_ui.header, screen_w, top_bar_h);
    lv_obj_set_style_bg_opa(s_ui.header, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_ui.header, 0, 0);
    lv_obj_set_style_pad_all(s_ui.header, 0, 0);
    lv_obj_clear_flag(s_ui.header, LV_OBJ_FLAG_SCROLLABLE);

    ::ui::widgets::TopBarConfig cfg;
    cfg.height = top_bar_h;
    ::ui::widgets::top_bar_init(s_ui.top_bar, s_ui.header, cfg);
    if (s_ui.top_bar.title_label)
    {
        lv_label_set_recolor(s_ui.top_bar.title_label, true);
        lv_label_set_long_mode(s_ui.top_bar.title_label, LV_LABEL_LONG_CLIP);
        lv_obj_set_style_text_font(s_ui.top_bar.title_label, s_layout.top_bar_title_font, 0);
    }

    char title_buf[96];
    snprintf(title_buf,
             sizeof(title_buf),
             "#%06lX USE: --/--#|#%06lX HDOP: --#|#%06lX FIX: --#",
             static_cast<unsigned long>(kColorText),
             static_cast<unsigned long>(kColorAmberDark),
             static_cast<unsigned long>(kColorTextDim));
    ::ui::widgets::top_bar_set_title(s_ui.top_bar, ::ui::skin::design() ? "USE: --/--|HDOP: --|FIX: --" : title_buf);
    ::ui::widgets::top_bar_set_back_callback(
        s_ui.top_bar,
        [](void*)
        {
#if defined(TRAIL_MATE_THEME_RUNTIME)
            if (s_page_state && s_page_state->interaction && s_ui.status_overlay_visible)
            {
                sky_view::toggle();
                return;
            }
#endif
            request_exit();
        },
        nullptr);
    ui_update_top_bar_battery(s_ui.top_bar);
    if (s_ui.top_bar.back_btn)
    {
        lv_obj_add_event_cb(s_ui.top_bar.back_btn, back_btn_key_event_cb, LV_EVENT_KEY, nullptr);
    }

#if defined(TRAIL_MATE_THEME_RUNTIME)
    if (s_page_state->interaction)
    {
        sky_view::create(top_bar_h, screen_w, screen_h);
        if (s_cached_status_valid) apply_status(s_cached_status);
#if defined(TRAIL_MATE_DISABLE_DASHBOARD_WIDGETS)
        auto* footer = ::ui::components::bottom_bar::create(s_ui.root);
        lv_obj_align(footer, LV_ALIGN_BOTTOM_MID, 0, 0);
#endif
        return s_ui.root;
    }
#endif
    s_ui.panel_sky = lv_obj_create(s_ui.root);
    lv_obj_set_pos(s_ui.panel_sky, s_layout.sky_panel_x, s_layout.sky_panel_y);
    lv_obj_set_size(s_ui.panel_sky, s_layout.sky_panel_w, s_layout.sky_panel_h);
    apply_common_container_style(s_ui.panel_sky,
                                 lv_color_hex(kColorPanelBg),
                                 lv_color_hex(kColorAmberDark),
                                 s_layout.panel_radius,
                                 s_layout.panel_border_width);

    s_ui.sky_area = lv_obj_create(s_ui.panel_sky);
    lv_obj_set_pos(s_ui.sky_area, s_layout.sky_area_x, s_layout.sky_area_y);
    lv_obj_set_size(s_ui.sky_area, s_layout.sky_area_size, s_layout.sky_area_size);
    lv_obj_set_style_bg_opa(s_ui.sky_area, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_ui.sky_area, 0, 0);
    lv_obj_set_style_pad_all(s_ui.sky_area, 0, 0);
    lv_obj_clear_flag(s_ui.sky_area, LV_OBJ_FLAG_SCROLLABLE);

    const int center_x = s_layout.sky_area_x + s_layout.sky_center;
    const int center_y = s_layout.sky_area_y + s_layout.sky_center;

    lv_obj_t* outer_ring = create_ring(s_ui.panel_sky, s_layout.sky_radius, s_layout.outer_ring_border_width);
    lv_obj_set_pos(outer_ring, center_x - s_layout.sky_radius, center_y - s_layout.sky_radius);
    lv_obj_move_background(outer_ring);

    lv_obj_t* mid_ring = create_ring(s_ui.panel_sky, s_layout.sky_radius60, s_layout.inner_ring_border_width);
    lv_obj_set_pos(mid_ring, center_x - s_layout.sky_radius60, center_y - s_layout.sky_radius60);
    lv_obj_move_background(mid_ring);

    lv_obj_t* inner_ring = create_ring(s_ui.panel_sky, s_layout.sky_radius30, s_layout.inner_ring_border_width);
    lv_obj_set_pos(inner_ring, center_x - s_layout.sky_radius30, center_y - s_layout.sky_radius30);
    lv_obj_move_background(inner_ring);

    s_ui.ns_points[0] = {static_cast<lv_value_precise_t>(center_x), static_cast<lv_value_precise_t>(center_y - s_layout.sky_radius)};
    s_ui.ns_points[1] = {static_cast<lv_value_precise_t>(center_x), static_cast<lv_value_precise_t>(center_y + s_layout.sky_radius)};
    lv_obj_t* ns_line = create_axis_line(s_ui.panel_sky, s_ui.ns_points, 2);
    lv_obj_set_pos(ns_line, 0, 0);
    lv_obj_move_background(ns_line);

    s_ui.ew_points[0] = {static_cast<lv_value_precise_t>(center_x - s_layout.sky_radius), static_cast<lv_value_precise_t>(center_y)};
    s_ui.ew_points[1] = {static_cast<lv_value_precise_t>(center_x + s_layout.sky_radius), static_cast<lv_value_precise_t>(center_y)};
    lv_obj_t* ew_line = create_axis_line(s_ui.panel_sky, s_ui.ew_points, 2);
    lv_obj_set_pos(ew_line, 0, 0);
    lv_obj_move_background(ew_line);

    lv_obj_t* center_dot = lv_obj_create(s_ui.panel_sky);
    lv_obj_set_size(center_dot, s_layout.center_dot_size, s_layout.center_dot_size);
    lv_obj_set_pos(center_dot,
                   center_x - (s_layout.center_dot_size / 2),
                   center_y - (s_layout.center_dot_size / 2));
    lv_obj_set_style_bg_color(center_dot, lv_color_hex(kColorLine), 0);
    lv_obj_set_style_bg_opa(center_dot, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(center_dot, 0, 0);
    lv_obj_set_style_radius(center_dot, s_layout.center_dot_radius, 0);
    lv_obj_clear_flag(center_dot, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_move_background(center_dot);

    s_ui.label_n = lv_label_create(s_ui.panel_sky);
    lv_label_set_text(s_ui.label_n, "N");
    lv_obj_set_style_text_color(s_ui.label_n, lv_color_hex(kColorText), 0);
    lv_obj_set_style_text_font(s_ui.label_n, s_layout.compass_font, 0);
    place_label_center_x(s_ui.label_n, center_x, s_layout.label_n_top);

    s_ui.label_e = lv_label_create(s_ui.panel_sky);
    lv_label_set_text(s_ui.label_e, "E");
    lv_obj_set_style_text_color(s_ui.label_e, lv_color_hex(kColorText), 0);
    lv_obj_set_style_text_font(s_ui.label_e, s_layout.compass_font, 0);
    lv_obj_set_pos(s_ui.label_e,
                   s_layout.sky_area_x + s_layout.sky_area_size + s_layout.label_e_gap,
                   s_layout.sky_area_y + s_layout.sky_center - s_layout.label_e_y_adjust);

    s_ui.label_w = lv_label_create(s_ui.panel_sky);
    lv_label_set_text(s_ui.label_w, "W");
    lv_obj_set_style_text_color(s_ui.label_w, lv_color_hex(kColorText), 0);
    lv_obj_set_style_text_font(s_ui.label_w, s_layout.compass_font, 0);
    lv_obj_set_pos(s_ui.label_w,
                   s_layout.label_w_x,
                   s_layout.sky_area_y + s_layout.sky_center - s_layout.label_w_y_adjust);

    s_ui.label_90 = lv_label_create(s_ui.panel_sky);
    ::ui::i18n::set_label_text_raw(s_ui.label_90, u8"90°");
    lv_obj_set_style_text_color(s_ui.label_90, lv_color_hex(kColorTextDim), 0);
    lv_obj_set_style_text_font(s_ui.label_90, s_layout.ring_label_font, 0);
    place_label_diagonal_1030(s_ui.label_90, center_x, center_y, s_layout.sky_radius);

    s_ui.label_60 = lv_label_create(s_ui.panel_sky);
    ::ui::i18n::set_label_text_raw(s_ui.label_60, u8"60°");
    lv_obj_set_style_text_color(s_ui.label_60, lv_color_hex(kColorTextDim), 0);
    lv_obj_set_style_text_font(s_ui.label_60, s_layout.ring_label_font, 0);
    place_label_diagonal_1030(s_ui.label_60, center_x, center_y, s_layout.sky_radius60);

    s_ui.label_30 = lv_label_create(s_ui.panel_sky);
    ::ui::i18n::set_label_text_raw(s_ui.label_30, u8"30°");
    lv_obj_set_style_text_color(s_ui.label_30, lv_color_hex(kColorTextDim), 0);
    lv_obj_set_style_text_font(s_ui.label_30, s_layout.ring_label_font, 0);
    place_label_diagonal_1030(s_ui.label_30, center_x, center_y, s_layout.sky_radius30);

    s_ui.label_horizon = lv_label_create(s_ui.panel_sky);
    ::ui::i18n::set_label_text(s_ui.label_horizon, u8"0° Horizon");
    lv_obj_set_style_text_color(s_ui.label_horizon, lv_color_hex(kColorTextDim), 0);
    ::ui::fonts::apply_localized_font(
        s_ui.label_horizon, lv_label_get_text(s_ui.label_horizon), s_layout.horizon_font);
    place_label_center(s_ui.label_horizon, center_x, s_layout.sky_area_y + s_layout.sky_center + s_layout.horizon_offset_y);

    struct LegendSys
    {
        const char* text;
        SatInfo::Sys system;
    };
    const LegendSys sys_legend[] = {
        {"GPS", SatInfo::GPS},
        {"GLONASS", SatInfo::GLN},
        {"Galileo", SatInfo::GAL},
        {"BeiDou", SatInfo::BD},
    };
    for (int i = 0; i < 4; ++i)
    {
        const int x = s_layout.legend_sys_x;
        const int y = s_layout.legend_sys_y + i * s_layout.legend_sys_row;
        lv_obj_t* block = lv_obj_create(s_ui.panel_sky);
        lv_obj_set_pos(block, x, y + s_layout.legend_block_y_offset);
        lv_obj_set_size(block, s_layout.legend_block_size, s_layout.legend_block_size);
        ::ui::skin::mark_data_color(block);
        lv_obj_set_style_bg_color(block, sys_color(sys_legend[i].system), 0);
        lv_obj_set_style_bg_opa(block, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(block, 0, 0);
        lv_obj_set_style_radius(block, s_layout.legend_block_radius, 0);
        lv_obj_clear_flag(block, LV_OBJ_FLAG_SCROLLABLE);

        lv_obj_t* label = lv_label_create(s_ui.panel_sky);
        lv_label_set_text(label, sys_legend[i].text);
        lv_obj_set_style_text_color(label, lv_color_hex(kColorText), 0);
        lv_obj_set_style_text_font(label, s_layout.legend_font, 0);
        lv_obj_set_pos(label, x + s_layout.legend_label_x_offset, y);
    }

    struct LegendSnr
    {
        const char* text;
        SatInfo::SNRState state;
    };
    const LegendSnr snr_legend[] = {
        {"SNR Good", SatInfo::GOOD},
        {"SNR Weak", SatInfo::WEAK},
        {"Not Used", SatInfo::NOT_USED},
        {"In View", SatInfo::IN_VIEW},
    };
    for (int i = 0; i < 4; ++i)
    {
        const int x = s_layout.legend_snr_x;
        const int y = s_layout.legend_snr_y + i * s_layout.legend_snr_row;
        lv_obj_t* dot = lv_obj_create(s_ui.panel_sky);
        lv_obj_set_pos(dot, x, y + s_layout.legend_block_y_offset);
        lv_obj_set_size(dot, s_layout.legend_block_size, s_layout.legend_block_size);
        ::ui::skin::mark_data_color(dot);
        lv_obj_set_style_bg_color(dot, snr_color(snr_legend[i].state), 0);
        lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(dot, 0, 0);
        lv_obj_set_style_radius(dot, s_layout.legend_block_size / 2, 0);
        lv_obj_clear_flag(dot, LV_OBJ_FLAG_SCROLLABLE);

        lv_obj_t* label = lv_label_create(s_ui.panel_sky);
        ::ui::i18n::set_label_text(label, snr_legend[i].text);
        lv_obj_set_style_text_color(label, lv_color_hex(kColorTextDim), 0);
        ::ui::fonts::apply_localized_font(label, lv_label_get_text(label), s_layout.legend_font);
        lv_obj_set_pos(label, x + s_layout.legend_label_x_offset, y);
    }

    s_ui.panel_status = lv_obj_create(s_ui.root);
    lv_obj_set_pos(s_ui.panel_status, s_layout.status_panel_x, s_layout.status_panel_y);
    lv_obj_set_size(s_ui.panel_status, s_layout.status_panel_w, s_layout.status_panel_h);
    apply_common_container_style(s_ui.panel_status,
                                 lv_color_hex(kColorPanelBg),
                                 lv_color_hex(kColorAmberDark),
                                 s_layout.panel_radius,
                                 s_layout.panel_border_width);

    s_ui.status_header = lv_obj_create(s_ui.panel_status);
    lv_obj_set_pos(s_ui.status_header, 0, 0);
    lv_obj_set_size(s_ui.status_header, s_layout.status_panel_w, s_layout.status_header_h);
    lv_obj_set_style_bg_color(s_ui.status_header, lv_color_hex(kColorAmber), 0);
    lv_obj_set_style_bg_opa(s_ui.status_header, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_ui.status_header, 0, 0);
    lv_obj_set_style_radius(s_ui.status_header, s_layout.panel_radius, 0);
    lv_obj_set_style_pad_all(s_ui.status_header, 0, 0);
    lv_obj_clear_flag(s_ui.status_header, LV_OBJ_FLAG_SCROLLABLE);

    s_ui.status_header_label = lv_label_create(s_ui.status_header);
    ::ui::i18n::set_label_text(s_ui.status_header_label, "SATELLITE STATUS");
    lv_obj_set_style_text_color(s_ui.status_header_label, lv_color_hex(0x2A1A05), 0);
    ::ui::fonts::apply_localized_font(
        s_ui.status_header_label, lv_label_get_text(s_ui.status_header_label), s_layout.status_header_font);
    lv_obj_center(s_ui.status_header_label);

    s_ui.table_header = lv_obj_create(s_ui.panel_status);
    lv_obj_set_pos(s_ui.table_header, 0, s_layout.table_header_y);
    lv_obj_set_size(s_ui.table_header, s_layout.status_panel_w, s_layout.table_header_h);
    lv_obj_set_style_bg_color(s_ui.table_header, lv_color_hex(0xF2D9A5), 0);
    lv_obj_set_style_bg_opa(s_ui.table_header, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_ui.table_header, 0, 0);
    lv_obj_set_style_pad_all(s_ui.table_header, 0, 0);
    lv_obj_clear_flag(s_ui.table_header, LV_OBJ_FLAG_SCROLLABLE);

    const char* header_texts[5] = {"ID", "SYS", "ELEV", "SNR", "USE"};
    const int* col_w = s_layout.table_col_w;
    int col_x = 0;
    for (int i = 0; i < 5; ++i)
    {
        s_ui.table_header_cells[i] = lv_label_create(s_ui.table_header);
        ::ui::i18n::set_label_text(s_ui.table_header_cells[i], header_texts[i]);
        lv_label_set_long_mode(s_ui.table_header_cells[i], LV_LABEL_LONG_CLIP);
        lv_obj_set_style_text_color(s_ui.table_header_cells[i], lv_color_hex(kColorTextDim), 0);
        ::ui::fonts::apply_localized_font(
            s_ui.table_header_cells[i], lv_label_get_text(s_ui.table_header_cells[i]), s_layout.table_header_font);
        lv_obj_set_size(s_ui.table_header_cells[i], col_w[i], s_layout.table_header_h);
        lv_obj_set_style_text_align(s_ui.table_header_cells[i], LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_pos(s_ui.table_header_cells[i], col_x, 0);
        col_x += col_w[i];
    }

    for (int row = 0; row < kTableRows; ++row)
    {
        TableRow& r = s_ui.table_rows[row];
        r.row = lv_obj_create(s_ui.panel_status);
        lv_obj_set_pos(r.row, 0, s_layout.table_row_start_y + row * s_layout.table_row_step);
        lv_obj_set_size(r.row, s_layout.status_panel_w, s_layout.table_row_h);
        lv_obj_set_style_bg_opa(r.row, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(r.row, 1, 0);
        lv_obj_set_style_border_color(r.row, lv_color_hex(kColorLine), 0);
        lv_obj_set_style_border_side(r.row, LV_BORDER_SIDE_BOTTOM, 0);
        lv_obj_set_style_pad_all(r.row, 0, 0);
        lv_obj_clear_flag(r.row, LV_OBJ_FLAG_SCROLLABLE);

        col_x = 0;
        for (int i = 0; i < 5; ++i)
        {
            r.cells[i] = lv_label_create(r.row);
            if (i == 1) ::ui::skin::mark_data_color(r.cells[i]);
            lv_label_set_text(r.cells[i], "");
            lv_label_set_long_mode(r.cells[i], LV_LABEL_LONG_CLIP);
            lv_obj_set_style_text_color(r.cells[i], lv_color_hex(kColorText), 0);
            lv_obj_set_style_text_font(r.cells[i], s_layout.table_row_font, 0);
            lv_obj_set_size(r.cells[i], col_w[i], s_layout.table_row_h);
            lv_obj_set_style_text_align(r.cells[i], LV_TEXT_ALIGN_CENTER, 0);
            lv_obj_set_pos(r.cells[i], col_x, 0);
            col_x += col_w[i];
        }
    }

    s_ui.empty_state_label = lv_label_create(s_ui.panel_status);
    lv_obj_set_size(s_ui.empty_state_label,
                    s_layout.status_panel_w - 20,
                    std::max<lv_coord_t>(s_layout.table_row_h * 2, 24));
    lv_obj_set_pos(s_ui.empty_state_label,
                   10,
                   s_layout.table_row_start_y + s_layout.table_row_step);
    lv_label_set_long_mode(s_ui.empty_state_label, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(s_ui.empty_state_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(s_ui.empty_state_label, lv_color_hex(kColorTextDim), 0);
    lv_obj_set_style_text_font(s_ui.empty_state_label, s_layout.table_row_font, 0);
    lv_obj_add_flag(s_ui.empty_state_label, LV_OBJ_FLAG_HIDDEN);

    apply_cached_sats();
    if (s_cached_status_valid)
    {
        apply_status(s_cached_status);
    }

    if (s_ui.compact_layout)
    {
        s_ui.status_toggle_btn = lv_btn_create(s_ui.root);
        lv_obj_set_size(s_ui.status_toggle_btn, s_layout.status_toggle_btn_w, s_layout.status_toggle_btn_h);
        lv_obj_set_pos(s_ui.status_toggle_btn,
                       plan.reverse() ? plan.gap() : screen_w - s_layout.status_toggle_btn_w - s_layout.status_panel_right_margin,
                       screen_h - s_layout.status_toggle_btn_h - s_layout.status_toggle_btn_bottom_margin);
        lv_obj_set_style_bg_color(s_ui.status_toggle_btn, lv_color_hex(kColorAmber), 0);
        lv_obj_set_style_bg_opa(s_ui.status_toggle_btn, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(s_ui.status_toggle_btn, 1, 0);
        lv_obj_set_style_border_color(s_ui.status_toggle_btn, lv_color_hex(kColorAmberDark), 0);
        lv_obj_set_style_radius(s_ui.status_toggle_btn, s_layout.status_toggle_btn_radius, 0);
        lv_obj_set_style_pad_all(s_ui.status_toggle_btn, 0, 0);
        lv_obj_clear_flag(s_ui.status_toggle_btn, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_event_cb(s_ui.status_toggle_btn, on_status_toggle_clicked, LV_EVENT_CLICKED, nullptr);

        s_ui.status_toggle_label = lv_label_create(s_ui.status_toggle_btn);
        lv_obj_set_style_text_color(s_ui.status_toggle_label, lv_color_hex(0x2A1A05), 0);
        lv_obj_set_style_text_font(s_ui.status_toggle_label, s_layout.status_toggle_font, 0);

        set_status_overlay_visible(false);
    }

#if defined(TRAIL_MATE_DISABLE_DASHBOARD_WIDGETS)
    auto* footer = ::ui::components::bottom_bar::create(s_ui.root);
    lv_obj_align(footer, LV_ALIGN_BOTTOM_MID, 0, 0);
#endif
    return s_ui.root;
}

void ui_gnss_skyplot_set_sats(const SatInfo* sats, int count)
{
    if (!ensure_page_state())
    {
        return;
    }

    if (count < 0)
    {
        count = 0;
    }
    if (!sats || count == 0)
    {
        s_page_state->cursor = 0;
        s_cached_sat_count = 0;
        if (s_ui.root)
        {
            if (s_page_state->interaction) set_empty_state_message("No fix yet");
            apply_cached_sats();
        }
        return;
    }
    count = std::min(count, kMaxSats);
    if (s_page_state->interaction && s_cached_sat_count)
    {
        const auto& target = s_cached_sats[s_page_state->cursor];
        s_page_state->cursor = 0;
        for (int i = 0; i < count; ++i)
        {
            if (sats[i].sys == target.sys && sats[i].id == target.id)
            {
                s_page_state->cursor = i;
                break;
            }
        }
    }
    s_cached_sat_count = count;
    std::memcpy(s_cached_sats, sats, sizeof(SatInfo) * count);
    if (s_ui.root)
    {
        if (s_page_state->interaction) set_empty_state_message(nullptr);
        apply_cached_sats();
    }
}

void ui_gnss_skyplot_set_status(GnssStatus st)
{
    if (!ensure_page_state())
    {
        return;
    }

    s_cached_status = st;
    s_cached_status_valid = true;
    if (s_ui.root)
    {
        apply_status(st);
    }
}

void ui_gnss_skyplot_enter(lv_obj_t* parent)
{
    if (!ensure_page_state())
    {
        return;
    }

    if (s_ui.root)
    {
        ui_gnss_skyplot_exit(parent);
    }

    lv_group_t* prev_group = lv_group_get_default();
    set_default_group(nullptr);

    if (!ui_gnss_skyplot_create(parent))
    {
        set_default_group(prev_group);
        return;
    }

    refresh_gnss_data();
    if (!s_refresh_timer)
    {
        s_refresh_timer = lv_timer_create(refresh_timer_cb, 1000, nullptr);
    }

    if (app_g && s_ui.top_bar.back_btn)
    {
        lv_group_remove_all_objs(app_g);
        auto* primary = s_page_state->interaction ? s_ui.panel_sky : s_ui.top_bar.back_btn;
        lv_group_add_obj(app_g, primary);
        if (s_ui.status_toggle_btn)
        {
            lv_group_add_obj(app_g, s_ui.status_toggle_btn);
        }
        lv_group_focus_obj(primary);
        set_default_group(app_g);
        lv_group_set_editing(app_g, s_page_state->interaction != 0);
    }
    else
    {
        set_default_group(prev_group);
    }
}

void ui_gnss_skyplot_exit(lv_obj_t* parent)
{
    (void)parent;
    if (s_refresh_timer)
    {
        lv_timer_del(s_refresh_timer);
        s_refresh_timer = nullptr;
    }
    if (!s_page_state)
    {
        return;
    }
    if (s_ui.root)
    {
        lv_obj_del(s_ui.root);
    }
    s_ui = {};
    s_layout = {};
    release_page_state();
}

namespace gnss::ui::runtime
{

bool is_available()
{
    return platform::ui::device::gps_supported();
}

void enter(const shell::Host* host, lv_obj_t* parent)
{
    s_host = host;
    if (!s_gps_power_lease_active)
    {
        platform::ui::gps::acquire_power_lease("lvgl-skyplot");
        s_gps_power_lease_active = true;
    }
    ui_gnss_skyplot_enter(parent);
}

void exit(lv_obj_t* parent)
{
    ui_gnss_skyplot_exit(parent);
    s_host = nullptr;
    if (s_gps_power_lease_active)
    {
        platform::ui::gps::release_power_lease("lvgl-skyplot");
        s_gps_power_lease_active = false;
    }
}

} // namespace gnss::ui::runtime
