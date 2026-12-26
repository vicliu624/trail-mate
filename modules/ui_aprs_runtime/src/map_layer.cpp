#include "ui_aprs_runtime/map_layer.h"
#include "platform/ui/aprs_runtime.h"
#include "src/misc/cache/instance/lv_image_cache.h"
#include "src/misc/cache/instance/lv_image_header_cache.h"
#include "ui_aprs_runtime/map_marker_slots.h"
#include "ui_aprs_runtime/pages.h"
#include "weave/symbol_art.hpp"
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>

namespace ui::aprs_runtime
{
namespace api = ::platform::ui::aprs;
struct MapLayer::Impl
{
    lv_obj_t* root = nullptr;
    lv_obj_t* overflow = nullptr;
    lv_timer_t* timer = nullptr;
    void* context;
    Project project;
    ::aprs::Settings settings;
    struct Marker
    {
        lv_obj_t* button = nullptr;
        lv_obj_t* image = nullptr;
        lv_obj_t* overlay = nullptr;
        lv_image_dsc_t descriptor{};
        communication::AprsStationId station;
        communication::PositionView position;
    };
    using Markers = std::array<Marker, 32>;
    std::unique_ptr<Markers> marker_storage;
    struct Workspace
    {
        // Read small pages; retain only ignored identities and visible entities.
        // This is page-owned scratch, never an automatic task-stack object.
        std::array<communication::PositionView, 16> positions{};
        std::array<communication::ContactView, 16> contacts{};
        std::array<communication::AprsStationId, 256> ignored{};
        std::array<communication::PositionView, 32> visible{};
        std::array<communication::PositionView, 32> previous{};
        std::array<lv_point_t, 32> points{};
    };
    static_assert(sizeof(Workspace) <= 24 * 1024, "APRS map scratch must not mirror complete model tables");
    std::unique_ptr<Workspace> workspace;
    explicit Impl(void* c, Project p) : context(c), project(p) {}
    void releaseActive()
    {
        if (marker_storage)
        {
            for (auto& marker : *marker_storage)
            {
                // The parent may already have deleted all child objects.
                if (root && marker.button) lv_obj_delete(marker.button);
                lv_image_cache_drop(&marker.descriptor);
                lv_image_header_cache_drop(&marker.descriptor);
            }
            marker_storage.reset();
        }
        workspace.reset();
    }
    void update()
    {
        if (!root) return;
        auto* service = api::service();
        std::uint64_t revision = 0;
        if (!service || service->settings(settings, revision) != radio_link::Error::None || !settings.enabled || !settings.presentation.aprs_map_layer)
        {
            lv_obj_add_flag(root, LV_OBJ_FLAG_HIDDEN);
            releaseActive();
            return;
        }
        // Keep the selected entity stable between pointer/key press and click.
        // Refreshing ring slots during a press could open a different station.
        if (marker_storage)
            for (const auto& marker : *marker_storage)
                if (marker.button && lv_obj_has_state(marker.button, LV_STATE_PRESSED)) return;
        if (!marker_storage) marker_storage = std::make_unique<Markers>();
        auto& markers = *marker_storage;
        if (!workspace) workspace = std::make_unique<Workspace>();
        auto& w = *workspace;
        std::size_t ignored_count = 0;
        std::uint64_t model_revision = 0;
        // Contacts and positions share a revision. Never publish a mixed paged
        // projection: hide it and retry at the next tick if the model changes.
        for (std::uint32_t offset = 0; offset < 256;)
        {
            ::aprs::PageResult people;
            const auto limit = static_cast<std::uint16_t>(std::min<std::uint32_t>(16, 256 - offset));
            if (service->contacts({offset, limit}, w.contacts.data(), limit, people) != radio_link::Error::None ||
                people.written > limit || (people.has_more && !people.written) ||
                (offset && people.revision != model_revision))
            {
                lv_obj_add_flag(root, LV_OBJ_FLAG_HIDDEN);
                return;
            }
            model_revision = people.revision;
            for (std::size_t j = 0; j < people.written; ++j)
                if (w.contacts[j].ignored)
                    if (const auto* id = std::get_if<communication::AprsStationId>(&w.contacts[j].address.value))
                        w.ignored[ignored_count++] = *id;
            if (!people.has_more) break;
            offset += static_cast<std::uint32_t>(people.written);
        }
        std::size_t shown = 0;
        bool truncated = false;
        for (std::uint32_t offset = 0; offset < 256 && !truncated;)
        {
            ::aprs::PageResult result;
            const auto limit = static_cast<std::uint16_t>(std::min<std::uint32_t>(16, 256 - offset));
            if (service->stations({offset, limit}, w.positions.data(), limit, result) != radio_link::Error::None ||
                result.written > limit || (result.has_more && !result.written) || result.revision != model_revision)
            {
                lv_obj_add_flag(root, LV_OBJ_FLAG_HIDDEN);
                return;
            }
            for (std::size_t i = 0; i < result.written; ++i)
            {
                const auto& position = w.positions[i];
                const auto* station = std::get_if<communication::AprsStationId>(&position.station.value);
                if (!station || !position.valid || !std::isfinite(position.latitude) || !std::isfinite(position.longitude)) continue;
                if (position.category > 6 || !(settings.presentation.station_category_mask & (1u << position.category))) continue;
                if (settings.presentation.destination_filter.size)
                {
                    const auto& a = settings.presentation.destination_filter;
                    const auto& b = position.destination;
                    if (a.size != b.size || !std::equal(a.bytes.begin(), a.bytes.begin() + a.size, b.bytes.begin(), [](unsigned char x, unsigned char y)
                                                        { return std::toupper(x) == std::toupper(y); })) continue;
                }
                bool ignored = false;
                for (std::size_t j = 0; j < ignored_count; ++j)
                {
                    const auto& peer = w.ignored[j];
                    if (peer.ssid == station->ssid && peer.callsign.size == station->callsign.size && std::equal(peer.callsign.bytes.begin(), peer.callsign.bytes.begin() + peer.callsign.size, station->callsign.bytes.begin()))
                    {
                        ignored = true;
                        break;
                    }
                }
                if (ignored) continue;
                lv_point_t point{};
                if (!project(context, position.latitude, position.longitude, point)) continue;
                if (point.x < 0 || point.y < 0 || point.x >= lv_obj_get_width(root) || point.y >= lv_obj_get_height(root)) continue;
                if (shown == markers.size())
                {
                    truncated = true;
                    break;
                }
                w.visible[shown] = position;
                w.points[shown++] = point;
            }
            if (!result.has_more) break;
            offset += static_cast<std::uint32_t>(result.written);
        }
        lv_obj_remove_flag(root, LV_OBJ_FLAG_HIDDEN);
        for (std::size_t slot = 0; slot < markers.size(); ++slot)
            w.previous[slot] = markers[slot].position;
        const auto slots = detail::assignMapMarkerSlots(w.previous, w.visible, shown);
        std::array<bool, 32> used{};
        for (std::size_t i = 0; i < shown; ++i)
        {
            const auto& position = w.visible[i];
            const auto& station = std::get<communication::AprsStationId>(position.station.value);
            const auto& point = w.points[i];
            auto& marker = markers[slots[i]];
            used[slots[i]] = true;
            // A retired entity's focused button must lose focus before reuse.
            if (marker.button && !detail::sameMapEntity(marker.position, position))
                lv_obj_add_flag(marker.button, LV_OBJ_FLAG_HIDDEN);
            marker.station = station;
            marker.position = position;
            if (!marker.button)
            {
                marker.button = lv_button_create(root);
                lv_obj_remove_style_all(marker.button);
                lv_obj_set_size(marker.button, 30, 30);
                lv_obj_set_style_bg_color(marker.button, lv_color_hex(0xFFFCF5), 0);
                lv_obj_set_style_bg_opa(marker.button, LV_OPA_COVER, 0);
                lv_obj_set_style_radius(marker.button, 5, 0);
                lv_obj_set_style_border_width(marker.button, 1, 0);
                lv_obj_set_style_border_color(marker.button, lv_color_hex(0xE7C98F), 0);
                lv_obj_set_style_border_color(marker.button, lv_color_hex(0xEBA341), LV_STATE_FOCUSED);
                lv_obj_set_style_border_width(marker.button, 2, LV_STATE_FOCUSED);
                marker.image = lv_image_create(marker.button);
                lv_obj_set_pos(marker.image, 2, 2);
                lv_obj_set_style_image_recolor(marker.image, lv_color_hex(0x245B50), 0);
                lv_obj_set_style_image_recolor_opa(marker.image, LV_OPA_COVER, 0);
                marker.overlay = lv_label_create(marker.button);
                lv_obj_set_pos(marker.overlay, 18, 14);
                lv_obj_set_style_text_font(marker.overlay, &lv_font_montserrat_10, 0);
                lv_obj_set_style_bg_color(marker.overlay, lv_color_hex(0x245B50), 0);
                lv_obj_set_style_bg_opa(marker.overlay, LV_OPA_COVER, 0);
                lv_obj_set_style_text_color(marker.overlay, lv_color_white(), 0);
                lv_obj_add_event_cb(
                    marker.button, [](lv_event_t* e)
                    {auto* selected=static_cast<Marker*>(lv_event_get_user_data(e));openPositionInfo(lv_obj_get_parent(lv_event_get_target_obj(e)),selected->position); },
                    LV_EVENT_CLICKED, &marker);
            }
            lv_obj_set_pos(marker.button, point.x - 15, point.y - 15);
            lv_obj_remove_flag(marker.button, LV_OBJ_FLAG_HIDDEN);
            weave::protocol::AprsSymbol symbol;
            weave::protocol::decode_symbol(position.symbol_table, position.symbol_code, symbol);
            const auto* art = weave::protocol::symbol_art(symbol);
            if (art)
            {
                auto& d = marker.descriptor;
                if (d.data != art->alpha)
                {
                    lv_image_cache_drop(&d);
                    lv_image_header_cache_drop(&d);
                    d = {};
                    d.header.magic = LV_IMAGE_HEADER_MAGIC;
                    d.header.cf = LV_COLOR_FORMAT_A8;
                    d.header.w = d.header.h = d.header.stride = 24;
                    d.data_size = 576;
                    d.data = art->alpha;
                    lv_image_set_src(marker.image, &d);
                }
                lv_obj_remove_flag(marker.image, LV_OBJ_FLAG_HIDDEN);
            }
            else lv_obj_add_flag(marker.image, LV_OBJ_FLAG_HIDDEN);
            if (symbol.overlay)
            {
                const char text[] = {symbol.overlay, 0};
                lv_label_set_text(marker.overlay, text);
                lv_obj_remove_flag(marker.overlay, LV_OBJ_FLAG_HIDDEN);
            }
            else lv_obj_add_flag(marker.overlay, LV_OBJ_FLAG_HIDDEN);
        }
        // Hiding the currently focused slot makes LVGL move focus elsewhere.
        // Keep live slots visible throughout refresh; retire only unused ones.
        for (std::size_t i = 0; i < markers.size(); ++i)
            if (!used[i] && markers[i].button) lv_obj_add_flag(markers[i].button, LV_OBJ_FLAG_HIDDEN);
        if (truncated)
        {
            lv_label_set_text(overflow, "APRS 32+");
            lv_obj_remove_flag(overflow, LV_OBJ_FLAG_HIDDEN);
            lv_obj_move_foreground(overflow);
        }
        else lv_obj_add_flag(overflow, LV_OBJ_FLAG_HIDDEN);
    }
};
MapLayer::MapLayer(lv_obj_t* parent, void* context, Project project) : impl_(std::make_unique<Impl>(context, project))
{
    auto& p = *impl_;
    p.root = lv_obj_create(parent);
    lv_obj_remove_style_all(p.root);
    lv_obj_set_size(p.root, LV_PCT(100), LV_PCT(100));
    lv_obj_remove_flag(p.root, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
    lv_obj_add_event_cb(
        p.root, [](lv_event_t* e)
        { static_cast<Impl*>(lv_event_get_user_data(e))->root = nullptr; },
        LV_EVENT_DELETE, &p);
    p.overflow = lv_label_create(p.root);
    lv_obj_align(p.overflow, LV_ALIGN_TOP_RIGHT, -3, 3);
    lv_obj_add_flag(p.overflow, LV_OBJ_FLAG_HIDDEN);
    p.timer = lv_timer_create([](lv_timer_t* t)
                              { static_cast<Impl*>(lv_timer_get_user_data(t))->update(); },
                              200, &p);
    p.update();
}
MapLayer::~MapLayer()
{
    auto& p = *impl_;
    if (p.timer) lv_timer_delete(p.timer);
    p.releaseActive();
    if (p.root) lv_obj_delete(p.root);
}
} // namespace ui::aprs_runtime
