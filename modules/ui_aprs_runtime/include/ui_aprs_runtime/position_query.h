#pragma once

#include "aprs_runtime/conversation_projection.h"
#include "radio_aprs/aprs_service.h"
#include "ui_presentation/position/position_policy.h"
#include <algorithm>
#include <array>
#include <cctype>

namespace ui::aprs_runtime
{
// This workspace belongs to the caller, never to the LVGL task stack.
// One pass reads the visibility policy and one pass reads its positions.
// Consumers discard their staging rows on an error or revision change.
class PositionQuery
{
    using Decision = ::ui::position::Decision;
    using Purpose = ::ui::position::Purpose;
    using Position = communication::PositionView;
    using Station = communication::AprsStationId;
    std::array<Position, 8> positions_{};
    std::array<communication::ContactView, 8> contacts_{};
    std::array<Station, 256> ignored_{};
    std::size_t ignored_count_ = 0;

    bool permitted(const Position& position, const ::aprs::PresentationSettings* map) const
    {
        const auto* id = std::get_if<Station>(&position.station.value);
        if (!id || position.station.protocol != communication::Protocol::Aprs ||
            !id->callsign.size || id->callsign.size > id->callsign.bytes.size() || id->ssid > 15) return false;
        if (position.entity_name.size > position.entity_name.bytes.size()) return false;
        if (map)
        {
            if (!map->aprs_map_layer || position.category > 6 || !(map->station_category_mask & (1u << position.category))) return false;
            const auto& filter = map->destination_filter;
            const auto& destination = position.destination;
            if (filter.size && (filter.size > filter.bytes.size() || filter.size != destination.size ||
                                !std::equal(filter.bytes.begin(), filter.bytes.begin() + filter.size, destination.bytes.begin(),
                                            [](unsigned char a, unsigned char b)
                                            { return std::toupper(a) == std::toupper(b); }))) return false;
        }
        for (std::size_t i = 0; i < ignored_count_; ++i)
            if (::aprs::runtime::sameAddress({communication::Protocol::Aprs, ignored_[i]}, position.station)) return false;
        return true;
    }

  public:
    // A station and its named objects may have exactly the same coordinates.
    // Only a matching owner, entity type and original name identify a map pick.
    template <typename Visitor>
    Decision visit(const ::aprs::IAprsReadModel& model, Purpose purpose, Visitor visit_row,
                   const ::aprs::PresentationSettings* map = nullptr, const std::uint64_t* expected = nullptr)
    {
        std::uint64_t revision = 0;
        ignored_count_ = 0;
        for (std::uint32_t offset = 0;;)
        {
            ::aprs::PageResult page;
            if (model.contacts({offset, 8}, contacts_.data(), contacts_.size(), page) != radio_link::Error::None ||
                page.written > contacts_.size() || offset + page.written > ignored_.size() || (page.has_more && !page.written)) return Decision::Unavailable;
            if ((expected && *expected != page.revision) || (offset && revision != page.revision)) return Decision::Changed;
            revision = page.revision;
            for (std::size_t i = 0; i < page.written; ++i)
            {
                if (!contacts_[i].ignored) continue;
                if (const auto* id = std::get_if<Station>(&contacts_[i].address.value))
                    ignored_[ignored_count_++] = *id;
            }
            if (!page.has_more) break;
            offset += static_cast<std::uint32_t>(page.written);
            if (offset >= ignored_.size()) return Decision::Unavailable;
        }
        for (std::uint32_t offset = 0;;)
        {
            ::aprs::PageResult page;
            if (model.stations({offset, 8}, positions_.data(), positions_.size(), page) != radio_link::Error::None ||
                page.written > positions_.size() || (page.has_more && !page.written)) return Decision::Unavailable;
            if (page.revision != revision) return Decision::Changed;
            for (std::size_t i = 0; i < page.written; ++i)
            {
                const auto& p = positions_[i];
                const auto basis = p.entity_kind == communication::AprsEntityKind::Station ? position::Basis::Report : position::Basis::Designated;
                if (position::evaluate(basis, purpose, p.latitude, p.longitude, p.valid, p.stale, permitted(p, map)) != Decision::Available) continue;
                if (!visit_row(p)) return Decision::Available;
            }
            if (!page.has_more) return Decision::Available;
            offset += static_cast<std::uint32_t>(page.written);
            if (offset >= 256) return Decision::Unavailable;
        }
    }

    Decision resolve(const ::aprs::IAprsReadModel& model, const communication::Address& address, Position& out,
                     const Position* entity = nullptr, const std::uint64_t* expected = nullptr)
    {
        out = {};
        const auto match = [&](const Position& p)
        {
            if (!::aprs::runtime::sameAddress(p.station, address)) return true;
            if (!entity && p.entity_kind != communication::AprsEntityKind::Station) return true;
            if (entity && (p.entity_kind != entity->entity_kind || p.entity_name.size != entity->entity_name.size ||
                           !std::equal(p.entity_name.bytes.begin(), p.entity_name.bytes.begin() + p.entity_name.size, entity->entity_name.bytes.begin()))) return true;
            out = p;
            return false;
        };
        const auto result = visit(model, Purpose::Detail, match, nullptr, expected);
        return result == Decision::Available && !out.valid ? Decision::Missing : result;
    }
};
} // namespace ui::aprs_runtime
