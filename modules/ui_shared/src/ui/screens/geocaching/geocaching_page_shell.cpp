#include "ui/screens/geocaching/geocaching_page_shell.h"
#include "platform/memory/psram_ptr.h"
#include "platform/ui/psram_ui_lease.h"
#include "ui/app_runtime.h"
#include "ui/components/bottom_bar.h"
#include "ui/components/widget_styles.h"
#include "ui/page/page_profile.h"
#include "ui/screens/gps/gps_page_runtime.h"
#include "ui/support/card_location.h"
#include "ui/theme/design_style.h"
#include "ui/theme/layout.h"
#include "ui/widgets/top_bar.h"
#include "ui_lvgl_ux_packs/common/touch_text_editor.h"
#include "ui_presentation/geocaching/local_map_overlay.h"
#include "ui_presentation/map/map_location_request.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <new>

namespace geocaching::ui::shell
{
namespace
{
namespace styles = ::ui::components::widget_styles;
using Section = ::ui::geocaching::Section;
constexpr size_t kVisibleRows = 1;
struct Editor
{
    ::ui::geocaching::DraftInput input;
    std::array<lv_obj_t*, 7> fields{};
    lv_obj_t* container = nullptr;
    lv_obj_t* publication_notice = nullptr;
    lv_obj_t* remove = nullptr;
    lv_obj_t* cancel_remove = nullptr;
    lv_obj_t* archive = nullptr;
    std::array<uint8_t, 64> publication_author{};
    uint32_t previous_revision = 0, publication_revision = 0;
    bool public_confirmation = false;
    bool dirty = false, saving = false, confirming = false, loading = false;
    bool deleting = false, delete_confirmation = false;
    bool archiving = false, archive_reload = false;
};
struct ListWidgets
{
    lv_obj_t* row;
    lv_obj_t* summary[3];
};

struct DetailWidgets
{
    lv_obj_t *heading, *description, *hint_card, *hint, *metadata, *remove, *archive;
};

struct PageState
{
    ::platform::ui::PsramUiLease memory_lease;
    ::ui::support::CardLocation* location = nullptr;
    Editor* editor = nullptr;
    ::ui::geocaching::Snapshot snapshot;
    ::ui::widgets::TopBar topbar;
    const ::ui::page::Host* host = nullptr;
    lv_obj_t *root = nullptr, *list = nullptr, *status = nullptr;
    lv_obj_t *refresh = nullptr, *previous = nullptr, *next = nullptr, *range = nullptr;
    lv_obj_t* tab_bar = nullptr;
    // Only one view occupies the list container. Reset its bindings on each transition.
    union
    {
        ListWidgets browse{};
        DetailWidgets detail;
    };
    std::array<lv_obj_t*, 3> tabs{};
    lv_group_t *group = nullptr, *previous_group = nullptr;
    lv_timer_t* timer = nullptr;
    ::ui::geocaching::Source* rendered_source = nullptr;
    size_t offset = 0, rendered_offset = 0, row_count = 0;
    size_t detail_index = 0;
    uint64_t detail_generation = 0;
    uint8_t detail_status = 255;
    Section section = Section::Discover, rendered_section = Section::Discover;
    std::array<uint8_t, 32> selected_id{}, detail_hash{};
    bool valid = false, details = false;
    bool detail_delete_confirmation = false, detail_deleting = false;
    bool archive_confirmation = false, detail_archiving = false;
};
static_assert(sizeof(PageState) <= 640, "Page state must not contain an entire result list");
::ui::geocaching::Source* source = nullptr;
PageState* page = nullptr;
struct MapOverlay : ::ui::geocaching::LocalMapOverlay
{
    ::platform::ui::PsramUiLease memory_lease;
};
MapOverlay* local_map = nullptr;
struct MapVisit
{
    ::ui::map::MapLocationRequest location;
    bool picking = false;
    ::gps::ui::runtime::MapTarget target;
    std::array<uint8_t, 32> selected_id{};
    uint64_t overlay_generation = 0;
    ::ui::page::Host host;
    lv_obj_t* parent = nullptr;
};
MapVisit* map_visit = nullptr;

void refreshView();
void closeDetails();
void showDetails(const ::ui::geocaching::Item& item, size_t index, bool hint_first = false);
void openEditor(const ::ui::geocaching::Item* item);
void editorBack();
void saveEditor();
void closeEditor();
void previewPublication();

void updateEditorLocation()
{
    if (!page || !page->editor) return;
    auto& editor = *page->editor;
    if (editor.input.has_coordinates)
        lv_label_set_text_fmt(editor.fields[2], "%.7f, %.7f", editor.input.latitude_e7 / 10000000.0, editor.input.longitude_e7 / 10000000.0);
    else lv_label_set_text(editor.fields[2], "No location selected");
}

// The paused refresh timer belongs to this visit. Reuse it after the
// current input event, even when LVGL cannot allocate an async payload.
void requestMapReturn(void*)
{
    if (!page || !page->timer || !map_visit) return;
    lv_timer_resume(page->timer);
    lv_timer_ready(page->timer);
}

void returnFromMap(void*)
{
    if (!map_visit) return;
    ::gps::ui::runtime::exit(map_visit->parent);
    bool invalid_location = false;
    if (map_visit->picking && page && page->editor)
    {
        const auto& result = map_visit->location.result;
        if (result.state == ::ui::map::MapLocationSelectionState::Picked)
        {
            if (std::isfinite(result.latitude) && std::isfinite(result.longitude) &&
                result.latitude >= -90 && result.latitude <= 90 && result.longitude >= -180 && result.longitude <= 180)
            {
                auto& editor = *page->editor;
                editor.input.latitude_e7 = static_cast<int32_t>(std::llround(result.latitude * 10000000.0));
                const auto longitude = std::llround(result.longitude * 10000000.0);
                editor.input.longitude_e7 = static_cast<int32_t>(longitude == 1800000000 ? -1800000000 : longitude);
                editor.input.has_coordinates = true;
                editor.dirty = true;
                updateEditorLocation();
            }
            else invalid_location = true;
        }
    }
    ::platform::memory::destroyPsram(map_visit);
    map_visit = nullptr;
    if (!page) return;
    lv_obj_remove_flag(page->root, LV_OBJ_FLAG_HIDDEN);
    set_default_group(page->group);
    if (page->timer) lv_timer_resume(page->timer);
    refreshView();
    if (invalid_location) lv_label_set_text(page->status, "Invalid map location; previous position retained");
    else if (page->editor) lv_label_set_text(page->status, "Editing local draft");
    if (page->group) lv_group_focus_obj(page->editor ? page->editor->fields[1] : page->topbar.back_btn);
}

void openLocationMap(void*)
{
    if (!page || !page->timer || !page->editor || map_visit || page->editor->saving || page->editor->loading || page->editor->public_confirmation) return;
    map_visit = ::platform::memory::createPsram<MapVisit>();
    if (!map_visit)
    {
        lv_label_set_text(page->status, "Cannot open map; edits retained");
        return;
    }
    map_visit->picking = true;
    const auto& input = page->editor->input;
    map_visit->location.has_initial_viewport = input.has_coordinates;
    map_visit->location.initial_viewport.center_lat = input.latitude_e7 / 10000000.0;
    map_visit->location.initial_viewport.center_lon = input.longitude_e7 / 10000000.0;
    map_visit->parent = lv_obj_get_parent(page->root);
    map_visit->host.request_exit = requestMapReturn;
    lv_obj_add_flag(page->root, LV_OBJ_FLAG_HIDDEN);
    if (page->timer) lv_timer_pause(page->timer);
    for (auto* indev = lv_indev_get_next(nullptr); indev; indev = lv_indev_get_next(indev)) lv_indev_wait_release(indev);
    ::gps::ui::runtime::enter(&map_visit->host, map_visit->parent, ::gps::ui::shell::Projection::Map, &map_visit->location);
    if (map_visit->location.result.state != ::ui::map::MapLocationSelectionState::Selecting)
    {
        returnFromMap(nullptr);
        if (page) lv_label_set_text(page->status, "Map unavailable; edits retained");
    }
}

bool openMap(const ::ui::geocaching::Item& item)
{
    if (!page || !page->timer || map_visit || !item.downloaded) return false;
    map_visit = ::platform::memory::createPsram<MapVisit>();
    if (!map_visit) return false;
    map_visit->target.latitude_e7 = item.latitude_e7;
    map_visit->target.longitude_e7 = item.longitude_e7;
    map_visit->selected_id = item.id;
    map_visit->target.overlay_context = map_visit;
    map_visit->target.append_overlays = [](void* context, ::ui::map::MapOverlaySnapshot& overlays)
    {
        if (!source) return;
        auto& visit = *static_cast<MapVisit*>(context);
        ::ui::geocaching::Snapshot saved;
        source->snapshot(Section::Downloaded, saved);
        visit.overlay_generation = saved.generation;
        ::ui::geocaching::Item cached;
        for (size_t index = 0; index < saved.count; ++index)
        {
            if (overlays.item_count == ::ui::map::MapOverlaySnapshot::kMaxItems)
            {
                overlays.truncated = true;
                break;
            }
            if (!source->item(Section::Downloaded, index, saved.generation, cached)) break;
            if (!cached.downloaded || cached.id == visit.selected_id) continue;
            auto& marker = overlays.items[overlays.item_count++];
            marker = ::ui::map::MapOverlayItem{};
            marker.kind = ::ui::map::MapOverlayKind::Geocache;
            marker.stable_id = static_cast<uint32_t>(index + 1);
            marker.point.valid = true;
            marker.point.lat = cached.latitude_e7 / 10000000.0;
            marker.point.lon = cached.longitude_e7 / 10000000.0;
            ::ui::copyText(marker.label, cached.name.data());
        }
    };
    map_visit->target.select_overlay = [](void* context, uint32_t id)
    {
        if (!page || !source) return;
        const auto& visit = *static_cast<MapVisit*>(context);
        if (id)
        {
            ::ui::geocaching::Item selected;
            if (!source->item(Section::Downloaded, id - 1, visit.overlay_generation, selected) || !selected.downloaded) return;
            page->section = Section::Downloaded;
            page->snapshot.generation = visit.overlay_generation;
            showDetails(selected, id - 1);
        }
        requestMapReturn(nullptr);
    };
    std::snprintf(map_visit->target.name, sizeof(map_visit->target.name), "%s", item.name.data());
    map_visit->parent = lv_obj_get_parent(page->root);
    map_visit->host.request_exit = requestMapReturn;
    lv_obj_add_flag(page->root, LV_OBJ_FLAG_HIDDEN);
    if (page->timer) lv_timer_pause(page->timer);
    if (::gps::ui::runtime::enter_target(&map_visit->host, map_visit->parent, map_visit->target)) return true;
    ::platform::memory::destroyPsram(map_visit);
    map_visit = nullptr;
    lv_obj_remove_flag(page->root, LV_OBJ_FLAG_HIDDEN);
    if (page->timer) lv_timer_resume(page->timer);
    set_default_group(page->group);
    return false;
}

bool cacheKeys(lv_event_t* event, uint32_t key);
void keyEvent(lv_event_t* event)
{
    if (!page) return;
    const auto key = lv_event_get_key(event);
    if (key == LV_KEY_ESC)
    {
        lv_event_stop_processing(event);
        if (page->editor) editorBack();
        else if (page->details) closeDetails();
        else if (page->host) ::ui::page::request_exit(page->host);
    }
    else if (page->editor && page->group &&
             (lv_group_get_editing(page->group) ||
              (lv_indev_active() && lv_indev_get_type(lv_indev_active()) == LV_INDEV_TYPE_KEYPAD &&
               (lv_obj_check_type(lv_event_get_target_obj(event), &lv_textarea_class) ||
                lv_obj_check_type(lv_event_get_target_obj(event), &lv_dropdown_class))))) return;
    else if (!page->details && !page->editor && cacheKeys(event, key)) return;
    else if (!page->details && !page->editor && lv_event_get_target(event) == page->browse.row &&
             (key == LV_KEY_DOWN || key == LV_KEY_RIGHT || key == LV_KEY_UP || key == LV_KEY_LEFT))
    {
        auto* target = key == LV_KEY_DOWN || key == LV_KEY_RIGHT ? page->next : page->previous;
        lv_event_stop_processing(event);
        if (!lv_obj_has_state(target, LV_STATE_DISABLED)) lv_obj_send_event(target, LV_EVENT_CLICKED, nullptr);
    }
    else if (page->details && (key == LV_KEY_DOWN || key == LV_KEY_UP))
        lv_obj_scroll_by(page->list, 0, key == LV_KEY_DOWN ? -28 : 28, LV_ANIM_OFF);
    else if (page->group && (key == LV_KEY_DOWN || key == LV_KEY_RIGHT)) lv_group_focus_next(page->group);
    else if (page->group && (key == LV_KEY_UP || key == LV_KEY_LEFT)) lv_group_focus_prev(page->group);
}
void addFocusable(lv_obj_t* object)
{
    if (page->group) lv_group_add_obj(page->group, object);
    const auto event = lv_obj_check_type(object, &lv_textarea_class)
                           ? static_cast<lv_event_code_t>(LV_EVENT_KEY | LV_EVENT_PREPROCESS)
                           : LV_EVENT_KEY;
    lv_obj_add_event_cb(object, keyEvent, event, nullptr);
}
void setEnabled(lv_obj_t* object, bool enabled)
{
    if (page->group) lv_group_remove_obj(object);
    if (enabled)
    {
        lv_obj_remove_state(object, LV_STATE_DISABLED);
        if (page->group) lv_group_add_obj(page->group, object);
    }
    else lv_obj_add_state(object, LV_STATE_DISABLED);
}
lv_obj_t* button(lv_obj_t* parent, const char* text, lv_coord_t height)
{
    auto* object = lv_button_create(parent);
    lv_obj_remove_style_all(object);
    styles::apply_btn_filter(object);
    lv_obj_set_style_pad_hor(object, 6, 0);
    lv_obj_set_style_pad_ver(object, 2, 0);
    lv_obj_set_style_opa(object, LV_OPA_50, LV_STATE_DISABLED);
    lv_obj_set_height(object, height);
    auto* label = lv_label_create(object);
    lv_obj_set_user_data(object, label);
    lv_label_set_text(label, text);
    lv_obj_center(label);
    addFocusable(object);
    return object;
}
lv_obj_t* buttonLabel(lv_obj_t* object)
{
    return static_cast<lv_obj_t*>(lv_obj_get_user_data(object));
}
void refreshDetailText()
{
    if (!page || !page->details || !source) return;
    source->readDetail(
        page->selected_id, page->detail_hash,
        [](const ::ui::geocaching::DetailView& view, void*)
        {
            auto& p = *page;
            const auto status = static_cast<uint8_t>(view.status);
            if (p.detail_status == status) return;
            p.detail_status = status;
            if (p.detail.archive && view.can_archive) lv_obj_remove_flag(p.detail.archive, LV_OBJ_FLAG_HIDDEN);
            auto* description = p.detail.description;
            auto* hint_card = p.detail.hint_card;
            auto* hint = p.detail.hint;
            if (view.status == ::ui::geocaching::DetailStatus::Ready)
            {
                lv_label_set_text_fmt(description, "%.*s", int(view.description.size()), view.description.empty() ? "" : view.description.data());
                if (view.description.empty()) lv_label_set_text(description, "No description provided.");
                lv_label_set_text_fmt(hint, "%.*s", int(view.hint.size()), view.hint.empty() ? "" : view.hint.data());
                if (view.hint.empty() && lv_obj_get_index(hint_card) == 0)
                {
                    lv_label_set_text(hint, "No hint provided.");
                    lv_obj_remove_flag(hint_card, LV_OBJ_FLAG_HIDDEN);
                }
                else if (view.hint.empty()) lv_obj_add_flag(hint_card, LV_OBJ_FLAG_HIDDEN);
                else lv_obj_remove_flag(hint_card, LV_OBJ_FLAG_HIDDEN);
            }
            else
            {
                if (view.status == ::ui::geocaching::DetailStatus::Pending) lv_label_set_text(description, "Loading details...");
                else lv_label_set_text_fmt(description, "%.*s", int(view.error.size()), view.error.empty() ? "" : view.error.data());
                lv_obj_add_flag(hint_card, LV_OBJ_FLAG_HIDDEN);
            }
        },
        nullptr);
}
void updateListControls(PageState& p)
{
    lv_label_set_text(p.status, p.snapshot.status.data());
    if (p.row_count > 1)
        lv_label_set_text_fmt(p.range, "%lu-%lu / %lu%s",
                              static_cast<unsigned long>(p.offset + 1), static_cast<unsigned long>(p.offset + p.row_count),
                              static_cast<unsigned long>(p.snapshot.count), p.snapshot.has_more ? "+" : "");
    else
        lv_label_set_text_fmt(p.range, "%lu / %lu%s",
                              static_cast<unsigned long>(p.row_count ? p.offset + 1 : 0),
                              static_cast<unsigned long>(p.snapshot.count), p.snapshot.has_more ? "+" : "");
    setEnabled(p.refresh, p.section == Section::Published ? p.snapshot.can_create : p.snapshot.can_refresh);
    lv_label_set_text(buttonLabel(p.refresh), p.section == Section::Published ? "New" : "Refresh");
    setEnabled(p.previous, p.offset != 0);
    setEnabled(p.next, (p.offset + p.row_count < p.snapshot.count || p.snapshot.has_more) && p.row_count != 0 && p.valid);
}

#include "geocaching_interaction.inc"

void refreshView()
{
    if (!page) return;
    if (page->editor)
    {
        auto& editor = *page->editor;
        if (editor.loading)
        {
            ::ui::geocaching::Item item;
            std::copy(editor.input.id.begin(), editor.input.id.end(), item.id.begin());
            openEditor(&item);
            return;
        }
        if (editor.remove)
        {
            setEnabled(editor.remove, !editor.saving && !editor.public_confirmation && !editor.confirming);
            setEnabled(editor.cancel_remove, !editor.saving);
        }
        if (editor.archive) setEnabled(editor.archive, !editor.loading && !editor.saving && !editor.public_confirmation && !editor.dirty);
        if (editor.archive_reload && source)
        {
            const auto read = source->readDraft(
                editor.input.id,
                [](const ::ui::geocaching::DraftInput& input, void* context)
                { static_cast<Editor*>(context)->input.generation = input.generation; },
                &editor);
            if (read == ::ui::geocaching::DraftReadStatus::Pending) return;
            editor.archive_reload = false;
            editor.archiving = false;
            editor.dirty = false;
            for (auto* field : editor.fields) lv_obj_remove_state(field, LV_STATE_DISABLED);
            lv_obj_remove_state(editor.container, LV_STATE_DISABLED);
            setEnabled(page->next, true);
            if (read == ::ui::geocaching::DraftReadStatus::Ready) previewPublication();
            else lv_label_set_text(page->status, "Archive retained locally; reopen to retry publication");
            return;
        }
        if (!editor.confirming && !editor.public_confirmation && !editor.saving && editor.input.generation)
        {
            lv_obj_remove_flag(page->previous, LV_OBJ_FLAG_HIDDEN);
            lv_label_set_text(buttonLabel(page->previous), editor.input.state == 2 ? "Archive" : "Publish");
            if (lv_obj_has_state(page->previous, LV_STATE_DISABLED) != editor.dirty) setEnabled(page->previous, !editor.dirty);
        }
        if (editor.saving && source)
        {
            const auto status = source->draftSaveStatus(editor.input.id, editor.input.generation);
            if (status == ::ui::geocaching::DraftSaveStatus::Saved)
            {
                if (editor.archiving)
                {
                    editor.saving = false;
                    editor.archive_reload = true;
                    lv_label_set_text(page->status, "Archive saved locally; preparing publication...");
                    return;
                }
                closeEditor();
                return;
            }
            if (status == ::ui::geocaching::DraftSaveStatus::Failed)
            {
                editor.saving = false;
                for (auto* field : editor.fields) lv_obj_remove_state(field, LV_STATE_DISABLED);
                lv_obj_remove_state(editor.container, LV_STATE_DISABLED);
                lv_label_set_text(page->status, editor.deleting ? "Delete failed; cache retained" : "Save failed; edits retained");
                setEnabled(page->next, true);
            }
        }
        return;
    }
    if (page->details)
    {
        if (!source) return;
        if (page->detail_archiving)
        {
            const auto result = source->archiveStatus(page->selected_id);
            if (result == ::ui::geocaching::DraftSaveStatus::Pending) return;
            page->detail_archiving = false;
            lv_label_set_text(buttonLabel(page->detail.archive), result == ::ui::geocaching::DraftSaveStatus::Saved ? "Archived; directory confirmed" : "Archive unconfirmed; retry");
            setEnabled(page->detail.archive, result != ::ui::geocaching::DraftSaveStatus::Saved);
            if (result == ::ui::geocaching::DraftSaveStatus::Failed)
                source->readDetail(
                    page->selected_id, page->detail_hash, [](const ::ui::geocaching::DetailView& view, void*)
                    {
                    if (!view.archive_error.empty()) lv_label_set_text_fmt(buttonLabel(page->detail.archive), "Archive: %.*s", int(view.archive_error.size()), view.archive_error.data()); },
                    nullptr);
            return;
        }
        if (page->detail_deleting)
        {
            const auto result = source->downloadedRemovalStatus(page->selected_id, page->detail_hash);
            if (result == ::ui::geocaching::DraftSaveStatus::Pending) return;
            page->detail_deleting = false;
            if (result == ::ui::geocaching::DraftSaveStatus::Saved)
            {
                closeDetails();
                return;
            }
            auto* action = page->detail.remove;
            setEnabled(action, true);
            lv_label_set_text(buttonLabel(action), "Delete failed; retry");
            return;
        }
        refreshDetailText();
        ::ui::geocaching::Snapshot current;
        source->snapshot(page->section, current);
        if (current.busy) return;
        if (current.generation == page->detail_generation) return;
        ::ui::geocaching::Item item;
        const bool same = source->item(page->section, page->detail_index, current.generation, item) &&
                          item.id == page->selected_id && item.revision_hash == page->detail_hash;
        lv_label_set_text(page->status, current.status.data());
        if (same)
        {
            lv_label_set_text(page->detail.metadata, item.detail.data());
            lv_label_set_text(page->detail.heading, item.downloaded ? "GEOCACHE  /  SAVED OFFLINE" : "GEOCACHE");
        }
        lv_label_set_text(buttonLabel(page->next), same && item.downloaded ? "Open map" : "Save offline");
        setEnabled(page->next, same && (item.can_download || item.downloaded));
        page->detail_generation = current.generation;
        return;
    }
    auto& p = *page;
    const auto old_generation = p.snapshot.generation;
    auto* focused = p.group ? lv_group_get_focused(p.group) : nullptr;
    bool focus_survives = focused != nullptr;
    for (auto* object = focused; object; object = lv_obj_get_parent(object))
        if (object == p.list) focus_survives = false;
    std::array<uint8_t, 32> focused_id{};
    const bool focused_row = p.row_count && focused == p.browse.row;
    if (focused_row) focused_id = p.selected_id;
    ::ui::geocaching::Snapshot current;
    if (source) source->snapshot(p.section, current);
    else std::snprintf(current.status.data(), current.status.size(), "Geocaching service unavailable");
    if (current.busy && p.valid && p.rendered_source == source && p.rendered_section == p.section &&
        p.rendered_offset == p.offset) return;
    const bool controls_changed = p.snapshot.can_create != current.can_create || p.snapshot.can_refresh != current.can_refresh ||
                                  p.snapshot.has_more != current.has_more || std::strcmp(p.snapshot.status.data(), current.status.data());
    const auto old_count = p.snapshot.count;
    p.snapshot = current;
    const auto mode = cacheMode();
    const size_t rows = mode == 2 ? 4 : kVisibleRows;
    if (p.offset >= p.snapshot.count && !(mode && current.busy))
        p.offset = p.snapshot.count ? ((p.snapshot.count - 1) / rows) * rows : 0;
    if (source) source->requestWindow(p.section, p.offset, rows);
    if (p.valid && p.rendered_source == source && p.rendered_section == p.section &&
        p.rendered_offset == p.offset && old_generation == p.snapshot.generation && old_count == p.snapshot.count)
    {
        if (mode == 1 && p.row_count && p.location)
            cacheLocation(p, p.location->valid, p.location->latitude, p.location->longitude);
        else if (!mode && p.row_count && p.location)
            ::ui::support::updateCardLocation(p.location, p.location->valid, p.location->latitude, p.location->longitude,
                                              p.browse.summary[1], p.browse.summary[0]);
        if (controls_changed) updateListControls(p);
        return;
    }
    p.valid = !current.busy;
    p.rendered_source = source;
    p.rendered_section = p.section;
    p.rendered_offset = p.offset;
    for (size_t i = 0; i < p.tabs.size(); ++i)
    {
        if (i == static_cast<size_t>(p.section)) lv_obj_add_state(p.tabs[i], LV_STATE_CHECKED);
        else lv_obj_remove_state(p.tabs[i], LV_STATE_CHECKED);
    }
    ::ui::geocaching::Item item;
    if (mode)
    {
        cacheRender(p, mode, focused, item);
        return;
    }
    if (!p.browse.row)
    {
        lv_obj_clean(p.list);
        auto* row = p.browse.row = button(p.list, "", 0);
        lv_obj_set_width(row, LV_PCT(100));
        lv_obj_set_flex_grow(row, 1);
        lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
        lv_obj_set_style_pad_all(row, 6, 0);
        lv_obj_set_style_bg_color(row, lv_color_hex(0xFFFCF5), 0);
        lv_obj_set_style_border_color(row, lv_color_hex(0xE7C98F), 0);
        lv_obj_set_style_border_width(row, 1, 0);
        lv_obj_set_style_radius(row, 10, 0);
        auto* label = buttonLabel(row);
        lv_obj_set_width(label, LV_PCT(100));
        lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_font(label, ::ui::page_profile::resolve_body_font(), 0);
        lv_obj_set_style_text_color(label, lv_color_hex(0x6B4A1E), 0);
        lv_obj_set_style_bg_color(label, lv_color_hex(0xF6E6C8), 0);
        lv_obj_set_style_bg_opa(label, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(label, 5, 0);
        lv_obj_set_style_pad_all(label, 4, 0);
        for (unsigned i = 0; i < 3; ++i)
        {
            auto* summary = p.browse.summary[i] = lv_label_create(row);
            lv_obj_set_width(summary, LV_PCT(100));
            lv_label_set_long_mode(summary, LV_LABEL_LONG_DOT);
            lv_obj_set_style_text_font(summary, ::ui::page_profile::resolve_caption_font(), 0);
            lv_obj_set_style_text_color(summary, lv_color_hex(i == 0 ? 0x245B50 : 0x66675F), 0);
            lv_obj_set_style_bg_color(summary, lv_color_hex(i == 0 ? 0xE4EFEB : 0xEEEDE7), 0);
            lv_obj_set_style_bg_opa(summary, LV_OPA_COVER, 0);
            lv_obj_set_style_radius(summary, 5, 0);
            lv_obj_set_style_pad_all(summary, 4, 0);
            if (i == 0) lv_obj_set_style_text_font(summary, ::ui::page_profile::resolve_title_font(), 0);
            if (i == 1) lv_label_set_long_mode(summary, LV_LABEL_LONG_SCROLL);
        }
        lv_obj_add_event_cb(
            row, [](lv_event_t*)
            {
            if (!page || !source) return;
            ::ui::geocaching::Item selected;
            if (page->row_count && page->valid &&
                source->item(page->section, page->offset, page->snapshot.generation, selected) &&
                selected.id == page->selected_id)
            { const auto index = page->offset; source->open(selected, page->snapshot.generation); if (page) showDetails(selected, index); }
            else { page->valid = false; refreshView(); } },
            LV_EVENT_CLICKED, nullptr);
        lv_obj_add_event_cb(
            row, [](lv_event_t*)
            {
            if (!page || page->details || page->editor) return;
            auto* input = lv_indev_get_act();
            if (!input) return;
            const auto direction = lv_indev_get_gesture_dir(input);
            auto* target = direction == LV_DIR_TOP || direction == LV_DIR_LEFT ? page->next :
                           direction == LV_DIR_BOTTOM || direction == LV_DIR_RIGHT ? page->previous : nullptr;
            if (target && !lv_obj_has_state(target, LV_STATE_DISABLED)) lv_obj_send_event(target, LV_EVENT_CLICKED, nullptr); },
            LV_EVENT_GESTURE, nullptr);
    }
    p.row_count = 0;
    if (p.offset < p.snapshot.count)
    {
        if (source && source->item(p.section, p.offset, p.snapshot.generation, item))
        {
            p.row_count = 1;
            p.selected_id = item.id;
            auto* card = p.browse.row;
            lv_label_set_text(buttonLabel(card), item.name.data());
            ::ui::support::updateCardLocation(p.location, item.has_coordinates, item.latitude_e7 / 10000000.0, item.longitude_e7 / 10000000.0,
                                              p.browse.summary[1], p.browse.summary[0]);
            auto* status = p.browse.summary[2];
            if (item.is_draft && item.publication_revision)
                lv_label_set_text_fmt(status, "v%lu | %s", static_cast<unsigned long>(item.publication_revision),
                                      item.publication_confirmed ? "Directory confirmed" : "Unconfirmed");
            else lv_label_set_text(status, item.is_draft ? "Local draft" : item.downloaded ? "Saved offline"
                                                                                           : "Shared cache");
        }
        else p.valid = false;
    }
    setEnabled(p.browse.row, p.row_count && p.valid);
    if (!p.row_count)
    {
        lv_label_set_text(buttonLabel(p.browse.row), p.snapshot.busy || !p.valid ? "Loading caches..." : source ? "No caches in this view"
                                                                                                                : "No cached items");
        for (auto* summary : p.browse.summary) lv_label_set_text(summary, "");
    }
    updateListControls(p);
    if (p.group)
    {
        if (focused_row)
        {
            auto* restore = p.tabs[static_cast<size_t>(p.section)];
            if (p.row_count && p.selected_id == focused_id) restore = p.browse.row;
            lv_group_focus_obj(restore);
        }
        else if (focus_survives && !lv_obj_has_state(focused, LV_STATE_DISABLED)) lv_group_focus_obj(focused);
        else lv_group_focus_obj(p.tabs[static_cast<size_t>(p.section)]);
    }
}
void closeDetails()
{
    if (!page) return;
    if (page->details && cacheMode())
        page->offset = cacheAnchor(page->detail_index);
    if (page->details && source) source->closeDetail();
    if (page->details) page->browse = ListWidgets{};
    page->details = false;
    page->detail_delete_confirmation = page->detail_deleting = false;
    page->archive_confirmation = page->detail_archiving = false;
    page->valid = false;
    lv_obj_remove_flag(page->tab_bar, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(page->status, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_style_pad_all(page->list, 3, 0);
    lv_obj_set_style_pad_row(page->list, 3, 0);
    lv_obj_remove_local_style_prop(page->range, LV_STYLE_TEXT_FONT, 0);
    lv_obj_remove_local_style_prop(page->next, LV_STYLE_BG_COLOR, 0);
    lv_obj_remove_local_style_prop(page->next, LV_STYLE_TEXT_COLOR, 0);
    lv_obj_remove_local_style_prop(page->next, LV_STYLE_BORDER_COLOR, 0);
    lv_obj_remove_flag(page->previous, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_width(page->next, ::ui::page_profile::current().control_button_height);
    lv_label_set_text(buttonLabel(page->next), LV_SYMBOL_RIGHT);
    lv_obj_remove_flag(page->list, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_scroll_to_y(page->list, 0, LV_ANIM_OFF);
    refreshView();
}
lv_obj_t* detailCard(lv_obj_t* parent, const char* heading, bool highlighted = false, lv_obj_t** heading_out = nullptr)
{
    auto* card = lv_obj_create(parent);
    lv_obj_remove_style_all(card);
    lv_obj_set_width(card, LV_PCT(100));
    lv_obj_set_height(card, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(card, 10, 0);
    lv_obj_set_style_pad_row(card, 6, 0);
    lv_obj_set_style_radius(card, 8, 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(card, lv_color_hex(highlighted ? 0xE7ECDD : 0xFFFAEF), 0);
    lv_obj_set_style_border_width(card, 1, 0);
    lv_obj_set_style_border_color(card, lv_color_hex(highlighted ? 0xB5C5A5 : ::ui::theme::widgets::kBorder), 0);
    lv_obj_remove_flag(card, LV_OBJ_FLAG_SCROLLABLE);
    auto* label = lv_label_create(card);
    lv_obj_set_width(label, LV_PCT(100));
    if (heading_out) *heading_out = label;
    lv_label_set_text(label, heading);
    lv_obj_set_style_text_font(label, ::ui::page_profile::resolve_caption_font(), 0);
    lv_obj_set_style_text_letter_space(label, 1, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(highlighted ? 0x365D45 : ::ui::theme::widgets::kTextMuted), 0);
    return card;
}
lv_obj_t* detailBody(lv_obj_t* card, const char* text)
{
    auto* label = lv_label_create(card);
    lv_obj_set_width(label, LV_PCT(100));
    lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
    lv_label_set_text(label, text);
    styles::apply_label_primary(label);
    lv_obj_set_style_text_line_space(label, 4, 0);
    return label;
}
void showDetails(const ::ui::geocaching::Item& item, size_t index, bool hint_first)
{
    if (item.is_draft)
    {
        openEditor(&item);
        return;
    }
    auto& p = *page;
    p.details = true;
    p.detail_status = 255;
    p.detail_index = index;
    p.detail_generation = p.snapshot.generation;
    p.selected_id = item.id;
    p.detail_hash = item.revision_hash;
    p.detail_delete_confirmation = p.detail_deleting = false;
    p.archive_confirmation = p.detail_archiving = false;
    lv_obj_clean(p.list);
    p.detail = DetailWidgets{};
    p.row_count = 0;
    lv_obj_add_flag(p.tab_bar, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(p.status, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_style_pad_all(p.list, 8, 0);
    lv_obj_set_style_pad_row(p.list, 8, 0);
    lv_obj_add_flag(p.list, LV_OBJ_FLAG_SCROLLABLE);
    auto* hero = detailCard(p.list, item.downloaded ? "GEOCACHE  /  SAVED OFFLINE" : "GEOCACHE", false, &p.detail.heading);
    lv_obj_set_style_border_side(hero, LV_BORDER_SIDE_LEFT, 0);
    lv_obj_set_style_border_width(hero, 3, 0);
    lv_obj_set_style_border_color(hero, lv_color_hex(0x567A52), 0);
    auto* title = detailBody(hero, item.name.data());
#if LV_FONT_MONTSERRAT_20
    lv_obj_set_style_text_font(title, &lv_font_montserrat_20, 0);
#else
    lv_obj_set_style_text_font(title, ::ui::page_profile::resolve_title_font(), 0);
#endif
    p.detail.description = detailBody(detailCard(p.list, "ABOUT THIS CACHE"), "Loading details...");
    auto* hint = p.detail.hint_card = detailCard(p.list, LV_SYMBOL_EYE_OPEN "  HINT", true);
    p.detail.hint = detailBody(hint, "");
    if (hint_first) lv_obj_move_to_index(hint, 0);
    lv_obj_add_flag(hint, LV_OBJ_FLAG_HIDDEN);
    auto* metadata = p.detail.metadata = detailBody(detailCard(p.list, "LOCATION & DETAILS"), item.detail.data());
    lv_obj_set_style_text_font(metadata, ::ui::page_profile::resolve_caption_font(), 0);
    lv_obj_set_style_text_color(metadata, lv_color_hex(::ui::theme::widgets::kTextMuted), 0);
    if (item.downloaded)
    {
        auto* remove = p.detail.remove = button(p.list, "Delete local copy", ::ui::page_profile::current().control_button_height);
        lv_obj_set_width(remove, LV_PCT(100));
        lv_obj_set_height(remove, LV_SIZE_CONTENT);
        auto* label = buttonLabel(remove);
        lv_label_set_text(label, "Delete local copy");
        lv_obj_set_width(label, LV_PCT(100));
        lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
        if (p.group) lv_group_add_obj(p.group, remove);
        lv_obj_add_event_cb(
            remove, [](lv_event_t* event)
            {
            if (!page || !page->details || !source || page->detail_deleting) return;
            auto* button = static_cast<lv_obj_t*>(lv_event_get_target(event));
            if (!page->detail_delete_confirmation)
            {
                page->detail_delete_confirmation = true;
                lv_label_set_text(buttonLabel(button), "Confirm local delete");
                return;
            }
            ::ui::geocaching::Item selected;
            selected.id = page->selected_id;
            selected.revision_hash = page->detail_hash;
            selected.downloaded = true;
            if (!source->removeDownloaded(selected))
            {
                lv_label_set_text(buttonLabel(button), "Busy; retry local delete");
                return;
            }
            page->detail_deleting = true;
            lv_label_set_text(buttonLabel(button), "Deleting local copy...");
            setEnabled(button, false);
            setEnabled(page->next, false); },
            LV_EVENT_CLICKED, nullptr);
    }
    p.detail.archive = button(p.list, "Archive public cache", ::ui::page_profile::current().control_button_height);
    lv_obj_set_width(p.detail.archive, LV_PCT(100));
    lv_obj_set_height(p.detail.archive, LV_SIZE_CONTENT);
    auto* archive_label = buttonLabel(p.detail.archive);
    lv_label_set_text(archive_label, "Archive public cache");
    lv_obj_set_width(archive_label, LV_PCT(100));
    lv_obj_set_style_text_align(archive_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_add_flag(p.detail.archive, LV_OBJ_FLAG_HIDDEN);
    if (p.group) lv_group_add_obj(p.group, p.detail.archive);
    lv_obj_add_event_cb(
        p.detail.archive, [](lv_event_t*)
        {
        if (!page || !source || page->detail_archiving || page->detail_deleting) return;
        if (!page->archive_confirmation)
        {
            page->archive_confirmation = true;
            lv_label_set_text(buttonLabel(page->detail.archive), "Confirm public archive");
            return;
        }
        if (!source->archiveCache(page->selected_id, page->detail_hash))
        {
            lv_label_set_text(buttonLabel(page->detail.archive), "Archive unavailable; retry");
            return;
        }
        page->detail_archiving = true;
        setEnabled(page->detail.archive, false);
        lv_label_set_text(buttonLabel(page->detail.archive), "Awaiting directory confirmation..."); },
        LV_EVENT_CLICKED, nullptr);
    refreshDetailText();
    lv_obj_scroll_to_y(p.list, 0, LV_ANIM_OFF);
    lv_label_set_text(p.range, "Scroll " LV_SYMBOL_DOWN);
    lv_obj_set_style_text_font(p.range, ::ui::page_profile::resolve_caption_font(), 0);
    lv_label_set_text(buttonLabel(p.refresh), "Back");
    setEnabled(p.refresh, true);
    setEnabled(p.previous, false);
    lv_obj_add_flag(p.previous, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_width(p.next, ::ui::page_profile::current().control_button_min_width + 20);
    lv_obj_set_style_bg_color(p.next, lv_color_hex(0x45694D), 0);
    lv_obj_set_style_border_color(p.next, lv_color_hex(0x45694D), 0);
    lv_obj_set_style_text_color(p.next, lv_color_hex(0xFFFFFF), 0);
    lv_label_set_text(buttonLabel(p.next), item.downloaded ? "Open map" : "Save offline");
    setEnabled(p.next, item.can_download || item.downloaded);
    if (p.group) lv_group_focus_obj(p.topbar.back_btn);
}
bool parseDecimal(const char* text, int32_t& out)
{
    if (!text || !*text) return false;
    const bool negative = *text == '-';
    if (negative) ++text;
    if (*text < '0' || *text > '9') return false;
    int64_t whole = 0, fraction = 0, scale = 1000000;
    while (*text >= '0' && *text <= '9')
    {
        whole = whole * 10 + (*text++ - '0');
        if (whole > 180) return false;
    }
    if (*text == '.')
    {
        ++text;
        if (*text < '0' || *text > '9') return false;
        while (*text >= '0' && *text <= '9')
        {
            if (!scale) return false;
            fraction += (*text++ - '0') * scale;
            scale /= 10;
        }
    }
    if (*text) return false;
    const auto value = whole * 10000000 + fraction;
    if (value > 1800000000) return false;
    out = static_cast<int32_t>(negative ? -value : value);
    return true;
}

void closeEditor()
{
    if (!page || !page->editor) return;
    if (page->editor->loading && source) source->cancelDraftRead(page->editor->input.id);
    ::platform::memory::destroyPsram(page->editor);
    page->editor = nullptr;
    ::platform::memory::destroyPsram(page->location);
    page->location = nullptr;
    for (auto* tab : page->tabs) setEnabled(tab, true);
    lv_obj_set_width(page->previous, ::ui::page_profile::current().control_button_height);
    lv_label_set_text(buttonLabel(page->previous), LV_SYMBOL_LEFT);
    closeDetails();
}

void editorBack()
{
    if (!page || !page->editor) return;
    auto& editor = *page->editor;
    if (editor.public_confirmation)
    {
        editor.public_confirmation = false;
        if (editor.publication_notice) lv_obj_delete(editor.publication_notice);
        editor.publication_notice = nullptr;
        for (auto* field : editor.fields) lv_obj_remove_state(field, LV_STATE_DISABLED);
        lv_obj_remove_state(editor.container, LV_STATE_DISABLED);
        lv_label_set_text(buttonLabel(page->refresh), "Back");
        lv_label_set_text(buttonLabel(page->next), "Save");
        lv_label_set_text(page->status, "Editing local draft");
        refreshView();
        return;
    }
    if (editor.saving)
    {
        lv_label_set_text(page->status, "Saving; please wait");
        return;
    }
    if (!editor.dirty)
    {
        closeEditor();
        return;
    }
    editor.confirming = !editor.confirming;
    lv_label_set_text(buttonLabel(page->previous), "Discard");
    lv_label_set_text(page->status, editor.confirming ? "Unsaved edits: save, discard or keep editing" : "Editing local draft");
    lv_label_set_text(buttonLabel(page->refresh), editor.confirming ? "Keep" : "Back");
    if (editor.confirming) lv_obj_remove_flag(page->previous, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(page->previous, LV_OBJ_FLAG_HIDDEN);
    setEnabled(page->previous, editor.confirming);
}

void previewPublication()
{
    if (!page || !page->editor || !source) return;
    auto& editor = *page->editor;
    if (editor.dirty || editor.saving || !editor.input.generation ||
        !source->publicationAuthor(editor.input.id, editor.input.generation, editor.publication_author, &editor.previous_revision, &editor.publication_revision))
    {
        lv_label_set_text(page->status, "Save location/name; check author, clock and directory");
        return;
    }
    editor.public_confirmation = true;
    char author[129];
    constexpr char hex[] = "0123456789abcdef";
    for (size_t i = 0; i < editor.publication_author.size(); ++i)
    {
        author[i * 2] = hex[editor.publication_author[i] >> 4];
        author[i * 2 + 1] = hex[editor.publication_author[i] & 15];
    }
    author[128] = 0;
    editor.publication_notice = lv_label_create(page->list);
    lv_obj_set_width(editor.publication_notice, LV_PCT(100));
    lv_label_set_long_mode(editor.publication_notice, LV_LABEL_LONG_WRAP);
    if (editor.input.state == 2)
        lv_label_set_text_fmt(editor.publication_notice, "Archive this public cache?\nThis is permanent once accepted by the directory.\nThe local copy is retained.\nv%lu -> v%lu\nAuthor public identity:\n%s",
                              static_cast<unsigned long>(editor.previous_revision), static_cast<unsigned long>(editor.publication_revision), author);
    else if (editor.previous_revision)
        lv_label_set_text_fmt(editor.publication_notice, "Publish this cache publicly on Reticulum?\nv%lu -> v%lu\nAuthor public identity:\n%s",
                              static_cast<unsigned long>(editor.previous_revision), static_cast<unsigned long>(editor.publication_revision), author);
    else
        lv_label_set_text_fmt(editor.publication_notice, "Publish this cache publicly on Reticulum?\nFirst publication: v%lu\nAuthor public identity:\n%s",
                              static_cast<unsigned long>(editor.publication_revision), author);
    styles::apply_label_primary(editor.publication_notice);
    lv_obj_move_to_index(editor.publication_notice, 0);
    for (auto* field : editor.fields) lv_obj_add_state(field, LV_STATE_DISABLED);
    lv_obj_add_state(editor.container, LV_STATE_DISABLED);
    lv_obj_scroll_to_y(page->list, 0, LV_ANIM_OFF);
    lv_label_set_text(page->status, "Review author and saved fields before publishing");
    lv_label_set_text(buttonLabel(page->refresh), "Cancel");
    lv_label_set_text(buttonLabel(page->next), editor.input.state == 2 ? "Confirm archive" : "Publish");
    setEnabled(page->previous, false);
    lv_obj_add_flag(page->previous, LV_OBJ_FLAG_HIDDEN);
    if (page->group) lv_group_focus_obj(page->refresh);
}

void saveEditor()
{
    if (!page || !page->editor || !source || page->editor->saving || page->editor->loading) return;
    auto& editor = *page->editor;
    if (editor.public_confirmation)
    {
        if (source->publishDraft(editor.input.id, editor.input.generation, editor.publication_author, editor.publication_revision)) closeEditor();
        else lv_label_set_text(page->status, "Publication not started; review identity and draft again");
        return;
    }
    auto& input = editor.input;
    int32_t difficulty = 0, terrain = 0;
    if (!parseDecimal(lv_textarea_get_text(editor.fields[5]), difficulty) || difficulty < 10000000 || difficulty > 50000000 || difficulty % 5000000 ||
        !parseDecimal(lv_textarea_get_text(editor.fields[6]), terrain) || terrain < 10000000 || terrain > 50000000 || terrain % 5000000)
    {
        lv_label_set_text(page->status, "Check 1-5 ratings (step 0.5)");
        return;
    }
    input.difficulty_x2 = static_cast<uint8_t>(difficulty / 5000000);
    input.terrain_x2 = static_cast<uint8_t>(terrain / 5000000);
    input.container_size = static_cast<uint8_t>(lv_dropdown_get_selected(editor.container));
    input.name = lv_textarea_get_text(editor.fields[0]);
    input.description = lv_textarea_get_text(editor.fields[3]);
    input.hint = lv_textarea_get_text(editor.fields[4]);
    if (!source->saveDraft(input))
    {
        lv_label_set_text(page->status, "Cannot save now; edits retained");
        return;
    }
    editor.saving = true;
    editor.deleting = false;
    for (auto* field : editor.fields) lv_obj_add_state(field, LV_STATE_DISABLED);
    lv_obj_add_state(editor.container, LV_STATE_DISABLED);
    setEnabled(page->next, false);
    setEnabled(page->previous, false);
    lv_label_set_text(page->status, "Saving local draft...");
}

void openEditor(const ::ui::geocaching::Item* item)
{
    if (!page || !source || (page->editor && !page->editor->loading)) return;
    if (!page->editor) page->editor = ::platform::memory::createPsram<Editor>();
    if (!page->editor) return;
    auto& editor = *page->editor;
    if (!editor.loading)
    {
        page->details = false;
        page->row_count = 0;
        page->browse = ListWidgets{};
        lv_obj_clean(page->list);
        lv_obj_add_flag(page->list, LV_OBJ_FLAG_SCROLLABLE);
        const char* names[] = {"Name", "Location", "Selected position", "Description", "Hint", "Difficulty (1-5)", "Terrain (1-5)"};
        const uint32_t limits[] = {96, 12, 13, 2048, 512, 3, 3};
        for (size_t i = 0; i < editor.fields.size(); ++i)
        {
            auto* label = lv_label_create(page->list);
            lv_label_set_text(label, names[i]);
            styles::apply_label_primary(label);
            if (i == 1)
            {
                auto* pick = editor.fields[i] = button(page->list, "Choose on map", ::ui::page_profile::current().control_button_height);
                lv_obj_set_width(pick, LV_PCT(100));
                lv_obj_add_event_cb(
                    pick, [](lv_event_t*)
                    {
                        if (!page || !page->timer || map_visit) return;
                        lv_timer_set_user_data(page->timer, page);
                        lv_timer_ready(page->timer); },
                    LV_EVENT_CLICKED, nullptr);
                continue;
            }
            if (i == 2)
            {
                editor.fields[i] = lv_label_create(page->list);
                lv_obj_set_width(editor.fields[i], LV_PCT(100));
                lv_label_set_long_mode(editor.fields[i], LV_LABEL_LONG_WRAP);
                styles::apply_label_primary(editor.fields[i]);
                updateEditorLocation();
                continue;
            }
            auto* field = editor.fields[i] = lv_textarea_create(page->list);
            lv_obj_set_width(field, LV_PCT(100));
            lv_textarea_set_one_line(field, i != 3 && i != 4);
            lv_obj_set_height(field, i == 3 || i == 4 ? 64 : 32);
            lv_textarea_set_max_length(field, limits[i]);
            lv_textarea_set_text(field, i == 5 || i == 6 ? "1.0" : "");
            ::ui::widgets::attach_touch_text_editor(field);
            lv_obj_set_style_bg_color(field, lv_color_hex(::ui::theme::widgets::kSurfaceBg), 0);
            lv_obj_set_style_text_color(field, lv_color_hex(::ui::theme::widgets::kTextPrimary), 0);
            lv_obj_set_style_border_color(field, lv_color_hex(::ui::theme::widgets::kBorder), 0);
            lv_obj_set_style_border_color(field, lv_color_hex(::ui::theme::widgets::kAccent), LV_STATE_FOCUSED);
            lv_obj_set_style_outline_color(field, lv_color_hex(::ui::theme::widgets::kAccent), LV_STATE_FOCUSED);
            addFocusable(field);
            lv_obj_add_event_cb(
                field, [](lv_event_t*)
                { if (page && page->editor) page->editor->dirty = true; },
                LV_EVENT_VALUE_CHANGED, nullptr);
        }
        auto* label = lv_label_create(page->list);
        lv_label_set_text(label, "Container");
        editor.container = lv_dropdown_create(page->list);
        lv_dropdown_set_options(editor.container, "Unspecified\nMicro\nSmall\nRegular\nLarge\nOther");
        lv_obj_set_style_bg_color(editor.container, lv_color_hex(::ui::theme::widgets::kMainPanelBg), 0);
        lv_obj_set_style_text_color(editor.container, lv_color_hex(::ui::theme::widgets::kTextPrimary), 0);
        lv_obj_set_style_border_color(editor.container, lv_color_hex(::ui::theme::widgets::kAccent), LV_STATE_FOCUSED);
        lv_obj_set_style_outline_color(editor.container, lv_color_hex(::ui::theme::widgets::kAccent), LV_STATE_FOCUSED);
        lv_obj_add_event_cb(
            editor.container, [](lv_event_t* event)
            {
        auto* list = lv_dropdown_get_list(lv_event_get_target_obj(event));
        if (!list) return;
        lv_obj_set_style_bg_color(list, lv_color_hex(::ui::theme::widgets::kMainPanelBg), 0);
        lv_obj_set_style_text_color(list, lv_color_hex(::ui::theme::widgets::kTextPrimary), 0);
        lv_obj_set_style_bg_color(list, lv_color_hex(::ui::theme::widgets::kAccent), LV_PART_SELECTED | LV_STATE_CHECKED); },
            LV_EVENT_CLICKED, nullptr);
        addFocusable(editor.container);
        lv_obj_add_event_cb(
            editor.container, [](lv_event_t*)
            { if (page && page->editor) page->editor->dirty = true; },
            LV_EVENT_VALUE_CHANGED, nullptr);
        if (item)
        {
            if (item->publication_revision && item->state != 2)
            {
                editor.archive = button(page->list, "Archive cache", ::ui::page_profile::current().control_button_height);
                lv_obj_add_event_cb(
                    editor.archive, [](lv_event_t*)
                    {
                    if (!page || !page->editor || !source) return;
                    auto& e = *page->editor;
                    if (e.loading || e.saving || e.public_confirmation || e.dirty) return;
                    e.input.state = 2;
                    e.archiving = true;
                    saveEditor(); },
                    LV_EVENT_CLICKED, nullptr);
            }
            detailBody(page->list, "Delete this device's copy only. Published directory records remain public.");
            editor.remove = button(page->list, "Delete local cache", ::ui::page_profile::current().control_button_height);
            editor.cancel_remove = button(page->list, "Cancel delete", ::ui::page_profile::current().control_button_height);
            lv_obj_add_flag(editor.cancel_remove, LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_event_cb(
                editor.cancel_remove, [](lv_event_t*)
                {
                if (!page || !page->editor || page->editor->saving) return;
                auto& e = *page->editor;
                e.delete_confirmation = false;
                lv_label_set_text(buttonLabel(e.remove), "Delete local cache");
                lv_obj_add_flag(e.cancel_remove, LV_OBJ_FLAG_HIDDEN); },
                LV_EVENT_CLICKED, nullptr);
            lv_obj_add_event_cb(
                editor.remove, [](lv_event_t*)
                {
                if (!page || !page->editor || !source) return;
                auto& e = *page->editor;
                if (e.loading || e.saving || e.public_confirmation || e.confirming) return;
                if (!e.delete_confirmation)
                {
                    e.delete_confirmation = true;
                    lv_label_set_text(buttonLabel(e.remove), "Confirm local delete");
                    lv_obj_remove_flag(e.cancel_remove, LV_OBJ_FLAG_HIDDEN);
                    return;
                }
                if (!source->deleteDraft(e.input.id, e.input.generation))
                {
                    lv_label_set_text(page->status, "Cannot delete now; cache retained");
                    return;
                }
                e.deleting = e.saving = true;
                for (auto* field : e.fields) lv_obj_add_state(field, LV_STATE_DISABLED);
                lv_obj_add_state(e.container, LV_STATE_DISABLED);
                setEnabled(page->previous, false);
                setEnabled(page->next, false);
                lv_label_set_text(page->status, "Deleting local cache...");
                refreshView(); },
                LV_EVENT_CLICKED, nullptr);
        }
    }
    if (item)
    {
        std::array<uint8_t, 16> id;
        std::copy_n(item->id.data(), id.size(), id.data());
        const auto result = source->readDraft(
            id, [](const ::ui::geocaching::DraftInput& input, void* context)
            {
            auto& e = *static_cast<Editor*>(context);
            e.input = input;
            const std::string_view texts[] = {input.name, input.description, input.hint};
            const size_t slots[] = {0, 3, 4};
            for (size_t i = 0; i < 3; ++i)
            {
                auto remaining = texts[i];
                while (!remaining.empty())
                {
                    size_t count = std::min<size_t>(64, remaining.size());
                    if (count < remaining.size())
                        while (count && (static_cast<uint8_t>(remaining[count]) & 0xc0) == 0x80) --count;
                    char chunk[65];
                    std::memcpy(chunk, remaining.data(), count); chunk[count] = 0;
                    lv_textarea_add_text(e.fields[slots[i]], chunk);
                    remaining.remove_prefix(count);
                }
            }
            char text[24];
            updateEditorLocation();
            std::snprintf(text, sizeof(text), "%.1f", input.difficulty_x2 / 2.0); lv_textarea_set_text(e.fields[5], text);
            std::snprintf(text, sizeof(text), "%.1f", input.terrain_x2 / 2.0); lv_textarea_set_text(e.fields[6], text);
            lv_dropdown_set_selected(e.container, input.container_size);
            e.input.name = e.input.description = e.input.hint = {}; },
            &editor);
        if (result == ::ui::geocaching::DraftReadStatus::Pending)
        {
            // Polling must not rebuild focus membership or scroll the form.
            if (editor.loading) return;
            editor.loading = true;
            editor.input.id = id;
            editor.dirty = false;
            for (auto* field : editor.fields)
                if (field != editor.fields[2]) setEnabled(field, false);
            setEnabled(editor.container, false);
            for (auto* tab : page->tabs) setEnabled(tab, false);
            setEnabled(page->previous, false);
            setEnabled(page->next, false);
            setEnabled(page->refresh, true);
            lv_label_set_text(buttonLabel(page->refresh), "Back");
            lv_label_set_text(page->status, "Loading local draft...");
            if (page->group) lv_group_focus_obj(page->topbar.back_btn);
            lv_obj_scroll_to_y(page->list, 0, LV_ANIM_OFF);
            return;
        }
        if (result == ::ui::geocaching::DraftReadStatus::Failed)
        {
            closeEditor();
            lv_label_set_text(page->status, "Cannot read local draft");
            return;
        }
    }
    editor.loading = false;
    for (auto* field : editor.fields)
        if (field != editor.fields[2]) setEnabled(field, true);
    setEnabled(editor.container, true);
    editor.dirty = !item;
    for (auto* tab : page->tabs) setEnabled(tab, false);
    lv_label_set_text(page->status, item && item->detail[0] ? item->detail.data() : "Editing local draft");
    lv_label_set_text(page->range, "Draft");
    lv_label_set_text(buttonLabel(page->refresh), "Back");
    setEnabled(page->refresh, true);
    lv_label_set_text(buttonLabel(page->previous), "Discard");
    lv_obj_set_width(page->previous, ::ui::page_profile::current().control_button_min_width);
    setEnabled(page->previous, false);
    lv_obj_add_flag(page->previous, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(buttonLabel(page->next), "Save");
    lv_obj_set_width(page->next, ::ui::page_profile::current().control_button_min_width);
    setEnabled(page->next, true);
    if (page->group) lv_group_focus_obj(editor.fields[0]);
}
} // namespace

void bind(::ui::geocaching::Source* value)
{
    endMapOverlays();
    if (value != source && page && page->editor && page->editor->loading) closeEditor();
    source = value;
    if (page) page->valid = false;
}
void beginMapOverlays()
{
    endMapOverlays();
    if (!source) return;
    local_map = ::platform::memory::createPsram<MapOverlay>();
    if (local_map && !page) source->activate(true);
}
void appendMapOverlays(::ui::map::MapOverlaySnapshot& out, double latitude, double longitude, uint8_t zoom)
{
    if (!source || !local_map) return;
    local_map->update(*source, latitude, longitude, zoom);
    local_map->append(out);
}
bool pollMapOverlays(double latitude, double longitude, uint8_t zoom)
{
    if (!source || !local_map) return false;
    const auto count = local_map->markerCount();
    const auto finished = local_map->finished();
    local_map->update(*source, latitude, longitude, zoom);
    return count != local_map->markerCount() || finished != local_map->finished();
}
void endMapOverlays()
{
    if (local_map && source && !page) source->activate(false);
    ::platform::memory::destroyPsram(local_map);
    local_map = nullptr;
}
void enter(void* user_data, lv_obj_t* parent)
{
    if (page || !parent) return;
    page = ::platform::memory::createPsram<PageState>();
    if (!page)
    {
        if (user_data) ::ui::page::request_exit(static_cast<const ::ui::page::Host*>(user_data));
        return;
    }
    auto& p = *page;
    const auto& profile = ::ui::page_profile::current();
    if (source) source->activate(true);
    p.previous_group = lv_group_get_default();
    p.group = lv_group_create();
    set_default_group(nullptr);
    p.host = static_cast<const ::ui::page::Host*>(user_data);
    p.root = lv_obj_create(parent);
    lv_obj_remove_style_all(p.root);
    lv_obj_set_size(p.root, LV_PCT(100), LV_PCT(100));
    lv_obj_set_flex_flow(p.root, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_bg_opa(p.root, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(p.root, lv_color_hex(::ui::theme::widgets::kSurfaceBg), 0);
    lv_obj_set_style_text_color(p.root, lv_color_hex(::ui::theme::widgets::kTextPrimary), 0);
    lv_obj_set_style_text_font(p.root, ::ui::page_profile::resolve_body_font(), 0);
    const auto plan = ::ui::skin::layout(::ui::skin::Route::Geocaching);
    lv_obj_set_style_pad_row(p.root, plan.native() ? profile.top_content_gap : plan.gap(), 0);
    lv_obj_remove_flag(p.root, LV_OBJ_FLAG_SCROLLABLE);
    ::ui::widgets::top_bar_init(p.topbar, p.root);
    ::ui::widgets::top_bar_set_title(p.topbar, "Geocaching");
    addFocusable(p.topbar.back_btn);
    ::ui::widgets::top_bar_set_back_callback(
        p.topbar, [](void*)
        {
        if (page && page->editor) editorBack();
        else if (page && page->details) closeDetails();
        else if (page && page->host) ::ui::page::request_exit(page->host); },
        nullptr);
    auto* tabs = p.tab_bar = lv_obj_create(p.root);
    lv_obj_remove_style_all(tabs);
    lv_obj_set_size(tabs, LV_PCT(100), profile.filter_button_height);
    lv_obj_set_style_pad_hor(tabs, 4, 0);
    lv_obj_set_style_pad_column(tabs, 4, 0);
    lv_obj_set_flex_flow(tabs, LV_FLEX_FLOW_ROW);
    lv_obj_remove_flag(tabs, LV_OBJ_FLAG_SCROLLABLE);
    const char* names[] = {"Discover", "Downloaded", "My caches"};
    const char* commands[] = {"1 Discover", "2 Saved", "3 Mine"};
    for (uintptr_t i = 0; i < 3; ++i)
    {
        p.tabs[i] = button(tabs, plan.interaction() == 3 ? commands[i] : names[i], profile.filter_button_height);
        lv_obj_set_width(p.tabs[i], 0);
        lv_obj_set_flex_grow(p.tabs[i], 1);
        lv_obj_add_event_cb(
            p.tabs[i], [](lv_event_t* event)
            {
            if (!page) return;
            page->section = static_cast<Section>(reinterpret_cast<uintptr_t>(lv_event_get_user_data(event)));
            page->offset = 0;
            if (cacheMode()) page->detail_index = 0;
            closeDetails(); },
            LV_EVENT_CLICKED, reinterpret_cast<void*>(i));
    }
    p.status = lv_label_create(p.root);
    lv_obj_set_width(p.status, LV_PCT(100));
    lv_label_set_long_mode(p.status, LV_LABEL_LONG_DOT);
    lv_obj_set_style_pad_hor(p.status, 6, 0);
    styles::apply_label_muted(p.status);
    p.list = lv_obj_create(p.root);
    lv_obj_remove_style_all(p.list);
    styles::apply_container_main(p.list);
    lv_obj_set_width(p.list, LV_PCT(100));
    lv_obj_set_height(p.list, 0);
    lv_obj_set_flex_grow(p.list, 1);
    lv_obj_set_flex_flow(p.list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(p.list, 3, 0);
    lv_obj_remove_flag(p.list, LV_OBJ_FLAG_SCROLLABLE);
    auto* footer = lv_obj_create(p.root);
    if (plan.reverse()) lv_obj_move_to_index(footer, lv_obj_get_index(p.list));
    lv_obj_remove_style_all(footer);
    lv_obj_set_size(footer, LV_PCT(100), profile.control_button_height);
    lv_obj_set_style_pad_hor(footer, 4, 0);
    lv_obj_set_style_pad_column(footer, 4, 0);
    lv_obj_set_flex_flow(footer, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(footer, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(footer, LV_OBJ_FLAG_SCROLLABLE);
    p.refresh = button(footer, "Refresh", profile.control_button_height);
    lv_obj_set_width(p.refresh, profile.control_button_min_width);
    lv_obj_add_event_cb(
        p.refresh, [](lv_event_t*)
        {
        if (page && page->editor) editorBack();
        else if (page && page->details) closeDetails();
        else if (page && page->section == Section::Published && page->snapshot.can_create) openEditor(nullptr);
        else if (page && source) { source->refresh(page->section); refreshView(); } },
        LV_EVENT_CLICKED, nullptr);
    p.range = lv_label_create(footer);
    lv_obj_set_flex_grow(p.range, 1);
    lv_obj_set_style_text_align(p.range, LV_TEXT_ALIGN_CENTER, 0);
    styles::apply_label_muted(p.range);
    p.previous = button(footer, LV_SYMBOL_LEFT, profile.control_button_height);
    p.next = button(footer, LV_SYMBOL_RIGHT, profile.control_button_height);
#if defined(TRAIL_MATE_DISABLE_DASHBOARD_WIDGETS)
    ::ui::components::bottom_bar::add_help(footer, p.root);
#endif
    lv_obj_set_width(p.previous, profile.control_button_height);
    lv_obj_set_width(p.next, profile.control_button_height);
    lv_obj_add_event_cb(
        p.previous, [](lv_event_t*)
        {
        if (page && page->editor) { if (page->editor->confirming && !page->editor->saving) closeEditor(); else previewPublication(); }
        else if (page && cacheMode()) cacheStep(false);
        else if (page) { page->offset = page->offset >= kVisibleRows ? page->offset - kVisibleRows : 0; refreshView(); } },
        LV_EVENT_CLICKED, nullptr);
    lv_obj_add_event_cb(
        p.next, [](lv_event_t*)
        {
        if (!page) return;
        if (page->editor) { saveEditor(); return; }
        if (page->details)
        {
            ::ui::geocaching::Item item;
            if (source && source->item(page->section, page->detail_index, page->detail_generation, item) &&
                item.id == page->selected_id && item.revision_hash == page->detail_hash &&
                (item.downloaded ? openMap(item) : item.can_download && source->download(item, page->detail_generation)))
            { if (!map_visit) refreshView(); }
            else lv_label_set_text(page->status, "Download could not start");
            return;
        }
        if (cacheMode())
        {
            cacheStep(true);
            return;
        }
        if (page->offset + page->row_count < page->snapshot.count) page->offset += kVisibleRows;
        else if (page->snapshot.has_more && source && source->loadMore()) { page->offset = 0; page->valid = false; }
        refreshView(); },
        LV_EVENT_CLICKED, nullptr);
    lv_label_set_text(p.status, " ");
    lv_obj_update_layout(p.root);
    refreshView();
    if (p.group)
    {
        set_default_group(p.group);
        lv_group_set_editing(p.group, false);
        lv_group_focus_obj(plan.interaction() && p.row_count ? p.browse.row : p.tabs[static_cast<size_t>(p.section)]);
    }
    else set_default_group(p.previous_group);
    p.timer = lv_timer_create([](lv_timer_t* timer)
                              {
        const bool pick = lv_timer_get_user_data(timer) != nullptr;
        lv_timer_set_user_data(timer, nullptr);
        if (map_visit) returnFromMap(nullptr);
        else if (pick) openLocationMap(nullptr);
        else refreshView(); },
                              500, nullptr);
}
void exit(void*, lv_obj_t*)
{
    if (!page) return;
    if (page->editor && page->editor->loading && source) source->cancelDraftRead(page->editor->input.id);
    ::platform::memory::destroyPsram(page->editor);
    page->editor = nullptr;
    ::platform::memory::destroyPsram(page->location);
    page->location = nullptr;
    if (map_visit)
    {
        ::gps::ui::runtime::exit(map_visit->parent);
        ::platform::memory::destroyPsram(map_visit);
        map_visit = nullptr;
    }
    if (page->timer) lv_timer_delete(page->timer);
    if (page->group && lv_group_get_default() == page->group) set_default_group(page->previous_group);
    if (page->root) lv_obj_delete(page->root);
    if (page->group) lv_group_delete(page->group);
    if (source) source->activate(false);
    ::platform::memory::destroyPsram(page);
    page = nullptr;
}
} // namespace geocaching::ui::shell
