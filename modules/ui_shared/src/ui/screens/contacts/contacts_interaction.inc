// Included by contacts_page_components.cpp. Keep the single hydrated peer,
// footer, focus target and six text buffers owned by the original node card.
namespace directory_ui
{
enum List : uint8_t
{
    Card,
    Preview,
    Tiles,
    Ledger
};
enum Detail : uint8_t
{
    Native,
    Inspect,
    Pages,
    Commands
};

static List list()
{
    return static_cast<List>(::ui::skin::layout(::ui::skin::Route::Contacts).interaction());
}

static Detail detail()
{
    return static_cast<Detail>(::ui::skin::layout(::ui::skin::Route::Contact).interaction());
}

static bool enabled()
{
    return list() != Card || detail() != Native;
}

static bool inspecting()
{
    return g_contacts_state.node_card && lv_obj_has_state(g_contacts_state.node_card, LV_STATE_USER_1);
}

static bool second()
{
    return lv_obj_has_state(g_contacts_state.node_card, LV_STATE_USER_2);
}

static void set_detail(bool show)
{
    auto& s = g_contacts_state;
    if (show) lv_obj_add_state(s.node_card, LV_STATE_USER_1);
    else lv_obj_remove_state(s.node_card, LV_STATE_USER_1);
    lv_obj_remove_state(s.node_card, LV_STATE_USER_2);
    refresh_ui();
    contacts_focus_to_list();
}

static bool enter_detail(const chat::contacts::PeerBrowseEntry* expected)
{
    if (detail() == Native || inspecting()) return false;
    const auto* entry = expected ? expected : selected_mesh_entry();
    ::communication::business::Peer peer;
    if (!entry || !resolve_card(*entry, peer) || !peer.capabilities.details) return false;
    set_detail(true);
    return true;
}

static bool leave_detail()
{
    if (!inspecting()) return false;
    set_detail(false);
    return true;
}

static int span()
{
    return list() == Preview ? 3 : 6;
}

static int start()
{
    return static_cast<int>(g_contacts_state.card_index) / span() * span();
}

static lv_obj_t* slot(int index)
{
    auto& s = g_contacts_state;
    switch (index)
    {
    case 0:
        return s.card_name;
    case 1:
        return s.card_identity;
    case 2:
        return s.card_distance;
    case 3:
        return s.card_region;
    case 4:
        return s.card_status;
    default:
        return s.card_counter;
    }
}

static void enable_button(lv_obj_t* obj, bool enabled)
{
    if (enabled) lv_obj_remove_state(obj, LV_STATE_DISABLED);
    else lv_obj_add_state(obj, LV_STATE_DISABLED);
}

static void detail_buttons()
{
    if (!inspecting() || detail() == Inspect) return;
    enable_button(g_contacts_state.prev_btn, second());
    enable_button(g_contacts_state.next_btn, !second());
}

static bool step_detail(int delta)
{
    if (!inspecting() || detail() == Inspect) return false;
    if (delta > 0) lv_obj_add_state(g_contacts_state.node_card, LV_STATE_USER_2);
    else lv_obj_remove_state(g_contacts_state.node_card, LV_STATE_USER_2);
    detail_buttons();
    lv_obj_invalidate(g_contacts_state.node_card);
    return true;
}

static uint32_t last_seen(size_t index)
{
    const auto& s = g_contacts_state;
    if (index < s.card_entries.size()) return s.card_entries[index].last_seen;
#if defined(TRAIL_MATE_LINUX_APRS)
    const auto station = index - s.card_entries.size();
    if (station < s.aprs_entries.size() && s.aprs_display_settings && s.aprs_display_settings->presentation.show_age)
        return ::ui::aprs_runtime::resolvePeer(s.aprs_entries[station]).heard_at;
#endif
    return 0;
}

static void row_identity(size_t index, char* text, size_t capacity)
{
    const auto& s = g_contacts_state;
#if defined(TRAIL_MATE_LINUX_APRS)
    if (index >= s.card_entries.size())
    {
        std::snprintf(text, capacity, "%s", ::ui::i18n::tr("APRS / RF"));
        return;
    }
#endif
    std::snprintf(text, capacity, "!%08lX", static_cast<unsigned long>(s.card_entries[index].node_id));
}

static bool prepare()
{
    auto& s = g_contacts_state;
    if (!enabled()) return false;
    if (inspecting() && !s.card_peer_valid)
        lv_obj_remove_state(s.node_card, LV_STATE_USER_1);
    const bool custom = inspecting() || list() != Card;
    for (unsigned i = 0; i < lv_obj_get_child_count(s.node_card); ++i)
    {
        auto* section = lv_obj_get_child(s.node_card, i);
        if (custom) lv_obj_add_flag(section, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_remove_flag(section, LV_OBJ_FLAG_HIDDEN);
    }
    lv_obj_invalidate(s.node_card);
    if (inspecting() || list() == Card)
    {
        lv_obj_set_user_data(s.card_counter, nullptr);
        return false;
    }

    // The identity directory contains no names. Project only the visible
    // entries, reusing the one peer scratch and restoring the selected peer
    // before any event can dispatch. Never request the full peer cache.
    const int first = start();
    const int count = static_cast<int>(node_card_count());
    const auto token = reinterpret_cast<void*>(static_cast<intptr_t>(first + 1));
    if (lv_obj_get_user_data(s.card_counter) != token || s.contacts_data_revision != s.rendered_data_revision)
    {
#if defined(TRAIL_MATE_LINUX_APRS)
        if (list() != Tiles && !s.aprs_entries.empty())
        {
            if (!s.aprs_display_settings) s.aprs_display_settings = std::make_unique<::aprs::Settings>();
            std::uint64_t revision = 0;
            if (auto* service = ::platform::ui::aprs::service()) service->settings(*s.aprs_display_settings, revision);
        }
#endif
        const int last = std::min(count, first + span());
        for (int i = first; i < last; ++i)
        {
            auto* label = slot(i - first);
            lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);
#if defined(TRAIL_MATE_LINUX_APRS)
            if (static_cast<size_t>(i) >= s.card_entries.size())
            {
                const auto& contact = s.aprs_entries[static_cast<size_t>(i) - s.card_entries.size()];
                const auto* station = std::get_if<communication::AprsStationId>(&contact.address.value);
                auto name = station ? ::ui::aprs_runtime::chatStationName(*station) : "--";
                // Ledger can replace its identity column with age.
                if (list() == Ledger) name = std::string(::ui::i18n::tr("APRS")) + " " + name;
                ::ui::i18n::set_content_label_text_raw(label, name.c_str());
                continue;
            }
#endif
            if (s.contact_service && s.contact_service->readPeer(s.card_entries[i], s.card_peer).succeeded())
                ::ui::i18n::set_content_label_text_raw(label, layout::preferred_node_display_name(s.card_peer).c_str());
            else lv_label_set_text(label, "--");
        }
        if (last > first) hydrate_node_card();
        lv_obj_set_user_data(s.card_counter, token);
    }
    enable_button(s.prev_btn, s.card_index > 0);
    enable_button(s.next_btn, s.card_index + 1 < node_card_count());
    return true;
}

struct Surface
{
    lv_layer_t* layer;
    lv_area_t area;
    int w, h;
    lv_color_t paper, ink, muted, selection, contrast;

