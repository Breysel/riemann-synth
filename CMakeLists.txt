# The Riemann synth: the sound in plain C++ (dsp/, zeta/), its tests, and the plugin around it (plugin/, JUCE).
#
#   cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build
#   ctest --test-dir build --output-on-failure
#
# -DRIEMANN_PLUGIN=OFF builds only the sound and its tests (no JUCE, nothing to install).
cmake_minimum_required(VERSION 3.22)

# The window is the system's WebKit drawing a page that needs Safari 16 (CSS container queries): macOS 13 has it, macOS
# 11 and 12 once Safari is updated. On Catalina the face would not lay out, so the plugin does not claim to run there.
# iPad and iPhone (branch ios-auv3-try): the same page needs Safari 16's WebKit, so iOS 16.
if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
  set(CMAKE_OSX_DEPLOYMENT_TARGET "16.0" CACHE STRING "Oldest iOS the plugin runs on")
  # what nothing calls is not in the app: JUCE's Bluetooth dialogue, for one, which Apple would ask a reason for
  set(CMAKE_XCODE_ATTRIBUTE_DEAD_CODE_STRIPPING YES)
else()
  set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Oldest macOS the plugin runs on")
endif()
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

set(RIEMANN_VERSION "1.0.0" CACHE STRING "The plugin's version: a release tag's, so a host notices an update")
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

