FetchContent_Declare(imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG 52fe0a05a7b1aa180a202bb24f0f2a049a9c1b7d
    GIT_SUBMODULES "")
FetchContent_Declare(implot
    GIT_REPOSITORY https://github.com/epezent/implot.git
    GIT_TAG 4707b245fbcd69075b1a8a74fa8d2435561b3134
    GIT_SUBMODULES "")
FetchContent_MakeAvailable(imgui implot)
configure_file("${imgui_SOURCE_DIR}/LICENSE.txt"
    "${CMAKE_BINARY_DIR}/licenses/imgui.txt" COPYONLY)
configure_file("${implot_SOURCE_DIR}/LICENSE"
    "${CMAKE_BINARY_DIR}/licenses/implot.txt" COPYONLY)
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/LICENSE-RobotoMono.txt"
    "${CMAKE_BINARY_DIR}/licenses/RobotoMono.txt" COPYONLY)
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/LICENSE-NerdFonts.txt"
    "${CMAKE_BINARY_DIR}/licenses/NerdFonts.txt" COPYONLY)

add_library(can_dude_widgets
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${implot_SOURCE_DIR}/implot.cpp
    ${implot_SOURCE_DIR}/implot_items.cpp)
target_include_directories(can_dude_widgets PUBLIC
    ${imgui_SOURCE_DIR} ${implot_SOURCE_DIR})
target_compile_features(can_dude_widgets PUBLIC cxx_std_20)

add_library(can_dude_ui src/ui/app.cpp src/ui/config_panel.cpp src/ui/font.cpp)
target_include_directories(can_dude_ui PUBLIC src/ui)
target_link_libraries(can_dude_ui PUBLIC can_dude_core can_dude_widgets)
if(BUILD_TESTING)
    add_executable(can_dude_ui_tests tests/ui_tests.cpp)
    target_link_libraries(can_dude_ui_tests PRIVATE can_dude_ui)
    target_compile_definitions(can_dude_ui_tests PRIVATE
        FONT_FILE="${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/RobotoMonoNerdFontMono-Regular.ttf"
        FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
    add_test(NAME headless_ui COMMAND can_dude_ui_tests)
endif()
if(MSVC)
    target_compile_options(can_dude_ui PRIVATE /W4 /permissive-)
else()
    target_compile_options(can_dude_ui PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()

if(WIN32)
    enable_language(RC)
    configure_file(src/platform/resources.rc.in "${CMAKE_CURRENT_BINARY_DIR}/resources.rc" @ONLY)
    add_executable(can_dude WIN32
        src/platform/windows_main.cpp
        src/platform/windows_dialog.cpp
        "${CMAKE_CURRENT_BINARY_DIR}/resources.rc"
        ${imgui_SOURCE_DIR}/backends/imgui_impl_win32.cpp
        ${imgui_SOURCE_DIR}/backends/imgui_impl_dx11.cpp)
    target_compile_definitions(can_dude PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(can_dude PRIVATE can_dude_ui d3d11 dxgi d3dcompiler dwmapi comdlg32)
endif()
