# Stress test for the plugin's window (plugin/src/Editor.cpp, the web face) with the processor behind it, on Linux
# under a virtual screen. A separate project: the root CMakeLists.txt and the release build stay as they are.
#
#   cmake -S tests/stress/window -B build-window-stress -G Ninja -DCMAKE_BUILD_TYPE=Debug
#   cmake --build build-window-stress --target window-stress
#   tests/stress/window/run.sh build-window-stress/window-stress_artefacts/Debug/window-stress --allow=1.fds --skip=2.non-ascii-id
#
# (1.fds and 2.non-ascii-id are JUCE's Linux web view, which no shipped build uses: its pipes left open per window,
# and its reading past a buffer on non-ASCII text from the page.)
#
# With AddressSanitizer and UndefinedBehaviorSanitizer:
#   -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer"
#   -DCMAKE_C_FLAGS=(same) -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=address,undefined"
#
# Needs WebKitGTK 4.1 (libwebkit2gtk-4.1-dev) and, to run, Xvfb (ImageMagick's import for the pictures).
cmake_minimum_required(VERSION 3.22)
project(RiemannWindowStress VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# the plugin with its real web face, as on a Mac or Windows
set(RIEMANN_PLUGIN ON CACHE BOOL "" FORCE)
set(RIEMANN_LINUX_WEB ON CACHE BOOL "" FORCE)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../.. riemann)

juce_add_gui_app(window-stress PRODUCT_NAME "window-stress" NEEDS_WEB_BROWSER TRUE)
target_sources(window-stress PRIVATE window_stress.cpp)
target_link_libraries(window-stress PRIVATE RiemannSynth riemann-dsp juce::juce_audio_utils juce::juce_gui_extra)
# as the root CMakeLists does for its targets: JUCE's web view on Linux needs its helper process
juce_link_with_embedded_linux_subprocess(window-stress)

# Mika against the sound, in the real window with a host's song running (mika_timing.cpp)
juce_add_gui_app(mika-timing PRODUCT_NAME "mika-timing" NEEDS_WEB_BROWSER TRUE)
target_sources(mika-timing PRIVATE mika_timing.cpp)
target_link_libraries(mika-timing PRIVATE RiemannSynth riemann-dsp juce::juce_audio_utils juce::juce_gui_extra)
juce_link_with_embedded_linux_subprocess(mika-timing)
