# Riemann synth

A synth detuned by the zeros of the Riemann zeta function: a web version (live on brumm.club) and a plugin (VST3, AU), one sound. Public repository. Product decisions and how the owner works live in the private repos this came from (`Breysel/unsquare`: `research/2026-11-27-riemann-synth-concept.md`, `research/riemann-synth/design/BRIEF.md`; `Breysel/responsive-music`: `docs/specs/2026-11-27-riemann-synth.md`); the rules there hold here.

## Rules that are easy to break

- **The web version is the reference for the sound.** `web/riemann-synth-worklet.js` (the voices) and the scheduler and room in `web/riemann-synth.js` are what the owner heard and approved. `dsp/` is a port of them. Change the sound in both or in neither; `tests/parity.mjs` must keep passing (same notes, same samples dry, under −80 dB with the room).
- **`web/riemann-synth.js` is two things:** the web page's face and player, and the plugin's window (everything marked `NATIVE`: there the sound, the grooves and the clock are the plugin's, the file only tells and shows). `tests/face.mjs` covers both.
- **The presets are written once,** in `web/riemann-synth.js`. `node scripts/presets.mjs` writes `dsp/presets.h` from them. The list, its order (the primes first with Prime cascade opening, then bells, plucks and stabs, arps, pads) and its names are the owner's, by ear (28 Nov; his verdicts are in the Brumm spec). **The order is frozen once the plugin is out:** a host saves a program by its number, so add at the end of a group only with his word, and never reorder.
- **A preset says two things that are no knobs:** `up`, the octave Play's chords sit in, and `follow`, a note's own height rising with its pitch so every note's primes return at the same moments (Prime cascade, Prime pad). In the plugin both live in the saved state, not among the parameters. He wants no new controls for now.
- **brumm.club serves its own copy** of the web version (`Breysel/responsive-music`, `toolbox/_pages/play/`): since 28 Nov the same two files, `riemann-synth.js` and `riemann-synth-worklet.js`. A change to `web/` that visitors should get is copied there, through that repo's checks (`pnpm toolbox:build`, `pnpm play-check`, which names the opening preset and the arrows' neighbours). The NATIVE parts are inert in a browser.
- **No mono compatibility** (owner's decision): don't measure a mono sum, don't argue from one, never narrow a sound for it. No dynamics processing beyond the two soft ceilings.
- **Nobody can listen in the cloud.** Measure, and say what was measured; never claim to have heard.
- **The low range of Height has its own rule** (owner's ear, 28 Nov: below about 800 it turned to noise, at the bottom it was noise): a voice far from the note fades, turns to sine and dies sooner; a lone zero rings as a quiet partial; the zero nearest the note always sounds (`web/riemann-synth-worklet.js`, REACH; the same in `dsp/synth.cpp` and `zeta/partials.h`). He chose the wide reach over a tight one ("too clean") because it changes nothing from 1,000 up: every preset rendered the same samples before and after. A new preset below 1,000 is shaped by it. Still open: between two zeros at the bottom the main tone is off the key.
- The window's text is UTF-8 and must be served as such (`plugin/src/Editor.cpp`), or flats turn into letters.

## Commands

```bash
git submodule update --init --depth 1                         # libs/JUCE (8.0.15); without --depth it fetches JUCE's whole history
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build
ctest --test-dir build --output-on-failure                    # dsp-tests (plain C++), plugin-tests (the processor without a host)
node tests/parity.mjs build/render                            # every preset: web page against the plugin's sound code
node tests/face.mjs                                           # the face with a stand-in plugin, and the plain web page
node scripts/presets.mjs                                      # after changing a preset in web/riemann-synth.js
cmake -B build-web -G Ninja -DRIEMANN_LINUX_WEB=ON && cmake --build build-web --target window-check
scripts/window-check.sh build-web/window-check_artefacts/Release/window-check   # the real window, real sound, pictures in .tmp/window/
```

pluginval: `xvfb-run -a pluginval --strictness-level 10 --validate "build/RiemannSynth_artefacts/Release/VST3/Riemann Synth.vst3"`.

## How it is built

- `zeta/`: zero tables and `partials.h` (header only). `dsp/synth.*`: the voices, in blocks of 128 samples like a browser's render quantum (settings, notes and grooves move once a block; that is why renders match to float rounding). `dsp/room.*`: hall and prime echo as partitioned convolution, the partition a fixed length in time (512 samples up to 50 kHz, 1,024 up to 100, 2,048 up to 200, 4,096 above: the cost grows with the rate, not its square); both responses start with more silence than one partition at every rate from 44.1 kHz up, which is cut, so nothing is late (`dsp-tests`; a response with less would get a smaller partition). Then the soft ceiling. `dsp/player.h`: grooves, arp, notes by hand, 48 ticks a bar. `dsp/instrument.h`: all of it on one clock, in step with a host's bars.
- `plugin/src/Processor.*`: parameters are knob positions 0 to 1 (mapped as the web's knobs; a knob still where its preset put it uses the preset's exact value), MIDI, tempo, programs, state. A thread makes the room's responses when hall size, echo time or tempo change. `plugin/src/Editor.cpp`: the web view and the one message channel `"rs"` (kinds: hello, state, params, now from the plugin; set, grab, drop, groove, preset, on, off, alloff, play, stop, prog, hold from the face).
- **With a host running, the grooves' steps come from the host's song position**, block by block, each step once (`Player::host`, `Instrument::block`); the own clock runs only while the host stands still. A block plays the steps up to its own first sample, never the ones ahead inside it: a chord a clip starts on a bar line arrives after the block around it was made, and the bar line's step would play the chord before it or nothing (`tests/stress/clip_timing.cpp`). Don't go back to predicting the next step and re-aligning: that doubled notes on block edges and dropped them on tempo changes (audit, 28 Nov). A bypass or a stop lets every note go; an export (`isNonRealtime`) builds a new hall or echo on the spot.
- Known debt, from the audit: at 176.4 and 192 kHz most presets can't keep up, at 88.2 and 96 kHz most can't at 64-sample buffers, and at 32-sample buffers it misses now and then (`stress bench`, 30 Nov: a typical preset takes 14% of a core at 48 kHz, 26% at 96, 67% at 192, the heaviest 125%; the voices and the room grow in step with the rate, and the sound is made in whole blocks of 128); the voices allocate on the sound's thread; fast notes on slow-attack pads pile up beyond the note limit; the window is 988 wide and can't be resized (its height follows the shortest screen, 596 to 681, and `plugin/ui/index.html` packs the face into it); the grooves assume 4/4; Windows has no real-host test yet.

## Git and releases

Push to `main`. Every push builds Linux, Mac and Windows (`.github/workflows/build.yml`) and replaces the **draft** release "beta-build" with the installers (a draft is not public; the job refuses to touch it once published). **A public release is a tag:** `git tag v0.1.0-beta.1 && git push origin v0.1.0-beta.1` builds that version and publishes it under the tag, which nothing deletes; only on the owner's word. Every public build gets its own version number (hosts cache plugins by it). A second workflow, `stress.yml`, runs the audit's host simulator and sanitizers (`tests/stress/`, findings in unsquare `research/riemann-synth/audit-2026-11-28-*.md`); it does not gate a release. Signing: `docs/SIGNING.md`. Commit messages say what changed for someone who plays it.
