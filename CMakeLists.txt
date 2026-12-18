# SPDX-License-Identifier: GPL-3.0-or-later
cmake_minimum_required(VERSION 3.24)
project(ConsoleLab LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED YES)
set(CMAKE_CXX_EXTENSIONS OFF)
option(CONSOLE_UI "Build the interactive desk" ON)
option(CONSOLE_ASIO "Enable Steinberg GPLv3 ASIO support on Windows" ON)
include(FetchContent)
include(CTest)
function(strict target)
  if(MSVC)
    target_compile_options(${target} PRIVATE /W4 /utf-8 /permissive-)
  else()
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
  endif()
endfunction()
FetchContent_Declare(json URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
  URL_HASH SHA256=42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa)
FetchContent_MakeAvailable(json)
FetchContent_Declare(miniz
  GIT_REPOSITORY https://github.com/richgel999/miniz.git
  GIT_TAG 77d0dce8627735138c51770d1799a1ef48f2117d) # 3.1.2
function(fetch_miniz)
  # miniz declares 3.5. Use current policy behavior through 3.10 for this dependency.
  if(NOT DEFINED CMAKE_POLICY_VERSION_MINIMUM)
    set(CMAKE_POLICY_VERSION_MINIMUM 3.10)
  endif()
  FetchContent_MakeAvailable(miniz)
endfunction()
fetch_miniz()
FetchContent_GetProperties(miniz)
FetchContent_Declare(miniaudio
  GIT_REPOSITORY https://github.com/mackron/miniaudio.git
  GIT_TAG 0.11.26
  GIT_SHALLOW TRUE
  SOURCE_SUBDIR _headers_only)
FetchContent_MakeAvailable(miniaudio)
add_library(miniaudio_headers INTERFACE)
target_include_directories(miniaudio_headers INTERFACE "${miniaudio_SOURCE_DIR}")
if(WIN32 AND CONSOLE_ASIO)
  FetchContent_Declare(asiosdk
    GIT_REPOSITORY https://github.com/audiosdk/asio.git
    GIT_TAG 496a0765b8bb9c26f764f22f9a9712a937177db2
    GIT_SHALLOW TRUE
    SOURCE_SUBDIR _headers_only)
  FetchContent_MakeAvailable(asiosdk)
  add_library(asio_headers INTERFACE)
  target_include_directories(asio_headers INTERFACE
    "${asiosdk_SOURCE_DIR}/common"
    "${asiosdk_SOURCE_DIR}/host"
    "${asiosdk_SOURCE_DIR}/host/pc")
endif()
add_library(console_core src/core/console.cpp src/core/layout.cpp src/core/simulation.cpp
  src/core/session.cpp src/core/stage.cpp src/core/session_file.cpp src/core/session_package.cpp)
target_include_directories(console_core PUBLIC src)
target_link_libraries(console_core PUBLIC nlohmann_json::nlohmann_json PRIVATE miniz)
strict(console_core)
add_library(console_dsp STATIC src/dsp/limiter.cpp src/dsp/channel.cpp src/dsp/stereo_fx.cpp
  src/dsp/console_graph.cpp src/dsp/console_engine.cpp)
target_link_libraries(console_dsp PUBLIC console_core)
strict(console_dsp)
add_library(console_audio STATIC
  src/audio/miniaudio_impl.cpp
  src/audio/audio_decoder.cpp
  src/audio/miniaudio_backend.cpp
  src/audio/asio_backend.cpp
  src/audio/audio_engine.cpp)
target_link_libraries(console_audio PUBLIC console_dsp PRIVATE miniaudio_headers)
if(WIN32)
  target_sources(console_audio PRIVATE src/platform/windows/platform_win.cpp)
  target_link_libraries(console_audio PRIVATE ole32 shell32 uuid)
  if(CONSOLE_ASIO)
    target_sources(console_audio PRIVATE src/platform/windows/asio_backend_win.cpp)
    target_compile_definitions(console_audio PUBLIC CONSOLE_HAS_ASIO=1)
    target_link_libraries(console_audio PRIVATE asio_headers advapi32)
  endif()
else()
  target_sources(console_audio PRIVATE src/platform/posix/platform_posix.cpp)
  if(APPLE)
    target_link_libraries(console_audio PRIVATE "-framework CoreAudio" "-framework AudioToolbox" "-framework CoreFoundation")
  elseif(UNIX)
    target_link_libraries(console_audio PRIVATE dl pthread m)
  endif()
