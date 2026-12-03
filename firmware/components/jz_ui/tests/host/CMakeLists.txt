cmake_minimum_required(VERSION 3.20)
project(jz_ui_host_test LANGUAGES C ASM)

set(LVGL_SOURCE_DIR "" CACHE PATH "LVGL 9.5.0 source directory")
if(NOT EXISTS "${LVGL_SOURCE_DIR}/lvgl.h")
    message(FATAL_ERROR "Set LVGL_SOURCE_DIR to LVGL 9.5.0 source")
endif()

set(LV_BUILD_CONF_PATH "${CMAKE_CURRENT_SOURCE_DIR}/lv_conf.h" CACHE FILEPATH "Host LVGL configuration" FORCE)
set(CONFIG_LV_BUILD_DEMOS OFF CACHE BOOL "Disable LVGL demos" FORCE)
set(CONFIG_LV_BUILD_EXAMPLES OFF CACHE BOOL "Disable LVGL examples" FORCE)
set(CONFIG_LV_USE_THORVG_INTERNAL OFF CACHE BOOL "Disable optional host graphics" FORCE)
add_subdirectory("${LVGL_SOURCE_DIR}" lvgl EXCLUDE_FROM_ALL)

get_filename_component(UI_COMPONENT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(HOST_ASSETS "${CMAKE_CURRENT_BINARY_DIR}/ui_assets")
set(HOST_ASSEMBLY "${CMAKE_CURRENT_BINARY_DIR}/ui_assets.S")
set(HOST_ASSET_DEPENDENCIES)
file(MAKE_DIRECTORY "${HOST_ASSETS}")
foreach(asset IN ITEMS jz_mark.rgb565 jz_boot_mark.rgb565a8 jz_publisher_banner.rgb565
                       jz_dedication_scene.rgb565 jz_font_body_glyphs.bin)
    configure_file("${UI_COMPONENT}/assets/${asset}" "${HOST_ASSETS}/${asset}" COPYONLY)
    list(APPEND HOST_ASSET_DEPENDENCIES "${HOST_ASSETS}/${asset}")
endforeach()
configure_file(assets.S.in "${HOST_ASSEMBLY}" @ONLY)
# The assembler dependency scanner does not see .incbin directives.
set_source_files_properties("${HOST_ASSEMBLY}" PROPERTIES OBJECT_DEPENDS "${HOST_ASSET_DEPENDENCIES}")

add_executable(jz_ui_host_test
    host_test.c
    "${HOST_ASSEMBLY}"
    "${UI_COMPONENT}/jz_ui.c"
    "${UI_COMPONENT}/assets/jz_font_ui.c"
    "${UI_COMPONENT}/assets/jz_font_heading.c"
    "${UI_COMPONENT}/assets/jz_font_body.c"
    "${UI_COMPONENT}/assets/jz_font_pairing.c"
)
target_include_directories(jz_ui_host_test PRIVATE "${UI_COMPONENT}/include")
target_link_libraries(jz_ui_host_test PRIVATE lvgl::lvgl)
target_link_options(jz_ui_host_test PRIVATE "LINKER:--wrap=lv_obj_create")

enable_testing()
add_test(NAME jz_ui_host_test COMMAND jz_ui_host_test)
add_test(NAME jz_ui_host_endurance COMMAND jz_ui_host_test --endurance)
set_tests_properties(jz_ui_host_test PROPERTIES TIMEOUT 30)
set_tests_properties(jz_ui_host_endurance PROPERTIES TIMEOUT 90)
