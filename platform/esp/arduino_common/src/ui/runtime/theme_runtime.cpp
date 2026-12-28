#if defined(TRAIL_MATE_THEME_RUNTIME)

#include "theme_io.h"
#if TM_SIGNED_LIBRARY
#include "theme_library.h"
#endif
#include "ui/theme/draw_bindings.h"
#include "ui/theme/images.h"
#if defined(ARDUINO_T_LORA_PAGER)
#include "ui/theme/pager_directory.h"
#endif
#include "ui/theme/selection.h"
#if __has_include("src/misc/cache/instance/lv_image_cache.h")
#include "src/draw/lv_image_decoder_private.h"
#include "src/misc/cache/instance/lv_image_cache.h"
#else
#include "lvgl/src/draw/lv_image_decoder_private.h"
#include "lvgl/src/misc/cache/instance/lv_image_cache.h"
#endif

#include <array>
#include <cstdio>
#include <new>

namespace ui::skin
{
namespace
{
Record active{};
// A preview directory never points at the live recipe. Paper and Watch
// accept native releases but do not reserve memory for a color launcher.
constexpr bool has_design = TM_SIGNED_LIBRARY && kPins.profile != 2 && kPins.profile != 5 && kPins.profile != 6;
std::array<Design, has_design ? 1 : 0> recipe{};
LayoutDirectory page_layouts{{}, has_design ? recipe.data() : nullptr};
Choice choice = Choice::Rescue;
bool initialized = false;
bool pending = false;
bool use_alternate = false;
bool pending_alternate = false;
bool failed = false;
uint32_t media_id = 0;
lv_fs_drv_t drive{};

bool external()
{
    return choice == Choice::Term;
}

const char* prefix()
{
#if TM_SIGNED_LIBRARY
    if (external()) return library::provider.prefix;
#endif
    return nullptr;
}

// LVGL owns the open/close pair for each decoder. File paths can only
// address numbered assets. The driver never accepts a filesystem path.
constexpr char paths[][10] = {
    "T:/01.bin",
    "T:/02.bin",
    "T:/03.bin",
    "T:/04.bin",
    "T:/05.bin",
    "T:/06.bin",
    "T:/07.bin",
    "T:/08.bin",
    "T:/09.bin",
    "T:/10.bin",
    "T:/11.bin",
    "T:/12.bin",
    "T:/13.bin",
    "T:/14.bin",
    "T:/15.bin",
    "T:/16.bin",
    "T:/17.bin",
    "T:/18.bin",
    "T:/19.bin",
    "T:/20.bin",
    "T:/21.bin",
    "T:/22.bin",
    "T:/23.bin",
    "T:/24.bin",
    "T:/25.bin",
    "T:/26.bin",
    "T:/27.bin",
    "T:/28.bin",
    "T:/29.bin",
    "T:/30.bin",
    "T:/31.bin",
    "T:/32.bin",
    "T:/33.bin",
    "T:/34.bin",
    "T:/35.bin",
    "T:/36.bin",
    "T:/37.bin",
    "T:/38.bin",
    "T:/39.bin",
    "T:/40.bin",
    "T:/41.bin",
};

void* open_image(lv_fs_drv_t*, const char* path, lv_fs_mode_t mode)
{
    if (!path || mode != LV_FS_MODE_RD || rescue()) return nullptr;
    if (*path == '/') ++path;
    if (std::strlen(path) != 6 || path[0] < '0' || path[0] > '4' || path[1] < '0' ||
        path[1] > '9' || std::strcmp(path + 2, ".bin"))
        return nullptr;
    unsigned id = (path[0] - '0') * 10 + (path[1] - '0');
    // LVGL probes the drive before invoking the icon decoder. This virtual
    // path exposes no file bytes. decode_icon authenticates the entire TMTB
    // before returning the embedded image on a cache miss.
    if (id == 41 && design() && design()->hero && media::current(media_id))
        return new (std::nothrow) AssetFile;
    if (!id || id > 40) return nullptr;
    auto* file = new (std::nothrow) AssetFile;
    if (!file) return nullptr;
    if (external() && !active.console && id == 18
            ? file->open_logo(media_id, prefix())
            : file->open(external() ? Root::SD : Root::FFat, id, media_id, prefix()))
        return file;
    delete file;
    failed = true;
    return nullptr;
}

// The stock streaming decoder supplies one row at a time. LVGL's transform
// engine requires neighboring rows for CONTAIN and direct image scaling.
// Keep large splash images streaming. Only small theme icons can enter the
// existing LVGL cache. A noncached buffer belongs to the decoder until close.
unsigned icon_id(const lv_image_decoder_dsc_t& dsc)
{
    if (dsc.src_type != LV_IMAGE_SRC_FILE) return 0;
    const auto* path = static_cast<const char*>(dsc.src);
    if (*path != 'T' || std::strlen(path) != 9) return 0;
    const unsigned id = (path[3] - '0') * 10 + (path[4] - '0');
    if (!id || id > 41 || id == 18 || std::strcmp(path, paths[id - 1])) return 0;
    if (id == 41 && (!design() || !design()->hero)) return 0;
    return id;
}

lv_result_t icon_info(lv_image_decoder_t*, lv_image_decoder_dsc_t* dsc, lv_image_header_t* header)
{
    const unsigned id = icon_id(*dsc);
    if (!id) return LV_RESULT_INVALID;
    const auto& pin = kAssets[external()][id == 41 ? 0 : id - 1];
    header->magic = LV_IMAGE_HEADER_MAGIC;
    header->cf = LV_COLOR_FORMAT_RGB565A8;
    header->w = pin.w;
    header->h = pin.h;
    header->stride = pin.w * 2;
    return LV_RESULT_OK;
}

#if TM_SIGNED_LIBRARY
// The extra 64x64 image lives at the end of the signed layout. Authenticate
// the whole record again on cache miss. Never cache data from a changed card.
bool read_hero(media::File& file, media::Hash& hash)
{
    const unsigned prefix_bytes = sizeof(Record) + active.count * sizeof(wire::Entry) + kDesignBytes;
    std::unique_ptr<char[]> path(new (std::nothrow) char[160]);
    if (!path || !library::join(path.get(), 160, prefix(), "theme.tmb") ||
        !file.openExact(Root::SD, path.get(), media_id, prefix_bytes + kHeroBytes)) return false;
    while (file.position() < prefix_bytes)
    {
        const unsigned left = prefix_bytes - file.position();
        const unsigned n = left < 160 ? left : 160;
        if (file.read(path.get(), n) != n || !hash.add(path.get(), n)) return false;
    }
    return true;
}
#endif

lv_result_t decode_icon(lv_image_decoder_t* decoder, lv_image_decoder_dsc_t* dsc)
{
    const unsigned id = icon_id(*dsc);
    if (!id || rescue()) return LV_RESULT_INVALID;
    const auto& pin = kAssets[external()][id == 41 ? 0 : id - 1];
    const unsigned size = 3u * pin.w * pin.h;
    if (!size || size > 12288) return LV_RESULT_INVALID;
    AssetFile file;
    media::Hash hash;
    Digest expected = pin.hash;
#if TM_SIGNED_LIBRARY
    if (id == 41)
    {
        expected = library::provider.layout;
        if (!read_hero(file, hash))
        {
            failed = true;
            return LV_RESULT_INVALID;
        }
    }
    else if (external() && !library::asset_hash(media_id, id, expected))
    {
        failed = true;
        return LV_RESULT_INVALID;
    }
#endif
    if (id != 41 && !file.open(external() ? Root::SD : Root::FFat, id, media_id, prefix()))
    {
        failed = true;
        return LV_RESULT_INVALID;
    }
    auto* buf = lv_draw_buf_create_ex(lv_draw_buf_get_image_handlers(), pin.w, pin.h,
                                      LV_COLOR_FORMAT_RGB565A8, 2 * pin.w);
    if (!buf) return LV_RESULT_INVALID;
    uint8_t header[12];
    if (buf->data_size < size || file.read(header, sizeof(header)) != sizeof(header) ||
        file.read(buf->data, size) != size || !hash.add(header, sizeof(header)) ||
        !hash.add(buf->data, size) || !hash.finish(expected))
    {
        lv_draw_buf_destroy(buf);
        failed = true;
        return LV_RESULT_INVALID;
    }
    dsc->decoded = buf;
    if (!dsc->args.no_cache && lv_image_cache_is_enabled())
    {
        lv_image_cache_data_t key{};
        key.src_type = LV_IMAGE_SRC_FILE;
        key.src = dsc->src;
        key.slot.size = buf->data_size;
        dsc->cache_entry = lv_image_decoder_add_to_cache(decoder, &key, buf, nullptr);
    }
    return LV_RESULT_OK;
}

void register_drive()
{
    lv_fs_drv_init(&drive);
    drive.letter = 'T';
    drive.open_cb = open_image;
    drive.close_cb = [](lv_fs_drv_t*, void* p)
    {
        delete static_cast<AssetFile*>(p);
        return LV_FS_RES_OK;
    };
    drive.read_cb = [](lv_fs_drv_t*, void* p, void* buffer, uint32_t bytes, uint32_t* count)
    {
        auto& file = *static_cast<AssetFile*>(p);
        unsigned left = file.size() - file.position();
        *count = file.read(buffer, bytes);
        if (*count < bytes && *count < left)
        {
            failed = true;
            return LV_FS_RES_FS_ERR;
        }
        return LV_FS_RES_OK;
    };
    drive.seek_cb = [](lv_fs_drv_t*, void* p, uint32_t pos, lv_fs_whence_t whence)
    {
        auto& file = *static_cast<AssetFile*>(p);
        const uint32_t start = whence == LV_FS_SEEK_CUR ? file.position() : whence == LV_FS_SEEK_END ? file.size()
                                                                                                     : 0;
        if (!file.size()) return pos == 0 ? LV_FS_RES_OK : LV_FS_RES_FS_ERR;
        return file.seek(start + pos) ? LV_FS_RES_OK : LV_FS_RES_FS_ERR;
    };
    drive.tell_cb = [](lv_fs_drv_t*, void* p, uint32_t* pos)
    {
        *pos = static_cast<AssetFile*>(p)->position();
        return LV_FS_RES_OK;
    };
    lv_fs_drv_register(&drive);
    auto* decoder = lv_image_decoder_create();
    if (!decoder)
    {
        failed = true;
        return;
    }
    decoder->name = "Trail Mate icon";
    lv_image_decoder_set_info_cb(decoder, icon_info);
    lv_image_decoder_set_open_cb(decoder, decode_icon);
    lv_image_decoder_set_close_cb(decoder, [](lv_image_decoder_t*, lv_image_decoder_dsc_t* dsc)
                                  {
                                     if (!dsc->cache_entry && dsc->decoded)
                                         lv_draw_buf_destroy(const_cast<lv_draw_buf_t*>(dsc->decoded)); });
}

void show_recovery()
{
    auto* panel = lv_obj_create(lv_layer_sys());
    lv_obj_set_size(panel, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(panel, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(panel, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(panel, 0, 0);
    lv_obj_set_style_border_width(panel, 0, 0);
    auto* label = lv_label_create(panel);
    lv_obj_set_width(label, LV_PCT(100));
    lv_obj_set_style_text_color(label, lv_color_white(), 0);
    lv_label_set_text_fmt(label, "TRAIL MATE / RESCUE\n%s\n\nFFat theme unavailable.\nRestore matching factory files via maintenance, then restart.", kProfile);
    lv_obj_center(label);
}

void drop_images()
{
    // Both supported LVGL versions also invalidate the matching header.
    for (const auto& path : paths) lv_image_cache_drop(path);
}

// A live image stores its own dimensions independently of LVGL's header
// cache. The splash is the only variable-size slot. Refresh it in place
// during the hand-off without retaining any widget beyond its lifetime.
void refresh_splash()
{
    const auto refresh = [](lv_obj_t* obj, void*)
    {
        if (lv_obj_check_type(obj, &lv_image_class))
        {
            const void* src = lv_image_get_src(obj);
            if (src && !design() && lv_image_src_get_type(src) == LV_IMAGE_SRC_FILE &&
                std::strcmp(static_cast<const char*>(src), paths[40]) == 0)
            {
                lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
                return LV_OBJ_TREE_WALK_NEXT;
            }
            if (src && lv_image_src_get_type(src) == LV_IMAGE_SRC_FILE &&
                std::strcmp(static_cast<const char*>(src), paths[17]) == 0)
            {
                lv_image_set_src(obj, src);
                lv_obj_send_event(obj, LV_EVENT_REFRESH, nullptr);
            }
        }
        return LV_OBJ_TREE_WALK_NEXT;
    };
    lv_obj_tree_walk(lv_layer_top(), refresh, nullptr);
    lv_obj_tree_walk(lv_screen_active(), refresh, nullptr);
}

void check_media(lv_event_t*)
{
    if (rescue() || (!failed && (!external() || media::current(media_id)))) return;
    // Never swap the resource source in the middle of an active draw.
    failed = false;
    drop_images();
    if (external())
    {
        ThemeIO io;
        choice = store::bundle(io, kPins, false, active, &page_layouts) ? Choice::Default : Choice::Rescue;
        pending = pending_alternate = use_alternate = false;
    }
    else
        choice = Choice::Rescue;
    if (rescue())
        show_recovery();
    else
        refresh_splash();
    lv_obj_invalidate(lv_screen_active());
    lv_obj_invalidate(lv_layer_top());
}
} // namespace

void initialize(bool menu)
{
    if (!initialized)
    {
        initialized = true;
        register_drive();
        ThemeIO io;
#if TM_SIGNED_LIBRARY
        choice = store::bundle(io, kPins, false, active, &page_layouts)
                     ? library::restore(io, active, page_layouts, use_alternate)
                     : Choice::Rescue;
#else
        choice = boot(io, kPins, active, &page_layouts, &use_alternate);
#endif
        pending_alternate = use_alternate;
        media_id = io.current() ? io.session() : 0;
        pending = external();
        if (rescue())
            show_recovery();
        lv_display_add_event_cb(lv_display_get_default(), check_media, LV_EVENT_REFR_START, nullptr);
    }
    // Some targets bring up their card after the first splash frame.
    if (menu && !rescue() && !media_id)
    {
        ThemeIO io;
        if (io.current())
        {
            media_id = io.session();
#if TM_SIGNED_LIBRARY
            choice = library::restore(io, active, page_layouts, use_alternate);
            if (external())
            {
                drop_images();
                pending = true;
                pending_alternate = use_alternate;
                refresh_splash();
            }
            else if (rescue()) show_recovery();
#else
            store::Snapshot state;
            if (store::recover(io, kPins, state) && state.term)
            {
                Record term;
                if (store::bundle(io, kPins, true, term, &page_layouts, state.alternate))
                {
                    drop_images();
                    active = term;
                    choice = Choice::Term;
                    pending = true;
                    pending_alternate = use_alternate = state.alternate;
                    refresh_splash();
                }
                else if (!io.readTheme(Root::FFat, kPins.factory.theme_tmb, kPins.profile, active, &page_layouts, false))
                {
                    choice = Choice::Rescue;
                    show_recovery();
                }
            }
#endif
        }
    }
}

bool rescue() { return choice == Choice::Rescue; }
Layout layout(Route route)
{
    if (rescue()) return {};
    if constexpr (kPins.profile == 2)
    {
        if (route == Route::ChatInbox) route = Route::WatchInbox;
        if (route == Route::ChatConversation) route = Route::WatchConversation;
    }
    return page_layouts.get(route);
}
bool console() { return external() && active.version == 2 && active.console; }
bool next_console() { return pending; }
bool alternate() { return external() && use_alternate; }
bool next_alternate() { return pending && pending_alternate; }
const Record* active_console() { return external() && active.console ? &active : nullptr; }
const Palette* native_palette()
{
    return !rescue() && !active.console && !active.paper ? &active.colors : nullptr;
}
const Design* design() { return external() && active.version >= 3 && active.console ? page_layouts.visual : nullptr; }
const void* launcher_logo() { return rescue() ? nullptr : paths[17]; }
const void* launcher_art() { return design() && design()->hero ? paths[40] : launcher_logo(); }
const char* image_path(unsigned id) { return rescue() || !id || id > 40 ? nullptr : paths[id - 1]; }

#if TM_SIGNED_LIBRARY
namespace
{
// One review surface at a time. Never keep file handles or one object per
// stored theme. Bind Apply to the reviewed digest, not its list position.
struct Review
{
    ThemePreview text;
    Digest chosen;
    bool authored = false;
    uint8_t row = 0, count = 0;
    uint32_t session = 0;
};
static_assert(sizeof(Review) <= 152, "Keep the review state within its original budget");
Review review;

// The 3.0 console names its variants List and Grid. Author packages can
// assign either layout to either slot or vary other pages independently.
const char* variant_label(bool authored, bool second)
{
    if (authored) return second ? "B" : "A";
    return second ? "Grid" : "List";
}

void format_choice(char (&dest)[30], const char* name, int length, const char* version, int digits, const char* tag, const char* layout)
{
    // Reserve four label bytes, two spaces and a terminator in both forms.
    if (length + digits <= 23)
        std::snprintf(dest, sizeof(dest), "%.*s %.*s %s", length, name, digits, version, layout);
    else
        std::snprintf(dest, sizeof(dest), "%.*s %.*s~%.8s %s", length < 8 ? length : 8, name, digits < 6 ? digits : 6, version, tag, layout);
}
} // namespace
#endif

const ThemePreview* preview()
{
#if TM_SIGNED_LIBRARY
    return review.text.active[0] ? &review.text : nullptr;
#else
    return nullptr;
#endif
}

bool preview_stale()
{
#if TM_SIGNED_LIBRARY
    const auto session = media::sd::sd_media_session();
    return preview() && review.session != (media::current(session) ? session : 0);
#else
    return false;
#endif
}

void browse(int direction, ThemeScope scope)
{
#if TM_SIGNED_LIBRARY
    if (scope == ThemeScope::Current) scope = review.text.scope;
    const bool turn = (direction == 1 || direction == -1) && review.count;
    const unsigned row = turn ? (review.row + review.count + direction) % review.count : 0;
    // A release can change ordinal on installation. Keep its reference
    // in place until the lookup finishes, without a second digest buffer.
    const auto* wanted = direction == 2 && review.count ? &review.chosen : nullptr;
    review.count = 0;
    auto& text = review.text;
    text = {};
    text.scope = scope;
    std::strcpy(text.active, "Default");
    std::strcpy(text.next, "Default");
    if (external())
    {
        auto* id = library::provider.prefix + std::strlen(library::root);
        auto* sep = std::strchr(id, '/');
        // The active version is pinned by its directory, even if a newer
        // release of the same theme is pending for the next boot.
        const auto* version = std::strrchr(id, '/');
        const auto* tag = version ? std::strrchr(version, '-') : nullptr;
        if (sep && tag) format_choice(text.active, id, int(sep - id), version + 1, int(tag - version - 1), tag + 1, variant_label(active.version >= 3, alternate()));
    }
    ThemeIO io;
    review.session = io.current() ? io.session() : 0;
    std::unique_ptr<library::Session> s(new (std::nothrow) library::Session(io));
    if (!s || !s->recover())
    {
        std::snprintf(text.release, sizeof(text.release), "SD unavailable");
        return;
    }
    auto short_tag = [](const library::Entry& item, char(&out)[9])
    {
        const auto* a = item.archive.bytes;
        std::snprintf(out, sizeof(out), "%02x%02x%02x%02x", a[0], a[1], a[2], a[3]);
    };
    char tag[9];
    // Keep the pending choice visible even when browsing the other group.
    // Only a matching group may use that lookup as its first page.
    const auto pending_scope = scope == ThemeScope::Uninstalled ? ThemeScope::Installed : scope;
    const bool has_pending = s->state.mode && s->find(&s->state.current, 0, true, nullptr, pending_scope);
    if (has_pending)
    {
        short_tag(s->selected, tag);
        format_choice(text.next, s->selected.id, std::strlen(s->selected.id), s->selected.version, std::strlen(s->selected.version), tag, variant_label(library::word(s->selected.minor) != 0, s->state.mode == 2));
    }
    const bool use_pending = !direction && has_pending && scope != ThemeScope::Uninstalled;
    if (!use_pending && (io.busy() || !s->find(wanted, row, true, nullptr, scope)))
    {
        if (io.busy() || !io.current())
        {
            std::strcpy(text.release, "SD unavailable");
            return;
        }
        // A deliberately empty group must never become a reset action.
        text.selected = scope == ThemeScope::All && s->state.mode && !has_pending && !s->count;
        if (text.selected) std::strcpy(text.next, "Theme unavailable");
        std::snprintf(text.release, sizeof(text.release), "No compatible themes");
        return;
    }
    if (!s->selected.reference(review.chosen)) return;
    review.row = s->position;
    review.count = s->count;
    text.multiple = s->count > 1;
    text.selected = library::same(s->state.current, review.chosen);
    text.offered = s->selected.offered();
    text.locked = s->protected_release(review.chosen);
    const int bytes = std::snprintf(text.release, sizeof(text.release), "%u/%u %s %s", s->position + 1, s->count, s->selected.id, s->selected.version);
    if (bytes < 0 || unsigned(bytes) >= sizeof(text.release))
    {
        short_tag(s->selected, tag);
        std::snprintf(text.release, sizeof(text.release), "%u/%u %.11s %.10s~%.8s", unsigned(uint8_t(s->position + 1)), unsigned(uint8_t(s->count)), s->selected.id, s->selected.version, tag);
    }
    Record trial;
    std::unique_ptr<LayoutDirectory> plans(new (std::nothrow) LayoutDirectory);
    const bool grid = text.selected && next_alternate();
    if (!plans || !s->verify(trial, plans.get(), grid))
    {
        text.verification_failed = true;
        return;
    }
    const auto menu = plans->get(Route::Dashboard);
    review.authored = trial.version >= 3;
    text.valid = true;
    text.previous = !text.selected && library::same(s->state.previous, review.chosen);
    text.columns = menu.columns();
    text.rows = menu.rows();
    text.routes = trial.count;
#else
    (void)direction;
    (void)scope;
#endif
}

#if defined(ARDUINO_T_LORA_PAGER)
#include "pager_theme_sample.inc"

bool read_theme_directory(ThemeScope scope, PagerThemeDirectory& directory, bool restore_focus)
{
#if TM_SIGNED_LIBRARY
    directory.scope = scope;
    directory.count = 0;
    directory.focus = 0;
    directory.available = false;
    ThemeIO io;
    directory.session = io.current() ? io.session() : 0;
    std::unique_ptr<library::Session> session(new (std::nothrow) library::Session(io));
    if (!io.current() || !session || !session->recover()) return true;
    session->directory = &directory;
    // One receipt scan per directory. Only opening a row verifies its
    // complete layout and assets. The group must not change the boot pin.
    if (!session->find(nullptr, 0, true, nullptr, scope))
    {
        directory.available = !directory.count && !io.busy() && io.current();
        directory.count = 0;
        return true;
    }
    directory.available = true;
    for (unsigned i = 0; i < directory.count; ++i)
    {
        const auto& row = directory.rows[i];
        if (restore_focus && review.count && !std::memcmp(row.reference, review.chosen.bytes, sizeof(row.reference)))
        {
            directory.focus = i;
            break;
        }
        if (row.selected) directory.focus = i;
    }
    return true;
#else
    (void)scope;
    (void)directory;
    (void)restore_focus;
    return false;
#endif
}

bool theme_directory_stale(const PagerThemeDirectory& directory)
{
    const auto session = media::sd::sd_media_session();
    return directory.session != (media::current(session) ? session : 0);
}

bool review_theme_release(const PagerThemeDirectory& directory, unsigned index)
{
#if TM_SIGNED_LIBRARY
    if (!directory.available || index >= directory.count || theme_directory_stale(directory)) return false;
    // Direction 2 resolves the reviewed digest again even if the catalog
    // has been reordered. A lost row must never open its replacement.
    const auto& row = directory.rows[index];
    std::memcpy(review.chosen.bytes, row.reference, sizeof(row.reference));
    review.count = directory.count;
    browse(2, directory.scope);
    return review.count && review.session == directory.session;
#else
    (void)directory;
    (void)index;
    return false;
#endif
}
#endif

const char* layout_label()
{
    if (const auto* view = preview())
    {
        if (!view->can_change_layout()) return view->confirming ? "Cancel" : "Recheck";
#if TM_SIGNED_LIBRARY
        if (review.authored) return view->selected && next_alternate() ? "Layout A" : "Layout B";
#endif
        return view->selected && next_alternate() ? "Use List" : "Use Grid";
    }
    return next_alternate() ? "Use Term List" : "Use Term Grid";
}

const char* selection_label()
{
    if (const auto* view = preview())
    {
        if (view->confirming) return "Confirm";
        if (view->offered && view->valid) return "Install";
        return view->selected ? "Use Default" : view->valid ? "Use theme"
                                                            : "Recheck";
    }
    return pending ? "Use Default" : "Use Term";
}

const char* manage()
{
#if TM_SIGNED_LIBRARY
    auto& view = review.text;
    if (preview() && view.valid && (view.offered || view.removable()))
    {
        if (preview_stale())
        {
            browse(0);
            return "Check theme files and SD";
        }
        if (!view.confirming)
        {
            view.confirming = true;
            return view.offered ? "Install theme?" : "Uninstall theme? Files stay on card.";
        }
        const bool install = view.offered;
        ThemeIO io;
        const bool saved = io.current() && review.session == io.session() &&
                           library::set_installed(io, review.chosen, install);
        browse(2, saved ? (install ? ThemeScope::Installed : ThemeScope::Uninstalled) : ThemeScope::Current);
        if (saved) return install ? "Installed" : "Available to install";
    }
#endif
    return "Check theme files and SD";
}

const char* toggle()
{
    ThemeIO io;
    if (!io.current()) return "SD unavailable";
#if TM_SIGNED_LIBRARY
    if (const auto* view = preview())
    {
        const bool restore = view->selected;
        if (view->confirming || (view->offered && view->valid)) return "Check theme files and SD";
        if (!restore && !view->valid)
        {
            browse(2);
            return preview()->valid ? "Verified. Select Use theme." : "Check theme files and SD";
        }
        if (review.session != io.session() || !library::select(io, restore ? 0 : 1, &review.chosen))
            return "Check theme files and SD";
        pending = !restore;
        pending_alternate = false;
        browse(2);
        return restore ? "Default on restart" : "Theme saved for restart";
    }
    if (!library::select(io, !pending)) return "Check theme files and SD";
#else
    if (!select(io, kPins, !pending)) return "Check theme files and SD";
#endif
    pending = !pending;
    pending_alternate = false;
    return pending ? "Term on restart" : "Default on restart";
}
const char* toggle_layout()
{
    ThemeIO io;
    if (!io.current()) return "SD unavailable";
    const bool grid = !next_alternate();
#if TM_SIGNED_LIBRARY
    if (const auto* view = preview())
    {
        const bool use_grid = !view->selected || grid;
        if (!view->can_change_layout() || review.session != io.session() || !library::select(io, use_grid ? 2 : 1, &review.chosen))
            return "Check theme files and SD";
        pending = true;
        pending_alternate = use_grid;
        const bool authored = review.authored;
        browse(2);
        if (authored) return "Theme saved for restart";
        return use_grid ? "Grid saved for restart" : "List saved for restart";
    }
    if (!library::select(io, grid ? 2 : 1)) return "Check theme files and SD";
#else
    if (!select(io, kPins, true, grid)) return "Check theme files and SD";
#endif
    pending = true;
    pending_alternate = grid;
    return grid ? "Term Grid on restart" : "Term List on restart";
}
} // namespace ui::skin
#endif