endif()
strict(console_audio)
if(BUILD_TESTING)
  add_executable(check_desk tests/desk.cpp)
  target_link_libraries(check_desk PRIVATE console_core)
  strict(check_desk)
  add_test(NAME desk COMMAND check_desk "${CMAKE_CURRENT_SOURCE_DIR}/studio")
  add_executable(check_session_package tests/session_package.cpp)
  target_link_libraries(check_session_package PRIVATE console_core miniz)
  strict(check_session_package)
  add_test(NAME session_package COMMAND check_session_package)
  add_test(NAME artwork COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/artwork.cmake")
  add_executable(check_stereo_fx tests/stereo_fx.cpp)
  target_link_libraries(check_stereo_fx PRIVATE console_dsp)
  strict(check_stereo_fx)
  add_test(NAME stereo_fx COMMAND check_stereo_fx)

  add_executable(check_channel tests/channel.cpp)
  target_link_libraries(check_channel PRIVATE console_dsp)
  strict(check_channel)
  add_test(NAME channel COMMAND check_channel)
  add_executable(check_audio_engine tests/audio_engine.cpp)
  target_link_libraries(check_audio_engine PRIVATE console_audio)
  strict(check_audio_engine)
  add_test(NAME audio_engine COMMAND check_audio_engine "${CMAKE_CURRENT_SOURCE_DIR}/studio")
  find_package(Threads REQUIRED)
  add_executable(check_audio_stress tests/audio_stress.cpp)
  target_link_libraries(check_audio_stress PRIVATE console_dsp Threads::Threads)
  strict(check_audio_stress)
  add_test(NAME audio_stress COMMAND check_audio_stress "${CMAKE_CURRENT_SOURCE_DIR}/studio")
  if(NOT WIN32)
    # Headless POSIX tests exercise the engine through NullAudioBackend without
    # querying host audio services that may not exist on CI runners.
    set_tests_properties(audio_engine PROPERTIES
      ENVIRONMENT "CONSOLELAB_SKIP_NATIVE_DEVICE_PROBE=1")
  endif()
endif()
if(CONSOLE_UI)
  find_package(Git REQUIRED)
  FetchContent_Declare(visage GIT_REPOSITORY https://github.com/VitalAudio/visage.git
    GIT_TAG c4b9f297693f1241c12312f4d3121c1c4b4017c5
    PATCH_COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_CURRENT_SOURCE_DIR}/tools/patch-visage.cmake")
  FetchContent_MakeAvailable(visage)
  if(TARGET spirv-cross-msl)
    target_compile_features(spirv-cross-msl PRIVATE cxx_std_17)
  endif()
  # Keep dependencies' own notices with the local build.
  function(notice source name)
    configure_file("${source}" "${CMAKE_BINARY_DIR}/notices/${name}.txt" COPYONLY)
  endfunction()
  notice("${visage_SOURCE_DIR}/LICENSE" Visage)
  notice("${visage_SOURCE_DIR}/visage_graphics/fonts/LICENSE" DroidSansMono)
  notice("${visage_SOURCE_DIR}/visage_graphics/third_party/stb/LICENSE" stb)
  notice("${visage_SOURCE_DIR}/visage_windowing/cursors/LICENSE" Cursors)
  notice("${json_SOURCE_DIR}/LICENSE.MIT" JSON)
  notice("${miniz_SOURCE_DIR}/LICENSE" miniz)
  notice("${miniaudio_SOURCE_DIR}/LICENSE" miniaudio)
  if(WIN32 AND CONSOLE_ASIO)
    notice("${asiosdk_SOURCE_DIR}/LICENSE.txt" ASIO-SDK)
  endif()
  notice("docs/Lato-OFL.txt" Lato)
  notice("docs/Shantell-OFL.txt" Shantell)
  notice("docs/PermanentMarker-LICENSE.txt" PermanentMarker)
  notice("THIRD_PARTY_LICENSES.md" Inventory)
  FetchContent_GetProperties(freetype)
  if(freetype_POPULATED)
    notice("${freetype_SOURCE_DIR}/docs/FTL.TXT" FTL)
  endif()
  FetchContent_GetProperties(glslang)
  FetchContent_GetProperties(spirv_cross)
  if(glslang_POPULATED AND spirv_cross_POPULATED)
    notice("${glslang_SOURCE_DIR}/LICENSE.txt" glslang)
    notice("${spirv_cross_SOURCE_DIR}/LICENSE" SPIRV-Cross)
  endif()
  add_executable(ConsoleLab src/ui/desk.cpp src/ui/paint.cpp src/ui/workspace.cpp src/ui/stage.cpp src/ui/patch.cpp)
  target_link_libraries(ConsoleLab PRIVATE console_audio visage)
  if(WIN32)
    enable_language(RC)
    target_sources(ConsoleLab PRIVATE src/platform/windows/fullscreen.cpp
      src/platform/windows/window_icon.cpp src/platform/windows/consolelab.rc)
    set_source_files_properties(src/platform/windows/consolelab.rc PROPERTIES
      OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tools/icons/consolelab.ico")
  elseif(APPLE)
    enable_language(OBJCXX)
    target_sources(ConsoleLab PRIVATE src/platform/macos/session_open.mm tools/icons/consolelab.icns)
    set_source_files_properties(src/platform/macos/session_open.mm PROPERTIES COMPILE_OPTIONS -fobjc-arc)
    set_source_files_properties(tools/icons/consolelab.icns PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    set_target_properties(ConsoleLab PROPERTIES MACOSX_BUNDLE TRUE OBJCXX_STANDARD 20
      MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/src/platform/macos/Info.plist.in")
    target_link_libraries(ConsoleLab PRIVATE "-framework AppKit")
    add_custom_command(TARGET ConsoleLab POST_BUILD
      COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CMAKE_BINARY_DIR}/Lato-Regular.ttf"
              "$<TARGET_BUNDLE_CONTENT_DIR:ConsoleLab>/Resources/Lato-Regular.ttf"
      COMMAND "${CMAKE_COMMAND}" -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/studio"
              "$<TARGET_BUNDLE_CONTENT_DIR:ConsoleLab>/Resources/studio" VERBATIM)
  endif()
  if(MSVC)
    set_target_properties(ConsoleLab PROPERTIES WIN32_EXECUTABLE TRUE)
    target_link_options(ConsoleLab PRIVATE /ENTRY:mainCRTStartup)
  endif()
  strict(ConsoleLab)
  configure_file("${visage_SOURCE_DIR}/visage_graphics/fonts/Lato-Regular.ttf" "${CMAKE_BINARY_DIR}/Lato-Regular.ttf" COPYONLY)
endif()
