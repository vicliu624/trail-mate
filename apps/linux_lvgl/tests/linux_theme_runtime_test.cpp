#include "ui/linux_theme_runtime.h"
#include "ui/theme/data_color.h"
#include "ui/theme/selection.h"

#include <cassert>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <sys/wait.h>
#include <unistd.h>

extern "C" const lv_image_dsc_t Chat;

int main(int argc, char** argv)
{
    namespace fs = std::filesystem;
    using namespace ui::skin;
    assert(argc == 1 || argc == 3);
    char folder[] = "/tmp/trailmate-theme-XXXXXX";
    assert(mkdtemp(folder));
    assert(!setenv("TRAIL_MATE_THEME_HOME", folder, 1));
    if (argc == 1)
    {
        trailmate::linux_ui::bindLinuxTheme("");
        initialize(false);
        browse(0);
        assert(!preview()->valid && !active_console() && layout(Route::Dashboard).native());
        fs::remove(folder);
        return 0;
    }

    // Copy only public test media. Never use a developer's installed releases
    // or persistent selection, even when rerunning the test after a failure.
    const fs::path source = argv[1];
    const fs::path root = folder;
    const fs::path target = root / argv[2];
    fs::copy_file(source / "trusted.pem", root / "trusted.pem");
    fs::create_directory(target);
    fs::copy(source / argv[2] / "available", target / "available", fs::copy_options::recursive);
    for (int boot = 0; boot < 3; ++boot)
    {
        // Every child inherits the same uninitialized runtime. Only the
        // target's storage survives the restart.
        const auto child = fork();
        assert(child >= 0);
        if (child == 0)
        {
            trailmate::linux_ui::bindLinuxTheme(argv[2]);
            initialize(false);
            initialize(true);
            browse(0);
            const auto* view = preview();
            assert(view->valid && view->multiple && view->scope == ThemeScope::All);
            if (boot == 0)
            {
                assert(view->offered);
                browse(0, ThemeScope::Installed);
                assert(!view->valid && !view->selected && !view->multiple && !view->removable());
                browse(0, ThemeScope::Uninstalled);
                assert(view->valid && view->multiple && view->offered);
                const std::string first = view->release;
                manage();
                assert(view->confirming);
                browse(1);
                assert(!view->confirming && view->offered && view->scope == ThemeScope::Uninstalled);
                browse(-1);
                assert(view->release == first);
                manage();
                browse(2);
                assert(view->release == first && !view->confirming && view->scope == ThemeScope::Uninstalled);
                manage();
                manage();
                assert(view->removable() && view->scope == ThemeScope::Installed && !view->multiple);
                assert(std::string(view->release) == "1/1" + first.substr(first.find(' ')));
                toggle_layout();
                assert(view->selected && next_alternate() && !alternate());
                assert(!active_console() && layout(Route::Dashboard).native());
                // An empty group has no restore-default action, even with
                // an installed theme pending for the next boot.
                fs::rename(target / "available", target / "paused");
                browse(0, ThemeScope::Uninstalled);
                assert(!view->valid && !view->selected && !std::strcmp(selection_label(), "Recheck"));
                toggle();
                assert(!view->valid && view->scope == ThemeScope::Uninstalled && next_alternate());
                fs::rename(target / "paused", target / "available");
            }
            else if (boot == 1)
            {
                assert(view->selected && view->locked && alternate() && active_console());
                browse(0, ThemeScope::Uninstalled);
                assert(view->valid && view->offered && !view->selected && !view->removable());
                browse(0, ThemeScope::Installed);
                assert(view->selected && view->locked && !view->multiple);
                lv_init();
                auto* display = lv_display_create(320, 170);
                auto* image = lv_image_create(lv_screen_active());
                lv_image_set_src(image, &Chat);
                const auto* replacement = static_cast<const lv_image_dsc_t*>(lv_image_get_src(image));
                assert(replacement && replacement != &Chat && replacement->data);
                auto ordinary = Chat;
                lv_image_set_src(image, &ordinary);
                assert(lv_image_get_src(image) == &ordinary);
                lv_display_delete(display);
                lv_deinit();
                toggle();
                assert(!next_console() && view->locked && !view->removable());
            }
            else
            {
                assert(view->removable() && !alternate() && !active_console());
                browse(0, ThemeScope::Installed);
                const std::string installed = view->release;
                manage();
                assert(view->confirming);
                manage();
                assert(view->offered && !view->confirming);
                assert(view->scope == ThemeScope::Uninstalled && view->multiple);
                const std::string available = view->release;
                assert(available.substr(available.find(' ')) == installed.substr(installed.find(' ')));
            }
            std::_Exit(0);
        }
        int status = 0;
        assert(waitpid(child, &status, 0) == child && WIFEXITED(status) && !WEXITSTATUS(status));
    }
    fs::remove_all(root);
}
