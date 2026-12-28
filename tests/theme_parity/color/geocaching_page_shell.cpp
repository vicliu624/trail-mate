#include "../../../modules/ui_shared/src/ui/screens/geocaching/geocaching_page_shell.cpp"
#include "geocaching_fixture.h"
#include <cassert>

namespace
{
namespace gc = ::ui::geocaching;
namespace shell = ::geocaching::ui::shell;
constexpr const char* sites[] = {
    "Cedar arch", "Moss bridge", "Bear trail", "Fox hollow", "Spruce hill",
    "Aspen loop", "Pine pass", "Elm lookout", "Fir creek", "Birch bend"};
constexpr const char* clue = "Look under the fallen log.";

class GeoProjection final : public gc::Source
{
  public:
    size_t first = 0, rows = 0;
    unsigned opened = 0;
    gc::Section section{};

    void snapshot(gc::Section part, gc::Snapshot& out) override
    {
        out = {};
        out.ready = true;
        out.can_refresh = part != gc::Section::Published;
        out.count = part == gc::Section::Discover ? 10 : part == gc::Section::Downloaded ? 3
                                                                                         : 0;
        out.generation = 73 + static_cast<unsigned>(part);
        std::snprintf(out.status.data(), out.status.size(), "%s",
                      part == gc::Section::Discover ? "Nearby caches" : part == gc::Section::Downloaded ? "Saved on this device"
                                                                                                        : "No local drafts");
    }
    void requestWindow(gc::Section part, size_t offset, size_t count) override
    {
        section = part;
        first = offset;
        rows = count;
        assert(count == (shell::cacheMode() == 2 ? 4u : 1u));
    }
    bool item(gc::Section part, size_t index, uint64_t generation, gc::Item& out) override
    {
        gc::Snapshot view;
        snapshot(part, view);
        assert(section == part && view.generation == generation && index < view.count);
        assert(index >= first && index - first < rows);
        out = {};
        const auto id = part == gc::Section::Discover ? index : index * 3 + 2;
        out.id[0] = id + 1;
        out.revision_hash[0] = 120 + id;
        out.downloaded = id % 3 == 2;
        out.can_download = !out.downloaded;
        out.has_coordinates = true;
        // Synthetic offsets from the simulator's fixed preview position.
        out.latitude_e7 = int32_t(312314000 + 12000 * id);
        out.longitude_e7 = int32_t(1214750000 + 11000 * id);
        std::snprintf(out.name.data(), out.name.size(), "%s", sites[id]);
        std::snprintf(out.detail.data(), out.detail.size(), "Trail marker %u", unsigned(id + 1));
        return true;
    }
    void refresh(gc::Section) override { assert(false); }
    void open(const gc::Item& item, uint64_t generation) override
    {
        assert(!opened && generation == 73u + static_cast<unsigned>(section));
        opened = item.id[0];
        assert(opened && item.revision_hash[0] == 119 + opened);
    }
    bool readDetail(const std::array<uint8_t, 32>& id, const std::array<uint8_t, 32>& hash,
                    void (*sink)(const gc::DetailView&, void*), void* context) override
    {
        assert(opened && id[0] == opened && hash[0] == 119 + opened);
        gc::DetailView detail;
        detail.status = gc::DetailStatus::Ready;
        detail.description = "Follow the marked path from the footbridge.";
        detail.hint = clue;
        sink(detail, context);
        return true;
    }
    void closeDetail() override
    {
        assert(opened);
        opened = 0;
    }
};
GeoProjection samples;
} // namespace

void geocaching_fixture()
{
    assert(shell::page && shell::cacheMode());
    shell::bind(&samples);
    shell::refreshView();
}

bool geocaching_slot(unsigned slot)
{
    auto& p = *shell::page;
    return !p.details && lv_group_get_focused(p.group) == shell::cacheSlot(p, slot);
}

void geocaching_check(unsigned index, bool details, bool hint, bool saved)
{
    auto& p = *shell::page;
    assert(!p.editor && p.details == details && p.detail_index == index);
    assert(p.section == (saved ? gc::Section::Downloaded : gc::Section::Discover));
    const auto id = saved ? index * 3 + 2 : index;
    if (details)
    {
        assert(samples.opened == id + 1 && p.selected_id[0] == samples.opened && p.detail_hash[0] == 120 + id);
        assert(!lv_obj_has_flag(p.detail.hint_card, LV_OBJ_FLAG_HIDDEN));
        assert(!std::strcmp(lv_label_get_text(p.detail.hint), clue));
        assert((lv_obj_get_index(p.detail.hint_card) == 0) == hint);
        assert(!p.detail_delete_confirmation && !p.archive_confirmation);
        return;
    }
    assert(!samples.opened && p.valid && p.offset == (shell::cacheMode() == 2 ? index - index % 4 : index));
    assert(index - p.offset < p.row_count && geocaching_slot(index - p.offset));
    assert(std::strstr(lv_label_get_text(shell::buttonLabel(shell::cacheSlot(p, index - p.offset))), sites[id]));
    if (shell::cacheMode() == 2)
    {
        assert(p.row_count == std::min<size_t>(4, p.snapshot.count - p.offset));
        char range[32];
        std::snprintf(range, sizeof(range), "%zu-%zu / %zu", p.offset + 1, p.offset + p.row_count, p.snapshot.count);
        assert(!std::strcmp(lv_label_get_text(p.range), range));
        for (size_t slot = 0; slot < 4; ++slot)
            assert(lv_obj_has_flag(shell::cacheSlot(p, slot), LV_OBJ_FLAG_HIDDEN) == (slot >= p.row_count));
    }
}

lv_point_t geocaching_tap(int target)
{
    auto& p = *shell::page;
    auto* object = target == -1 ? p.next : target == -2 ? p.tabs[1]
                                       : target == -3   ? p.tabs[0]
                                                        : shell::cacheSlot(p, target);
    assert(lv_obj_is_visible(object) && !lv_obj_has_state(object, LV_STATE_DISABLED));
    lv_area_t box{};
    lv_obj_get_coords(object, &box);
    return {(box.x1 + box.x2) / 2, (box.y1 + box.y2) / 2};
}
