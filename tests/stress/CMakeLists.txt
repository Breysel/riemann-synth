# Stress tests for the plugin's processor, driven the way hosts drive it, without a host (tests/stress/host.cpp).
# A separate project, so the release build (the root CMakeLists.txt, .github/workflows/build.yml) stays as it is:
#
#   cmake -S tests/stress -B build-stress -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build-stress
#   build-stress/stress_artefacts/Release/stress help
#
# With sanitizers (one at a time; thread can't be combined with address):
#   -DSTRESS_SANITIZE=address,undefined   or   -DSTRESS_SANITIZE=thread   (use CMAKE_BUILD_TYPE=RelWithDebInfo)
cmake_minimum_required(VERSION 3.22)
project(RiemannStress VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(STRESS_SANITIZE "" CACHE STRING "Sanitizers for everything built here, e.g. address,undefined or thread")
if(STRESS_SANITIZE)
  add_compile_options(-fsanitize=${STRESS_SANITIZE} -fno-omit-frame-pointer -fno-sanitize-recover=undefined)
  add_link_options(-fsanitize=${STRESS_SANITIZE})
endif()

set(RIEMANN_PLUGIN ON CACHE BOOL "" FORCE)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../.. riemann)

juce_add_console_app(stress PRODUCT_NAME "stress")
target_sources(stress PRIVATE host.cpp)
target_link_libraries(stress PRIVATE RiemannSynth riemann-dsp juce::juce_audio_utils juce::juce_gui_extra)
target_compile_definitions(stress PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)

add_executable(clip-timing clip_timing.cpp)
target_link_libraries(clip-timing PRIVATE riemann-dsp)
target_compile_definitions(clip-timing PRIVATE ZEROS_FILE="${CMAKE_CURRENT_SOURCE_DIR}/../../zeta/zeros.f32")

# an export whose tempo moves, against one at one tempo and the same song played (audit 2026-11-30)
juce_add_console_app(export-ramp PRODUCT_NAME "export-ramp")
target_sources(export-ramp PRIVATE export_ramp.cpp)
target_link_libraries(export-ramp PRIVATE RiemannSynth riemann-dsp juce::juce_audio_utils juce::juce_gui_extra)
target_compile_definitions(export-ramp PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
