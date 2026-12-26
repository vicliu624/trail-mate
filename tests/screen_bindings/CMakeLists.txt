cmake_minimum_required(VERSION 3.20)
project(trailmate_screen_bindings LANGUAGES CXX)
include(CTest)
option(TRAILMATE_TEST_ADDRESS_SANITIZER "Enable ASan where the host virtual address space supports it" ON)
set(TEST_SANITIZERS undefined)
if(TRAILMATE_TEST_ADDRESS_SANITIZER)
    set(TEST_SANITIZERS "address,undefined")
endif()
get_filename_component(ROOT "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
add_library(bindings_core STATIC
    "${ROOT}/modules/ui_presentation/src/menu/menu_model.cpp"
    "${ROOT}/modules/ui_presentation/src/screen/screen_binding_registry.cpp"
    "${ROOT}/modules/ui_lvgl_ux_packs/src/runtime/compatibility_screen_factory.cpp"
    "${ROOT}/modules/ui_lvgl_ux_packs/src/runtime/lvgl_menu_runtime_adapter.cpp"
    "${ROOT}/modules/ui_lvgl_ux_packs/src/runtime/lvgl_screen_host_adapter.cpp"
    "${ROOT}/modules/ui_lvgl_ux_packs/src/runtime/lvgl_screen_graph_bridge.cpp"
    "${ROOT}/modules/ui_gtk_runtime/src/gtk_menu_runtime_adapter.cpp"
    "${ROOT}/modules/ui_gtk_runtime/src/gtk_screen_host_adapter.cpp"
    "${ROOT}/modules/ui_gtk_runtime/src/gtk_uconsole_screen_graph_bridge.cpp"
    "${ROOT}/modules/ui_ascii_runtime/src/ascii_menu_runtime_adapter.cpp"
    "${ROOT}/modules/ui_ascii_runtime/src/ascii_screen_host_adapter.cpp"
    "${ROOT}/modules/ui_ascii_runtime/src/ascii_screen_graph_bridge.cpp")
foreach(module ui_presentation ui_lvgl_ux_packs ui_gtk_runtime ui_ascii_runtime product_composition)
    target_include_directories(bindings_core PUBLIC "${ROOT}/modules/${module}/include")
endforeach()
target_compile_features(bindings_core PUBLIC cxx_std_17)
target_compile_options(bindings_core PUBLIC -UNDEBUG -Wall -Wextra -Werror -fsanitize=${TEST_SANITIZERS} -fno-omit-frame-pointer -fno-pie)
target_link_options(bindings_core PUBLIC -fsanitize=${TEST_SANITIZERS} -no-pie)
add_executable(binding_authority test_binding_authority.cpp)
target_link_libraries(binding_authority PRIVATE bindings_core)
add_test(NAME binding_authority COMMAND binding_authority)
add_executable(binding_registry "${ROOT}/modules/ui_presentation/tests/test_screen_binding_registry.cpp")
target_link_libraries(binding_registry PRIVATE bindings_core)
add_test(NAME binding_registry COMMAND binding_registry)
add_executable(binding_lvgl_host "${ROOT}/modules/ui_lvgl_ux_packs/tests/test_lvgl_screen_host_adapter.cpp")
target_link_libraries(binding_lvgl_host PRIVATE bindings_core)
add_test(NAME binding_lvgl_host COMMAND binding_lvgl_host)
