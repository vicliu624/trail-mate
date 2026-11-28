#include "chat/infra/lxmf/lxmf_delivery_ticket_fields.h"
#include <algorithm>
#include <cassert>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace
{
std::vector<uint8_t> unhex(const std::string& text)
{
    assert(text.size() % 2 == 0);
    std::vector<uint8_t> bytes(text.size() / 2);
    for (size_t i = 0; i < bytes.size(); ++i)
    {
        unsigned value = 0;
        std::istringstream input(text.substr(2 * i, 2));
        input >> std::hex >> value;
        assert(input && value <= 255);
        bytes[i] = uint8_t(value);
    }
    return bytes;
}
} // namespace

int main()
{
    chat::LxmfTicketKey key;
    key.local_source.fill(0x31);
    key.remote_destination.fill(0x72);
    size_t cases = 0;
    std::string line;
    while (std::getline(std::cin, line))
    {
        std::istringstream input(line);
        std::string payload_hex, expected_hex;
        unsigned expected_status = 0;
        double expires = 0;
        assert(input >> payload_hex >> expected_status >> expires >> expected_hex);
        auto payload = unhex(payload_hex == "-" ? "" : payload_hex);
        const auto expected = unhex(expected_hex);
        chat::LxmfDeliveryTicket ticket;
        ticket.bytes.fill(0xff);
        const auto status = chat::lxmf::extractDeliveryTicketField({payload.data(), payload.size()}, key, ticket);
        assert(unsigned(status) == expected_status);
        std::fill(payload.begin(), payload.end(), 0);
        if (status == chat::lxmf::DeliveryTicketFieldStatus::Present)
        {
            assert(ticket.key == key && ticket.expires_s == expires && expected.size() == 16);
            assert(std::equal(expected.begin(), expected.end(), ticket.bytes.begin()));
        }
        else
        {
            assert(!ticket.key.valid() && ticket.expires_s == 0);
            assert(std::all_of(ticket.bytes.begin(), ticket.bytes.end(), [](uint8_t value)
                               { return value == 0; }));
        }
        ++cases;
        std::cout << "OK\n"
                  << std::flush;
    }
    chat::LxmfDeliveryTicket ticket;
    const uint8_t tiny[]{0x94, 0, 0xc4, 0, 0xc4, 0, 0x80};
    const auto invalid = chat::lxmf::DeliveryTicketFieldStatus::Invalid;
    assert(chat::lxmf::extractDeliveryTicketField({nullptr, 1}, key, ticket) == invalid);
    assert(chat::lxmf::extractDeliveryTicketField({tiny, sizeof(tiny)}, {}, ticket) == invalid);
    assert(chat::lxmf::extractDeliveryTicketField({tiny, chat::lxmf::msgpack::kMaxPayloadBytes + 1}, key, ticket) == invalid);
    std::cout << "DONE " << cases << " 3\n";
}