# A VST3 gets its MIDI controllers as parameters. JUCE makes one for each of 130 controllers on each of 16 channels,
# 2,080 in all, and Ableton Live leaves its device panel empty for a plugin with more than 64 and mixes up which one an
# automation moves. This plugin needs six controllers and ignores the channel: one parameter for each, shared by all
# channels, and one that takes every other controller and does nothing. (JUCE's switch for all this would take the
# pitch wheel, the modulation wheel and the pedal away.) They keep the ids JUCE gave them on channel 1.
# JUCE itself stays as it is: the one file with that code is copied into the build, changed there, and built instead.
# (There is no VST3 on an iPad, and JUCE has no target for one there.)
if(NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
set(vst3_client "${CMAKE_CURRENT_SOURCE_DIR}/libs/JUCE/modules/juce_audio_plugin_client/juce_audio_plugin_client_VST3")
set(vst3_ours "${CMAKE_CURRENT_BINARY_DIR}/vst3-client/juce_audio_plugin_client_VST3")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${vst3_client}.cpp")
file(READ "${vst3_client}.cpp" text)
string(REPLACE "\r\n" "\n" text "${text}")
set(theirs [=[
        for (int c = 0, p = 0; c < numMIDIChannels; ++c)
        {
            for (int i = 0; i < Vst::kCountCtrlNumber; ++i, ++p)
            {
                midiControllerToParameter[c][i] = static_cast<Vst::ParamID> (p) + parameterToMidiControllerOffset;
                parameterToMidiController[p].channel = c;
                parameterToMidiController[p].ctrlNumber = i;

                parameters.addParameter (new Vst::Parameter (toString ("MIDI CC " + String (c) + "|" + String (i)),
                                         static_cast<Vst::ParamID> (p) + parameterToMidiControllerOffset, nullptr, 0, 0,
                                         0, Vst::kRootUnitId));
            }
        }
]=])
set(ours [=[
        // Riemann Synth (CMakeLists.txt): one parameter for each controller it uses, shared by all channels
        const auto share = [this] (int number, const char* name, double rest)
        {
            const auto id = static_cast<Vst::ParamID> (number) + parameterToMidiControllerOffset;

            for (auto& channel : midiControllerToParameter)
                for (int i = 0; i < Vst::kCountCtrlNumber; ++i)
                    if (number == i || number == 0)
                        channel[i] = id;

            if (number != 0)
            {
                parameterToMidiController[number].channel = 0;
                parameterToMidiController[number].ctrlNumber = number;
            }

            // no flags, as JUCE's: not kIsHidden, which also says read only, and a host then could not write to it
            parameters.addParameter (new Vst::Parameter (toString (String (name)), id, nullptr, rest, 0, 0, Vst::kRootUnitId));
        };

        share (0, "MIDI other controllers", 0.0); // first: the ones below take theirs back from it
        share (Vst::kCtrlModWheel, "MIDI mod wheel", 0.0);
        share (Vst::kCtrlSustainOnOff, "MIDI sustain pedal", 0.0);
        share (Vst::kCtrlAllSoundsOff, "MIDI all sound off", 0.0);
        share (Vst::kCtrlResetAllCtrlers, "MIDI reset controllers", 0.0);
        share (Vst::kCtrlAllNotesOff, "MIDI all notes off", 0.0);
        share (Vst::kPitchBend, "MIDI pitch wheel", 0.5);
]=])
string(FIND "${text}" "${theirs}" found)
if(found EQUAL -1)
  message(FATAL_ERROR "JUCE's VST3 wrapper (${vst3_client}.cpp) no longer makes its MIDI parameters the way this file expects (initialiseMidiControllerMappings). Look at what JUCE changed, and fix the text in CMakeLists.txt: without it the plugin has 2,080 more parameters and Ableton Live can't show or automate them.")
endif()
string(REPLACE "${theirs}" "${ours}" text "${text}")
# written only when it is new, so configuring again builds nothing again; the Mac's .mm only includes the .cpp beside it
set(before "")
if(EXISTS "${vst3_ours}.cpp")
  file(READ "${vst3_ours}.cpp" before)
  string(REPLACE "\r\n" "\n" before "${before}")
endif()
if(NOT text STREQUAL before)
  file(WRITE "${vst3_ours}.cpp" "${text}")
endif()
configure_file("${vst3_client}.mm" "${vst3_ours}.mm" COPYONLY)
get_target_property(sources juce_audio_plugin_client_VST3 INTERFACE_SOURCES)
string(REPLACE "${vst3_client}." "${vst3_ours}." swapped "${sources}")
if(swapped STREQUAL sources)
  message(FATAL_ERROR "JUCE no longer builds its VST3 wrapper from ${vst3_client}.cpp: CMakeLists.txt has to find where its source is now.")
endif()
set_target_properties(juce_audio_plugin_client_VST3 PROPERTIES INTERFACE_SOURCES "${swapped}")
endif()

set(FORMATS VST3)
if(APPLE)
  list(APPEND FORMATS AU)
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  list(APPEND FORMATS Standalone) # for the checks; not shipped
endif()
# iPad and iPhone: an AUv3 extension inside an app (JUCE's Standalone, which embeds the extension). Needs the Xcode
# generator. What is only for them lies in plugin/ios/.
#
# JUCE's licence: on a desktop it is used under the AGPL-3.0 (THIRD_PARTY_NOTICES.md), on iOS under the JUCE 8 End User
# Licence Agreement, free of charge (Starter tier). The App Store's rules don't go with the GPL and the AGPL, so the app
# is not passed on under either: it carries its own licence text (plugin/ios/Licences.txt.in) and neither LICENSE nor
# THIRD_PARTY_NOTICES.md. JUCE 8 has no build flag for this; its splash screen is gone.
set(IOS_ARGS "")
set(COPYRIGHT "Copyright (C) 2026 Daniel Breyer. GPL-3.0-or-later, with JUCE under AGPL-3.0")
if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
  set(COPYRIGHT "Copyright (C) 2026 Daniel Breyer")
  set(RIEMANN_IOS_BUILD "1" CACHE STRING "The build number: every upload to Apple needs a higher one than the last")
  set(RIEMANN_PUSH_ENV "sandbox" CACHE STRING "Whose device tokens these are: production (TestFlight, App Store) or sandbox")
  set(ios_dir "${CMAKE_CURRENT_SOURCE_DIR}/plugin/ios")
  set(FORMATS Standalone AUv3)
  list(APPEND IOS_ARGS
    TARGETED_DEVICE_FAMILY "1,2" # iPhone and iPad
    BUILD_VERSION "${RIEMANN_IOS_BUILD}"
    CUSTOM_XCASSETS_FOLDER "${ios_dir}/Images.xcassets" # the icon (scripts/ios-icon.mjs)
    LAUNCH_STORYBOARD_FILE "${ios_dir}/LaunchScreen.storyboard"
    STATUS_BAR_HIDDEN TRUE
    IPHONE_SCREEN_ORIENTATIONS UIInterfaceOrientationPortrait UIInterfaceOrientationLandscapeLeft UIInterfaceOrientationLandscapeRight
    # an iPad app that shares the screen with others must turn all four ways, or Apple refuses it
    IPAD_SCREEN_ORIENTATIONS UIInterfaceOrientationPortrait UIInterfaceOrientationPortraitUpsideDown UIInterfaceOrientationLandscapeLeft UIInterfaceOrientationLandscapeRight
    # No encryption that Apple needs papers for: the app does ordinary HTTPS with the system's own code (the
    # device's token for notifications, to brumm.club) and nothing else.
    PLIST_TO_MERGE "<plist version=\"1.0\"><dict><key>ITSAppUsesNonExemptEncryption</key><false/></dict></plist>")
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
  COMPANY_COPYRIGHT "${COPYRIGHT}"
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
  if(TARGET RiemannSynth_${fmt} AND NOT fmt STREQUAL "Standalone" AND NOT fmt STREQUAL "AUv3") # iPad and iPhone: below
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

if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
  target_sources(RiemannSynth PRIVATE "${ios_dir}/Licences.mm")
  # The app of its own: the synth full screen, and news by notification (App.mm). Only the app may have those, so only it
  # has the entitlement; its `development` becomes `production` when Xcode exports it for the App Store.
  target_sources(RiemannSynth_Standalone PRIVATE "${ios_dir}/App.mm")
  target_compile_definitions(RiemannSynth_Standalone PRIVATE
    JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1
    RIEMANN_PUSH_ENV="${RIEMANN_PUSH_ENV}")
  target_link_libraries(RiemannSynth_Standalone PRIVATE "-framework UserNotifications")
  set_target_properties(RiemannSynth_Standalone PROPERTIES XCODE_ATTRIBUTE_CODE_SIGN_ENTITLEMENTS "${ios_dir}/App.entitlements")

  # In both: the licences of what they are built from, and what Apple wants declared about data and system calls
  file(READ licenses/OFL-1.1-BricolageGrotesque.txt BRICOLAGE)
  file(READ licenses/OFL-1.1-Figtree.txt FIGTREE)
  file(READ licenses/HarfBuzz-COPYING.txt HARFBUZZ)
  file(READ licenses/Apache-2.0.txt APACHE)
  configure_file("${ios_dir}/Licences.txt.in" Licences.txt @ONLY)
  foreach(fmt Standalone AUv3)
    add_custom_command(TARGET RiemannSynth_${fmt} POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_BINARY_DIR}/Licences.txt" "$<TARGET_BUNDLE_CONTENT_DIR:RiemannSynth_${fmt}>/Licences.txt"
      COMMAND ${CMAKE_COMMAND} -E copy "${ios_dir}/${fmt}.xcprivacy" "$<TARGET_BUNDLE_CONTENT_DIR:RiemannSynth_${fmt}>/PrivacyInfo.xcprivacy"
      VERBATIM)
  endforeach()
  return() # no tests: those run on a desktop
