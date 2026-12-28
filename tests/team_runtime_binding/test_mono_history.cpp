#include "chat_view.h"

#include <cassert>

namespace
{
struct Model
{
    struct Result
    {
        bool ok;
    };
    unsigned calls = 0;
    bool accept = false;

    Result markVisibleRead(const ::ui::chat::ChatWorkspaceSnapshot&)
    {
        ++calls;
        return {accept};
    }
};
} // namespace

int main()
{
    using namespace ui::mono::screens::screen_240x320::detail;
    static ui::chat::ChatWorkspaceSnapshot page;
    page.header.valid = true;
    page.message_count = 3;
    page.messages[0].ref.local_id = 11;
    page.messages[1].ref.local_id = 12;
    page.messages[2].ref.local_id = 13;
    page.messages[2].outgoing = true;

    uint16_t offset = 0;
    assert(!step_history(page, true, offset) && !step_history(page, false, offset));
    page.has_older_messages = true;
    assert(step_history(page, true, offset) && offset == page.kMaxMessages);
    assert(!step_history(page, true, offset)); // The first request is still pending.
    page.message_offset = offset;
    page.has_newer_messages = true;
    page.has_older_messages = false;
    assert(!step_history(page, true, offset));

    Model model;
    uint64_t confirmed = 0;
    assert(!confirm_history(page, model, true, true, confirmed));
    assert(step_history(page, false, offset) && offset == 0);
    page.message_offset = 0;
    assert(!confirm_history(page, model, true, true, confirmed));
    page.has_newer_messages = false;
    assert(!confirm_history(page, model, false, true, confirmed));
    assert(!confirm_history(page, model, true, false, confirmed));
    assert(model.calls == 0);
    assert(!confirm_history(page, model, true, true, confirmed));
    assert(confirmed == 0 && model.calls == 1);
    model.accept = true;
    assert(confirm_history(page, model, true, true, confirmed) && confirmed == 12);
    assert(!confirm_history(page, model, true, true, confirmed));
    assert(model.calls == 2);
    page.messages[2].outgoing = false;
    assert(confirm_history(page, model, true, true, confirmed) && confirmed == 13);
    page.messages[2].ref.local_id = 0;
    assert(!confirm_history(page, model, true, true, confirmed));
    assert(confirmed == 13 && model.calls == 3);

    offset = page.message_offset = UINT16_MAX - 1;
    page.has_older_messages = true;
    assert(!step_history(page, true, offset) && offset == UINT16_MAX - 1);
}
