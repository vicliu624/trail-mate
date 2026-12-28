#pragma once

#include "ui/theme/layout_reader.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace trail::themes
{
enum class Target : uint8_t
{
    Display = 1,
    UConsole = 2,
    Zero = 3
};

struct Release
{
    std::string id, version;
    bool installed = false, active = false, selected = false, previous = false;
    uint8_t columns = 0, rows = 0, routes = 0;
    std::string digest;
};

struct Image
{
    const uint8_t* data = nullptr;
    unsigned width = 0, height = 0;
};

// load() is the only operation that changes the running UI. All image planes,
// records and layout references remain valid until the next load or destruction.
class Library
{
  public:
    explicit Library(Target target);
    ~Library();
    Library(const Library&) = delete;
    Library& operator=(const Library&) = delete;
    bool load();
    const ui::skin::Record& record() const;
    const ui::skin::Design* design() const;
    ui::skin::Layout layout(ui::skin::Route route) const;
    Image image(unsigned slot) const;
    const std::string& active() const;
    const std::string& selected() const;
    bool alternate() const;
    bool next_alternate() const;
    std::vector<Release> list();
    bool offer(const std::string& path);
    bool install(const Release& release);
    bool remove(const Release& release);
    bool select(const Release& release, bool alternate);
    bool restore();
    const std::string& error() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace trail::themes
