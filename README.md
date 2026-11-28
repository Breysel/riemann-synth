# Riemann synth

A unison synth whose detune comes from the zeros of the Riemann zeta function.

A note is a stack of voices, one per zero in a window on the critical line. Voice *k* sounds at the note's pitch times γₖ / T, where γₖ is the height of a zero and T the height the window is centred on, so the window's centre is the note. Low on the line the zeros are far apart and a note is a bell. They crowd together as you climb, about 2π / ln(T / 2π) apart, so the same sixteen zeros span less and less: a cluster, then, around height 1,000, the 30-odd cents of a supersaw. The zeros repel each other, so no two voices sit close enough to beat slowly, which is what random detune does.

Two more things come from the same mathematics:

- **Stereo.** The middle is zeta's zeros; the sides are the zeros of its sister, the Dirichlet L-function mod 4, from the same stretch of the line (left = middle + sides).
- **The primes.** Start the voices in phase and the note plucks, falls nearly silent, and comes back in pulses at the logarithm of 2, 3, 4, 5, 7…: one side of Riemann's explicit formula, played. The echo is the other side: one repeat at the logarithm of every prime power.

It exists twice, with the same sound:

- **In a browser:** [brumm.club/learn/riemann-synth](https://brumm.club/learn/riemann-synth). Its source is `web/`.
- **As a plugin:** VST3 and AU for macOS (Apple and Intel chips), VST3 for Windows. Beta. Downloads are on the [releases page](https://github.com/Breysel/riemann-synth/releases).

## What is where

| Folder | What |
| --- | --- |
| `zeta/` | The mathematics as a small library to take away: the zero tables, how they were computed, and how a stretch of zeros becomes the partials of a note. Header only, no dependencies. [zeta/README.md](zeta/README.md) |
| `dsp/` | The sound in plain C++ (no framework): the voices, the hall and the prime echo, the grooves and the arp. |
| `plugin/` | The plugin around it, with [JUCE](https://juce.com). Its window is the web version's face in a web view. |
| `web/` | The web version: one script for the face and what plays it, one audio worklet for the sound. No build step. |
| `tests/` | The checks, among them the proof that the plugin sounds like the web version. |

## The same sound, measured

Nobody can listen in a cloud build, so it measures. `tests/parity.mjs` renders every preset twice, once with the web page's own code in a headless browser and once with the plugin's sound code, and compares sample by sample:

- the groove plays the same notes at the same times,
- without reverb and echo the two renders are the same samples, bit for bit,
- with them the difference stays more than 95 dB under the sound (two different FFTs round differently).

It runs on every push; the result of the last run is `parity.txt` in the release.

## Building

```bash
git clone --recurse-submodules https://github.com/Breysel/riemann-synth
cd riemann-synth
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

The plugin lands in `build/RiemannSynth_artefacts/Release/`. On Windows the window needs the WebView2 package: `nuget install Microsoft.Web.WebView2 -OutputDirectory webview2`, then add `-DJUCE_WEBVIEW2_PACKAGE_LOCATION=<path>/webview2`. On Linux the plugin builds for the tests and shows the host's plain knobs; `-DRIEMANN_LINUX_WEB=ON` gives it the face too (needs WebKitGTK 4.1).

Only the sound and its tests, without JUCE: `cmake -B build -DRIEMANN_PLUGIN=OFF`.

The web version needs no build: serve `web/` with any static server and open it.

```bash
node tests/parity.mjs build/render      # the web version against the plugin's sound (needs Playwright)
node tests/face.mjs                     # the face as the plugin's window, and as the web page
```

## In a host

- MIDI notes play it. A groove (Stabs, Pulse, Arp) plays the notes you hold in the host's tempo, on the host's bars.
- The modulation wheel moves Height. The sustain pedal holds.
- Every knob is a parameter a host can automate; the 33 presets are the plugin's programs.
- Play on the face runs the preset's groove over a chord progression, for trying a sound without a clip.

## Licence

GPL-3.0-or-later, see [LICENSE](LICENSE). JUCE is used under its open-source licence (AGPLv3). The zero tables are numbers; take them.

Made by [Brumm](https://brumm.club) in Berlin.
