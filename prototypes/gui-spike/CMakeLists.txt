# SPDX-License-Identifier: GPL-3.0-or-later
cmake_minimum_required(VERSION 3.24)
project(ConsoleLabGuiSpike LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(FetchContent)

set(VISAGE_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(VISAGE_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)

FetchContent_Declare(
    visage
    GIT_REPOSITORY https://github.com/VitalAudio/visage.git
    GIT_TAG main
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(visage)

set(SPIKE_SHADERS
    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vs_pbr_quad.sc"
    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/fs_electrostatic_chassis.sc"
    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/fs_walnut_wood.sc"
    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/fs_reverb_brushed_blue.sc"
    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/fs_knob_pbr.sc"
    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/fs_xlr_pbr.sc"
    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/fs_trs_pbr.sc"
    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/fs_fader_pbr.sc"
    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/fs_led_pbr.sc"
    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/fs_switch_pbr.sc"
)

visage_embed_shaders(SpikeShaders "spike_shaders.h" "spike::shaders" "${SPIKE_SHADERS}")

add_executable(consolelab_gui_spike WIN32
    src/main.cpp
    src/assets.cpp
    src/skeuo_draw.cpp
    src/studio_canvas.cpp
    src/title_bar.cpp
    src/transport_hud.cpp
    src/multitrack_window.cpp
)

target_link_libraries(consolelab_gui_spike PRIVATE visage SpikeShaders)
target_include_directories(consolelab_gui_spike PRIVATE "${visage_SOURCE_DIR}/visage_graphics/third_party")

if(MSVC)
    target_compile_options(consolelab_gui_spike PRIVATE /W4 /utf-8 /MP)
else()
    target_compile_options(consolelab_gui_spike PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_custom_command(TARGET consolelab_gui_spike POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/assets"
        "$<TARGET_FILE_DIR:consolelab_gui_spike>/assets"
    COMMAND ${CMAKE_COMMAND} -E make_directory
        "$<TARGET_FILE_DIR:consolelab_gui_spike>/assets/fonts"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${visage_SOURCE_DIR}/visage_graphics/fonts/Lato-Regular.ttf"
        "${visage_SOURCE_DIR}/visage_graphics/fonts/DroidSansMono.ttf"
        "$<TARGET_FILE_DIR:consolelab_gui_spike>/assets/fonts/"
    COMMENT "Copying GUI spike assets and fonts next to executable"
)
