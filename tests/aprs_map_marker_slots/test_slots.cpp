#include "ui_aprs_runtime/map_marker_slots.h"
#include <cassert>
#include <cstring>

using communication::PositionView;
PositionView station(char suffix)
{
    PositionView result;
    result.station.protocol = communication::Protocol::Aprs;
    communication::AprsStationId id;
    id.callsign.bytes = {'B', 'I', '8', 'T', 'C', suffix};
    id.callsign.size = 6;
    result.station.value = id;
    result.valid = true;
    return result;
}

int main()
{
    using ui::aprs_runtime::detail::assignMapMarkerSlots;
    using ui::aprs_runtime::detail::sameMapEntity;
    std::array<PositionView, 3> previous{station('A'), station('B'), station('C')};
    std::array<PositionView, 3> visible{station('C'), station('A'), station('B')};
    auto slots = assignMapMarkerSlots(previous, visible, 3);
    assert((slots == std::array<std::size_t, 3>{2, 0, 1}));
    // A newcomer at the front must not claim a surviving entity's slot.
    visible = {station('D'), station('C'), station('B')};
    slots = assignMapMarkerSlots(previous, visible, 3);
    assert((slots == std::array<std::size_t, 3>{0, 2, 1}));
    visible = {station('C'), station('A'), station('B')};
    // A new first row must not consume B's button, even after A retires.
    visible = {station('D'), station('B'), station('C')};
    slots = assignMapMarkerSlots(previous, visible, 3);
    assert((slots == std::array<std::size_t, 3>{0, 1, 2}));
    visible = {station('C'), {}, {}};
    slots = assignMapMarkerSlots(previous, visible, 1);
    assert((slots == std::array<std::size_t, 3>{2, 3, 3}));
    visible[0].latitude = 20;
    visible[0].symbol_code = '>';
    visible[0].source.observed_at_ms = 12345;
    assert(sameMapEntity(previous[2], visible[0]));
    auto object = station('C');
    object.entity_kind = communication::AprsEntityKind::Object;
    object.entity_name.size = 3;
    std::memcpy(object.entity_name.bytes.data(), "ONE", 3);
    assert(!sameMapEntity(previous[2], object));
    auto item = object;
    item.entity_kind = communication::AprsEntityKind::Item;
    assert(!sameMapEntity(object, item));
    item = object;
    item.entity_name.bytes[0] = 'T';
    assert(!sameMapEntity(object, item));
    item = object;
    std::get<communication::AprsStationId>(item.station.value).ssid = 1;
    assert(!sameMapEntity(object, item));
    assert(!sameMapEntity(PositionView{}, PositionView{}));
    slots = assignMapMarkerSlots(previous, visible, 0);
    assert((slots == std::array<std::size_t, 3>{3, 3, 3}));
}
