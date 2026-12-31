// A small dashboard sample for the native Pager library. Candidate pixels
// never enter the running theme provider or the global icon cache.
struct PagerSampleView
{
    ::ui::skin::PagerThemeSample data;
    lv_image_dsc_t images[::ui::skin::PagerThemeSample::slots]{};
    lv_image_decoder_t* decoder = nullptr;

    // Dispatch only these known RGB565A8 descriptors directly to LVGL's
    // binary decoder. The generic JPEG probe reserves 4 KiB on the UI stack
    // even when it rejects a thumbnail. Never cache a page-owned pointer.
    bool bind()
    {
        decoder = lv_image_decoder_create();
        if (!decoder) return false;
        decoder->user_data = this;
        decoder->name = "Pager preview";
        lv_image_decoder_set_info_cb(decoder, [](lv_image_decoder_t* self, lv_image_decoder_dsc_t* dsc, lv_image_header_t* header)
                                     {
            if (dsc->src_type == LV_IMAGE_SRC_VARIABLE)
                for (const auto& image : static_cast<PagerSampleView*>(self->user_data)->images)
                    if (dsc->src == &image) return lv_bin_decoder_info(self, dsc, header);
            return LV_RESULT_INVALID; });
        lv_image_decoder_set_open_cb(decoder, [](lv_image_decoder_t* self, lv_image_decoder_dsc_t* dsc)
                                     {
            dsc->args.no_cache = true;
            return lv_bin_decoder_open(self, dsc); });
        lv_image_decoder_set_get_area_cb(decoder, lv_bin_decoder_get_area);
        lv_image_decoder_set_close_cb(decoder, lv_bin_decoder_close);
        return true;
    }

    ~PagerSampleView()
    {
        if (decoder) lv_image_decoder_delete(decoder);
    }
};