    explicit Surface(lv_event_t* event) : layer(lv_event_get_layer(event))
    {
        using ::ui::skin::pigment;
        const auto& focus = ::ui::skin::design()->focus;
        lv_obj_get_coords(g_contacts_state.node_card, &area);
        w = lv_area_get_width(&area);
        h = lv_area_get_height(&area);
        paper = pigment(0);
        ink = pigment(4);
        muted = pigment(5);
        selection = pigment(focus.fill);
        contrast = pigment(focus.ink);
    }

    void box(int x, int y, int width, int height, lv_color_t color, int radius = 0) const
    {
        if (width <= 0 || height <= 0) return;
        lv_draw_rect_dsc_t d;
        lv_draw_rect_dsc_init(&d);
        d.bg_color = color;
        d.radius = radius;
        const lv_area_t bounds{area.x1 + x, area.y1 + y, area.x1 + x + width - 1, area.y1 + y + height - 1};
        lv_draw_rect(layer, &d, &bounds);
    }

    void text(int x, int y, int width, const char* value, lv_color_t color, const lv_font_t* font = &lv_font_montserrat_12,
              lv_text_align_t align = LV_TEXT_ALIGN_LEFT) const
    {
        if (!value || !*value || width <= 0) return;
        lv_draw_label_dsc_t d;
        lv_draw_label_dsc_init(&d);
        d.text = value;
        d.text_local = 1;
        d.color = color;
        d.font = font;
        d.align = align;
        const int left = area.x1 + x, top = area.y1 + y - static_cast<int>(lv_font_get_line_height(font)) / 2;
        const lv_area_t bounds{left, top, left + width - 1, top + static_cast<int>(lv_font_get_line_height(font)) - 1};
        lv_draw_label(layer, &d, &bounds);
    }

