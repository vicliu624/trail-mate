#pragma once

#include "lvgl.h"
#include "ui/components/bottom_bar.h"
#include <cstddef>
#include <cstdint>

namespace ui::components::page_navigation
{
struct Adapter
{
    void* ctx = nullptr;
    bool (*is_alive)(void* ctx) = nullptr;
    lv_obj_t* (*get_key_target)(void* ctx) = nullptr;
    lv_obj_t* (*get_top_back_button)(void* ctx) = nullptr;

    size_t (*get_filter_count)(void* ctx) = nullptr;
    lv_obj_t* (*get_filter_button)(void* ctx, size_t index) = nullptr;
    int (*get_preferred_filter_index)(void* ctx) = nullptr;

    size_t (*get_list_count)(void* ctx) = nullptr;
    lv_obj_t* (*get_list_button)(void* ctx, size_t index) = nullptr;
    int (*get_preferred_list_index)(void* ctx) = nullptr;
    lv_obj_t* (*get_list_back_button)(void* ctx) = nullptr;

    bool (*handle_filter_activate)(void* ctx, lv_obj_t* filter_button) = nullptr;
    bool (*handle_list_activate)(void* ctx, lv_obj_t* list_button) = nullptr;
    bool (*handle_list_back_activate)(void* ctx, lv_obj_t* back_button) = nullptr;

    bool (*handle_list_enter)(void* ctx, lv_obj_t* focused) = nullptr;
    void (*on_menu_changed)(void* ctx, bool open) = nullptr;

    lv_obj_t* filter_panel = nullptr;
    lv_obj_t* bottom_bar = nullptr;
    void (*build_info)(lv_obj_t* parent) = nullptr;
    bool menu_back_last = false;
    bool content_back_first = false;
};

struct Binding
{
    Adapter adapter{};
    lv_group_t* group = nullptr;
    lv_group_t* prev_group = nullptr;
    bottom_bar::Menu menu{};
    lv_obj_t* menu_bar = nullptr;
    lv_obj_t* info_button = nullptr;
    bool owns_menu_bar = false;
};

// LVGL stores callback pointers into the controller. Keep it at a stable address.
class Controller
{
  public:
    Controller() = default;
    Controller(const Controller&) = delete;
    Controller& operator=(const Controller&) = delete;
    void init(const Adapter& adapter);
    void cleanup();
    void on_ui_refreshed();
    void open_menu();
    void focus_content();
    void show_submenu(lv_obj_t* content);
    bool content_active() const { return binding_.group && !binding_.menu.is_open(); }
    lv_group_t* group() const { return binding_.group; }
    const bottom_bar::Menu& menu() const { return binding_.menu; }

  private:
    Binding binding_{};
};
} // namespace ui::components::page_navigation