lv_obj_t* pager_sample_panel(lv_obj_t* parent, int x, int y, int width, int height, lv_color_t fill)
{
    auto* panel = lv_obj_create(parent);
    lv_obj_remove_style_all(panel);
    ::ui::skin::mark_data_color(panel);
    lv_obj_remove_flag(panel, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(panel, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(panel, width, height);
    lv_obj_set_pos(panel, x, y);
    lv_obj_set_style_bg_color(panel, fill, 0);
    lv_obj_set_style_bg_opa(panel, LV_OPA_COVER, 0);
    return panel;
}

void pager_sample_view(lv_obj_t* parent, bool alternate)
{
    using namespace ::ui::skin;
    platform::memory::PsramPtr<PagerSampleView> view(platform::memory::createPsram<PagerSampleView>());
    if (!view || !read_pager_sample(view->data, alternate) || !view->bind())
    {
        auto* fallback = lv_label_create(parent);
        ::ui::i18n::set_label_text(fallback, "Preview failed");
        lv_obj_align(fallback, LV_ALIGN_LEFT_MID, 36, 0);
        return;
    }
    const auto& sample = view->data;
    const auto& palette = sample.theme.colors;
    const auto& design = sample.design;
    const bool custom = sample.theme.console && sample.theme.version >= 3;
    const auto pigment = [&](uint8_t index)
    {
        if (index >= 14) index = 0;
        const auto* ptr = index < 10 ? reinterpret_cast<const uint8_t*>(&palette) + 3 * index
                                     : design.colors[index - 10];
        return lv_color_make(ptr[0], ptr[1], ptr[2]);
    };
    constexpr int width = 266, height = 140;
    auto* preview = pager_sample_panel(parent, 2, 1, width, height, color(palette.canvas));
    lv_obj_set_style_radius(preview, 4, 0);
    const auto layout = sample.layout;
    const int cols = layout.columns() ? layout.columns() : 6;
    const int rows = layout.rows() ? layout.rows() : 2;
    const int gap = std::max(1, layout.gap() / 2);
    const int pitch_x = (width - 4) / cols;
    const int pitch_y = (height - 4) / rows;
    constexpr const char* names[] = {"Chat", "Contacts", "Map", "Sky Plot", "Tracker", "Settings", "Walkie", "Extensions",
                                     "Agenda", "Geocaching", "Calculator", "Music"};
    constexpr int edge = PagerThemeSample::edge;
    for (int i = 0; i < cols * rows && i < int(PagerThemeSample::slots); ++i)
    {
        const auto& surface = i ? design.card : design.focus;
        const auto fill = custom ? pigment(surface.fill) : color(i ? palette.panel : palette.selected);
        const auto ink = custom ? pigment(surface.ink) : color(palette.ink);
        auto* cell = pager_sample_panel(preview, 2 + i % cols * pitch_x, 2 + i / cols * pitch_y,
                                        pitch_x - gap, pitch_y - gap, fill);
        if (custom)
        {
            lv_obj_set_style_radius(cell, surface.radius / 2, 0);
            lv_obj_set_style_border_color(cell, pigment(surface.stroke), 0);
            lv_obj_set_style_border_width(cell, (surface.width + 1) / 2, 0);
            lv_obj_set_style_border_side(cell, static_cast<lv_border_side_t>(surface.sides), 0);
        }
        else if (sample.theme.console)
        {
            lv_obj_set_style_border_color(cell, color(palette.rule), 0);
            lv_obj_set_style_border_width(cell, 1, 0);
        }
        auto& image = view->images[i];
        image.header.magic = LV_IMAGE_HEADER_MAGIC;
        image.header.cf = LV_COLOR_FORMAT_RGB565A8;
        image.header.w = edge;
        image.header.h = edge;
        image.header.stride = 2 * edge;
        image.data_size = sizeof(sample.icons[i]);
        image.data = sample.icons[i];
        auto* icon = lv_image_create(cell);
        lv_image_set_src(icon, &image);
        const bool wide = pitch_x >= 100;
        const bool caption = wide || (pitch_x >= 57 && pitch_y >= 48);
        if (wide) lv_obj_align(icon, LV_ALIGN_LEFT_MID, 6, 0);
        else lv_obj_align(icon, LV_ALIGN_CENTER, 0, caption ? -9 : 0);
        if (caption)
        {
            auto* label = lv_label_create(cell);
            mark_data_color(label);
            ::ui::i18n::set_label_text(label, names[i]);
            lv_obj_set_style_text_color(label, ink, 0);
            lv_obj_set_style_text_align(label, wide ? LV_TEXT_ALIGN_LEFT : LV_TEXT_ALIGN_CENTER, 0);
            lv_obj_set_width(label, pitch_x - gap - (wide ? 40 : 4));
            lv_obj_set_height(label, lv_font_get_line_height(lv_obj_get_style_text_font(label, LV_PART_MAIN)));
            lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
            if (wide) lv_obj_align(label, LV_ALIGN_LEFT_MID, 36, 0);
            else lv_obj_align(label, LV_ALIGN_CENTER, 0, 14);
        }
    }
    lv_obj_add_event_cb(
        preview, [](lv_event_t* event)
        {
                            if (lv_event_get_target(event) != lv_event_get_current_target(event)) return;
                            platform::memory::destroyPsram(static_cast<PagerSampleView*>(lv_event_get_user_data(event))); },
        LV_EVENT_DELETE, view.release());
}

bool pager_theme_key(uint32_t key)
{
    const auto* item = ::ui::skin::preview();
    if (!item || !item->multiple || item->confirming || s_runtime.menu.is_open() ||
        !app_g || lv_group_get_default() != app_g) return false;
    const bool previous = key == LV_KEY_LEFT || key == 'a' || key == 'A';
    if (!previous && key != LV_KEY_RIGHT && key != 'd' && key != 'D') return false;
    ::ui::skin::browse(previous ? -1 : 1);
    show_theme(nullptr);
    return true;
}

void show_pager_theme(const ::ui::skin::ThemePreview& item, const char* result, bool variant)
{
    namespace skin = ::ui::skin;
    namespace bar = ::ui::components::bottom_bar;
    auto* body = s_runtime.body_panel;
    if (!body || body == s_runtime.visible_body_panel) return;
    const bool alternate = (item.selected && skin::next_alternate()) != variant;
    auto* row = lv_obj_create(body);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, LV_PCT(100), 144);
    lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    pager_sample_view(row, alternate);
    const auto line = [row](int y, const char* text, bool bold = false)
    {
        auto* label = lv_label_create(row);
        lv_obj_set_pos(label, 278, y);
        lv_obj_set_size(label, 188, 20);
        lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
        if (bold) lv_obj_set_style_text_font(label, &lv_font_montserrat_16, 0);
        ::ui::i18n::set_content_label_text_raw(label, text);
    };
    const char* name = std::strchr(item.release, ' ');
    const char* version = std::strrchr(item.release, ' ');
    if (name && version && name < version)
    {
        line(5, std::string(name + 1, version).c_str(), true);
        const std::string position(item.release, name);
        line(29, (position + "   v" + (version + 1) + (alternate ? "   B" : "   A")).c_str());
    }
    else line(5, item.release, true);
    const auto identity = [](const char* id)
    { return std::strcmp(id, "Default") ? id : ::ui::i18n::tr("Default"); };
    const auto active = ::ui::i18n::format("Active: %s", identity(item.active));
    const auto summary = ::ui::i18n::format("%s\nNext: %s", active.c_str(), identity(item.next));
    const auto split = summary.find('\n');
    line(55, active.c_str());
    line(76, split == std::string::npos ? identity(item.next) : summary.c_str() + split + 1);
    auto* status = lv_label_create(row);
    lv_obj_set_pos(status, 278, 101);
    lv_obj_set_size(status, 188, 40);
    lv_label_set_long_mode(status, LV_LABEL_LONG_DOT);
    ::ui::i18n::set_label_text(status, result ? result : item.locked ? "To uninstall, use Default and restart."
                                                     : item.offered  ? "Available to install"
                                                                     : "Installed");
    auto* actions = pager_review_bar();
    s_runtime.detail_back_btn = bar::add_button(actions, item.confirming ? "Cancel" : "Back",
                                                item.confirming ? on_theme_cancel : on_detail_back_clicked);
    if (!item.confirming && item.multiple)
    {
        const auto step = [](lv_event_t* event)
        {
            if (pager_theme_toolbar()) pager_theme_key(lv_event_get_user_data(event) ? 'd' : 'a');
        };
        s_runtime.list_buttons.push_back(bar::add_button(actions, LV_SYMBOL_LEFT " A", step));
        s_runtime.list_buttons.push_back(bar::add_button(actions, "D " LV_SYMBOL_RIGHT, step, actions));
    }
    if (item.can_change_layout())
    {
        auto* layout = bar::add_button(
            actions, alternate ? "Layout A" : "Layout B", [](lv_event_t* event)
            {
            auto* current = ::ui::skin::preview();
            if (!pager_theme_toolbar() || !current || !current->can_change_layout()) return;
            const bool changed = lv_event_get_user_data(event) == nullptr;
            clear_body();
            show_pager_theme(*current, nullptr, changed); },
            variant ? actions : nullptr);
        s_runtime.list_buttons.push_back(layout);
    }
    const auto apply = [](lv_event_t* event)
    {
        if (!pager_theme_toolbar() || lv_event_get_target(event) != s_runtime.primary_action_btn) return;
        if (lv_event_get_user_data(event)) show_theme(::ui::skin::toggle_layout());
        else on_theme_apply(event);
    };
    s_runtime.primary_action_btn = bar::add_button(actions, variant ? "Use theme" : skin::selection_label(), apply,
                                                   variant ? actions : nullptr);
    if (item.removable() && !item.confirming)
        s_runtime.uninstall_btn = bar::add_button(actions, "Uninstall", on_theme_remove);
    sync_focus_group(s_runtime.detail_back_btn);
    lv_obj_scroll_to_y(s_runtime.body_host, 0, LV_ANIM_OFF);
}