    void label(int x, int y, int width, lv_obj_t* obj, lv_color_t color) const
    {
        text(x, y, width, lv_label_get_text(obj), color, lv_obj_get_style_text_font(obj, LV_PART_MAIN));
    }
};

static int row_start(int y, int height, int slot)
{
    if (list() != Preview) return y + slot * height;
    const int selected = static_cast<int>(g_contacts_state.card_index) - start();
    return y + (slot + (slot > selected ? 1 : 0)) * height;
}

static int command_height()
{
    return ::ui::page_profile::current().large_touch_hitbox ? 44 : 28;
}

static void draw_shortcut(const Surface& p, int index, const char* label, bool available = true)
{
    const int x = index * p.w / 3;
    const int width = (index + 1) * p.w / 3 - x;
    const int h = command_height();
    if (available) p.box(x + 2, 1, width - 4, h - 3, ::ui::skin::pigment(1), list() == Ledger ? 0 : 5);
    p.text(x + 3, h / 2, width - 6, label, available ? p.ink : p.muted, &lv_font_montserrat_12, LV_TEXT_ALIGN_CENTER);
}

static void draw_list(const Surface& p)
{
    const auto& s = g_contacts_state;
    // Keep names and signal readings out of a translucent search editor.
    if (::ui::components::floating_search_box::is_open(s.search_box)) return;
    const int count = static_cast<int>(node_card_count());
    const auto mode = list();
    const int first = start(), index = static_cast<int>(s.card_index);
    const bool show_id = mode == Ledger && lv_obj_has_state(s.node_card, LV_STATE_USER_3);
    const int top = command_height();
    const auto now = mode == Tiles ? 0u : sys::epoch_seconds_now();
    char line[56];
    draw_shortcut(p, 0, search_active() ? "X  Clear" : "S  Search");
    if (!count)
    {
        if (search_active()) draw_shortcut(p, 2, "S  Search");
        p.text(0, p.h / 2, p.w, ::ui::i18n::tr(s.contacts_data_hydration_pending ? "Loading..." : search_active() ? "No results"
                                                                                                                  : "No nodes"),
               p.ink, ::ui::page_profile::resolve_body_font(), LV_TEXT_ALIGN_CENTER);
        if (search_active())
            p.text(8, p.h / 2 + 24, p.w - 16, s.search_query, p.muted, ::ui::page_profile::resolve_body_font(), LV_TEXT_ALIGN_CENTER);
        return;
    }
    const int h = (p.h - top) / (mode == Preview ? 4 : (mode == Tiles ? 3 : 6));
    if (mode == Tiles)
    {
        std::snprintf(line, sizeof(line), "%s%d / %d", first > 0 ? "<   " : "", first / span() + 1, (count + span() - 1) / span());
        draw_shortcut(p, 1, line, first > 0);
        if (first + span() < count) draw_shortcut(p, 2, "Next   >");
        else draw_shortcut(p, 2, "End", false);
    }
    else
    {
        if (mode == Ledger && !show_id && index < count)
            row_identity(index, line, sizeof(line));
        else std::snprintf(line, sizeof(line), "%d / %d", index + 1, count);
        draw_shortcut(p, 1, line, false);
        draw_shortcut(p, 2, mode == Preview ? "R  Latest" : show_id ? "T  Seen"
                                                                    : "T  IDs");
    }
    for (int i = 0; i < span() && first + i < count; ++i)
    {
        const bool selected = index == first + i;
        const auto fg = selected ? p.contrast : p.ink;
        const auto hint = selected ? p.contrast : p.muted;
        const int w = mode == Tiles ? p.w / 2 : p.w;
        const int x = mode == Tiles ? i % 2 * w : 0;
        const int y = row_start(top, h, mode == Tiles ? i / 2 : i);
        const int height = h * (selected && mode == Preview ? 2 : 1);
        const auto fill = selected ? p.selection : ::ui::skin::pigment(1);
        p.box(x + 2, y + 1, w - 4, height - 2, fill, mode == Ledger ? 0 : 6);
        row_identity(first + i, line, sizeof(line));
        if (mode == Tiles)
        {
            const char number[] = {static_cast<char>('1' + i), 0};
            p.box(x + 7, y + h / 2 - 11, 21, 22, selected ? p.contrast : p.paper, 5);
            p.text(x + 7, y + h / 2, 21, number, selected ? p.selection : p.ink, &lv_font_montserrat_12, LV_TEXT_ALIGN_CENTER);
            p.label(x + 35, y + h / 3, w - 42, slot(i), fg);
            p.text(x + 35, y + h * 2 / 3, w - 42, line, hint);
        }
        else
        {
            const int left = mode == Ledger ? 28 : 10;
            if (mode == Ledger)
            {
                if (selected) p.text(5, y + h / 2, 20, ">", fg);
                if (!show_id)
                {
                    const auto seen = last_seen(first + i);
                    if (!seen || seen > now) std::snprintf(line, sizeof(line), "--");
                    else
                    {
                        const auto age = now - seen;
                        const unsigned unit = age < 60 ? 1 : age < 3600 ? 60
                                                         : age < 86400  ? 3600
                                                                        : 86400;
                        std::snprintf(line, sizeof(line), "%lu%c", static_cast<unsigned long>(age / unit),
                                      unit == 1 ? 's' : unit == 60 ? 'm'
                                                    : unit == 3600 ? 'h'
                                                                   : 'd');
                    }
                }
            }
            p.label(left, y + h / 2, w - left - 106, slot(i), fg);
            p.text(w - 102, y + h / 2, 92, line, hint, &lv_font_montserrat_12, LV_TEXT_ALIGN_RIGHT);
            if (selected && mode == Preview)
            {
                const auto& peer = s.card_peer;
                const auto seen = last_seen(first + i);
                const auto age = seen && seen <= now ? format_time_status(seen) : "--";
                if (s.card_peer_valid && peer.has_snr && std::isfinite(peer.snr))
                    std::snprintf(line, sizeof(line), "SNR %.1f dB", peer.snr);
                else line[0] = 0;
                p.text(10, y + h * 3 / 2, w / 2, age.c_str(), fg, ::ui::page_profile::resolve_caption_font());
                p.text(w / 2, y + h * 3 / 2, w / 2 - 10, line, fg, &lv_font_montserrat_12, LV_TEXT_ALIGN_RIGHT);
            }
        }
    }
}

static void draw_detail(const Surface& p)
{
    const auto& s = g_contacts_state;
    const auto mode = detail();
    const int w = p.w, h = p.h;
    const auto surface = ::ui::skin::pigment(1);
    const auto action = is_reticulum_node(s.card_peer) ? "Peer info" : "Map / info";
    const auto* body = ::ui::page_profile::resolve_body_font();
    if (mode == Inspect)
    {
        const int left = w * 2 / 5;
        p.box(3, 3, left - 4, h - 6, p.selection, 10);
        p.label(10, h / 4, left - 18, s.card_name, p.contrast);
        p.label(10, h / 2, left - 18, s.card_identity, p.contrast);
        p.label(10, h * 3 / 4, left - 18, s.card_counter, p.contrast);
        p.label(left + 8, h / 6, w - left - 12, s.card_distance, p.ink);
        p.label(left + 8, h * 2 / 5, w - left - 12, s.card_region, p.muted);
        p.label(left + 8, h * 3 / 5, w - left - 12, s.card_status, p.ink);
        p.box(left + 6, h * 3 / 4, w - left - 10, h / 4 - 4, surface, 8);
        p.text(left + 12, h * 7 / 8, w - left - 18, action, p.ink, body, LV_TEXT_ALIGN_CENTER);
    }
    else if (mode == Pages)
    {
        p.box(4, 3, w - 8, h - 7, surface, 12);
        p.box(10, 9, w - 20, h / 4 - 6, p.selection, 8);
        p.label(18, h / 8 + 6, w - 92, s.card_name, p.contrast);
        p.text(w - 70, h / 8 + 6, 48, second() ? "2 / 2" : "1 / 2", p.contrast);
        p.label(18, h * 2 / 5, w - 36, second() ? s.card_distance : s.card_identity, p.ink);
        p.label(18, h * 3 / 5, w - 36, second() ? s.card_region : s.card_status, p.ink);
        p.text(16, h * 5 / 6, w / 2, second() ? "<  Identity" : "Position  >", p.muted, body);
        p.text(w / 2, h * 5 / 6, w / 2 - 16, action, p.ink, body, LV_TEXT_ALIGN_RIGHT);
    }
    else
    {
        p.label(8, h / 10, w / 2 - 8, s.card_name, p.ink);
        p.label(w / 2, h / 10, w / 2 - 8, s.card_identity, p.muted);
        p.label(8, h / 4, w - 16, s.card_status, p.ink);
        p.label(8, h * 2 / 5, w - 16, s.card_distance, p.muted);
        for (int i = 0; i < 2; ++i)
        {
            const bool selected = i == static_cast<int>(second());
            const auto color = selected ? p.contrast : p.ink;
            const int y = h / 2 + i * (h / 4);
            p.box(4, y + 1, w - 8, h / 4 - 2, selected ? p.selection : surface);
            p.text(12, y + h / 8, 46, selected ? ">" : "-", color);
            p.text(40, y + h / 8, w - 48, i ? "Actions" : action, color, body);
        }
    }
}

static void draw(lv_event_t* event)
{
    if (!::ui::skin::design() || (!inspecting() && list() == Card)) return;
    const Surface p(event);
    p.box(0, 0, p.w, p.h, p.paper);
    if (inspecting()) draw_detail(p);
    else draw_list(p);
}

static void move(int delta)
{
    const int index = static_cast<int>(g_contacts_state.card_index);
    const int last = static_cast<int>(node_card_count()) - 1;
    if (last >= 0) step_node_card(std::clamp(index + delta, 0, last) - index);
}

static bool contact_shortcut(uint32_t key)
{
    auto& s = g_contacts_state;
    const auto mode = list();
    if (mode == Card || inspecting()) return false;
    const int count = static_cast<int>(node_card_count());
    if ((key == 'x' || key == 'X') && search_active()) on_search_clear(nullptr);
    else if (mode == Preview && (key == 'r' || key == 'R'))
    {
        // Select from the current identity snapshot, independent of order.
        // Skip future/unknown timestamps and hydrate only the chosen peer.
        const auto now = sys::epoch_seconds_now();
        int best = -1;
        uint32_t latest = 0;
        for (int i = 0; i < count; ++i)
        {
            const auto seen = last_seen(i);
            if (seen <= latest || seen > now) continue;
            best = i;
            latest = seen;
        }
        if (best >= 0 && best != static_cast<int>(s.card_index)) move(best - static_cast<int>(s.card_index));
    }
    else if (mode == Ledger && (key == 't' || key == 'T'))
    {
        if (lv_obj_has_state(s.node_card, LV_STATE_USER_3)) lv_obj_remove_state(s.node_card, LV_STATE_USER_3);
        else lv_obj_add_state(s.node_card, LV_STATE_USER_3);
        lv_obj_invalidate(s.node_card);
    }
    else if (mode == Tiles && key >= '1' && key <= '6')
    {
        const int i = start() + static_cast<int>(key - '1');
        if (i < count && i != static_cast<int>(s.card_index)) move(i - static_cast<int>(s.card_index));
    }
    else return false;
    return true;
}

static bool navigate(lv_event_t* event)
{
    if (!enabled()) return false;
    const bool gesture = lv_event_get_code(event) == LV_EVENT_GESTURE;
    auto* input = lv_indev_active();
    uint32_t key = 0;
    if (gesture)
    {
        if (!input) return false;
        const auto dir = lv_indev_get_gesture_dir(input);
        key = dir == LV_DIR_TOP ? LV_KEY_DOWN : dir == LV_DIR_BOTTOM ? LV_KEY_UP
                                            : dir == LV_DIR_LEFT     ? LV_KEY_RIGHT
                                                                     : LV_KEY_LEFT;
    }
    else key = lv_event_get_key(event);
    if (key == LV_KEY_ESC || key == LV_KEY_BACKSPACE)
    {
        if (!leave_detail()) return false;
    }
    else if (key == 'i' || key == 'I')
    {
        if (!enter_detail()) on_card_details(nullptr);
    }
    else if (key == LV_KEY_UP || key == LV_KEY_DOWN || key == LV_KEY_LEFT || key == LV_KEY_RIGHT)
    {
        if (!inspecting() && list() == Card) return false;
        const int dir = key == LV_KEY_UP || key == LV_KEY_LEFT ? -1 : 1;
        const bool wheel = input && lv_indev_get_type(input) == LV_INDEV_TYPE_ENCODER;
        const bool horizontal = key == LV_KEY_LEFT || key == LV_KEY_RIGHT;
        if (inspecting())
        {
            if (!step_detail(dir)) move(dir);
        }
        else if (wheel) move(dir);
        else if (list() == Tiles) move(dir * (horizontal ? (gesture ? span() : 1) : 2));
        else move(dir * (horizontal ? span() : 1));
    }
    else if (!contact_shortcut(key)) return false;
    if (gesture) lv_indev_wait_release(input);
    lv_event_stop_processing(event);
    lv_event_stop_bubbling(event);
    return true;
}

static bool activate(lv_event_t* event)
{
    auto* card = g_contacts_state.node_card;
    if (!enabled() || lv_event_get_target_obj(event) != card) return false;
    auto* input = lv_indev_active();
    const bool tap = input && lv_indev_get_type(input) == LV_INDEV_TYPE_POINTER;
    lv_point_t point{};
    if (tap)
    {
        lv_area_t area;
        lv_obj_get_coords(card, &area);
        lv_indev_get_point(input, &point);
        point.x -= area.x1;
        point.y -= area.y1;
    }
    if (inspecting())
    {
        if (tap && detail() == Pages && point.x < lv_obj_get_width(card) / 2)
            step_detail(second() ? -1 : 1);
        else if (detail() == Commands && (tap ? point.y >= lv_obj_get_height(card) * 3 / 4 : second()))
            open_action_menu_modal();
        else on_card_details(nullptr);
        return true;
    }
    if (!tap || list() == Card) return false;
    const int top = command_height();
    const int count = static_cast<int>(node_card_count());
    if (point.y < top)
    {
        const int part = point.x * 3 / std::max<int>(1, lv_obj_get_width(card));
        if (part == 0)
        {
            if (search_active()) contact_shortcut('x');
            else open_search_modal();
        }
        else if (!count)
        {
            if (part == 2 && search_active()) open_search_modal();
        }
        else if (list() == Tiles)
        {
            if (part == 1 && start() > 0) move(-span());
            else if (part == 2 && start() + span() < count) move(span());
        }
        else if (part == 2) contact_shortcut(list() == Preview ? 'r' : 't');
        return true;
    }
    if (!count) return true;
    const int rows = list() == Preview ? 4 : (list() == Tiles ? 3 : 6);
    const int height = (lv_obj_get_height(card) - top) / rows;
    if (height <= 0 || point.y >= top + rows * height) return true;
    int i = (point.y - top) / height;
    const int selected = static_cast<int>(g_contacts_state.card_index) - start();
    if (list() == Tiles) i = i * 2 + (point.x >= lv_obj_get_width(card) / 2);
    else if (list() == Preview && i > selected) --i;
    if (i >= span() || start() + i >= static_cast<int>(node_card_count())) return true;
    if (i == selected) return false;
    move(i - selected);
    return true;
}

static void bind(lv_obj_t* card, lv_obj_t* details)
{
    lv_obj_clear_flag(card, LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_add_event_cb(card, draw, LV_EVENT_DRAW_POST, nullptr);
    lv_obj_add_event_cb(
        card, [](lv_event_t* e)
        {
        auto* group = lv_obj_get_group(lv_event_get_target_obj(e));
        if (group && !lv_group_get_editing(group)) lv_group_set_editing(group, true); },
        LV_EVENT_FOCUSED, nullptr);
    lv_obj_add_event_cb(
        details, [](lv_event_t*)
        {
        if (!enter_detail()) on_card_details(nullptr); },
        LV_EVENT_CLICKED, nullptr);
}
} // namespace directory_ui
