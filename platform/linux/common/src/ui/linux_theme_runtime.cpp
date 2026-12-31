#include "ui/linux_theme_runtime.h"

#include "linux_themes/library.h"
#include "ui/theme/draw_bindings.h"
#include "ui/theme/selection.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <memory>
#include <optional>

namespace
{
using trail::themes::Library;
using trail::themes::Release;
using trail::themes::Target;
std::optional<Library> library;
bool initialized = false;
const ui::skin::Record* running = nullptr;

// Same stable 1..40 ordering as theme_assets.ASSET_NAMES. Weak references
// leave optional apps (and their artwork) out of the link when absent.
namespace assets
{
extern "C"
{
#define TM_ICON(name) extern const lv_image_dsc_t name __attribute__((weak))
    TM_ICON(agenda);
    TM_ICON(alert);
    TM_ICON(aprs);
    TM_ICON(AreaCleared);
    TM_ICON(BaseCamp);
    TM_ICON(ble_topbar);
    TM_ICON(calc);
    TM_ICON(Chat);
    TM_ICON(contact);
    TM_ICON(ext);
    TM_ICON(fm_radio_icon);
    TM_ICON(fsk_mod_topbar);
    TM_ICON(geocaching);
    TM_ICON(GoodFind);
    TM_ICON(gps_icon);
    TM_ICON(gps_topbar);
    TM_ICON(img_usb);
    TM_ICON(logo);
    TM_ICON(lora_mod_topbar);
    TM_ICON(message_topbar);
    TM_ICON(music);
    TM_ICON(nomad);
    TM_ICON(oneseg_tv_icon);
    TM_ICON(radar);
    TM_ICON(rally);
    TM_ICON(rf);
    TM_ICON(room_24px);
    TM_ICON(route_topbar);
    TM_ICON(Satellite);
    TM_ICON(Setting);
    TM_ICON(shutdown);
    TM_ICON(sos);
    TM_ICON(sstv);
    TM_ICON(team_icon);
    TM_ICON(team_topbar);
    TM_ICON(tracker_icon);
    TM_ICON(tracker_topbar);
    TM_ICON(walkie_monitor_topbar);
    TM_ICON(walkie_talkie);
    TM_ICON(wifi_topbar);
#undef TM_ICON
}
constexpr const lv_image_dsc_t* originals[] = {
    &agenda, &alert, &aprs, &AreaCleared, &BaseCamp, &ble_topbar, &calc, &Chat, &contact, &ext,
    &fm_radio_icon, &fsk_mod_topbar, &geocaching, &GoodFind, &gps_icon, &gps_topbar, &img_usb, &logo,
    &lora_mod_topbar, &message_topbar, &music, &nomad, &oneseg_tv_icon, &radar, &rally, &rf, &room_24px,
    &route_topbar, &Satellite, &Setting, &shutdown, &sos, &sstv, &team_icon, &team_topbar, &tracker_icon,
    &tracker_topbar, &walkie_monitor_topbar, &walkie_talkie, &wifi_topbar};
static_assert(std::size(originals) == 40);
} // namespace assets

// Metadata only. The library owns verified RGB565 and alpha planes for the
// running release. Changing the next-boot choice never invalidates them.
using Artwork = std::array<lv_image_dsc_t, 41>;
std::unique_ptr<Artwork> artwork;

void loadThemeArtwork()
{
    artwork = std::make_unique<Artwork>();
    for (unsigned id = 1; id <= artwork->size(); ++id)
    {
        const auto image = library->image(id);
        if (!image.data) continue;
        auto& descriptor = (*artwork)[id - 1];
        descriptor.header.magic = LV_IMAGE_HEADER_MAGIC;
        descriptor.header.cf = LV_COLOR_FORMAT_RGB565A8;
        descriptor.header.w = image.width;
        descriptor.header.h = image.height;
        descriptor.header.stride = image.width * 2;
        descriptor.data = image.data;
        descriptor.data_size = image.width * image.height * 3;
    }
}

struct LinuxThemeReview
{
    ui::skin::ThemePreview text;
    std::optional<Release> release;
};
LinuxThemeReview review;

void describeChoice(char (&label)[30], const std::string& key, bool second)
{
    const auto split = key.find('@');
    if (key == "builtin.default" || split == std::string::npos)
    {
        std::snprintf(label, sizeof(label), "Default");
        return;
    }
    const auto slot = second ? 'B' : 'A';
    const auto* version = key.c_str() + split + 1;
    if (key.size() + 2 < sizeof(label))
        std::snprintf(label, sizeof(label), "%.*s %s %c", int(split), key.c_str(), version, slot);
    else
        std::snprintf(label, sizeof(label), "%.*s~ %.10s %c", int(std::min<size_t>(split, 15)), key.c_str(), version, slot);
}
} // namespace

void trailmate::linux_ui::bindLinuxTheme(std::string_view target)
{
    if (initialized) return;
    if (target == "linux_t_display_cm0") library.emplace(Target::Display);
    else if (target == "linux_uconsole") library.emplace(Target::UConsole);
}

extern "C"
{
    void __real_lv_image_set_src(lv_obj_t*, const void*);
    void __wrap_lv_image_set_src(lv_obj_t* object, const void* source)
    {
        // Only replace known application descriptors. Files, camera frames,
        // map tiles and other variable images are intentionally untouched.
        if (artwork && source)
        {
            const auto* item = std::find(std::begin(assets::originals), std::end(assets::originals), source);
            if (item != std::end(assets::originals))
            {
                const auto& replacement = (*artwork)[item - assets::originals];
                if (replacement.data) source = &replacement;
            }
        }
        __real_lv_image_set_src(object, source);
    }
}