endif()

# the plugin's own code driven without a host: programs, state, MIDI, and a preset against the plain renderer
juce_add_console_app(plugin-tests PRODUCT_NAME "plugin-tests" ${WEB_ARGS})
target_sources(plugin-tests PRIVATE tests/plugin_tests.cpp)
target_link_libraries(plugin-tests PRIVATE RiemannSynth riemann-dsp juce::juce_audio_utils juce::juce_gui_extra)
target_compile_definitions(plugin-tests PRIVATE ZEROS_FILE="${CMAKE_CURRENT_SOURCE_DIR}/zeta/zeros.f32")
add_test(NAME plugin-tests COMMAND plugin-tests)

# what the plugin remembers on a computer (plugin/src/Settings.h)
juce_add_console_app(settings-tests PRODUCT_NAME "settings-tests")
target_sources(settings-tests PRIVATE tests/settings_tests.cpp)
target_link_libraries(settings-tests PRIVATE juce::juce_data_structures)
target_compile_definitions(settings-tests PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
add_test(NAME settings-tests COMMAND settings-tests)

# the built VST3 loaded by a VST3 host: its parameters, and the MIDI controllers through them
juce_add_console_app(vst3-check PRODUCT_NAME "vst3-check")
target_sources(vst3-check PRIVATE tests/vst3_check.cpp)
target_link_libraries(vst3-check PRIVATE juce::juce_audio_processors_headless juce::juce_recommended_config_flags)
target_compile_definitions(vst3-check PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
add_dependencies(vst3-check RiemannSynth_VST3)
add_test(NAME vst3-check COMMAND vst3-check "$<TARGET_GENEX_EVAL:RiemannSynth_VST3,$<TARGET_PROPERTY:RiemannSynth_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>")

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
