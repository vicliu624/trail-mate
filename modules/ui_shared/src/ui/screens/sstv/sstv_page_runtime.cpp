#include "ui/screens/sstv/sstv_page_runtime.h"

#if defined(ARDUINO) || defined(ESP_PLATFORM) || defined(TRAIL_MATE_PLATFORM_LINUX)

#include "platform/ui/device_runtime.h"
#include "platform/ui/screen_runtime.h"
#include "platform/ui/sstv_runtime.h"
#include "ui/app_runtime.h"
#include "ui/localization.h"
#include "ui/page/page_profile.h"
#include "ui/runtime/ui_feedback.h"
#include "ui/theme/data_color.h"
#include "ui/theme/layout.h"
#include "ui/ui_common.h"
#include "ui/widgets/top_bar.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

#include "../walkie_talkie/radio_readouts.h"

#if !defined(LV_FONT_MONTSERRAT_12) || !LV_FONT_MONTSERRAT_12
#define lv_font_montserrat_12 lv_font_montserrat_14
#endif
#if !defined(LV_FONT_MONTSERRAT_16) || !LV_FONT_MONTSERRAT_16
#define lv_font_montserrat_16 lv_font_montserrat_14
#endif

namespace
{
const sstv_page::ui::shell::Host* s_host = nullptr;

void request_exit()
{
    if (s_host)
    {
        ::ui::page::request_exit(s_host);
        return;
    }
    ui_request_exit_to_menu();
}

constexpr lv_coord_t kScreenW = 480;
constexpr lv_coord_t kMainHeight = 192;

lv_coord_t top_bar_height()
{
    const auto& profile = ::ui::page_profile::current();
    return profile.top_bar_height > 0 ? profile.top_bar_height
                                      : static_cast<lv_coord_t>(::ui::widgets::kTopBarHeight);
}

lv_coord_t screen_height()
{
    return top_bar_height() + kMainHeight;
}
constexpr lv_coord_t kPadding = 8;

constexpr lv_coord_t kImgW = 288;
constexpr lv_coord_t kImgH = 192;
constexpr lv_coord_t kImgX = kPadding;
constexpr lv_coord_t kImgY = 0;

constexpr lv_coord_t kInfoX = kImgX + kImgW + kPadding;
constexpr lv_coord_t kInfoW = 168;
constexpr lv_coord_t kInfoH = 192;
constexpr lv_coord_t kInfoTextW = 140;

constexpr lv_coord_t kProgressH = 8;
constexpr lv_coord_t kProgressY = kMainHeight - 14;
constexpr lv_coord_t kProgressW = kInfoW;

constexpr lv_coord_t kMeterX = 136;
constexpr lv_coord_t kMeterY = 34;
constexpr lv_coord_t kMeterW = 32;
constexpr lv_coord_t kMeterH = 120;
constexpr lv_coord_t kMeterSegH = 8;
constexpr lv_coord_t kMeterSegGap = 2;
constexpr int kMeterSegments = 12;
constexpr uint32_t kColorWarmBg = 0xF6E6C6;
constexpr uint32_t kColorAccent = 0xEBA341;
constexpr uint32_t kColorPanelBg = 0xFAF0D8;
constexpr uint32_t kColorLine = 0xE7C98F;
constexpr uint32_t kColorText = 0x6B4A1E;
constexpr uint32_t kColorTextDim = 0x8A6A3A;
constexpr uint32_t kColorOk = 0x3E7D3E;
constexpr uint32_t kColorWarn = 0xB94A2C;
constexpr uint32_t kColorGray = 0x6E6E6E;
constexpr uint32_t kColorMeterMid = 0xC18B2C;

struct SstvUi
{
    lv_obj_t* root = nullptr;
    ui::widgets::TopBar top_bar = {};
    lv_obj_t* img_box = nullptr;
    lv_obj_t* img = nullptr;
    lv_obj_t* img_placeholder = nullptr;
    lv_obj_t* info_area = nullptr;
    lv_obj_t* label_state_sub = nullptr;
    lv_obj_t* label_mode = nullptr;
    lv_obj_t* label_ready = nullptr;
    lv_obj_t* progress = nullptr;
    lv_obj_t* meter_box = nullptr;
    lv_obj_t* meter_segments[kMeterSegments] = {};
    lv_obj_t* btn_rx = nullptr;
    lv_obj_t* btn_rx_label = nullptr;
};

struct SstvLayout
{
    bool large_touch = false;
    lv_coord_t screen_w = kScreenW;
    lv_coord_t screen_h = 0;
    lv_coord_t main_h = kMainHeight;

    lv_coord_t img_x = kImgX;
    lv_coord_t img_y = kImgY;
    lv_coord_t img_w = kImgW;
    lv_coord_t img_h = kImgH;

    lv_coord_t info_x = kInfoX;
    lv_coord_t info_y = kImgY;
    lv_coord_t info_w = kInfoW;
    lv_coord_t info_h = kInfoH;
    lv_coord_t info_text_w = kInfoTextW;

