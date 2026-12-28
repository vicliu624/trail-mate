#pragma once

#include "../../../core_communication/include/communication/peer.h"
#include "aprs_runtime/conversation_projection.h"
#include "ui_aprs_runtime/chat_adapter.h"
#include "ui_aprs_runtime/position_query.h"
#include <cctype>
#include <memory>
#include <vector>

namespace ui::aprs_runtime
{
// Identity is the entire padded callsign and SSID. Packet paths, object
// names, favorite flags and the Bluetooth address do not name a station.
inline communication::business::PeerKey stationKey(const communication::Address& address)
{
    using namespace communication::business;
    const auto* id = std::get_if<communication::AprsStationId>(&address.value);
    if (address.protocol != communication::Protocol::Aprs || !id || !id->callsign.size ||
        id->callsign.size > id->callsign.bytes.size() || id->ssid > 15) return {};
    uint8_t bytes[7]{};
    for (size_t i = 0; i < id->callsign.size; ++i)
    {
        const char c = id->callsign.bytes[i];
        if (!(c >= '0' && c <= '9') && !(c >= 'A' && c <= 'Z')) return {};
        bytes[i] = static_cast<uint8_t>(c);
    }
    bytes[6] = id->ssid;
    return PeerKey::fromBytes(ChatProtocolKind::Aprs, bytes, sizeof(bytes));
}

inline communication::business::Peer resolvePeer(const communication::ContactView& contact)
{
    using namespace communication::business;
    Peer out;
    out.key = stationKey(contact.address);
    if (!out.key.isValid()) return {};
    out.stable = true;
    out.relationship.saved = contact.favorite;
    out.relationship.ignored = contact.ignored;
    const auto& heard = contact.last_heard;
    if (heard.protocol == communication::Protocol::Aprs &&
        (heard.domain == communication::IngressDomain::Radio || heard.domain == communication::IngressDomain::Internet) &&
        heard.has_epoch && heard.epoch_seconds <= UINT32_MAX) out.heard_at = static_cast<uint32_t>(heard.epoch_seconds);
    out.addressing = PeerAddressing::Direct;
    out.capabilities.details = true;
    out.capabilities.ignore = true;
    out.capabilities.save = !contact.favorite;
    out.capabilities.remove = contact.favorite;
    out.capabilities.message = !contact.ignored;
    return out;
}

// A map can address a station before it has a saved row. An action
// launched from an existing contact must still resolve that exact row.
inline bool canMessageStation(const ::aprs::IAprsReadModel& service, const communication::Address& address,
                              bool require_contact = false)
{
    const auto key = stationKey(address);
    if (!key.isValid()) return false;
    communication::ContactView current;
    if (service.findContact(std::get<communication::AprsStationId>(address.value), current) != radio_link::Error::None)
        return false;
    if (current.address.protocol == communication::Protocol::Unknown) return !require_contact;
    const auto peer = resolvePeer(current);
    return peer.key == key && peer.canMessage(communication::business::PeerAddressing::Direct);
}

// Contacts and positions in the Linux read model share a revision. Keep the
// filtered rows owned by the page and hydrate only the selected position.
class ContactAdapter
{
    std::uint64_t revision_ = 0;
    bool current_ = false;
    communication::PositionView position_;

    template <typename Row, typename Read, typename Visit>
    bool visitPages(Read read, Visit visit) const
    {
        constexpr std::uint32_t batch = 8;
        auto rows = std::make_unique<Row[]>(batch);
        for (std::uint32_t offset = 0;;)
        {
            ::aprs::PageResult page;
            if (read({offset, batch}, rows.get(), batch, page) != radio_link::Error::None || page.revision != revision_) return false;
            for (std::size_t i = 0; i < page.written; ++i)
                if (!visit(rows[i])) return true;
            if (!page.has_more) return true;
            if (!page.written) return false;
            offset += static_cast<std::uint32_t>(page.written);
        }
    }

