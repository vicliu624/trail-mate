#include "uconsole/uconsole_desktop_shell.h"

#include <png.h>

#include <iostream>
#include <stdexcept>
#include <string>

namespace
{
using namespace trailmate::cardputer_zero;

// Only the display surface is replaced. The GTK/SDL shell, services, timers,
// input routing, package verification and LVGL framebuffer are unchanged.
class ThemeCanvas final : public platform::SurfacePresenter
{
  public:
    std::string keys;
    const char* path = nullptr;
    std::size_t frame = 0;
    static constexpr unsigned settle = 6;

    bool pump() override
    {
        return ++frame <= settle * (keys.size() + 1);
    }

    std::vector<app::InputEvent> drainInput() override
    {
        if (frame % settle != 1 || frame < settle) return {};
        const char key = keys[frame / settle - 1];
        switch (key)
        {
        case '+':
            return {{app::InputKey::Down}};
        case '-':
            return {{app::InputKey::Up}};
        case '>':
            return {{app::InputKey::Right}};
        case '!':
            return {{app::InputKey::Enter}};
        case '~':
            return {{app::InputKey::Power}};
        default:
            return {app::makeCharacterInput(key)};
        }
    }

    void present(const core::Canvas& canvas) override
    {
        if (frame != settle * (keys.size() + 1)) return;
        static_assert(sizeof(core::Color) == 4);
        png_image image{};
        image.version = PNG_IMAGE_VERSION;
        image.width = canvas.width();
        image.height = canvas.height();
        image.format = PNG_FORMAT_RGBA;
        if (!png_image_write_to_file(&image, path, 0, canvas.pixels().data(), 0, nullptr))
            throw std::runtime_error(image.message);
    }
};
} // namespace

int main(int argc, char** argv)
{
    if (argc != 3 && argc != 5)
    {
        std::cerr << "Usage: uconsole_theme_canvas FILE.png KEYS [WIDTH HEIGHT]\n";
        return 2;
    }
    ThemeCanvas presenter;
    presenter.path = argv[1];
    presenter.keys = argv[2];
    trailmate::uconsole::runUConsoleShell(presenter, {argc == 5 ? std::stoi(argv[3]) : 1024,
                                                      argc == 5 ? std::stoi(argv[4]) : 576, 16});
}
