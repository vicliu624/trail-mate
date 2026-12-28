#include "linux_themes/library.h"

#include <iostream>
#include <string>

int main(int argc, char** argv)
{
    using namespace trail::themes;
    const auto usage = []()
    {
        std::cerr << "Usage: trailmate-theme --profile linux_t_display_cm0|linux_uconsole|linux_cardputer_zero "
                     "list|status|offer FILE|install ID@VERSION|activate ID@VERSION [alternate]|restore|remove ID@VERSION\n";
        return 2;
    };
    if (argc < 4 || std::string(argv[1]) != "--profile") return usage();
    Target target;
    const std::string profile = argv[2], action = argv[3];
    if (profile == "linux_t_display_cm0") target = Target::Display;
    else if (profile == "linux_uconsole") target = Target::UConsole;
    else if (profile == "linux_cardputer_zero") target = Target::Zero;
    else return usage();
    Library library(target);
    const bool loaded = library.load();
    if (action == "status" && argc == 4)
    {
        std::cout << library.active() << (library.alternate() ? " alternate" : " primary") << '\n';
        if (!loaded) std::cerr << library.error() << '\n';
        return loaded ? 0 : 1;
    }
    bool ok = false;
    if (action == "restore" && argc == 4) ok = library.restore();
    else if (action == "offer" && argc == 5) ok = library.offer(argv[4]);
    else if (action == "list" && argc == 4)
    {
        for (const auto& item : library.list())
            std::cout << item.id << '@' << item.version << (item.installed ? " installed" : " available")
                      << (item.active ? " active" : "") << (item.previous ? " previous" : "")
                      << " routes=" << unsigned(item.routes) << '\n';
        ok = library.error().empty();
    }
    else
    {
        if ((action != "install" && action != "remove" && action != "activate") ||
            (argc != 5 && !(argc == 6 && action == "activate" && std::string(argv[5]) == "alternate"))) return usage();
        for (const auto& item : library.list())
        {
            if (item.id + "@" + item.version != argv[4]) continue;
            if (action == "activate") ok = library.select(item, argc == 6);
            else if (action == "install") ok = library.install(item);
            else ok = library.remove(item);
            break;
        }
    }
    if (!ok) std::cerr << (library.error().empty() ? "No matching release" : library.error()) << '\n';
    return ok ? 0 : 1;
}
