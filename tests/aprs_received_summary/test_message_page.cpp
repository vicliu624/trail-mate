#include "ui_aprs_runtime/message_page.h"
#include <cassert>

int main()
{
    using namespace ui::aprs_runtime;
    auto page = messagePage(0, MessagePage::latest, 0);
    assert(page.first == 0 && page.end == 0 && page.capacity == 1);
    page = messagePage(3, MessagePage::latest, 8);
    assert(page.first == 0 && page.end == 3);
    page = messagePage(130, MessagePage::latest, 2);
    assert(page.first == 128 && page.end == 130);
    page = messagePage(130, page.older(), 2);
    assert(page.first == 126 && page.end == 128);
    // An arrival does not jump a reader out of their history page.
    page = messagePage(131, page.end, 2);
    assert(page.first == 126 && page.end == 128 && page.newer() == 130);
    page = messagePage(131, page.newer(), 2);
    assert(page.first == 128 && page.end == 130 && page.newer() == MessagePage::latest);
    page = messagePage(131, page.newer(), 2);
    assert(page.first == 129 && page.end == 131);
    // Every retained message is reachable, including those older than 64 rows.
    unsigned visited = 0;
    page = messagePage(130, MessagePage::latest, 2);
    for (;;)
    {
        visited += page.end - page.first;
        if (!page.first) break;
        page = messagePage(130, page.older(), 2);
    }
    assert(visited == 130);
    page = messagePage(4, 100, 2);
    assert(page.end == 4 && page.first == 2);
}