namespace ui::skin
{
void initialize(bool)
{
    if (initialized) return;
    initialized = true;
#if defined(TRAIL_MATE_LINUX_THEME_ZERO)
    library.emplace(Target::Zero);
#endif
    if (library && library->load() && library->active() != "builtin.default")
    {
        running = &library->record();
        loadThemeArtwork();
    }
}

// A missing or invalid package always leaves the compiled default intact.
bool rescue() { return false; }
Layout layout(Route route) { return running ? library->layout(route) : Layout{}; }
bool console() { return running && running->version == 2 && running->console; }
bool next_console() { return library && library->selected() != "builtin.default"; }
bool alternate() { return running && library->alternate(); }
bool next_alternate() { return next_console() && library->next_alternate(); }
const Record* active_console() { return running && running->console ? running : nullptr; }
const Palette* native_palette() { return running && !running->console && !running->paper ? &running->colors : nullptr; }
const Design* design() { return running ? library->design() : nullptr; }
const void* launcher_logo() { return artwork ? &(*artwork)[17] : &assets::logo; }
const void* launcher_art() { return artwork && (*artwork)[40].data ? &(*artwork)[40] : launcher_logo(); }

const ThemePreview* preview() { return &review.text; }

// Linux has no SD session counter. Don't poll the filesystem on the UI
// timer. The library revalidates the reviewed release on each mutation.
bool preview_stale() { return false; }

void browse(int direction, ThemeScope scope)
{
    if (scope == ThemeScope::Current) scope = review.text.scope;
    auto old = std::move(review.release);
    review = {};
    auto& text = review.text;
    text.scope = scope;
    describeChoice(text.active, library ? library->active() : "builtin.default", alternate());
    auto entries = library ? library->list() : std::vector<Release>{};
    describeChoice(text.next, library ? library->selected() : "builtin.default", next_alternate());
    if (scope != ThemeScope::All)
    {
        const bool installed = scope == ThemeScope::Installed;
        entries.erase(std::remove_if(entries.begin(), entries.end(), [installed](const Release& entry)
                                     { return entry.installed != installed; }),
                      entries.end());
    }
    if (entries.empty())
    {
        text.selected = scope == ThemeScope::All && next_console();
        std::snprintf(text.release, sizeof(text.release), "No compatible themes");
        return;
    }

    // Follow the release identity across install/remove and sorting changes.
    auto item = std::find_if(entries.begin(), entries.end(), [&](const Release& entry)
                             { return direction && old ? entry.id == old->id && entry.version == old->version && entry.digest == old->digest : entry.selected; });
    const size_t count = entries.size();
    size_t row = item == entries.end() ? 0 : size_t(item - entries.begin());
    if (direction == 1) row = (row + 1) % count;
    if (direction == -1) row = (row + count - 1) % count;
    const auto& entry = entries[row];
    review.release = entry;
    text.valid = true;
    text.multiple = count > 1;
    text.selected = entry.selected;
    text.previous = entry.previous;
    text.offered = !entry.installed;
    text.locked = entry.active || entry.selected || entry.previous;
    text.columns = entry.columns;
    text.rows = entry.rows;
    text.routes = entry.routes;
    const int length = std::snprintf(text.release, sizeof(text.release), "%zu/%zu %s %s", row + 1, count,
                                     entry.id.c_str(), entry.version.c_str());
    if (length < 0 || size_t(length) >= sizeof(text.release))
        std::snprintf(text.release, sizeof(text.release), "%zu/%zu %.10s %.10s~%.8s", row + 1, count,
                      entry.id.c_str(), entry.version.c_str(), entry.digest.c_str());
}

const char* layout_label()
{
    if (!review.text.can_change_layout()) return review.text.confirming ? "Cancel" : "Recheck";
    return review.text.selected && next_alternate() ? "Layout A" : "Layout B";
}

const char* selection_label()
{
    const auto& view = review.text;
    if (view.confirming) return "Confirm";
    if (view.offered) return "Install";
    if (view.selected) return "Use Default";
    return view.valid ? "Use theme" : "Recheck";
}

const char* manage()
{
    auto& view = review.text;
    if (!library || !review.release || (!view.offered && !view.removable())) return "Theme unavailable";
    if (!view.confirming)
    {
        view.confirming = true;
        return view.offered ? "Install theme?" : "Uninstall theme?";
    }
    const bool install = view.offered;
    const bool saved = install ? library->install(*review.release) : library->remove(*review.release);
    browse(2, saved ? (install ? ThemeScope::Installed : ThemeScope::Uninstalled) : ThemeScope::Current);
    if (!saved) return "Verification failed";
    return install ? "Installed" : "Available to install";
}

const char* saveChoice(bool variant)
{
    const bool restore = !variant && review.text.selected;
    if (!library || review.text.confirming || (!restore && (!review.release || !review.text.can_change_layout())))
    {
        browse(2);
        return "Theme unavailable";
    }
    const bool second = variant && (!review.text.selected || !next_alternate());
    const bool saved = restore ? library->restore() : library->select(*review.release, second);
    browse(2);
    if (!saved) return "Verification failed";
    return restore ? "Default on restart" : "Theme saved for restart";
}

const char* toggle() { return saveChoice(false); }
const char* toggle_layout() { return saveChoice(true); }
} // namespace ui::skin