    lv_coord_t state_y = 6;
    lv_coord_t mode_y = 56;
    lv_coord_t ready_y = 128;
    lv_coord_t btn_x = 0;
    lv_coord_t btn_y = 150;
    lv_coord_t btn_w = 72;
    lv_coord_t btn_h = 22;

    lv_coord_t progress_x = kInfoX;
    lv_coord_t progress_y = kProgressY;
    lv_coord_t progress_w = kProgressW;
    lv_coord_t progress_h = kProgressH;

    lv_coord_t meter_x = kMeterX;
    lv_coord_t meter_y = kMeterY;
    lv_coord_t meter_w = kMeterW;
    lv_coord_t meter_h = kMeterH;
    lv_coord_t meter_seg_h = kMeterSegH;
    lv_coord_t meter_seg_gap = kMeterSegGap;
};

SstvUi s_ui;
SstvLayout s_layout;
lv_timer_t* s_refresh_timer = nullptr;
int s_last_meter_active = -1;
platform::ui::sstv::State s_last_state = platform::ui::sstv::State::Idle;
uint16_t s_last_line = 0;
char s_last_mode[24] = "";
lv_image_dsc_t s_frame_dsc = {};
bool s_frame_ready = false;

SstvLayout make_classic_layout()
{
    SstvLayout layout{};
    layout.screen_h = screen_height();
    return layout;
}

SstvLayout make_large_touch_layout(lv_coord_t parent_w, lv_coord_t parent_h)
{
    SstvLayout layout{};
    layout.large_touch = true;
    layout.screen_w = parent_w > 0 ? parent_w : 1168;
    layout.screen_h = parent_h > 0 ? parent_h : 540;

    const lv_coord_t top_h = top_bar_height();
    const bool landscape = layout.screen_w >= layout.screen_h;
    const lv_coord_t margin = 14;
    const lv_coord_t gap = 14;
    layout.main_h = std::max<lv_coord_t>(360, layout.screen_h - top_h);

    if (landscape)
    {
        layout.info_w = std::min<lv_coord_t>(380, std::max<lv_coord_t>(320, layout.screen_w / 3));
        layout.img_x = margin;
        layout.img_y = margin;
        layout.img_w = layout.screen_w - (margin * 2) - gap - layout.info_w;
        layout.img_h = layout.main_h - (margin * 2);
        layout.info_x = layout.img_x + layout.img_w + gap;
        layout.info_y = margin;
        layout.info_h = layout.img_h;
    }
    else
    {
        layout.img_x = margin;
        layout.img_y = margin;
        layout.img_w = layout.screen_w - (margin * 2);
        layout.img_h = std::max<lv_coord_t>(420, (layout.main_h * 62) / 100);
        layout.info_x = margin;
        layout.info_y = layout.img_y + layout.img_h + gap;
        layout.info_w = layout.img_w;
        layout.info_h = std::max<lv_coord_t>(300, layout.main_h - layout.info_y - margin);
    }

    layout.info_text_w = layout.info_w - 86;
    if (layout.info_text_w < 180)
    {
        layout.info_text_w = layout.info_w - 28;
    }

    layout.state_y = 10;
    layout.mode_y = 76;
    layout.ready_y = 152;
    layout.btn_x = 0;
    layout.btn_w = std::min<lv_coord_t>(160, std::max<lv_coord_t>(118, layout.info_w / 3));
    layout.btn_h = 50;
    layout.btn_y = layout.info_h - layout.btn_h - 18;

    layout.progress_x = layout.info_x;
    layout.progress_w = layout.info_w;
    layout.progress_h = 14;
    layout.progress_y = layout.info_y + layout.info_h - layout.progress_h - 8;

    layout.meter_w = 42;
    layout.meter_x = layout.info_w - layout.meter_w - 10;
    layout.meter_y = 54;
    layout.meter_h = std::max<lv_coord_t>(132, layout.info_h - 148);
    layout.meter_seg_gap = 3;
    layout.meter_seg_h =
        std::max<lv_coord_t>(6, (layout.meter_h - 4 - ((kMeterSegments - 1) * layout.meter_seg_gap)) / kMeterSegments);
    return layout;
}

SstvLayout resolve_layout(lv_obj_t* parent)
{
    if (parent)
    {
        lv_obj_update_layout(parent);
    }
    const lv_coord_t parent_w = parent ? lv_obj_get_width(parent) : 0;
    const lv_coord_t parent_h = parent ? lv_obj_get_height(parent) : 0;
    const lv_coord_t long_side = std::max(parent_w, parent_h);
    const lv_coord_t short_side = std::min(parent_w, parent_h);
    const bool large = ::ui::page_profile::current().large_touch_hitbox && long_side >= 900 && short_side >= 500;
    const auto plan = ::ui::skin::layout(::ui::skin::Route::Sstv);
    const auto height = parent_h - plan.gap();
    auto layout = large ? make_large_touch_layout(parent_w, height) : make_classic_layout();
    if (plan.native() || parent_w <= 0 || parent_h <= 0) return layout;

    layout.screen_w = parent_w;
    layout.screen_h = parent_h;
    layout.main_h = height - top_bar_height();
    if (!large)
    {
        const auto side = parent_w < kScreenW ? 3 : kPadding;
        layout.img_x = side;
        layout.img_w = parent_w - 3 * side - kInfoW;
        layout.img_h = layout.main_h;
        layout.info_x = layout.img_x + layout.img_w + side;
        layout.info_h = layout.main_h;
        layout.progress_x = layout.info_x;
        layout.progress_y = layout.main_h - 14;
        layout.btn_y = layout.progress_y - 6 - layout.btn_h;
        layout.ready_y = std::min(layout.ready_y, layout.btn_y - 22);
        layout.meter_h = std::min(layout.meter_h, layout.progress_y - layout.meter_y);
        layout.meter_seg_h = std::max<lv_coord_t>(
            1, (layout.meter_h - 4 - ((kMeterSegments - 1) * layout.meter_seg_gap)) / kMeterSegments);
    }
    return layout;
}

void ensure_frame_dsc();

void on_back(lv_event_t*)
{
    request_exit();
}

void root_key_event_cb(lv_event_t* e)
{
    uint32_t key = lv_event_get_key(e);
    if (key != LV_KEY_BACKSPACE && key != LV_KEY_ESC)
    {
        return;
    }
    on_back(nullptr);
}

#include "sstv_readouts.inc"

void update_battery_labels()
{
    if (!s_ui.top_bar.right_label)
    {
        return;
    }
    ui_update_top_bar_battery(s_ui.top_bar);
}

void update_rx_button_label()
{
    if (!s_ui.btn_rx_label)
    {
        return;
    }
    const auto* label = platform::ui::sstv::is_active() ? "STOP" : "RX";
    if (::ui::skin::layout(::ui::skin::Route::Sstv).interaction() == 3)
        radio::label_with_prefix(s_ui.btn_rx_label, "3", ::ui::i18n::tr(label));
    else
        ::ui::i18n::set_label_text(s_ui.btn_rx_label, label);
}

void on_rx_btn_clicked(lv_event_t*)
{
    if (platform::ui::sstv::is_active())
    {
        platform::ui::sstv::stop();
    }
    else
    {
        bool ok = platform::ui::sstv::start();
        if (!ok && s_ui.label_state_sub)
        {
            const char* err = platform::ui::sstv::last_error();
            ::ui::i18n::set_label_text(s_ui.label_state_sub, err ? err : "SSTV start failed");
        }
    }
    update_rx_button_label();
}

void on_rx_btn_key(lv_event_t* e)
{
    if (!e)
    {
        return;
    }
    uint32_t key = lv_event_get_key(e);
    if (key != LV_KEY_ENTER)
    {
        return;
    }
    on_rx_btn_clicked(nullptr);
}

void refresh_cb(lv_timer_t*)
{
    update_battery_labels();
    platform::ui::sstv::Status st = platform::ui::sstv::get_status();
    ui_sstv_set_audio_level(st.audio_level);

    const char* mode = platform::ui::sstv::mode_name();
    if (!mode || mode[0] == '\0' || strcmp(mode, "Unknown") == 0 ||
        st.state == platform::ui::sstv::State::Waiting)
    {
        mode = "Auto";
    }
    if (s_ui.label_mode && strcmp(mode, s_last_mode) != 0)
    {
        ui_sstv_set_mode(mode);
        snprintf(s_last_mode, sizeof(s_last_mode), "%s", mode);
    }

    if (st.state != s_last_state)
    {
        s_last_state = st.state;
        if (st.state == platform::ui::sstv::State::Waiting)
        {
            ui_sstv_set_state(SSTV_STATE_WAITING);
        }
        else if (st.state == platform::ui::sstv::State::Idle && ::ui::skin::layout(::ui::skin::Route::Sstv).interaction())
        {
            ui_sstv_set_state(SSTV_STATE_WAITING);
            ::ui::i18n::set_label_text(s_ui.label_state_sub, "Press RX to start");
        }
        else if (st.state == platform::ui::sstv::State::Receiving)
        {
            ui_sstv_set_state(SSTV_STATE_RECEIVING);
        }
        else if (st.state == platform::ui::sstv::State::Complete)
        {
            ui_sstv_set_state(SSTV_STATE_COMPLETE);
        }
        else if (st.state == platform::ui::sstv::State::Error)
        {
            if (s_ui.label_state_sub)
            {
                const char* err = platform::ui::sstv::last_error();
                ::ui::i18n::set_label_text(s_ui.label_state_sub, err ? err : "Decoder error");
            }
            if (s_ui.label_ready)
            {
                ::ui::i18n::set_label_text(s_ui.label_ready, "ERROR");
                lv_obj_set_style_text_color(s_ui.label_ready, lv_color_hex(kColorWarn), 0);
            }
        }
    }

    if (st.state == platform::ui::sstv::State::Receiving)
    {
        if (s_ui.label_state_sub)
        {
            int pct = static_cast<int>(st.progress * 100.0f + 0.5f);
            const std::string text = ::ui::i18n::format("Decoding: %d%%", pct);
            lv_label_set_text(s_ui.label_state_sub, text.c_str());
        }
        ui_sstv_set_progress(st.progress);
    }
    else if (st.state == platform::ui::sstv::State::Complete)
    {
        ui_sstv_set_progress(1.0f);
        if (s_ui.label_state_sub)
        {
            const char* saved = platform::ui::sstv::last_saved_path();
            if (saved && saved[0] != '\0')
            {
                const std::string text = ::ui::i18n::format("Saved: %s", saved);
                lv_label_set_text(s_ui.label_state_sub, text.c_str());
            }
        }
    }

    if (st.state == platform::ui::sstv::State::Receiving || st.state == platform::ui::sstv::State::Complete)
    {
        if (st.has_image)
        {
            ensure_frame_dsc();
            if (s_frame_ready && s_ui.img)
            {
                ui_sstv_set_image(&s_frame_dsc);
                if (st.line != s_last_line)
                {
                    lv_obj_invalidate(s_ui.img);
                }
            }
        }
    }
    else if (st.state == platform::ui::sstv::State::Waiting)
    {
        ui_sstv_set_image(nullptr);
    }

    if (st.line != s_last_line)
    {
        s_last_line = st.line;
    }
    update_rx_button_label();
}

void ensure_frame_dsc()
{
    // Adapters may refresh an owner-thread frame copy in this getter. Cache
    // descriptor storage, not the act of acquiring the latest pixels.
    const uint16_t* frame = platform::ui::sstv::framebuffer();
    if (!frame)
    {
        s_frame_ready = false;
        return;
    }

    const uint16_t w = platform::ui::sstv::frame_width();
    const uint16_t h = platform::ui::sstv::frame_height();
    if (w == 0 || h == 0)
    {
        s_frame_ready = false;
        return;
    }

    s_frame_dsc.header.w = w;
    s_frame_dsc.header.h = h;
    s_frame_dsc.header.cf = LV_COLOR_FORMAT_RGB565;
    s_frame_dsc.data = reinterpret_cast<const uint8_t*>(frame);
    s_frame_dsc.data_size = static_cast<uint32_t>(w) * h * 2;
    s_frame_ready = true;
}

void apply_label_style(lv_obj_t* label, const lv_font_t* font, uint32_t color)
{
    if (!label)
    {
        return;
    }
    if (font)
    {
        lv_obj_set_style_text_font(label, font, 0);
    }
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
}

void build_top_bar(lv_obj_t* parent)
{
    ::ui::widgets::TopBarConfig cfg;
    ::ui::widgets::top_bar_init(s_ui.top_bar, parent, cfg);
    ::ui::widgets::top_bar_set_title(s_ui.top_bar, ::ui::i18n::tr("SSTV RECEIVER"));
    ::ui::widgets::top_bar_set_back_callback(
        s_ui.top_bar, [](void*)
        { request_exit(); },
        nullptr);
    if (s_ui.top_bar.container)
    {
        const auto plan = ::ui::skin::layout(::ui::skin::Route::Sstv);
        lv_obj_set_pos(s_ui.top_bar.container, 0, plan.reverse() ? s_layout.screen_h - top_bar_height() : 0);
    }
    if (s_ui.top_bar.back_btn)
    {
        lv_obj_add_event_cb(s_ui.top_bar.back_btn, root_key_event_cb, LV_EVENT_KEY, nullptr);
    }
    update_battery_labels();
}

void build_main_area(lv_obj_t* parent)
{
    lv_obj_t* main = lv_obj_create(parent);
    lv_obj_set_size(main, s_layout.screen_w, s_layout.main_h);
    const auto plan = ::ui::skin::layout(::ui::skin::Route::Sstv);
    lv_obj_set_pos(main, 0, plan.reverse() ? 0 : top_bar_height() + plan.gap());
    lv_obj_set_style_bg_opa(main, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(main, 0, 0);
    lv_obj_set_style_pad_all(main, 0, 0);
    lv_obj_clear_flag(main, LV_OBJ_FLAG_SCROLLABLE);

    s_ui.progress = lv_bar_create(main);
    lv_obj_set_size(s_ui.progress, s_layout.progress_w, s_layout.progress_h);
    lv_obj_set_pos(s_ui.progress, s_layout.progress_x, s_layout.progress_y);
    lv_bar_set_range(s_ui.progress, 0, 100);
    lv_bar_set_value(s_ui.progress, 0, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(s_ui.progress, lv_color_hex(kColorLine), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_ui.progress, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(s_ui.progress, 4, LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_ui.progress, lv_color_hex(kColorAccent), LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(s_ui.progress, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_set_style_radius(s_ui.progress, 4, LV_PART_INDICATOR);

    s_ui.img_box = lv_obj_create(main);
    lv_obj_set_size(s_ui.img_box, s_layout.img_w, s_layout.img_h);
    lv_obj_set_pos(s_ui.img_box, s_layout.img_x, s_layout.img_y);
    lv_obj_set_style_bg_color(s_ui.img_box, lv_color_hex(kColorPanelBg), 0);
    lv_obj_set_style_bg_opa(s_ui.img_box, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_ui.img_box, 2, 0);
    lv_obj_set_style_border_color(s_ui.img_box, lv_color_hex(kColorLine), 0);
    lv_obj_set_style_radius(s_ui.img_box, 8, 0);
    lv_obj_set_style_pad_all(s_ui.img_box, 0, 0);
    lv_obj_clear_flag(s_ui.img_box, LV_OBJ_FLAG_SCROLLABLE);

    s_ui.img = lv_image_create(s_ui.img_box);
    if (!plan.native())
    {
        lv_obj_set_size(s_ui.img, LV_PCT(100), LV_PCT(100));
        lv_image_set_inner_align(s_ui.img, LV_IMAGE_ALIGN_CONTAIN);
    }
    lv_obj_center(s_ui.img);
    lv_obj_add_flag(s_ui.img, LV_OBJ_FLAG_HIDDEN);

    s_ui.img_placeholder = lv_label_create(s_ui.img_box);
    apply_label_style(s_ui.img_placeholder, &lv_font_montserrat_12, kColorTextDim);
    ::ui::i18n::set_label_text(s_ui.img_placeholder, "No image");
    lv_obj_center(s_ui.img_placeholder);

    s_ui.info_area = lv_obj_create(main);
    lv_obj_set_size(s_ui.info_area, s_layout.info_w, s_layout.info_h);
    lv_obj_set_pos(s_ui.info_area, s_layout.info_x, s_layout.info_y);
    lv_obj_set_style_bg_opa(s_ui.info_area, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_ui.info_area, 0, 0);
    lv_obj_set_style_pad_all(s_ui.info_area, 0, 0);
    lv_obj_clear_flag(s_ui.info_area, LV_OBJ_FLAG_SCROLLABLE);

    s_ui.label_state_sub = lv_label_create(s_ui.info_area);
    lv_obj_set_pos(s_ui.label_state_sub, 0, s_layout.state_y);
    lv_obj_set_width(s_ui.label_state_sub, s_layout.info_text_w);
    lv_obj_set_style_text_align(s_ui.label_state_sub, LV_TEXT_ALIGN_LEFT, 0);
    lv_label_set_long_mode(s_ui.label_state_sub, LV_LABEL_LONG_WRAP);
    apply_label_style(s_ui.label_state_sub, &lv_font_montserrat_14, kColorTextDim);

    s_ui.label_mode = lv_label_create(s_ui.info_area);
    lv_obj_set_pos(s_ui.label_mode, 0, s_layout.mode_y);
    lv_obj_set_width(s_ui.label_mode, s_layout.info_text_w);
    lv_obj_set_style_text_align(s_ui.label_mode, LV_TEXT_ALIGN_LEFT, 0);
    lv_label_set_long_mode(s_ui.label_mode, LV_LABEL_LONG_WRAP);
    apply_label_style(s_ui.label_mode, &lv_font_montserrat_14, kColorTextDim);

    s_ui.label_ready = lv_label_create(s_ui.info_area);
    lv_obj_set_pos(s_ui.label_ready, 0, s_layout.ready_y);
    lv_obj_set_width(s_ui.label_ready, s_layout.info_text_w);
    lv_obj_set_style_text_align(s_ui.label_ready, LV_TEXT_ALIGN_LEFT, 0);
    lv_label_set_long_mode(s_ui.label_ready, LV_LABEL_LONG_WRAP);
    apply_label_style(s_ui.label_ready, &lv_font_montserrat_14, kColorText);

    s_ui.btn_rx = lv_btn_create(s_ui.info_area);
    lv_obj_set_size(s_ui.btn_rx, s_layout.btn_w, s_layout.btn_h);
    lv_obj_set_pos(s_ui.btn_rx, s_layout.btn_x, s_layout.btn_y);
    lv_obj_set_style_bg_color(s_ui.btn_rx, lv_color_hex(kColorPanelBg), 0);
    lv_obj_set_style_bg_opa(s_ui.btn_rx, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_ui.btn_rx, 1, 0);
    lv_obj_set_style_border_color(s_ui.btn_rx, lv_color_hex(kColorLine), 0);
    lv_obj_set_style_radius(s_ui.btn_rx, 6, 0);
    lv_obj_t* rx_label = lv_label_create(s_ui.btn_rx);
    apply_label_style(rx_label, &lv_font_montserrat_16, kColorText);
    ::ui::i18n::set_label_text(rx_label, "RX");
    lv_obj_center(rx_label);
    s_ui.btn_rx_label = rx_label;
    lv_obj_add_event_cb(s_ui.btn_rx, on_rx_btn_clicked, LV_EVENT_CLICKED, nullptr);
    lv_obj_add_event_cb(s_ui.btn_rx, on_rx_btn_key, LV_EVENT_KEY, nullptr);

    s_ui.meter_box = lv_obj_create(s_ui.info_area);
    lv_obj_set_size(s_ui.meter_box, s_layout.meter_w, s_layout.meter_h);
    lv_obj_set_pos(s_ui.meter_box, s_layout.meter_x, s_layout.meter_y);
    lv_obj_set_style_bg_opa(s_ui.meter_box, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_ui.meter_box, 1, 0);
    lv_obj_set_style_border_color(s_ui.meter_box, lv_color_hex(kColorLine), 0);
    lv_obj_set_style_radius(s_ui.meter_box, 2, 0);
    lv_obj_set_style_pad_all(s_ui.meter_box, 0, 0);
    lv_obj_clear_flag(s_ui.meter_box, LV_OBJ_FLAG_SCROLLABLE);

    for (int i = 0; i < kMeterSegments; ++i)
    {
        lv_obj_t* seg = lv_obj_create(s_ui.meter_box);
        lv_obj_set_size(seg, s_layout.meter_w - 4, s_layout.meter_seg_h);
        lv_coord_t y = s_layout.meter_h - 2 - s_layout.meter_seg_h -
                       (i * (s_layout.meter_seg_h + s_layout.meter_seg_gap));
        lv_obj_set_pos(seg, 2, y);
        lv_obj_set_style_border_width(seg, 0, 0);
        lv_obj_set_style_radius(seg, 2, 0);
        lv_obj_set_style_bg_color(seg, lv_color_hex(kColorLine), 0);
        lv_obj_set_style_bg_opa(seg, LV_OPA_40, 0);
        lv_obj_clear_flag(seg, LV_OBJ_FLAG_SCROLLABLE);
        s_ui.meter_segments[i] = seg;
    }

    if (s_ui.progress)
    {
        lv_obj_move_foreground(s_ui.progress);
    }

    if (plan.interaction())
    {
        radio::radio_place(s_ui.info_area, 0, 0, s_layout.screen_w, s_layout.main_h);
        lv_obj_clear_flag(s_ui.info_area, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_clear_flag(s_ui.img, LV_OBJ_FLAG_CLICKABLE);
        using namespace ::ui::skin;
        for (auto* segment : s_ui.meter_segments)
        {
            lv_obj_clear_flag(segment, LV_OBJ_FLAG_CLICKABLE);
            mark_data_color(segment);
        }
        // The empty receiver and quiet scale must stay visible even if
        // ordinary panels are transparent in this theme.
        mark_data_color(s_ui.img_box);
        lv_obj_set_style_bg_color(s_ui.img_box, lv_color_hex(data_rgb(kColorPanelBg, &Palette::panel)), 0);
        lv_obj_set_style_border_color(s_ui.img_box, lv_color_hex(data_rgb(kColorLine, &Palette::muted)), 0);
        lv_obj_set_style_border_width(s_ui.img_box, 1, 0);
        lv_obj_set_style_border_opa(s_ui.img_box, LV_OPA_40, 0);
        mark_data_color(s_ui.progress);
        lv_obj_set_style_bg_color(s_ui.progress, lv_color_hex(data_rgb(kColorLine, &Palette::muted)), LV_PART_MAIN);
        lv_obj_set_style_bg_opa(s_ui.progress, LV_OPA_20, LV_PART_MAIN);
        lv_obj_set_style_bg_color(s_ui.progress, lv_color_hex(data_rgb(kColorAccent, &Palette::accent)), LV_PART_INDICATOR);
        for (auto* item : {s_ui.img_box, s_ui.meter_box})
        {
            lv_obj_clear_flag(item, LV_OBJ_FLAG_CLICK_FOCUSABLE);
            lv_obj_add_event_cb(item, sstv_readout_event, LV_EVENT_CLICKED, nullptr);
        }
        for (auto* item : {s_ui.label_mode, s_ui.label_ready})
        {
            lv_obj_set_style_text_align(item, LV_TEXT_ALIGN_CENTER, 0);
            lv_label_set_long_mode(item, LV_LABEL_LONG_DOT);
        }
        lv_label_set_long_mode(s_ui.label_state_sub, LV_LABEL_LONG_DOT);
        if (plan.interaction() == 3)
            lv_obj_set_style_text_font(s_ui.btn_rx_label, &lv_font_montserrat_14, 0);
        lv_obj_set_style_pad_all(s_ui.btn_rx, 0, 0);
    }
}

void reset_ui_pointers()
{
    s_ui = {};
    s_layout = {};
    s_last_meter_active = -1;
    s_last_state = platform::ui::sstv::State::Idle;
    s_last_line = 0;
    s_last_mode[0] = '\0';
    s_frame_ready = false;
}

} // namespace

lv_obj_t* ui_sstv_create(lv_obj_t* parent)
{
    if (!parent)
    {
        return nullptr;
    }
    if (s_ui.root)
    {
        lv_obj_del(s_ui.root);
        reset_ui_pointers();
    }

    s_layout = resolve_layout(parent);
    s_ui.root = lv_obj_create(parent);
    lv_obj_set_size(s_ui.root, s_layout.screen_w, s_layout.screen_h);
    lv_obj_set_style_bg_color(s_ui.root, lv_color_hex(kColorWarmBg), 0);
    lv_obj_set_style_bg_opa(s_ui.root, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_ui.root, 0, 0);
    lv_obj_set_style_pad_all(s_ui.root, 0, 0);
    lv_obj_clear_flag(s_ui.root, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(s_ui.root, root_key_event_cb, LV_EVENT_KEY, nullptr);

    build_top_bar(s_ui.root);
    build_main_area(s_ui.root);

    ui_sstv_set_state(SSTV_STATE_WAITING);
    ui_sstv_set_mode("Auto");
    ui_sstv_set_progress(0.0f);
    ui_sstv_set_audio_level(0.0f);
    update_rx_button_label();

    update_battery_labels();
    return s_ui.root;
}

void ui_sstv_enter(lv_obj_t* parent)
{
    if (platform::ui::device::power_tier() >= 1)
    {
        ui::feedback::show_notice(::ui::i18n::tr("Low battery - audio disabled"), 3000);
    }

    lv_group_t* prev_group = lv_group_get_default();
    set_default_group(nullptr);

    ui_sstv_create(parent);

    const auto mode = ::ui::skin::layout(::ui::skin::Route::Sstv).interaction();
    if (::app_g && s_ui.top_bar.back_btn)
    {
        lv_group_remove_all_objs(::app_g);
        lv_group_add_obj(::app_g, s_ui.top_bar.back_btn);
        if (mode) radio::bind_readouts(::app_g, s_ui.label_mode, s_ui.label_ready, sstv_readout_event);
        if (s_ui.btn_rx)
        {
            lv_group_add_obj(::app_g, s_ui.btn_rx);
        }
        if (!mode) lv_group_focus_obj(s_ui.top_bar.back_btn);
        set_default_group(::app_g);
        lv_group_set_editing(::app_g, false);
    }
    else
    {
        if (mode) radio::bind_readouts(nullptr, s_ui.label_mode, s_ui.label_ready, sstv_readout_event);
        set_default_group(prev_group);
    }

    if (s_ui.label_state_sub)
    {
        ::ui::i18n::set_label_text(s_ui.label_state_sub, "Press RX to start");
    }
    update_rx_button_label();

    platform::ui::screen::disable_sleep();

    if (!s_refresh_timer)
    {
        s_refresh_timer = lv_timer_create(refresh_cb, 120, nullptr);
    }
    refresh_cb(nullptr);
}

void ui_sstv_exit(lv_obj_t* parent)
{
    (void)parent;
    if (s_refresh_timer)
    {
        lv_timer_del(s_refresh_timer);
        s_refresh_timer = nullptr;
    }
    platform::ui::sstv::stop();
    platform::ui::screen::enable_sleep();

    if (s_ui.root)
    {
        lv_obj_del(s_ui.root);
        reset_ui_pointers();
    }
}

void ui_sstv_set_state(SstvState state)
{
    if (!s_ui.label_state_sub || !s_ui.label_ready)
    {
        return;
    }

    switch (state)
    {
    case SSTV_STATE_WAITING:
        ::ui::i18n::set_label_text(s_ui.label_state_sub, "Listening for SSTV signal...");
        ::ui::i18n::set_label_text(s_ui.label_ready, "SSTV RX READY");
        lv_obj_set_style_text_color(s_ui.label_ready, lv_color_hex(kColorText), 0);
        ui_sstv_set_image(nullptr);
        ui_sstv_set_progress(0.0f);
        break;
    case SSTV_STATE_RECEIVING:
        ::ui::i18n::set_label_text(s_ui.label_state_sub, "Decoding: 0%");
        ::ui::i18n::set_label_text(s_ui.label_ready, "RECEIVING");
        lv_obj_set_style_text_color(s_ui.label_ready, lv_color_hex(kColorOk), 0);
        break;
    case SSTV_STATE_COMPLETE:
        ::ui::i18n::set_label_text(s_ui.label_state_sub, "Image received");
        ::ui::i18n::set_label_text(s_ui.label_ready, "COMPLETE");
        lv_obj_set_style_text_color(s_ui.label_ready, lv_color_hex(kColorOk), 0);
        ui_sstv_set_progress(1.0f);
        break;
    default:
        break;
    }
    show_sstv_meter();
}

void ui_sstv_set_mode(const char* mode_str)
{
    if (!s_ui.label_mode)
    {
        return;
    }
    char buf[48];
    if (!mode_str || mode_str[0] == '\0')
    {
        snprintf(buf, sizeof(buf), "%s", ::ui::i18n::tr("MODE: Auto"));
    }
    else
    {
        const std::string text = ::ui::i18n::format("MODE: %s", mode_str);
        snprintf(buf, sizeof(buf), "%s", text.c_str());
    }
    const auto mode = ::ui::skin::layout(::ui::skin::Route::Sstv).interaction();
    if (mode)
        radio::label_with_prefix(s_ui.label_mode, mode == 1 ? "I" : mode == 2 ? "<"
                                                                              : "1",
                                 mode_str && *mode_str ? mode_str : "Auto");
    else
        lv_label_set_text(s_ui.label_mode, buf);
}

void ui_sstv_set_audio_level(float level_0_1)
{
    if (!s_ui.meter_segments[0])
    {
        return;
    }
    if (level_0_1 < 0.0f)
    {
        level_0_1 = 0.0f;
    }
    if (level_0_1 > 1.0f)
    {
        level_0_1 = 1.0f;
    }
    int active = static_cast<int>(lroundf(level_0_1 * kMeterSegments));
    if (active < 0)
    {
        active = 0;
    }
    if (active > kMeterSegments)
    {
        active = kMeterSegments;
    }
    if (active == s_last_meter_active)
    {
        return;
    }
    s_last_meter_active = active;
    show_sstv_meter();

    const bool instruments = ::ui::skin::layout(::ui::skin::Route::Sstv).interaction();
    for (int i = 0; i < kMeterSegments; ++i)
    {
        lv_obj_t* seg = s_ui.meter_segments[i];
        if (!seg)
        {
            continue;
        }
        bool on = (i < active);
        uint32_t color = kColorLine;
        if (i >= 8)
        {
            color = kColorWarn;
        }
        else if (i >= 4)
        {
            color = kColorMeterMid;
        }
        else
        {
            color = kColorOk;
        }
        if (instruments)
        {
            using namespace ::ui::skin;
            const auto role = !on ? &Palette::muted : i >= 8 ? &Palette::error
                                                  : i >= 4   ? &Palette::warning
                                                             : &Palette::accent;
            lv_obj_set_style_bg_color(seg, lv_color_hex(data_rgb(on ? color : kColorLine, role)), 0);
            lv_obj_set_style_bg_opa(seg, on ? LV_OPA_COVER : LV_OPA_30, 0);
        }
        else if (on)
        {
            lv_obj_set_style_bg_color(seg, lv_color_hex(color), 0);
            lv_obj_set_style_bg_opa(seg, LV_OPA_COVER, 0);
        }
        else
        {
            lv_obj_set_style_bg_color(seg, lv_color_hex(kColorLine), 0);
            lv_obj_set_style_bg_opa(seg, LV_OPA_40, 0);
        }
    }
}

void ui_sstv_set_progress(float p_0_1)
{
    if (!s_ui.progress)
    {
        return;
    }
    if (p_0_1 < 0.0f)
    {
        p_0_1 = 0.0f;
    }
    if (p_0_1 > 1.0f)
    {
        p_0_1 = 1.0f;
    }
    int value = static_cast<int>(lroundf(p_0_1 * 100.0f));
    lv_bar_set_value(s_ui.progress, value, LV_ANIM_OFF);
}

void ui_sstv_set_image(const void* img_src_or_lv_img_dsc)
{
    if (!s_ui.img)
    {
        return;
    }
    if (img_src_or_lv_img_dsc)
    {
        lv_image_set_src(s_ui.img, img_src_or_lv_img_dsc);
        lv_obj_center(s_ui.img);
        lv_obj_clear_flag(s_ui.img, LV_OBJ_FLAG_HIDDEN);
        if (s_ui.img_placeholder)
        {
            lv_obj_add_flag(s_ui.img_placeholder, LV_OBJ_FLAG_HIDDEN);
        }
    }
    else
    {
        lv_obj_add_flag(s_ui.img, LV_OBJ_FLAG_HIDDEN);
        if (s_ui.img_placeholder)
        {
            lv_obj_clear_flag(s_ui.img_placeholder, LV_OBJ_FLAG_HIDDEN);
        }
    }
}

namespace sstv_page::ui::runtime
{

bool is_available()
{
    return platform::ui::sstv::is_supported();
}

void enter(const shell::Host* host, lv_obj_t* parent)
{
    s_host = host;
    ui_sstv_enter(parent);
}

void exit(lv_obj_t* parent)
{
    ui_sstv_exit(parent);
    s_host = nullptr;
}

} // namespace sstv_page::ui::runtime

#else

namespace sstv_page::ui::runtime
{

bool is_available()
{
    return false;
}

void enter(const shell::Host* host, lv_obj_t* parent)
{
    (void)host;
    (void)parent;
}

void exit(lv_obj_t* parent)
{
    (void)parent;
}

} // namespace sstv_page::ui::runtime

#endif
