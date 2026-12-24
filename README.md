# Riemann synth

**Play it in your browser: [brumm.club/learn/riemann-synth](https://brumm.club/learn/riemann-synth)** · Plugin (Mac, Windows): [releases](https://github.com/Breysel/riemann-synth/releases)

A unison synth whose detune comes from the zeros of the Riemann zeta function.

A note is a stack of voices, one per zero in a window on the critical line. Voice *k* sounds at the note's pitch times γₖ / T, where γₖ is the height of a zero and T the height the window is centred on, so the window's centre is the note. Low on the line the zeros are far apart and a note rings like struck metal, somewhere between a gong and a detuned church bell. They crowd together as you climb, about 2π / ln(T / 2π) apart, so the same sixteen zeros span less and less: metallic, then, around height 1,000, the 30-odd cents of a supersaw. The zeros repel each other, so no two voices sit much closer than the average gap (the closest two of sixteen are typically 0.4 of it apart), while random detune keeps putting a pair a twentieth of the gap apart, beating about eight times more slowly.

Two more things come from the same mathematics:

- **Stereo.** The middle is zeta's zeros; the sides are the zeros of its sister, the Dirichlet L-function mod 4, from the same stretch of the line (left = middle + sides).
- **The primes.** Start the voices in phase and the note plucks, falls nearly silent, and comes back in pulses at the logarithm of 2, 3, 4, 5, 7… (clearest with 64 sine voices): the zeros' side of the explicit formula, played. The echo adds the primes on their own: one repeat at the logarithm of every prime power n, as loud as ln p / n.

It exists twice, with the same sound:

- **In a browser:** [brumm.club/learn/riemann-synth](https://brumm.club/learn/riemann-synth). Its source is `web/`.
- **As a plugin:** VST3 and AU for macOS (Apple and Intel chips), VST3 for Windows. Beta. Downloads are on the [releases page](https://github.com/Breysel/riemann-synth/releases). It needs macOS 13 or newer (on macOS 11 and 12, Safari 16 or newer: the plugin's window is drawn by the system's WebKit), or Windows 10 or 11 with Microsoft's WebView2.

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
- without reverb and echo the two renders are the same samples up to float rounding (the largest difference in the last run was 3 · 10⁻⁸, more than 170 dB under the sound),
- with them the difference stayed 95 dB or more under the sound in the last run (two different FFTs round differently; the test fails at 80 dB).

It runs on every push; the result of the last run is `parity.txt` in the release.

## Building

You need CMake 3.22 or newer, Ninja and a C++17 compiler; on each system first:

- **Linux** (Ubuntu 24.04): `sudo apt install build-essential cmake ninja-build git pkg-config libasound2-dev libx11-dev libxext-dev libxrandr-dev libxinerama-dev libxcursor-dev libfreetype-dev libfontconfig1-dev`.
- **Mac:** Xcode 12.4 or newer, and `brew install cmake ninja`.
- **Windows:** Visual Studio 2022 with "Desktop development with C++" (it brings CMake and Ninja). Run everything in the **x64 Native Tools Command Prompt for VS 2022**; the plain developer prompt builds 32-bit. The plugin's window needs Microsoft's WebView2 package, and the build stops without it: get [nuget.exe](https://dist.nuget.org/win-x86-commandline/latest/nuget.exe), run `nuget install Microsoft.Web.WebView2 -Version 1.0.2903.40 -OutputDirectory webview2`, and add `-DJUCE_WEBVIEW2_PACKAGE_LOCATION=C:/full/path/to/webview2` (forward slashes) to the first `cmake` line.

```bash
git clone --recurse-submodules https://github.com/Breysel/riemann-synth
cd riemann-synth
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

The plugin lands in `build/RiemannSynth_artefacts/Release/`; nothing is installed for you. On a Mac the plain build is for the chip it runs on; `-DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"` makes one for both. On Linux the plugin builds for the tests and shows the host's plain knobs; `-DRIEMANN_LINUX_WEB=ON` gives it the face too (needs `libwebkit2gtk-4.1-dev`).

Only the sound and its tests, without JUCE (no submodule, no Ninja needed): `cmake -B build-dsp -DRIEMANN_PLUGIN=OFF && cmake --build build-dsp && ctest --test-dir build-dsp`.

The web version needs no build: serve `web/` with any static server and open it.

The checks that compare the web version with the plugin's sound run in a headless browser. Once, in the clone (Node 18 or newer): `npm install --no-save playwright@1.49.1` and `npx playwright install --with-deps chromium`. Then:

```bash
node tests/parity.mjs build/render      # the web version against the plugin's sound
node tests/face.mjs                     # the face as the plugin's window, and as the web page
python3 tests/zeros.py                  # the zero tables against an independent computation (needs numpy and mpmath)
```

## In a host

- MIDI notes play it. A groove (Stabs, Pulse, Arp) plays the notes you hold in the host's tempo, on the host's bars.
- The modulation wheel moves Height, the pitch wheel bends two semitones. The sustain pedal holds.
- The − and + by the face's keys are the synth's octave switch, from three octaves down to two up: the keys, the chord buttons, Play's chords and the host's MIDI notes all move with it. A preset leaves it where it is; the project saves it.
- Every knob is a parameter a host can automate, and so are Play, Hold, the octave switch and the chord buttons (Chord 1 to 4), so a controller can be mapped to them; the 33 presets are the plugin's programs. Automate the knobs, not the program: a host changes programs from its window, not in time with the sound, so no two exports of such a song are the same.
- Play on the face runs the preset's groove over a chord progression while the host plays, for trying a sound without a clip. Pressed with the host stopped, it plays by itself until the song starts. The host stopping stops it; it then reads Waiting and goes on with the host's play button. Notes you hold play their groove with the host stopped too.
- The window's bottom right corner makes it bigger or smaller, from 60% to 200%; a double-click there brings back its normal size. Your computer remembers it for every project.
- The first time its window opens in a host, and once a day after that, the plugin asks brumm.club whether there is a new version or news. It sends nothing but the request itself: nothing about you, your music or the version you have ([privacy](https://brumm.club/privacy#plugin-news)). On Windows, Microsoft's WebView2 draws the window; it includes Microsoft Defender SmartScreen, which collects information about you and sends it to Microsoft ([privacy](https://brumm.club/privacy#plugin-window)).
- Where to find it: hosts list it under its maker, Daniel Breyer. Ableton Live shows VST3 plugins only once Settings, Plug-Ins, "Use VST3 Plug-In System Folders" is on (then Rescan); Live 11 nests it under VST3, Daniel Breyer.

## Licence

Copyright © 2026 Daniel Breyer. GPL-3.0-or-later, see [LICENSE](LICENSE); no warranty. The plugin is built with JUCE, used under its open-source licence (AGPLv3, [licenses/AGPL-3.0.txt](licenses/AGPL-3.0.txt)), so a plugin binary is a combined work under both, as section 13 of each allows. It also contains code and fonts under permissive licences: [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). The zero tables are numbers; take them.

VST® is a registered trademark of Steinberg Media Technologies GmbH.

Idea and sound by Daniel Breyer, Berlin; code written with Claude. Part of [Brumm](https://brumm.club).
