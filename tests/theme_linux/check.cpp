#include "linux_themes/library.h"

#include <cstdlib>
#include <filesystem>
#include <iostream>

#define CHECK(test)                             \
    do                                          \
    {                                           \
        if (!(test))                            \
        {                                       \
            std::cerr << "Failed: " #test "\n"; \
            return 1;                           \
        }                                       \
    } while (false)

int main()
{
    namespace fs = std::filesystem;
    using namespace trail::themes;
    Library ui(Target::Zero);
    CHECK(ui.load());
    auto rows = ui.list();
    CHECK(rows.size() == 4);
    const auto folder = fs::path(std::getenv("TRAIL_MATE_THEME_HOME")) / "linux_cardputer_zero";
    const auto file = folder / "available" / (rows[0].id + "-" + rows[0].version + "-linux_cardputer_zero.tmtl");
    fs::rename(file, folder / "saved");
    CHECK(!ui.install(rows[0]));
    fs::rename(folder / "saved", file);
    CHECK(ui.install(rows[0]));
    auto item = ui.list().front();
    CHECK(item.installed && ui.select(item, true));
    CHECK(ui.active() == "builtin.default" && ui.next_alternate() && !ui.alternate());
    CHECK(ui.load() && ui.alternate() && ui.design());
    CHECK(ui.layout(ui::skin::Route::Dashboard).flags);
    CHECK(!ui.image(0).data && !ui.image(42).data);
    for (unsigned i = 1; i <= 40; ++i) CHECK(ui.image(i).data);
    CHECK(ui.image(18).width == 90 && ui.image(18).height == 59);
    const auto* pixels = ui.image(1).data;
    CHECK(ui.restore());
    CHECK(ui.image(1).data == pixels && !ui.remove(item));
    Library other(Target::Zero);
    CHECK(other.load() && !other.remove(item));
    CHECK(ui.load() && !ui.image(1).data && !ui.design());
    CHECK(other.remove(item));
    return 0;
}
