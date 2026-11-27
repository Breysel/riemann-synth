// The plugin's window: the web version's face (web/riemann-synth.js) in a web view, talking to the plugin's sound.
// Where there is no web view (Linux builds, an old Windows without WebView2), the host's plain list of knobs.
#pragma once

#include "Processor.h"

juce::AudioProcessorEditor *makeEditor(RiemannProcessor &);