  public:
    bool readContact(::aprs::IAprsReadModel& service, const communication::Address& address,
                     communication::ContactView& out) const
    {
        out = {};
        const auto expected = stationKey(address);
        if (!expected.isValid()) return false;
        if (service.findContact(std::get<communication::AprsStationId>(address.value), out) == radio_link::Error::None &&
            stationKey(out.address) == expected && out.display_name.size <= out.display_name.bytes.size()) return true;
        out = {};
        return false;
    }

    template <typename Visible>
    void refresh(::aprs::IAprsReadModel* service, bool same_context, const char* search, Visible visible,
                 std::vector<communication::ContactView>& entries)
    {
        ::aprs::PageResult page;
        if (!service || service->contacts({0, 0}, nullptr, 0, page) != radio_link::Error::None)
        {
            current_ = false;
            if (!service || !same_context) entries.clear();
            return;
        }
        if (current_ && same_context && revision_ == page.revision) return;
        current_ = false;
        revision_ = page.revision;
        position_.station = {};
        std::vector<communication::ContactView> next;
        const auto lower = [](unsigned char c)
        { return static_cast<char>(std::tolower(c)); };
        std::string query(search);
        std::transform(query.begin(), query.end(), query.begin(), lower);
        const auto read = [service](::aprs::PageRequest request, auto* out, auto size, auto& result)
        { return service->contacts(request, out, size, result); };
        const auto collect = [&](const communication::ContactView& contact)
        {
            const auto* id = std::get_if<communication::AprsStationId>(&contact.address.value);
            if (!id || !stationKey(contact.address).isValid() ||
                contact.display_name.size > contact.display_name.bytes.size() || !visible(contact)) return true;
            if (!query.empty())
            {
                std::string name(contact.display_name.bytes.data(), contact.display_name.size);
                name += ' ';
                name += chatStationName(*id);
                std::transform(name.begin(), name.end(), name.begin(), lower);
                if (name.find(query) == std::string::npos) return true;
            }
            next.push_back(contact);
            return true;
        };
        current_ = !page.total || visitPages<communication::ContactView>(read, collect);
        if (current_) entries.swap(next);
        else if (!same_context) entries.clear();
    }

    const communication::PositionView* position(::aprs::IAprsReadModel* service, const communication::Address& address)
    {
        if (!service || !current_) return nullptr;
        if (!::aprs::runtime::sameAddress(position_.station, address))
        {
            auto reader = std::make_unique<PositionQuery>();
            const auto result = reader->resolve(*service, address, position_, nullptr, &revision_);
            if (result != position::Decision::Available && result != position::Decision::Missing) return nullptr;
            position_.station = address; // Cache absence for the same station and revision too.
        }
        return position_.valid ? &position_ : nullptr;
    }
};
// The view owns one outstanding edit. Prefer the latest directory row so
// that changing one flag cannot restore an obsolete display name or symbol.
class ContactEdit
{
  public:
    enum class Field : uint8_t
    {
        Favorite,
        Ignored
    };

    bool pending() const { return request_ != 0; }

    bool begin(::aprs::IAprsService& service, const communication::ContactView& displayed,
               Field field, radio_link::RequestId request)
    {
        if (pending() || !request) return false;
        communication::ContactView next;
        if (!ContactAdapter{}.readContact(service, displayed.address, next)) return false;
        const auto peer = resolvePeer(next);
        if (field == Field::Favorite)
        {
            if (next.favorite != displayed.favorite ||
                !(next.favorite ? peer.capabilities.remove : peer.capabilities.save)) return false;
            next.favorite = !next.favorite;
        }
        else
        {
            if (next.ignored != displayed.ignored || !peer.capabilities.ignore) return false;
            next.ignored = !next.ignored;
        }
        const auto result = service.requestContactUpdate(request, next);
        if (result.admission == radio_link::Admission::Rejected) return false;
        request_ = request;
        key_ = peer.key;
        return true;
    }

    bool finish(const ::aprs::ContactCommitted& event)
    {
        if (!pending() || request_ != event.request || key_ != stationKey(event.address)) return false;
        request_ = 0;
        key_ = {};
        return true;
    }

  private:
    radio_link::RequestId request_ = 0;
    communication::business::PeerKey key_{};
};
} // namespace ui::aprs_runtime
