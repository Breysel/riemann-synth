# The Riemann synth: the sound in plain C++ (dsp/, zeta/), its tests, and the plugin around it (plugin/, JUCE).
#
#   cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build
#   ctest --test-dir build --output-on-failure
#
# -DRIEMANN_PLUGIN=OFF builds only the sound and its tests (no JUCE, nothing to install).
cmake_minimum_required(VERSION 3.22)

# The window is the system's WebKit drawing a page that needs Safari 16 (CSS container queries): macOS 13 has it, macOS
# 11 and 12 once Safari is updated. On Catalina the face would not lay out, so the plugin does not claim to run there.
# iOS (branch ios-auv3-try, an experiment): the same page needs Safari 16's WebKit, so iOS 16.
if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
  set(CMAKE_OSX_DEPLOYMENT_TARGET "16.0" CACHE STRING "Oldest iOS the plugin runs on")
else()
  set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Oldest macOS the plugin runs on")
endif()
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

set(RIEMANN_VERSION "0.1.0" CACHE STRING "The plugin's version: a release tag's, so a host notices an update")
project(RiemannSynth VERSION ${RIEMANN_VERSION} LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
if(MSVC)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>") # no runtime to install beside the plugin
endif()

option(RIEMANN_PLUGIN "Build the plugin (needs libs/JUCE: git submodule update --init)" ON)
option(RIEMANN_LINUX_WEB "On Linux, give the plugin its web face too (needs WebKitGTK); off, it shows the host's plain knobs" OFF)
set(RIEMANN_BUILD "local" CACHE STRING "Build label, shown nowhere but kept in the plugin")

# ---------- the sound: no framework ----------
add_library(riemann-dsp STATIC dsp/synth.cpp dsp/room.cpp)
target_include_directories(riemann-dsp PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
if(MSVC)
  target_compile_options(riemann-dsp PRIVATE /W3)
else()
  target_compile_options(riemann-dsp PRIVATE -Wall -Wextra)
endif()

# renders a preset the way the web version's render() does: tests/parity.mjs compares the two
add_executable(render tests/render.cpp)
target_link_libraries(render PRIVATE riemann-dsp)

add_executable(dsp-tests tests/dsp_tests.cpp)
target_link_libraries(dsp-tests PRIVATE riemann-dsp)
target_compile_definitions(dsp-tests PRIVATE ZEROS_FILE="${CMAKE_CURRENT_SOURCE_DIR}/zeta/zeros.f32")

enable_testing()
add_test(NAME dsp-tests COMMAND dsp-tests)

if(NOT RIEMANN_PLUGIN)
  return()
endif()

# ---------- the plugin ----------
add_subdirectory(libs/JUCE EXCLUDE_FROM_ALL)

set(FORMATS VST3)
if(APPLE)
  list(APPEND FORMATS AU)
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  list(APPEND FORMATS Standalone) # for the checks; not shipped
endif()
# iOS: an AUv3 extension inside an app (JUCE's Standalone, which embeds the extension). Needs the Xcode generator.
set(IOS_ARGS "")
if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
  set(FORMATS Standalone AUv3)
  list(APPEND IOS_ARGS TARGETED_DEVICE_FAMILY "1,2") # iPhone and iPad
endif()

# the face is a web page: WKWebView on a Mac, WebView2 on Windows
if(APPLE OR WIN32 OR RIEMANN_LINUX_WEB)
  set(RIEMANN_WEB 1)
else()
  set(RIEMANN_WEB 0)
endif()
set(WEB_ARGS "")
if(RIEMANN_WEB)
  list(APPEND WEB_ARGS NEEDS_WEB_BROWSER TRUE)
  if(WIN32)
    list(APPEND WEB_ARGS NEEDS_WEBVIEW2 TRUE)
  endif()
endif()

juce_add_plugin(RiemannSynth
  PRODUCT_NAME "Riemann Synth"
  COMPANY_NAME "Daniel Breyer"
  COMPANY_WEBSITE "https://brumm.club"
  COMPANY_COPYRIGHT "Copyright (C) 2026 Daniel Breyer. GPL-3.0-or-later, with JUCE under AGPL-3.0"
  BUNDLE_ID "club.brumm.riemann-synth"
  PLUGIN_MANUFACTURER_CODE Brsl
  PLUGIN_CODE Rsyn
  IS_SYNTH TRUE
  NEEDS_MIDI_INPUT TRUE
  NEEDS_MIDI_OUTPUT FALSE
  IS_MIDI_EFFECT FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS FALSE
  VST3_CATEGORIES Instrument Synth
  AU_MAIN_TYPE kAudioUnitType_MusicDevice
  COPY_PLUGIN_AFTER_BUILD FALSE
  ${WEB_ARGS}
  ${IOS_ARGS}
  FORMATS ${FORMATS})

# the face, its pictures and fonts, and the zeros, inside the plugin
juce_add_binary_data(riemann-data
  NAMESPACE RiemannData
  HEADER_NAME RiemannData.h
  SOURCES
    zeta/zeros.f32
    plugin/ui/index.html
    web/riemann-synth.js
    web/riemann-synth.css
    web/zeros.json
    web/mika.webp
    web/fonts/bricolage-grotesque-latin.woff2
    web/fonts/figtree-latin.woff2)

target_sources(RiemannSynth PRIVATE plugin/src/Processor.cpp plugin/src/Editor.cpp)

target_compile_definitions(RiemannSynth PUBLIC
  JUCE_WEB_BROWSER=${RIEMANN_WEB}
  JUCE_USE_CURL=0
  JUCE_VST3_CAN_REPLACE_VST2=0
  JUCE_DISPLAY_SPLASH_SCREEN=0
  JUCE_REPORT_APP_USAGE=0
  JUCE_USE_FLAC=0
  JUCE_USE_OGGVORBIS=0
  $<$<BOOL:${WIN32}>:JUCE_USE_WIN_WEBVIEW2_WITH_STATIC_LINKING=1>
  RIEMANN_WEB=${RIEMANN_WEB}
  RIEMANN_BUILD="${RIEMANN_BUILD}")

target_link_libraries(RiemannSynth
  PRIVATE
    riemann-dsp
    riemann-data
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_gui_extra
  PUBLIC
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags)

# The licences travel inside the plugin: ours, and the notices of everything built into it (THIRD_PARTY_NOTICES.md).
# Copied into each bundle's Resources as it is built, so before anything signs it.
foreach(fmt ${FORMATS})
  if(TARGET RiemannSynth_${fmt} AND NOT fmt STREQUAL "Standalone" AND NOT fmt STREQUAL "AUv3") # iOS: not yet
    if(fmt STREQUAL "AU")
      set(ext component)
    else()
      string(TOLOWER ${fmt} ext)
    endif()
    set(res "${CMAKE_CURRENT_BINARY_DIR}/RiemannSynth_artefacts/$<CONFIG>/${fmt}/Riemann Synth.${ext}/Contents/Resources")
    add_custom_command(TARGET RiemannSynth_${fmt} POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E make_directory "${res}"
      COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE" "${CMAKE_CURRENT_SOURCE_DIR}/THIRD_PARTY_NOTICES.md" "${res}"
      COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/licenses" "${res}/licenses"
      VERBATIM)
  endif()
endforeach()

if(CMAKE_SYSTEM_NAME STREQUAL "iOS") # the experiment builds only the app and its extension
  return()
endif()

# the plugin's own code driven without a host: programs, state, MIDI, and a preset against the plain renderer
juce_add_console_app(plugin-tests PRODUCT_NAME "plugin-tests" ${WEB_ARGS})
target_sources(plugin-tests PRIVATE tests/plugin_tests.cpp)
target_link_libraries(plugin-tests PRIVATE RiemannSynth riemann-dsp juce::juce_audio_utils juce::juce_gui_extra)
target_compile_definitions(plugin-tests PRIVATE ZEROS_FILE="${CMAKE_CURRENT_SOURCE_DIR}/zeta/zeros.f32")
add_test(NAME plugin-tests COMMAND plugin-tests)

# the window with the plugin behind it, for scripts/window-check.sh: only where the Linux build has the web face
if(RIEMANN_LINUX_WEB)
  juce_add_gui_app(window-check PRODUCT_NAME "window-check" ${WEB_ARGS})
  target_sources(window-check PRIVATE tests/window.cpp)
  target_link_libraries(window-check PRIVATE RiemannSynth riemann-dsp juce::juce_audio_utils juce::juce_gui_extra)
endif()

# a target that takes the plugin's code in also compiles JUCE's web view, and on Linux that needs the helper JUCE
# gives only to plugins
if(RIEMANN_WEB AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
  foreach(t plugin-tests window-check)
    juce_link_with_embedded_linux_subprocess(${t})
  endforeach()
endif()
