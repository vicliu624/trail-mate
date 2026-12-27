#include "ui/presentation_sources/chat_sender_source.h"
#include <cassert>

namespace
{
struct Names
{
    inline static int lookups = 0;
    inline static const char* local = "Unit";
    static const char* self() { return local; }
    static std::string contact(uint32_t node)
    {
        ++lookups;
        return node == 1 ? "long contact nickname" : "";
    }
};
} // namespace

int main()
{
    using Source = ui::presentation_sources::ChatSenderSource<Names>;
    static ui::chat::MessageRow row;
    int translations = 0;
    auto unknown = [&]()
    {
        ++translations;
        return "localized";
    };
    row.outgoing = true;
    ui::copyText(row.sender_label, "label");
    assert(Source::message(row, "", unknown) == "Unit");
    Names::local = "";
    assert(Source::message(row, "", unknown) == "label");
    row.sender_label.clear();
    assert(Source::message(row, "", unknown) == "Me");
    assert(Source::voice(true, 1) == "You");
    row.outgoing = false;
    assert(Source::message(row, "prefix", unknown) == "prefix");
    assert(Source::message(row, "", unknown) == "localized");
    ui::copyText(row.sender_label, "label");
    assert(Source::message(row, "prefix", unknown) == "prefix");
    row.sender_node_id = 1;
    assert(Source::message(row, "", unknown) == "label");
    assert(Names::lookups == 0 && translations == 1);
    row.sender_label.clear();
    assert(Source::message(row, "", unknown) == "long contact nickname");
    assert(Source::voice(false, 1) == "long contact nickname");
    row.sender_node_id = 0x123400ab;
    assert(Source::message(row, "", unknown) == "00AB");
    assert(Source::voice(false, row.sender_node_id) == "00AB");
    assert(Names::lookups == 4 && translations == 1);
}
