// SPDX-License-Identifier: GPL-3.0-or-later · Copyright (C) 2026 Daniel Breyer · https://github.com/Breysel/riemann-synth
// The Riemann synth: a unison synth whose detune is a stretch of consecutive zeros of Riemann's zeta function.
// This file is its face and, in a browser, what plays it: the sound is riemann-synth-worklet.js beside it, the zeros
// are zeros.json (zeta/), the look is riemann-synth.css. Plain script, no build step; the sound loads on the first tap.
//
// The same file is the plugin's window (plugin/). There the sound, the grooves and the clock are the plugin's own
// (dsp/, a port of this file's scheduler and of the worklet), and this is only the face: it tells the plugin what
// was touched and shows what the plugin plays. Everything for that is marked NATIVE.
(() => {
  const BASE = document.currentScript?.dataset.base ?? "/toolbox/play/";
  const FACE = `
<section class="syn" id="rs-syn" aria-label="Riemann synth"><div class="face">
    <h2 class="plate">Riemann synth</h2>
    <div class="tools">
      <button type="button" class="ibtn" id="rs-midi" aria-pressed="false" aria-label="MIDI keyboard" title="MIDI keyboard"><svg viewBox="0 0 24 24" aria-hidden="true"><rect x="3" y="6" width="18" height="12" rx="2"/><path d="M7 6v7M12 6v7M17 6v7"/></svg></button>
      <button type="button" class="ibtn" id="rs-wav" aria-label="Download the last 30 seconds as a WAV" title="The last 30 seconds as a WAV"><svg viewBox="0 0 40 40" aria-hidden="true"><circle class="ring0" cx="20" cy="20" r="16"/><circle class="ring" id="rs-wavRing" cx="20" cy="20" r="16" pathLength="100" stroke-dasharray="0 100" transform="rotate(-90 20 20)"/><path class="arrow" d="M20 12v13m-5-5 5 5 5-5M14 29h12"/></svg></button>
    </div>
    <span class="mika" id="rs-mika" aria-hidden="true"><svg class="crown" viewBox="0 0 200 110"><path d="M26,92 L40,22 Q100,8 160,22 L174,92 Z" fill="#d8f697" stroke="#0b0e0c" stroke-width="8"/></svg><img alt="" src="${BASE}mika.webp"><svg class="brim" viewBox="0 0 200 110"><path d="M30,74 Q100,62 170,74 L174,92 L26,92 Z" fill="#ff8b6a" stroke="#0b0e0c" stroke-width="8"/><path d="M4,94 Q100,76 196,94 Q100,112 4,94 Z" fill="#d8f697" stroke="#0b0e0c" stroke-width="8"/></svg></span>

    <div class="screen" id="rs-screen">
      <canvas id="rs-scr" aria-label="The zeros: the line on top, where Height takes a note's zeros; the voices of one note in the middle; the note as it plays at the bottom, left above, right below. Drag sideways to move Height."></canvas>
      <div class="readout" id="rs-readout" aria-hidden="true"><small></small><b></b><span></span></div>
      <div class="explain" id="rs-explain" hidden>
        <p><b>1 · The line.</b> Every tick is a zero of Riemann's zeta function; the hypothesis says they all lie on this one line. They crowd together as you climb, so the same number of zeros spans less and less. Height picks where. <a href="#knobs">More on the page</a></p>
        <p><b>2 · One note.</b> One line per zero, one voice: its pitch is the note times the zero's height over the window's centre. The zeros repel each other: two voices almost never sit as close as random detune puts them. Below, the sides: the zeros of a sister function, Dirichlet's L-function mod 4. <a href="#knobs">Why it's wide</a></p>
        <p><b>3 · As it plays.</b> Started in step, the voices add up to one side of the explicit formula, whose other side is the primes. So the note falls quiet and comes back at the log of 2, 3, 4, 5, 7. The sister function's sign sends 5 left, 3 and 7 right. <a href="#why">Why the primes</a></p>
      </div>
      <div class="sline"><p class="status" id="rs-status" aria-live="polite"><i></i><span>Press Play, or flip through the presets.</span></p><button type="button" class="why" id="rs-why" aria-pressed="false" aria-controls="rs-explain" aria-label="What the screen shows">?</button></div>
    </div>

    <div class="pbar">
      <button type="button" id="rs-prev" aria-label="Previous preset"><svg viewBox="0 0 24 24" aria-hidden="true"><path d="m15 5-7 7 7 7"/></svg></button>
      <button type="button" class="pname" id="rs-pname" aria-label="All presets"><b id="rs-pTitle">Preset</b><i class="mod" id="rs-pMod" hidden title="Changed"></i></button>
      <button type="button" id="rs-next" aria-label="Next preset"><svg viewBox="0 0 24 24" aria-hidden="true"><path d="m9 5 7 7-7 7"/></svg></button>
    </div>

    <div class="pd" aria-label="What plays">
      <div class="pd-top">
        <button type="button" class="play invite" id="rs-play" aria-pressed="false"><svg class="go" viewBox="0 0 24 24" aria-hidden="true"><path d="M6 3.5v17l14-8.5z"/></svg><svg class="stop" viewBox="0 0 24 24" aria-hidden="true"><rect x="5" y="5" width="14" height="14" rx="1.5"/></svg><span id="rs-playLbl">Play</span></button>
        <button type="button" class="lbtn" id="rs-change">Change chords</button>
      </div>
      <div class="seg groove" id="rs-groove" role="group" aria-label="Groove"></div>
      <div class="arp" id="rs-arp" hidden>
        <button type="button" class="chip" id="rs-aOrder"><small>Order</small><span></span></button>
        <button type="button" class="chip" id="rs-aRhythm" data-help="With Primes, the arp steps only on the prime sixteenths of a bar: 2, 3, 5, 7, 11 and 13."><small>Rhythm</small><span></span></button>
        <button type="button" class="chip" id="rs-aRate"><small>Rate</small><span></span></button>
        <button type="button" class="chip" id="rs-aOct"><small>Octaves</small><span></span></button>
      </div>
      <div class="pd-chords">
        <div class="chords" id="rs-chords" role="group" aria-label="Chords"></div>
        <button type="button" class="tog" id="rs-hold" aria-pressed="false">Hold</button>
      </div>
      <div class="kb">
        <button type="button" id="rs-octDn" aria-label="An octave down">−</button>
        <div class="keys" id="rs-keys" aria-label="Keys"></div>
        <button type="button" id="rs-octUp" aria-label="An octave up">+</button>
      </div>
    </div>

    <div class="knobs">
      <div class="tabs" role="tablist" aria-label="Knobs">
        <button type="button" role="tab" data-tab="zeros" aria-selected="true">Zeros</button>
        <button type="button" role="tab" data-tab="env" aria-selected="false">Envelope</button>
        <button type="button" role="tab" data-tab="space" aria-selected="false">Space</button>
      </div>
      <section class="grp g-zeros on" data-panel="zeros" aria-label="Zeros">
        <h3>Zeros</h3>
        <div class="row zrow">
          <div class="knob big m" data-k="height"></div><div class="knob" data-k="shape"></div><div class="knob" data-k="bright"></div>
          <div class="zk" data-help="Each note is this many zeros of zeta in a row, one voice per zero. More voices, fewer notes at once."><button type="button" class="zbtn" id="rs-zeros" aria-label="Zeros a note"><b id="rs-zN">16</b></button><span class="kname">Zeros</span><span class="kval" id="rs-zCap">8 notes</span></div>
        </div>
      </section>
      <section class="grp g-env" data-panel="env" aria-label="Envelope">
        <h3>Envelope</h3>
        <div class="row"><div class="knob m" data-k="phase"></div><div class="knob" data-k="attack"></div><div class="knob" data-k="decay"></div><div class="knob" data-k="release"></div></div>
      </section>
      <section class="grp g-space" data-panel="space" aria-label="Space">
        <h3>Space</h3>
        <div class="space-row">
          <div class="knob m" data-k="width"></div>
          <div class="pair"><span>Reverb</span><div class="knob" data-k="reverb"></div><div class="knob" data-k="size"></div></div>
          <div class="pair"><span>Echo</span><div class="knob" data-k="echo"></div><div class="knob" data-k="etime"></div></div>
        </div>
      </section>
    </div>
  </div></section>
<div class="sheet" id="rs-sheet" hidden><div role="dialog" aria-modal="true" aria-labelledby="rs-sheetTitle">
  <div class="top"><h2 id="rs-sheetTitle">Presets</h2><button type="button" class="lbtn" id="rs-sheetClose">Close</button></div>
  <div id="rs-sheetBody"></div>
</div></div>`;

  function synth(root) {
  root.classList.add("rs");
  root.innerHTML = FACE;
  // A page in another language sets window.brummText, { English: its words }, for the face's sentences: what the screen
  // shows, the status line, the help (brumm.club's German page). The names of the controls, their readouts and the
  // presets stay as the plugin has them. Without it (the English page, the embed, the plugin) every word is English.
  const WORDS = globalThis.brummText ?? null;
  const T = (s) => (WORDS && WORDS[s]) || s;
  if (WORDS) {
    for (const el of root.querySelectorAll("[aria-label], [title], [data-help]")) for (const a of ["aria-label", "title", "data-help"]) if (el.hasAttribute(a)) el.setAttribute(a, T(el.getAttribute(a)));
    for (const el of root.querySelectorAll(".explain p, .status span")) el.innerHTML = T(el.innerHTML);
  }
  const fill = (s, n) => T(s).replace("{n}", n);
  const tenths = (x) => x.toLocaleString(document.documentElement.lang || "en", { minimumFractionDigits: 1, maximumFractionDigits: 1 });
  // inside the plugin: one channel to it, "rs". Nothing is told before the plugin has said how it is set (linked),
  // nor while its word is being put on the face (applying).
  const NATIVE = window.__JUCE__?.backend ?? null;
  // IOS: the plugin on an iPad or iPhone (it puts data-ios on <html>, plugin/src/Editor.cpp). A host there gives the window
  // whatever room it has, and fingers play it: the face is laid out for that room (fitIOS), nothing is asked of brumm.club.
  const IOS = !!NATIVE && document.documentElement.hasAttribute("data-ios");
  let linked = false, applying = false;
  // A button that comes up over another window, or while this one is hidden, is not heard of: whatever is dragged or held
  // by hand ends at the first move without a button (a finger's end is always told), or when the page goes out of sight.
  const letUp = (e) => e.pointerType === "mouse" && !e.buttons;
  const onHide = (end) => document.addEventListener("visibilitychange", () => { if (document.hidden) end({}); });
  const tell = (m) => { if (NATIVE && linked && !applying) NATIVE.emitEvent("rs", m); };
  const H_MIN = 14.134725, H_MAX = 6000, TAU = 2 * Math.PI;
  const $ = (s) => root.querySelector(s.replace(/#/g, "#rs-"));        // the face's ids all start rs-, so none meets one of the page's
  const fmt = (n) => n.toLocaleString("en-US");
  const NAMES = ["C", "C♯", "D", "E♭", "E", "F", "F♯", "G", "A♭", "A", "B♭", "B"];
  const noteName = (m) => `${NAMES[m % 12]}${Math.floor(m / 12) - 1}`;
  const hz = (m) => 440 * 2 ** ((m - 69) / 12);
  const clamp = (x, lo, hi) => Math.min(hi, Math.max(lo, x));
  const LOG = (lo, hi) => ({ to: (x) => lo * (hi / lo) ** (x / 1000), from: (v) => (1000 * Math.log(v / lo)) / Math.log(hi / lo) });
  const LIN = (lo, hi) => ({ to: (x) => lo + ((hi - lo) * x) / 1000, from: (v) => (1000 * (v - lo)) / (hi - lo) });
  const STEPS = (vals) => ({ to: (x) => vals[Math.round((x / 1000) * (vals.length - 1))], from: (v) => (1000 * Math.max(0, vals.indexOf(v))) / (vals.length - 1), steps: vals.length });
  const DECAY = { to: (x) => (x >= 1000 ? 0 : 0.05 * 160 ** (x / 999)), from: (v) => (v <= 0 ? 1000 : (999 * Math.log(v / 0.05)) / Math.log(160)) };
  const time = (s) => (s < 1 ? `${Math.round(s * 1000)} ms` : `${s.toFixed(1)} s`);
  const pct = (v) => `${Math.round(v * 100)}%`;
  const hall = (size) => 0.6 * 10 ** size;                // hall size 0..1 in seconds: 0.6 to 6
  const sz = (seconds) => Math.log10(seconds / 0.6);
  const S16 = 60 / 124 / 4, TK = S16 / 3;                 // a sixteenth at 124, and the scheduler's tick: 48 a bar, so triplets fit
  const ECHO = 1.3, HALL = 2.5;                           // the sound chat's levels: at 100% the hall is about as loud as the note
  const ETIMES = [1, 2, 3, 4], ETEXT = { 1: "1/16", 2: "1/8", 3: "3/16", 4: "1/4" };
  const tauE = (et) => (et * S16) / Math.LN2;             // the echo of n arrives at tauE · ln n: the echo of 2 on the chosen note value

  // ---------- the chords and the grooves ----------
  // as riemann-synth.js: the chords by step of the scale in F minor (root, fifth, third, seventh, bass), Beat + Bass's progressions
  const CHORDS = { 1: ["Fm7", [53, 60, 56, 63, 41]], 2: ["Gm7", [55, 62, 58, 65, 43]], 3: ["A♭maj7", [56, 63, 60, 67, 44]], 4: ["B♭m7", [58, 65, 61, 68, 46]], 5: ["Cm7", [48, 55, 51, 58, 36]], 6: ["D♭maj7", [49, 56, 53, 60, 37]], 7: ["E♭maj7", [51, 58, 55, 62, 39]] };
  const PROGRESSIONS = [[1, 6, 3, 7], [1, 7], [1, 4], [1, 5], [1, 6], [1, 7, 6, 7], [1, 4, 7, 3], [1, 1, 6, 7], [1, 3, 7, 4], [1, 5, 6, 4], [1, 4, 6, 5], [1, 1, 4, 4, 6, 6, 7, 7], [1, 1, 7, 7, 6, 6, 5, 5], [1, 1, 1, 1, 6, 6, 7, 7]];
  const GROOVES = [["held", "Held"], ["stabs", "Stabs"], ["pulse", "Pulse"], ["arp", "Arp"], ["one", "One A"]];
  const ORDERS = [["up", "Up"], ["down", "Down"], ["updown", "Up-down"], ["converge", "Converge"], ["diverge", "Diverge"], ["pedal", "Pedal"], ["random", "Random"]];
  // rhythms on the sixteenths of a bar, counted from 0: primes are sixteenths 2, 3, 5, 7, 11 and 13 counted from 1
  const RHYTHMS = [["straight", "Straight"], ["primes", "Primes"], ["332", "3-3-2"], ["gallop", "Gallop"]];
  const RHY = { primes: new Set([1, 2, 4, 6, 10, 12]), 332: new Set([0, 3, 6, 8, 11, 14]), gallop: new Set([0, 2, 3, 4, 6, 7, 8, 10, 11, 12, 14, 15]) };
  const RATES = [["1/4", 12], ["1/8.", 9], ["1/8", 6], ["1/8T", 4], ["1/16", 3], ["1/16T", 2]];
  const STABS = [3, 6, 9, 12, 14];

  // ---------- the presets: Daniel's kept sketches first, as he heard them, then drafts (his Keep and Kill come from the
  // dummy's database, unsquare research/riemann-synth/design/BRIEF.md; none judged when this was ported) ----------
  const D = { width: 1.51, late: 0, reverb: 0.23, size: sz(2.3), echo: 0.11, etime: 2, attack: 0.002, decay: 0, release: 0.503, bright: 5300, shape: 1, phase: 0, voices: 16, follow: 0, up: 0, groove: "held", arp: { order: "up", rhythm: "straight", rate: "1/16", oct: 2 } };
  const P0 = (o) => ({ ...D, ...o, arp: { ...D.arp, ...(o.arp ?? {}) } });
  const CATS = [["primes", "The primes"], ["bells", "Bells"], ["plucks", "Plucks and stabs"], ["arps", "Arps"], ["pads", "Pads"]];
  const WHY = {
    instep: "In step: the zeros agree for an instant, that's the hit. Then they drift apart, and the primes come through.",
    scattered: "Scattered: the zeros never line up. They repel each other, so two voices almost never crowd together, as random detune's do.",
    supersaw: "Sixteen zeros at height 1,009 lie within about 32 cents: the detune of a supersaw, set by zeta, not by hand.",
    primes: "One A in step: after the hit, the primes arrive at the log of 2, 3, 4, 5, 7. 5 on the left, 3 and 7 on the right.",
    echo: "The echo plays the primes themselves: a repeat at the log of every prime power n, as loud as log p / n.",
    bloom: "Sines high on the line, cents apart: a struck note blooms as the zeros drift out of step.",
    wide: "The sides are the L-function's zeros at nearly 200%: the same habits as zeta's, in different places.",
    lr: "The sides start in step too, a moment late: primes one above a multiple of four answer left, three above answer right.",
    primearp: "The arp steps only on the prime sixteenths of a bar: 2, 3, 5, 7, 11 and 13.",
    dotted: "The echo's repeat of 2 lands on a dotted eighth. 3, 5 and 7 keep their places at log 3, log 5 and log 7 of it.",
    pcascade: "Every note is answered twice: by its own primes, and by the echo's repeat at the log of every prime power. Both put the 2 an eighth later. The arp starts in the middle and works outwards.",
    ppad: "The slow attack hides the hit. What is left is the chord coming back at the log of 2, 3, 4, 5, 7: the 2 a beat after it, the 4 on the next beat.",
    parptop: "High notes bring their primes back fast: up here the 2, 3, 5 and 7 fit inside one note of the arp.",
    prain: "Short high notes in step. Each one flickers at its own primes, left and right.",
    ptop: "One high A in step: the 2 an eighth after the hit, the 4 on the quarter, the 8 a dotted quarter. 5 on the left, 3 and 7 on the right.",
  };
  // Width: the short sounds that start in phase sit at 151% or more. In phase the hit is in the middle and far louder than
  // the sides (measured 8 dB), so at 100% they come out narrower than the pads. Pads, bells and the two Primes presets stay
  // where the design put them (Claude's judgement, 27 Nov, on Daniel's "wherever you think it makes sense"; not yet heard by him).
  const PRESETS = [
    // The primes first: they are why this synth exists. The list, its order and its names are the owner's, by ear (28 Nov);
    // five of the primes are new from that day (cascade, ladder, rain, pad, chime). up: the octave Play's chords sit in.
    // follow: a note takes its zeros higher up the line the higher it is, so every note's primes return at the same moments
    // (at height 965 the 2 an eighth after the note at 124, at 1,930 a quarter).
    ["pcascade", "primes", "Prime cascade", "@pcascade", { height: 965, follow: 1, phase: 1, shape: 0.53, bright: 7100, decay: 0.701, release: 0.601, voices: 32, late: 1, reverb: 0.13, size: sz(1.3), echo: 0.31, up: 1, groove: "arp", arp: { order: "diverge" } }],
    ["primecho", "primes", "Primes as an echo", "@echo", { height: 1009, phase: 1, width: 1.51, bright: 7100, decay: 0.157, release: 0.083, reverb: 0.11, echo: 1 }],
    ["parptop", "primes", "Prime ladder", "@parptop", { height: 1999, phase: 1, shape: 0, bright: 13000, decay: 1.1, release: 0.701, voices: 32, late: 1, reverb: 0.23, echo: 0.07, up: 2, groove: "arp", arp: { order: "updown", rate: "1/8", oct: 1 } }],
    ["prain", "primes", "Prime rain", "@prain", { height: 2999, phase: 1, shape: 0, bright: 16000, decay: 0.503, release: 0.601, voices: 32, late: 1, reverb: 0.31, size: sz(3.1), echo: 0.07, up: 2, groove: "arp", arp: { order: "random", rate: "1/16", oct: 2 } }],
    ["plucklr", "primes", "Prime pluck", "@lr", { height: 1009, phase: 1, width: 1.31, bright: 7100, decay: 0.157, release: 0.083, late: 1, reverb: 0.13, size: sz(1.3), echo: 0.23, groove: "stabs" }],
    ["primearp", "primes", "Prime arp", "@primearp", { height: 1999, phase: 1, width: 1.51, shape: 0.53, bright: 7300, decay: 0.307, release: 0.199, voices: 32, reverb: 0.19, echo: 0.29, groove: "arp", arp: { rhythm: "primes" } }],
    ["ppad", "primes", "Prime pad", "@ppad", { height: 1930, follow: 1, phase: 1, shape: 0.13, bright: 1300, attack: 0.199, release: 1.3, voices: 32, late: 1, reverb: 0.29, size: sz(3.1), echo: 0 }],
    ["ptop", "primes", "Prime chime", "@ptop", { height: 3860, phase: 1, shape: 0, bright: 16000, release: 1.1, voices: 64, late: 1, reverb: 0, echo: 0, up: 2, groove: "one" }],
    ["primes", "primes", "Listen to the primes", "@primes", { height: 1999, phase: 1, shape: 0, bright: 11300, release: 1.1, voices: 64, late: 1, reverb: 0, echo: 0.07, groove: "one" }],
    ["glass", "bells", "Glass bell", "@bloom", { height: 2999, phase: 1, width: 0.79, shape: 0.47, bright: 13000, decay: 2.3, release: 1.7, voices: 32, reverb: 0.31, echo: 0.13, groove: "arp", arp: { rate: "1/8." } }],
    ["sinebell", "bells", "Sine bell, high", "@bloom", { height: 2999, phase: 1, width: 0.79, shape: 0, bright: 16000, decay: 2.3, release: 1.7, voices: 32, reverb: 0.31, echo: 0.13, groove: "arp", arp: { rate: "1/8." } }],
    ["musicbox", "bells", "Music box", "@bloom", { height: 1499, phase: 1, shape: 0.13, bright: 16000, decay: 0.701, release: 0.307, voices: 32, reverb: 0.31, echo: 0.23, groove: "arp", arp: { order: "updown" } }],
    ["pluck", "plucks", "Pluck", "@instep", { height: 1009, phase: 1, width: 1.51, bright: 7100, decay: 0.157, release: 0.083, reverb: 0.13, size: sz(1.3), echo: 0.23, groove: "stabs" }],
    ["house", "plucks", "House stab", "@instep", { height: 1201, phase: 0.97, width: 1.51, bright: 4700, decay: 0.239, release: 0.199, reverb: 0.29, size: sz(1.7), echo: 0.31, groove: "stabs" }],
    ["trackstabs", "plucks", "Track stabs", "@instep", { height: 1009, phase: 1, width: 1.97, bright: 7100, decay: 0.157, release: 0.083, reverb: 0.17, size: sz(1.7), echo: 0.29, groove: "stabs" }],
    ["pulse", "plucks", "Pulse", "@instep", { height: 2003, phase: 1, shape: 0.71, bright: 6100, decay: 0.101, release: 0.101, reverb: 0.17, size: sz(1.3), echo: 0.41, etime: 1, groove: "pulse" }],
    ["keller", "plucks", "Keller pulse", "@instep", { height: 1009, phase: 0.89, width: 1.51, bright: 1300, decay: 0.149, release: 0.113, reverb: 0.13, echo: 0.23, groove: "pulse" }],
    ["stabs", "plucks", "Stabs, scattered", "@scattered", { height: 1009, bright: 7100, decay: 0.157, release: 0.083, reverb: 0.13, size: sz(1.3), echo: 0.19, groove: "stabs" }],
    ["trance", "arps", "Trance arp", "@instep", { height: 1103, phase: 1, width: 1.51, bright: 5300, decay: 0.229, release: 0.199, voices: 32, reverb: 0.23, size: sz(1.7), echo: 0.37, groove: "arp" }],
    ["arp332", "arps", "3-3-2 arp", "@instep", { height: 1201, phase: 1, width: 1.51, bright: 4300, decay: 0.199, release: 0.151, voices: 32, reverb: 0.19, echo: 0.29, groove: "arp", arp: { order: "converge", rhythm: "332" } }],
    ["gallop", "arps", "Gallop", "@instep", { height: 2003, phase: 0.97, shape: 0.71, decay: 0.149, release: 0.113, voices: 32, reverb: 0.17, echo: 0.23, etime: 1, groove: "arp", arp: { order: "pedal", rhythm: "gallop", oct: 1 } }],
    ["diverge", "arps", "Diverge", "@bloom", { height: 2999, phase: 1, shape: 0.13, bright: 11300, decay: 0.401, release: 0.199, voices: 32, reverb: 0.31, echo: 0.19, groove: "arp", arp: { order: "diverge" } }],
    ["sinearp", "arps", "Sine arp", "@bloom", { height: 2999, phase: 1, width: 0.89, shape: 0, bright: 16000, decay: 0.601, release: 0.113, voices: 64, reverb: 0.31, size: sz(3.1), echo: 0.17, groove: "arp", arp: { order: "updown", rate: "1/16T", oct: 3 } }],
    ["slowarp", "arps", "Slow arp, wide", "@scattered", { height: 1201, width: 1.73, bright: 3100, attack: 0.011, release: 0.503, voices: 32, reverb: 0.41, size: sz(4.3), echo: 0.13, groove: "arp", arp: { order: "random", rate: "1/8" } }],
    ["bloom", "arps", "Bloom arp", "@bloom", { height: 3001, phase: 1, shape: 0, bright: 13000, release: 1.3, voices: 64, reverb: 0.29, size: sz(3.1), groove: "arp", arp: { order: "updown", rate: "1/4", oct: 1 } }],
    ["triplet", "arps", "Triplet pluck", "@instep", { height: 1301, phase: 1, width: 1.51, bright: 6100, decay: 0.199, release: 0.151, voices: 32, reverb: 0.17, echo: 0.23, etime: 1, groove: "arp", arp: { order: "down", rate: "1/8T" } }],
    ["dotted", "arps", "Dotted", "@dotted", { height: 1499, phase: 0.89, width: 1.51, shape: 0.71, decay: 0.307, release: 0.211, voices: 32, reverb: 0.23, echo: 0.43, etime: 3, groove: "arp", arp: { rate: "1/8." } }],
    ["pad", "pads", "Supersaw pad", "@supersaw", { height: 1009, bright: 3700, attack: 0.029, release: 0.251, reverb: 0.17 }],
    ["trackpad", "pads", "Track pad", "@scattered", { height: 1009, bright: 1300, attack: 0.199, release: 0.307, reverb: 0.11, echo: 0.07 }],
    ["hit", "pads", "Track hit", "@instep", { height: 1009, phase: 1, width: 1.79, bright: 5300, attack: 0.003, decay: 0.701, release: 1.1, reverb: 0.23, echo: 0.17 }],
    ["wide", "pads", "Wide pad", "@wide", { height: 1201, width: 1.97, bright: 4300, attack: 0.307, release: 1.3, voices: 32, reverb: 0.41, size: sz(4.3) }],
    ["sinepad", "pads", "Sine pad", "@scattered", { height: 1301, width: 1.13, shape: 0, bright: 6100, attack: 0.503, release: 1.7, voices: 32, reverb: 0.37, size: sz(3.1), echo: 0.13 }],
    ["dark", "pads", "Dark pad", "@scattered", { height: 1601, width: 1.31, bright: 1100, attack: 0.701, release: 2.3, voices: 32, reverb: 0.43, size: sz(5.3) }],
  ].map(([id, cat, name, why, o]) => ({ id, cat, name, say: WHY[why.slice(1)], p: P0(o) }));
  const list = () => PRESETS;
  const byId = (id) => list().find((x) => x.id === id);

  const ZONES = [[H_MIN, 28, "detuned bell"], [28, 300, "metallic"], [300, 2500, "supersaw"], [2500, H_MAX, "one note"]];
  const zone = (h) => ZONES.find(([lo, hi]) => h >= lo && h < hi + 1e-9)?.[2] ?? "one note";
  const wide = (c) => (c >= 150 ? `${(c / 100).toFixed(c >= 1000 ? 0 : 1)} semitones wide` : `${c >= 10 ? Math.round(c) : c.toFixed(1)} cents wide`);
  const KN = {
    height: { name: "Height", map: LOG(H_MIN, H_MAX), text: (v) => fmt(Math.round(v)), sub: (v) => (zeros ? wide(stack(v, P.voices).spread) : zone(v)), help: "Where on the critical line a note takes its zeros. The higher, the closer together they sit: about 2π / ln(t / 2π) apart." },
    shape: { name: "Shape", map: LIN(0, 1), text: (v) => (v < 0.02 ? "sine" : v > 0.98 ? "saw" : `${pct(v)} saw`), },
    bright: { name: "Bright", long: "Brightness", map: LOG(200, 16000), text: (v) => (v < 1000 ? `${Math.round(v / 10) * 10} Hz` : `${(v / 1000).toFixed(1)} kHz`), },
    phase: { name: "Phase", map: LIN(0, 1), text: (v) => (v < 0.02 ? "scattered" : v > 0.98 ? "in phase" : `${pct(v)} in step`), help: "In step, the zeros' waves agree for an instant, cancel each other, then meet again at the log of each prime." },
    attack: { name: "Attack", map: LOG(0.002, 2), text: time, },
    decay: { name: "Decay", map: DECAY, text: (v) => (v <= 0 ? "holds" : time(v)), },
    release: { name: "Release", map: LOG(0.03, 5), text: time, },
    width: { name: "Width", map: LIN(0, 2), text: (v) => (v < 0.02 ? "mono" : pct(v)), help: "The sides play the zeros of a sister function, Dirichlet's L-function mod 4, from the same stretch of the line." },
    reverb: { name: "Amount", long: "Reverb", map: LIN(0, 1), text: (v) => (v < 0.01 ? "off" : pct(v)), },
    size: { name: "Size", long: "Hall size", map: LIN(0, 1), text: (v) => `${hall(v).toFixed(1)} s`, },
    echo: { name: "Amount", long: "Echo", map: LIN(0, 1), text: (v) => (v < 0.01 ? "off" : pct(v)), help: "One repeat at the log of every prime power n, as loud as log p / n." },
    etime: { name: "Time", long: "Echo time", map: STEPS(ETIMES), text: (v) => ETEXT[v], help: "Where the repeat of 2 lands. Every other repeat keeps its ratio: 3 comes log 3 / log 2 times as late, 5 log 5 / log 2." },
  };
  const SOUND = ["height", "phase", "width", "shape", "bright", "attack", "decay", "release", "voices", "late", "follow"], FX = ["reverb", "size", "echo", "etime"];

  const P = {};                                         // the sound's settings, as the worklet has them, plus the effects
  // waits (NATIVE): the plugin says its host tells where the song is and stands still, so Play's chords wait for it.
  // shift: the octave switch (− and +, see octave), whole octaves on everything the synth plays; the keys start at S.octave.
  // lined: the steps the scheduler lined up ahead, to line them up again when the octave switch moves (relineUp).
  const S = { preset: "", last: "", base: {}, up: 0, groove: "held", arp: { ...D.arp }, prog: PROGRESSIONS[0], playing: false, waits: false, clock: false,
    n: 0, next: 0, timer: 0, hits: 0, arpI: 0, arpLast: -1, auto: 0, ready: false, booting: null, held: new Map(), latched: new Set(), hold: false, down: 0, lined: [],
    shift: 0, get octave() { return 60 + 12 * this.shift; }, height: 1009, notes: 0, ring: [], ringLen: 0, onsets: [], lit: [], show: { midi: 69, at: -1e9 }, tab: "zeros", explain: false };
  let ctx = null, node = null, zeros = null, fx = null, sizing = 0, echoing = 0, dirty = true;

  // ---------- the window of zeros: the same arithmetic as the sound (riemann-synth-worklet.js) ----------
  function place(g, T) {
    let lo = 0, hi = g.length - 1;
    if (T <= g[0]) return (T - g[0]) / (g[1] - g[0]);
    if (T >= g[hi]) return hi + (T - g[hi]) / (g[hi] - g[hi - 1]);
    while (hi - lo > 1) { const mid = (lo + hi) >> 1; if (g[mid] <= T) lo = mid; else hi = mid; }
    return lo + (T - g[lo]) / (g[hi] - g[lo]);
  }
  function heightAt(g, k) {
    const n = g.length - 1;
    if (k <= 0) return g[0] + k * (g[1] - g[0]);
    if (k >= n) return g[n] + (k - n) * (g[n] - g[n - 1]);
    const i = Math.floor(k); return g[i] + (k - i) * (g[i + 1] - g[i]);
  }
  /** a note's voices at height T: ratio, weight (normalised as the sound does), tilt; f (the note) cuts the sides' bottom */
  function stack(T, voices, f = 0) {
    const Z = zeros.zeta, L = zeros.l4, W = 0.79 * voices, kc = place(Z, T);
    const tLo = heightAt(Z, Math.max(0, kc - W)), tHi = heightAt(Z, kc + W);
    const jc = place(L, T), jLo = place(L, tLo), jHi = place(L, tHi), Ws = Math.max(1, jHi - jc, jc - jLo);
    // the low range of Height, as the sound does it (riemann-synth-worklet.js, REACH)
    const reach = 2.5 * W, ramp = (x, lo, hi) => (x <= lo ? 0 : x >= hi ? 1 : (x - lo) / (hi - lo));
    const gapOf = (g, k) => Math.min(k + 1 < g.length ? 1200 * Math.log2(g[k + 1] / g[k]) : 1e9, k > 0 ? 1200 * Math.log2(g[k] / g[k - 1]) : 1e9);
    const k0 = Math.min(Z.length - 1, Math.max(0, Math.floor(kc))), k9 = Math.min(Z.length - 1, k0 + 1), main = Math.min(Math.abs(1200 * Math.log2(Z[k0] / T)), Math.abs(1200 * Math.log2(Z[k9] / T)));
    const part = (g, c, w, from, to, side) => {
      const out = []; let power = 0, most = 0;
      for (let k = Math.max(0, Math.ceil(Math.max(from, c - w) + 1e-9)); k <= Math.min(g.length - 1, Math.floor(Math.min(to, c + w) - 1e-9)); k++) {
        const r = g[k] / T, tilt = r > 1 ? 1 / r : 1; let w0 = Math.cos((Math.PI / 2) * (k - c) / w) * tilt;
        const off = Math.abs(1200 * Math.log2(r)), far = off - main;
        most = Math.max(most, w0 * w0);
        if (far > reach) w0 *= (reach / far) ** 4 + ramp(gapOf(g, k), 60, 300) * ramp(off, 150, 450) * (r > 1 ? 0.5 : 0.25);
        power += w0 * w0;
        if (side && f) { const q = (f * r / 160) ** 2; w0 *= q / Math.sqrt(1 + q * q); }
        out.push({ r, w: w0, tilt, c: 1200 * Math.log2(r) });
      }
      if (most > power) power = most;
      const n = power > 0 ? 1 / Math.sqrt(power) : 0; for (const v of out) v.w *= n;
      return out;
    };
    const from = Math.max(0, kc - (voices - 1) / 2), spread = 1200 * Math.log2(heightAt(Z, from + voices - 1) / heightAt(Z, from));
    return { mid: part(Z, kc, W, -1e9, 1e9, false), side: part(L, jc, Ws, jLo, jHi, true), span: (f * (tHi - tLo)) / T / 2, spread };
  }
  // the scattered phases the picture uses: fixed, so the picture doesn't flicker while a knob turns
  const SEEDED = (() => { let s = 20261127; return Array.from({ length: 512 }, () => ((s = (Math.imul(s, 1664525) + 1013904223) >>> 0) / 4294967296)); })();
  const ECHO_TAPS = (() => {
    const out = [], prime = (n) => { for (let d = 2; d * d <= n; d++) if (n % d === 0) return false; return n > 1; };
    for (let p = 2; p <= 300; p++) if (prime(p)) for (let q = p; q <= 300; q *= p) out.push([q, Math.log(p) / q, q % 2 === 0 ? 0 : q % 4 === 1 ? 1 : -1]);
    return out;
  })();

  /** the height a note takes its zeros at: the knob's, or with Follow one that rises with the note's pitch (the knob's is A4's) */
  const heightFor = (h, f) => (P.follow > 0.5 ? clamp((h * f) / 440, H_MIN, H_MAX - 100) : h);
  const arpStep = () => (S.arp.rhythm !== "straight" ? S16 : RATES.find((r) => r[0] === S.arp.rate)[1] * TK);
  /** how long the screen's bottom row looks, and how long the note in it lasts, by groove */
  function showing() {
    const g = S.groove;
    if (g === "held") return { win: 2.4, len: 48 * TK - 0.08 };
    if (g === "stabs") return { win: 1.6, len: 0.2 };
    if (g === "pulse") return { win: 1.6, len: 0.18 };
    if (g === "arp") { const st = arpStep(); return { win: clamp(st * 8, 1.2, 3), len: st * 0.9 }; }
    return { win: 4.5, len: 6.6 };
  }
  /** one note as it plays, left and right, from the zeros: the interference of its voices (overtones included) times its envelope, then the room */
  function curve(p, f, win, len, N) {
    const v = stack(p.height, p.voices, f), dt = win / (N - 1), H = p.shape < 0.02 ? 1 : 6;
    const late = p.late > 0.5 ? p.phase : 0;
    const acc = (lst, scatter, offset) => {
      const re = Array.from({ length: H }, () => new Float32Array(N)), im = Array.from({ length: H }, () => new Float32Array(N));
      lst.forEach((vo, j) => {
        const phi = SEEDED[(j + offset) % 512] * scatter * TAU, fade = p.decay > 0 ? Math.exp(-dt / (p.decay * Math.pow(vo.tilt, 0.8))) : 1;
        for (let h = 1; h <= H; h++) {
          const w = h * TAU * f * (vo.r - 1) * dt, cr = Math.cos(w), ci = Math.sin(w);
          let zr = Math.cos(h * phi) * vo.w, zi = Math.sin(h * phi) * vo.w; const R = re[h - 1], I = im[h - 1];
          for (let i = 0; i < N; i++) { R[i] += zr; I[i] += zi; const nr = (zr * cr - zi * ci) * fade; zi = (zr * ci + zi * cr) * fade; zr = nr; }
        }
      });
      return [re, im];
    };
    const [mr, mi] = acc(v.mid, 1 - p.phase, 0), [sr, si] = acc(v.side, late > 0 ? 1 - p.phase : 1, 257);
    const L = new Float32Array(N), Rr = new Float32Array(N);
    for (let i = 0; i < N; i++) {
      const t = i * dt; let x = t * v.span / 2.5; if (x > 1) x = 1;
      const s = p.width * (1 - late * (1 - x * x));
      let env = Math.min(1, t / Math.max(0.002, p.attack));
      if (t > len) env *= Math.exp((-6.9 * (t - len)) / Math.max(0.02, p.release));
      let eL = 0, eR = 0;
      for (let h = 0; h < H; h++) {
        const a = h === 0 ? 1 : p.shape / (h + 1), a2 = a * a;
        const lr = mr[h][i] + s * sr[h][i], li = mi[h][i] + s * si[h][i], rr = mr[h][i] - s * sr[h][i], ri = mi[h][i] - s * si[h][i];
        eL += a2 * (lr * lr + li * li); eR += a2 * (rr * rr + ri * ri);
      }
      L[i] = env * Math.sqrt(eL); Rr[i] = env * Math.sqrt(eR);
    }
    // the room, as energies: the echo's repeats at tauE · ln q (q a prime power, ln p / q loud, 4k+1 left, 4k+3 right),
    // then the hall over dry and echo alike, as reverb² of the input smoothed over the hall's length (the hall is normalised)
    const TL = new Float32Array(N), TR = new Float32Array(N), eL0 = L.map((a) => a * a), eR0 = Rr.map((a) => a * a);
    const inL = Float32Array.from(eL0), inR = Float32Array.from(eR0), te = tauE(p.etime);
    if (p.echo > 0.005) for (const [q, w, chi] of ECHO_TAPS) {
      const sh = Math.round((te * Math.log(q)) / dt); if (sh >= N) continue;
      const g = ECHO * p.echo * w, gl = (g * (1 + chi)) / 2, gr = (g * (1 - chi)) / 2;
      for (let i = sh; i < N; i++) { inL[i] += gl * gl * eL0[i - sh]; inR[i] += gr * gr * eR0[i - sh]; }
    }
    const a = Math.exp((-13.8 * dt) / hall(p.size)), rv = p.reverb * p.reverb;
    let hl = 0, hr = 0;
    for (let i = 0; i < N; i++) {
      hl = a * hl + (1 - a) * inL[i]; hr = a * hr + (1 - a) * inR[i];
      TL[i] = Math.sqrt(inL[i] + rv * hl); TR[i] = Math.sqrt(inR[i] + rv * hr);
    }
    return { L, R: Rr, TL, TR };
  }

  // ---------- the status line, and every control explaining itself ----------
  const elStatus = $("#status"), elRead = $("#readout");
  let statusT = 0, said = { text: "Press Play, or flip through the presets.", kind: "" };
  function status(text, kind = "", keep = false) {
    elStatus.className = `status ${kind}`; elStatus.querySelector("span").textContent = T(text);
    clearTimeout(statusT);
    if (kind !== "help") said = { text, kind };
    if (!keep && kind !== "bad" && kind !== "help") statusT = setTimeout(() => { const pr = byId(S.preset); if (S.playing && S.waits) status(WAITING, "ok", true); else if (pr) status(pr.say, S.ready ? "ok" : "", true); }, 7000);
  }
  const unhelp = () => { elStatus.className = `status ${said.kind}`; elStatus.querySelector("span").textContent = T(said.text); };
  function helpOf(el) {
    if (!el?.closest) return null;
    const k = el.closest(".knob"); if (k) return KN[k.dataset.k].help ?? null;
    return el.closest("[data-help]")?.dataset.help ?? null;
  }
  root.addEventListener("pointerover", (e) => { if (e.pointerType !== "mouse") return; const h = helpOf(e.target); if (h) status(h, "help"); else if (elStatus.classList.contains("help")) unhelp(); });
  $("#syn").addEventListener("pointerleave", (e) => { if (e.pointerType === "mouse") unhelp(); });
  const touchy = () => IOS || !matchMedia("(hover:hover) and (pointer:fine)").matches;
  let helpT = 0;
  const tapHelp = (text) => { if (!text || !touchy()) return; status(text, "help"); clearTimeout(helpT); helpT = setTimeout(unhelp, 3500); };

  // ---------- the face ----------
  $("#groove").innerHTML = GROOVES.map(([id, name]) => `<button type="button" data-groove="${id}" aria-pressed="false">${name}</button>`).join("");
  // white keys: one octave and the top C on a phone, two octaves and the top C on a laptop (data-hi only shows there)
  (() => {
    const LET = { 0: "A", 2: "S", 4: "D", 5: "F", 7: "G", 9: "H", 11: "J", 12: "K" }, W = [0, 2, 4, 5, 7, 9, 11, 12, 14, 16, 17, 19, 21, 23, 24];
    const B = [[1, 1], [3, 2], [6, 4], [8, 5], [10, 6], [13, 8], [15, 9], [18, 11], [20, 12], [22, 13]];
    $("#keys").innerHTML = W.map((st) => `<button type="button" class="wk" data-key="${st}"${st > 12 ? " data-hi" : ""} tabindex="-1">${st === 0 ? '<span class="c" data-oct></span>' : LET[st] ? `<span class="lt">${LET[st]}</span>` : ""}</button>`).join("")
      + B.map(([st, at]) => `<button type="button" class="bk" data-key="${st}"${st > 12 ? " data-hi" : ""} tabindex="-1" style="--at:${at}"></button>`).join("");
  })();
  function chordsView() {
    const steps = [...new Set(S.prog)];
    $("#chords").style.setProperty("--n", steps.length);
    $("#chords").innerHTML = steps.map((st) => `<button type="button" class="chord" data-chord="${st}" aria-pressed="false">${CHORDS[st][0]}</button>`).join("");
  }
  chordsView();

  // ---------- knobs ----------
  const pt = (deg, r) => { const a = (deg * Math.PI) / 180; return [50 + r * Math.sin(a), 50 - r * Math.cos(a)]; };
  const arc = (f0, f1, r = 43) => {
    const a = -135 + 270 * f0, b = -135 + 270 * f1; if (b - a < 0.6) return "";
    const [x0, y0] = pt(a, r), [x1, y1] = pt(b, r);
    return `M${x0.toFixed(2)} ${y0.toFixed(2)}A${r} ${r} 0 ${b - a > 180 ? 1 : 0} 1 ${x1.toFixed(2)} ${y1.toFixed(2)}`;
  };
  const knobs = {};
  for (const el of root.querySelectorAll(".knob")) {
    const k = el.dataset.k, sp = KN[k];
    el.innerHTML = `<div class="dial" role="slider" tabindex="0" aria-label="${sp.long ?? sp.name}" aria-valuemin="0" aria-valuemax="1000"><svg viewBox="0 0 100 100" aria-hidden="true"><path class="trk" d="${arc(0, 1)}"/><path class="arcv"/><circle class="shd" cx="53.5" cy="53.5" r="31"/><circle class="cap" cx="50" cy="50" r="31"/><line class="base" x1="50" y1="2" x2="50" y2="13"/><line class="ptr" x1="50" y1="50" x2="50" y2="25"/></svg><span class="bubble"></span></div><span class="kname">${sp.name}</span><span class="kval"></span>`;
    knobs[k] = { el, dial: el.querySelector(".dial"), arc: el.querySelector(".arcv"), ptr: el.querySelector(".ptr"), base: el.querySelector(".base"), val: el.querySelector(".kval"), sub: el.querySelector(".ksub"), bubble: el.querySelector(".bubble") };
    wireKnob(k);
  }
  const valOf = (k) => (k === "height" ? S.height : P[k]);
  const posOf = (k, v = valOf(k)) => clamp(KN[k].map.from(v), 0, 1000);
  function knobView(k) {
    const kn = knobs[k], sp = KN[k], v = valOf(k), x = posOf(k) / 1000, deg = -135 + 270 * x;
    kn.arc.setAttribute("d", arc(0, x));
    kn.ptr.setAttribute("transform", `rotate(${deg.toFixed(1)} 50 50)`);
    const b = S.base[k] !== undefined ? -135 + (270 * posOf(k, S.base[k])) / 1000 : null;
    kn.base.style.display = b === null ? "none" : "";
    if (b !== null) kn.base.setAttribute("transform", `rotate(${b.toFixed(1)} 50 50)`);
    kn.val.textContent = sp.text(v); kn.bubble.textContent = sp.text(v);
    if (kn.sub) kn.sub.textContent = sp.sub(v);
    kn.dial.setAttribute("aria-valuenow", String(Math.round(posOf(k)))); kn.dial.setAttribute("aria-valuetext", `${sp.text(v)}${sp.sub ? `, ${sp.sub(v)}` : ""}`);
    kn.el.classList.toggle("auto", k === "height" && performance.now() < S.auto);
  }
  let roT = 0;
  function readout(k) {
    const sp = KN[k], v = valOf(k);
    elRead.querySelector("small").textContent = sp.long ?? sp.name; elRead.querySelector("b").textContent = sp.text(v);
    elRead.querySelector("span").textContent = sp.sub ? sp.sub(v) : "";
    elRead.classList.add("on"); clearTimeout(roT);
  }
  const readoutOff = () => { clearTimeout(roT); roT = setTimeout(() => elRead.classList.remove("on"), 1300); };
  function turn(k, pos) {
    const v = KN[k].map.to(clamp(pos, 0, 1000));
    if (v === valOf(k)) return;
    if (k === "height") tip(v > valOf(k) ? 1 : -1);
    set(k, v); S.preset = ""; presetView(); knobView(k); readout(k); dirty = true;
  }
  /** Height from outside the face (the page's pictures): as a hand on the knob, also while something plays */
  function setHeight(v) {
    v = clamp(+v, H_MIN, H_MAX);
    if (v === v) { turn("height", posOf("height", v)); readoutOff(); }
  }
  function wireKnob(k) {
    let drag = null, lastTap = -Infinity;                    // the page's clock starts at 0: a first press right after it opened is no second tap
    queueMicrotask(() => {
      const d = knobs[k].dial;
      d.addEventListener("pointerdown", (e) => {
        e.preventDefault(); if (e.pointerType === "mouse") d.focus({ preventScroll: true }); d.setPointerCapture(e.pointerId);
        const now = performance.now();
        if (now - lastTap < 320 && S.base[k] !== undefined) { turn(k, posOf(k, S.base[k])); lastTap = -Infinity; drag = null; readoutOff(); return; }
        lastTap = now;
        drag = { x: e.clientX, y: e.clientY, pos: posOf(k), px: (e.pointerType === "mouse" ? 260 : 190) * (KN[k].map.steps ? 0.5 : 1), moved: false, phase: P.phase };
        tell({ t: "grab", k });
        knobs[k].el.classList.add("turning"); readout(k); clearTimeout(helpT); if (KN[k].help) status(KN[k].help, "help");
      });
      d.addEventListener("pointermove", (e) => {
        if (!drag) return;
        if (letUp(e)) { end(e); return; }
        const dd = e.clientX - drag.x - (e.clientY - drag.y);
        if (Math.abs(dd) > 3) { drag.moved = true; lastTap = -Infinity; }
        turn(k, drag.pos + (dd * 1000) / drag.px * (e.shiftKey ? 0.15 : 1));
      });
      const end = (e) => {
        if (!drag) return;
        const was = drag; drag = null; knobs[k].el.classList.remove("turning"); readoutOff(); tell({ t: "drop", k });
        if (e.pointerType !== "mouse" && KN[k].help) { clearTimeout(helpT); helpT = setTimeout(unhelp, 4000); }
      };
      for (const type of ["pointerup", "pointercancel", "lostpointercapture"]) d.addEventListener(type, end);
      onHide(end);
      d.addEventListener("keydown", (e) => {
        const big = KN[k].map.steps ? 1000 / (KN[k].map.steps - 1) : 100, step = { ArrowUp: 1, ArrowRight: 1, ArrowDown: -1, ArrowLeft: -1, PageUp: 10, PageDown: -10 }[e.key];
        if (step !== undefined) { e.preventDefault(); turn(k, posOf(k) + (KN[k].map.steps ? Math.sign(step) * big : step * 10)); readoutOff(); }
        else if (e.key === "Home" || e.key === "End") { e.preventDefault(); turn(k, e.key === "Home" ? 0 : 1000); readoutOff(); }
      });
    });
  }

  // ---------- settings ----------
  const post = (m) => { if (node) node.port.postMessage(m); };
  function set(k, v) {
    P[k] = v;
    if (k === "height") S.height = v;
    if (NATIVE) tell({ t: "set", k, v });
    else if (SOUND.includes(k)) post({ t: "set", k, v }); else if (FX.includes(k)) room(k);
  }
  const cap = () => (P.voices <= 16 ? 8 : P.voices <= 32 ? 4 : 2);
  function presetView() {
    const pr = byId(S.last);
    $("#pTitle").textContent = pr ? pr.name : "No preset";
    $("#pMod").hidden = !(pr && !S.preset);
    $("#zN").textContent = String(P.voices);
    $("#zCap").textContent = `${cap()} notes`;
  }
  const label = (arr, id) => arr.find((x) => x[0] === id)[1];
  function grooveView() {
    for (const b of root.querySelectorAll("[data-groove]")) b.setAttribute("aria-pressed", String(b.dataset.groove === S.groove));
    const on = S.groove === "arp", straight = S.arp.rhythm === "straight";
    $("#arp").hidden = !on;
    $("#aOrder span").textContent = label(ORDERS, S.arp.order);
    $("#aRhythm span").textContent = label(RHYTHMS, S.arp.rhythm);
    $("#aRate span").textContent = straight ? S.arp.rate : "16ths";
    $("#aOct span").textContent = String(S.arp.oct);
    $("#aOrder").disabled = $("#aRhythm").disabled = $("#aOct").disabled = !on;
    $("#aRate").disabled = !on || !straight;
    tell({ t: "groove", groove: S.groove, order: S.arp.order, rhythm: S.arp.rhythm, rate: S.arp.rate, oct: S.arp.oct, up: S.up });
    dirty = true;
  }
  function allKnobs() { for (const k of Object.keys(knobs)) knobView(k); }
  function preset(id, start = true) {
    const pr = byId(id); if (!pr) return;
    const p = pr.p, by = 12 * S.shift, kept = by && S.hold && S.groove === p.groove ? [...S.held] : [];
    if (by) { allOff(); toOctave(0); }                    // a preset loads as it was made: the octave switch goes back
    S.preset = id; S.last = id;
    for (const k of [...SOUND, ...FX]) set(k, p[k]);
    S.base = Object.fromEntries(Object.keys(KN).map((k) => [k, p[k]]));
    if (S.groove !== p.groove) { allOff(); S.arpI = 0; }
    S.groove = p.groove; S.arp = { ...p.arp }; S.up = p.up;
    presetView(); grooveView(); allKnobs(); dirty = true;
    for (const [k, { midi, v }] of kept) on(String(k).replace(/\d+$/, midi - by), midi - by, v);      // and what Hold keeps comes along
    status(pr.say, S.ready ? "ok" : "", true);
    tell({ t: "preset", id });
    if (NATIVE) return;                                   // a host decides when something plays
    if (S.playing) restart(); else if (start && !S.held.size) play();
  }
  function step(d) {
    const all = list(), i = all.findIndex((x) => x.id === (S.preset || S.last));
    preset(all[(i < 0 ? 0 : i + d + all.length) % all.length].id);
  }

  // ---------- the sound: made on the first tap ----------
  async function load() {
    const table = await (await fetch(`${BASE}zeros.json`)).json();
    const floats = (b64) => new Float32Array(Uint8Array.from(atob(b64), (c) => c.charCodeAt(0)).buffer);
    zeros = { zeta: floats(table.zetaZeros), l4: floats(table.l4Zeros) };
  }
  async function addWorklet() {
    try { await ctx.audioWorklet.addModule(`${BASE}riemann-synth-worklet.js`); return; } catch { /* a preview may refuse the address: try the code itself */ }
    const code = await (await fetch(`${BASE}riemann-synth-worklet.js`)).text();
    try { await ctx.audioWorklet.addModule(URL.createObjectURL(new Blob([code], { type: "text/javascript" }))); return; } catch { /* and then as a data address */ }
    await ctx.audioWorklet.addModule(`data:text/javascript;base64,${btoa(unescape(encodeURIComponent(code)))}`);
  }
  // reverb and echo behind the synth, and the tap for the WAV after them: as riemann-synth.js, with the echo's time free
  /** a plain hall: decaying noise, a different one for each ear, without its bottom and its top */
  function hallSound(seconds, ac = ctx, rnd = Math.random) {
    const sr = ac.sampleRate, n = Math.round(seconds * sr), pre = Math.round(0.012 * sr), buf = ac.createBuffer(2, n + pre, sr);
    const top = 1 - Math.exp((-2 * Math.PI * 5000) / sr), bottom = 1 - Math.exp((-2 * Math.PI * 250) / sr);
    for (let c = 0; c < 2; c++) {
      const d = buf.getChannelData(c); let lo = 0, sub = 0;
      for (let i = 0; i < n; i++) { const x = (rnd() * 2 - 1) * Math.exp((-6.9 * i) / n); lo += top * (x - lo); sub += bottom * (lo - sub); d[pre + i] = lo - sub; }
    }
    return buf;
  }
  /** one repeat at the logarithm of every prime power n, as loud as ln p / n; 4k+1 answers left, 4k+3 right */
  function echoSound(et, ac = ctx) {
    const sr = ac.sampleRate, TOP = 60000, tau = tauE(et), n = Math.ceil(tau * Math.log(TOP) * sr) + 2, buf = ac.createBuffer(2, n, sr);
    const L = buf.getChannelData(0), R = buf.getChannelData(1), sieve = new Uint8Array(TOP + 1).fill(1);
    for (let i = 2; i * i <= TOP; i++) if (sieve[i]) for (let j = i * i; j <= TOP; j += i) sieve[j] = 0;
    for (let p = 2; p <= TOP; p++) if (sieve[p]) for (let q = p; q <= TOP; q *= p) {
      const w = Math.log(p) / q, chi = q % 2 === 0 ? 0 : q % 4 === 1 ? 1 : -1, at = tau * Math.log(q) * sr, i = Math.floor(at), f = at - i;
      L[i] += (w * (1 + chi) / 2) * (1 - f); L[i + 1] += (w * (1 + chi) / 2) * f; R[i] += (w * (1 - chi) / 2) * (1 - f); R[i + 1] += (w * (1 - chi) / 2) * f;
    }
    return buf;
  }
  /** behind the synth: the echo, the hall (the echoes ring in it too), then the tap with its soft ceiling */
  function wire(ac, from, p, rnd) {
    const sum = ac.createGain(), tap = new AudioWorkletNode(ac, "riemann-tap", { numberOfInputs: 1, numberOfOutputs: 1, outputChannelCount: [2], channelCount: 2, channelCountMode: "explicit" });
    const room = { echo: ac.createConvolver(), echoLevel: ac.createGain(), hall: ac.createConvolver(), hallLevel: ac.createGain(), tap };
    room.echo.normalize = false; room.echo.buffer = echoSound(p.etime, ac); room.hall.buffer = hallSound(hall(p.size), ac, rnd);
    from.connect(sum);
    from.connect(room.echo); room.echo.connect(room.echoLevel); room.echoLevel.connect(sum);
    from.connect(room.hall); room.echoLevel.connect(room.hall); room.hall.connect(room.hallLevel); room.hallLevel.connect(sum);
    sum.connect(tap); tap.connect(ac.destination);
    room.echoLevel.gain.value = ECHO * p.echo; room.hallLevel.gain.value = HALL * p.reverb;
    return room;
  }
  function room(k) {
    if (!fx) return;
    if (k === "echo") fx.echoLevel.gain.setTargetAtTime(ECHO * P.echo, ctx.currentTime, 0.03);
    else if (k === "reverb") fx.hallLevel.gain.setTargetAtTime(HALL * P.reverb, ctx.currentTime, 0.03);
    else if (k === "size") { clearTimeout(sizing); sizing = setTimeout(() => { fx.hall.buffer = hallSound(hall(P.size)); }, 150); }
    else { clearTimeout(echoing); echoing = setTimeout(() => { fx.echo.buffer = echoSound(P.etime); }, 120); }
  }
  async function boot() {
    if (S.ready) return true;
    if (S.booting) return S.booting;
    if (NATIVE) { S.ready = true; return true; }
    const AC = window.AudioContext || window.webkitAudioContext;
    if (!window.AudioWorkletNode || !AC) { status("This browser can't run the synth. A current Chrome, Safari or Firefox can.", "bad"); return false; }
    // an iPhone in silent mode mutes a web page's sound unless the page says it is playing media
    try { if (navigator.audioSession) navigator.audioSession.type = "playback"; } catch { /* an older Safari: the hint after Play says what to do */ }
    ctx = ctx || new AC({ latencyHint: "interactive" });
    ctx.resume();
    S.booting = (async () => {
      try {
        if (!zeros) await load();
        await addWorklet();
        const params = Object.fromEntries(SOUND.map((k) => [k, k === "height" ? S.height : P[k]]));
        node = new AudioWorkletNode(ctx, "riemann-synth", { numberOfInputs: 0, numberOfOutputs: 1, outputChannelCount: [2], processorOptions: { zeta: zeros.zeta, l4: zeros.l4, params } });
        node.port.onmessage = (e) => heard(e.data);
        fx = wire(ctx, node, P);
        fx.tap.port.onmessage = (e) => heard(e.data);
        S.ready = true;
        if (direct()) for (const [id, n] of S.held) post({ t: "on", id, f: hz(n.midi), v: n.v });
        const pr = byId(S.preset); if (pr) status(pr.say, "ok", true);
        return true;
      } catch {
        S.booting = null;
        status("The sound didn't load. Check the connection and tap Play again.", "bad");
        return false;
      }
    })();
    return S.booting;
  }
  function heard(m) {
    if (m.t === "state") { S.notes = m.notes; }
    else if (m.t === "tap") {
      S.ring.push([m.l, m.r]); S.ringLen += m.l.length;
      while (S.ringLen - S.ring[0][0].length >= 30 * ctx.sampleRate) S.ringLen -= S.ring.shift()[0].length;
      const s = S.ringLen / ctx.sampleRate;
      $("#wavRing").setAttribute("stroke-dasharray", `${((100 * s) / 30).toFixed(1)} 100`);
    }
  }
  // The picture runs on the page's clock; a note lined up on the sound's clock is converted to when it is heard. The
  // browser says when one of its samples reaches the speaker (getOutputTimestamp): without it a phone or Bluetooth
  // headphones would show a note 40 to 200 ms before it sounds. A note without a time starts in the next render.
  const nowA = () => performance.now() / 1000;
  function toPage(at) {
    if (!ctx) return nowA();
    if (at === undefined) at = ctx.currentTime;
    const o = ctx.getOutputTimestamp?.(), lag = o ? ctx.currentTime - o.contextTime : -1, now = nowA();
    if (o && o.contextTime > 0 && lag >= 0 && lag < 1 && Math.abs(o.performanceTime / 1000 - now) < 1) return o.performanceTime / 1000 + (at - o.contextTime);
    return now + (at - ctx.currentTime) + (ctx.outputLatency || 0) + (ctx.baseLatency || 0);
  }
  function onset(midi, at, len, t = toPage(at)) {
    let i = S.onsets.length; while (i > 0 && S.onsets[i - 1].at > t) i--;
    S.onsets.splice(i, 0, { midi, at: t });
    if (len) S.lit.push({ midi, on: t, off: t + len });
  }

  // ---------- notes by hand: held straight away, or handed to the groove ----------
  const direct = () => S.groove === "held" || S.groove === "one";
  const uninvite = () => $("#play").classList.remove("invite");      // Play's pulse: until something sounds (the plugin's window: windowUp)
  const KEY = 0.8;                                        // what a key on the face sends: a groove played from keys this hard sounds as before
  function on(id, midi, v = KEY) {
    if (S.hold && S.held.has(id)) { off(id, true); return; }
    S.held.set(id, { midi, v });
    if (S.hold) S.latched.add(id);
    if (NATIVE) tell({ t: "on", id, midi, v });
    else if (direct()) { if (S.ready) post({ t: "on", id, f: hz(midi), v }); else boot(); onset(midi); }
    else if (!S.ready) boot().then((ok) => { if (ok && S.held.size) startHand(); });
    else if (!S.clock) startHand();
    else if (S.groove !== "arp" && !S.starting) {
      // the groove is already running: this note sounds now, then joins the groove
      const at = ctx.currentTime + 0.01, len = S.groove === "stabs" ? 0.2 : 0.18;
      post({ t: "on", id: `h${id}`, f: hz(midi), v, at }); post({ t: "off", id: `h${id}`, at: at + len }); onset(midi, at, len);
    }
    uninvite();
    keysView();
  }
  function off(id, force = false) {
    if (!S.held.has(id) || (S.latched.has(id) && !force)) return;
    S.held.delete(id); S.latched.delete(id);
    if (NATIVE) tell({ t: "off", id });
    else if (direct()) post({ t: "off", id });
    keysView();
  }
  function allOff() { S.held.clear(); S.latched.clear(); post({ t: "alloff" }); tell({ t: "alloff" }); keysView(); }
  function keysView() {
    const held = new Set([...S.held.values()].map((n) => n.midi));
    for (const b of root.querySelectorAll("[data-key]")) { const m = S.octave + +b.dataset.key; b.classList.toggle("on", held.has(m)); b.setAttribute("aria-label", noteName(m)); }
    for (const b of root.querySelectorAll("[data-chord]")) b.setAttribute("aria-pressed", String(chordHeld(+b.dataset.chord)));
    const lab = root.querySelector("[data-oct]"); if (lab) lab.textContent = noteName(S.octave);
  }
  const chordNotes = (st) => CHORDS[st][1].map((m) => m + 12 * (S.up + S.shift));   // a preset says in which octave its chords play (up), the octave switch moves them on
  // a chord button sounds what Play sounds for that chord in this groove: Play's stabs sit an octave higher (tick)
  const handChord = (st) => chordNotes(st).slice(0, direct() ? cap() : 4).map((m) => (S.groove === "stabs" ? m + 12 : m));
  const chordOn = (st) => { for (const m of handChord(st)) on(`c${st}:${m}`, m, 0.75); };
  const chordOff = (st, force) => { for (const id of [...S.held.keys()]) if (String(id).startsWith(`c${st}:`)) off(id, force); };   // a plugin's held list may carry anything as an id
  // held here, or (NATIVE) by the host's Chord 1 to 4 (S.down, a bit for each step)
  const chordHeld = (st) => !!(S.down >> st & 1) || handChord(st).every((m) => S.held.has(`c${st}:${m}`));

  // ---------- one scheduler for Play and the grooves: 48 ticks a bar at 124 ----------
  /** the arp's notes in the order asked for: from the chord's notes, sorted, over the octaves */
  function arpSeq(src) {
    const base = [], sorted = [...new Set(src)].sort((a, b) => a - b);
    for (let o = 0; o < S.arp.oct; o++) for (const m of sorted) base.push(m + 12 * o);
    const n = base.length, o = S.arp.order;
    if (n < 2) return base;
    if (o === "down") return [...base].reverse();
    if (o === "updown") return [...base, ...base.slice(1, -1).reverse()];
    if (o === "converge") { const out = []; for (let i = 0, j = n - 1; i <= j; i++, j--) { out.push(base[i]); if (i !== j) out.push(base[j]); } return out; }
    if (o === "diverge") { const m = Math.floor((n - 1) / 2), out = [base[m]]; for (let d = 1; out.length < n; d++) { if (m + d < n) out.push(base[m + d]); if (m - d >= 0) out.push(base[m - d]); } return out; }
    if (o === "pedal") { const top = base[n - 1], out = []; for (let i = 0; i < n - 1; i++) out.push(top, base[i]); return out; }
    return base;
  }
  function arpNext(src) {
    const seq = arpSeq(src);
    if (S.arp.order === "random") { let j = Math.floor(Math.random() * seq.length); if (seq.length > 1 && seq[j] === S.arpLast) j = (j + 1) % seq.length; S.arpLast = seq[j]; return seq[j]; }
    return seq[S.arpI++ % seq.length];
  }
  /** the held key an arp note comes from: that very note, else the nearest of its name below it (the arp adds octaves);
   *  the first pressed of two alike; -1 if there is none */
  function keyOf(keys, m) {
    let best = -1;
    for (let i = 0; i < keys.length; i++) {
      const k = keys[i][1].midi;
      if (k === m) return i;
      if (k < m && (m - k) % 12 === 0 && (best < 0 || k > keys[best][1].midi)) best = i;
    }
    return best;
  }
  /** what the groove plays at tick n from the notes src: hit(id, midi, seconds, loudness) for each note. By hand, src is
   *  what is held, in order, and a note is as loud as the groove's own loudness times its key's velocity against a key on
   *  the face's, at most 1; a chord button has no velocity of its own and plays as Play's chords do. */
  function tick(n, src, hand, playing, hit) {
    const pos = n % 48, g = S.groove, keys = hand ? [...S.held] : [];
    const byHand = (fixed, i) => { const [id, k] = keys[i] ?? []; return !k || id[0] === "c" ? fixed : Math.min(1, fixed * (k.v / KEY)); };
    if (g === "held") { if (playing && pos === 0) for (const m of src.slice(0, cap())) hit(`p${m}`, m, 48 * TK - 0.08); }
    else if (g === "stabs") { if (pos % 3 === 0 && STABS.includes(pos / 3)) (hand ? src : src.slice(0, 4).map((x) => x + 12)).slice(0, cap()).forEach((m, i) => hit(`p${m}`, m, 0.2, byHand(0.75, i))); }
    else if (g === "pulse") { if (pos % 6 === 0) src.slice(0, hand ? cap() : Math.min(4, cap())).forEach((m, i) => hit(`p${m}`, m, 0.18, byHand(0.75, i))); }
    else if (g === "arp") { if (fires(n)) { const m = arpNext(hand ? src : src.slice(0, 4)); hit(`a${n}`, m, arpStep() * 0.9, byHand(0.8, keyOf(keys, m))); } }
    else if (g === "one") { if (playing && n % (48 * 4) === 0) hit("p-one", 69 + 12 * (S.up + S.shift), 6.6, 1); }
  }
  function schedule() {
    const hand = S.held.size > 0 && !direct();
    if (!S.playing && !hand) { S.clock = false; clearInterval(S.timer); return; }
    while (S.lined.length && S.lined[0].at < ctx.currentTime - 0.05) S.lined.shift();
    while (S.next < ctx.currentTime + 0.2) {
      const n = S.n, at = S.next;
      S.lined.push({ n, at, arpI: S.arpI, arpLast: S.arpLast });
      const src = hand ? [...S.held.values()].map((x) => x.midi) : chordNotes(S.prog[Math.floor(n / 48) % S.prog.length]);
      tick(n, src, hand, S.playing, (id, m, len, v = 0.75) => { post({ t: "on", id, f: hz(m), v, at }); post({ t: "off", id, at: at + len }); onset(m, at, len); S.hits++; });
      S.n++; S.next += TK;
    }
    const now = S.prog[Math.floor(Math.max(0, S.n - 6) / 48) % S.prog.length];
    for (const b of root.querySelectorAll("[data-chord]")) b.classList.toggle("now", S.playing && !hand && S.groove !== "one" && +b.dataset.chord === now);
  }
  /** would the groove play at tick n? */
  function fires(n) {
    const pos = n % 48, g = S.groove;
    if (g === "stabs") return pos % 3 === 0 && STABS.includes(pos / 3);
    if (g === "pulse") return pos % 6 === 0;
    if (g === "arp") return S.arp.rhythm === "straight" ? n % RATES.find((r) => r[0] === S.arp.rate)[1] === 0 : pos % 3 === 0 && RHY[S.arp.rhythm].has(pos / 3);
    return pos === 0;
  }
  function startClock(from = 0) {
    if (S.clock || !ctx) return;
    S.clock = true; S.n = from; S.arpI = 0; S.next = ctx.currentTime + 0.03; S.lined = [];
    clearInterval(S.timer); schedule(); S.timer = setInterval(schedule, 40);
  }
  // played by hand with Play off: the groove starts on its first hit, so even a short tap sounds; a chord's notes go in together
  function startHand() {
    if (S.starting) return;
    S.starting = true;
    queueMicrotask(() => { S.starting = false; if (!S.held.size || S.clock) return; let k = 0; while (k < 48 && !fires(k)) k++; startClock(k % 48); });
  }
  // NATIVE: pressed, Play plays, the host running or not; the host stops it and it waits to go on with the host, as it
  // does in a project that opens. The button stays lit and says so, the status line says what starts it.
  const WAITING = "Play is on: it starts with your DAW's play button.";
  function playView() {
    const waiting = S.playing && S.waits;
    $("#playLbl").textContent = waiting ? "Waiting" : S.playing ? "Stop" : "Play"; $("#play").setAttribute("aria-pressed", String(S.playing));
    if (S.playing) uninvite();
    if (!S.playing || waiting) for (const b of root.querySelectorAll("[data-chord]")) b.classList.remove("now");
    if (waiting && said.text !== WAITING) status(WAITING, "ok", true);
    else if (!waiting && said.text === WAITING) status(sayPreset(), "ok", true);
  }
  const sayPreset = () => byId(S.preset)?.say ?? "Play a note, or press Play.";
  // NATIVE: what an opened window says until something in it is touched (a tester, Dec 2026, had not seen that the
  // synth plays the notes of his clips)
  const FIRST = "Play your own notes from a clip or a keyboard, or press Play for chords.";
  const FIRST_APP = "Play the keys, or press Play for chords.";      // the app of its own on an iPad or iPhone: no host, no clips
  let touched = false;
  if (NATIVE) for (const type of ["pointerdown", "keydown"]) window.addEventListener(type, () => { touched = true; if (said.text === FIRST || said.text === FIRST_APP) status(sayPreset(), "ok", true); }, true);
  async function play() {
    if (NATIVE) { S.playing = true; S.waits = false; tell({ t: "play" }); playView(); return; }
    const lbl = $("#playLbl");
    lbl.textContent = "…"; uninvite();
    if (!(await boot())) { lbl.textContent = "Play"; return; }
    S.playing = true; S.clock = false; startClock();
    lbl.textContent = "Stop"; $("#play").setAttribute("aria-pressed", "true");
    if (!navigator.audioSession && (/iPhone|iPad/.test(navigator.userAgent) || (/Mac/.test(navigator.userAgent) && navigator.maxTouchPoints > 1))) status("No sound? Silent mode on an iPhone or iPad silences web pages too.", "ok");
  }
  function restart() { if (NATIVE) return; post({ t: "flush" }); S.onsets = []; S.lit = []; S.clock = false; startClock(); }
  /** the octave switch moved: what the groove had lined up and holds is let go, and the steps not yet heard are lined
   *  up again, in the new octave (the plugin lines up nothing ahead: dsp/player.h, moveTo) */
  function relineUp() {
    if (NATIVE) return;
    post({ t: "flush" });
    const t = nowA(); S.onsets = S.onsets.filter((o) => o.at <= t); S.lit = [];
    if (!S.clock || !ctx) return;
    const back = S.lined.find((x) => x.at > ctx.currentTime);
    if (back) Object.assign(S, { n: back.n, next: back.at, arpI: back.arpI, arpLast: back.arpLast });
    S.lined = []; schedule();
  }
  function stop() {
    S.playing = false; post({ t: "flush" }); tell({ t: "stop" }); S.onsets = []; S.lit = [];
    playView();
  }

  // ---------- pointers: keys sound while a finger is on them and follow it; chords hold while pressed ----------
  const fingers = new Map(), syn = $("#syn");
  const keyAt = (e) => { const el = document.elementFromPoint(e.clientX, e.clientY); return el && el.closest ? el.closest("[data-key]") : null; };
  const pressChord = (finger, st) => {
    boot();
    if (S.hold) { const was = chordHeld(st); allOff(); if (!was) chordOn(st); }
    else { fingers.set(finger, `chord${st}`); chordOn(st); }
  };
  syn.addEventListener("pointerdown", (e) => {
    const key = e.target.closest("[data-key]"), chord = e.target.closest("[data-chord]");
    if (key) { e.preventDefault(); boot(); const m = S.octave + +key.dataset.key, id = `k${m}`; fingers.set(e.pointerId, id); on(id, m); }
    else if (chord) { e.preventDefault(); pressChord(e.pointerId, +chord.dataset.chord); }
  });
  syn.addEventListener("pointermove", (e) => {
    const id = fingers.get(e.pointerId);
    if (id && letUp(e)) { lift(e); return; }
    if (!id || !id.startsWith("k") || S.hold) return;
    const key = keyAt(e), next = key ? `k${S.octave + +key.dataset.key}` : null;
    if (next && next !== id) { off(id); fingers.set(e.pointerId, next); on(next, S.octave + +key.dataset.key); }
  });
  const lift = (e) => {
    const id = fingers.get(e.pointerId);
    // a phone lets sound start only when a finger lifts, and the first touch is often over before the sound has loaded:
    // that touch then plays once, briefly, by itself
    const asleep = !!ctx && e.type === "pointerup" && (ctx.state !== "running" || !S.ready);
    if (ctx && ctx.state !== "running" && e.type === "pointerup") ctx.resume();
    if (!id) return;
    fingers.delete(e.pointerId);
    const chord = id.startsWith("chord") ? +id.slice(5) : -1, midi = chord < 0 ? +id.slice(1) : 0;
    if (chord >= 0) chordOff(chord); else off(id);
    if (asleep && !S.hold) boot().then((ok) => {
      if (!ok) return;
      if (chord >= 0) { chordOn(chord); setTimeout(() => { if (!fingers.size) chordOff(chord); }, 1500); }
      else { on(id, midi); setTimeout(() => { if (![...fingers.values()].includes(id)) off(id); }, 1200); }
    });
  };
  window.addEventListener("pointerup", lift); window.addEventListener("pointercancel", lift);
  // a chord button with the keyboard on it: Enter or Space is a finger too
  const presses = (e) => e.key === "Enter" || e.key === " ";
  syn.addEventListener("keydown", (e) => {
    const chord = e.target.closest("[data-chord]"); if (!chord || !presses(e)) return;
    e.preventDefault(); if (!e.repeat && !fingers.has("typed")) pressChord("typed", +chord.dataset.chord);
  });
  window.addEventListener("keyup", (e) => { if (presses(e)) lift({ pointerId: "typed", type: "pointerup" }); });
  for (const type of ["touchend", "click"]) window.addEventListener(type, () => { if (ctx && ctx.state !== "running") ctx.resume(); }, { passive: true });
  syn.addEventListener("contextmenu", (e) => { if (e.target.closest("[data-key], [data-chord], .dial")) e.preventDefault(); });

  // the computer's keys: A to K white, W E T Y U black, Z and X the octave
  const TYPED = { a: 0, w: 1, s: 2, e: 3, d: 4, f: 5, t: 6, g: 7, y: 8, h: 9, u: 10, j: 11, k: 12 };
  // Not in the plugin: a host has its own computer keyboard, and typed keys there would also reach the host.
  // A typed note is remembered by the key that started it, so the key coming up ends it whatever else was pressed since.
  const typed = new Map();
  if (!NATIVE) window.addEventListener("keydown", (e) => {
    if (e.repeat || e.metaKey || e.ctrlKey || e.altKey || /INPUT|TEXTAREA|SELECT/.test(document.activeElement?.tagName ?? "")) return;
    const c = e.key.toLowerCase();
    if (c === "z" || c === "x") { octave(c === "z" ? -1 : 1); return; }
    const s = TYPED[c]; if (s === undefined || typed.has(e.code)) return;
    const id = `k${S.octave + s}`; typed.set(e.code, id);
    boot(); on(id, S.octave + s);
  });
  window.addEventListener("keyup", (e) => { const id = typed.get(e.code); if (id) { typed.delete(e.code); off(id); } });
  // A window that loses the keyboard or goes out of sight: every note held by hand ends there, unless Hold keeps it.
  const letGo = () => { typed.clear(); fingers.clear(); if (!S.hold) for (const id of [...S.held.keys()]) off(id); };
  window.addEventListener("blur", letGo);
  onHide(letGo);
  if (NATIVE) {
    // The plugin's window is no browser tab: no page menu, no zoom, no reload, and a clicked button doesn't keep the
    // keyboard. WebView2 also saves, prints, finds, opens files, downloads, history and a text cursor (F7) by its own keys,
    // and passes the host none; a Mac's web view gives the host what the page leaves, so Cmd and the F keys are never taken.
    const MAC = /Mac/.test(navigator.userAgent), CTRL = [..."rpfg+-=0", ...(MAC ? "" : "sojhu")];
    window.addEventListener("contextmenu", (e) => e.preventDefault());
    window.addEventListener("wheel", (e) => { if (e.ctrlKey || e.metaKey) e.preventDefault(); }, { passive: false });
    window.addEventListener("keydown", (e) => {
      const k = e.key.toLowerCase();
      if ((e.ctrlKey && !e.altKey && !e.metaKey && CTRL.includes(k)) || (!MAC && (["f3", "f5", "f7"].includes(k) || (e.altKey && ["arrowleft", "arrowright"].includes(k))))) e.preventDefault();
    });
    window.addEventListener("click", (e) => { if (e.detail > 0 && document.activeElement instanceof HTMLElement && document.activeElement !== document.body) document.activeElement.blur(); });
  }
  // The octave switch: − and + move everything the synth plays by whole octaves (S.shift, −3 to +2, the keys from C1 to
  // C6): the keys, the chord buttons, Play's chords and One A's note (chordNotes, tick), and MIDI (played; in the plugin
  // the host's notes, Processor.cpp). A preset puts it back to 0. What sounds is let go, as the keys' octave
  // always did (Hold keeps what it holds), and Play carries on in the new octave from its next step. At either end a
  // button does nothing more.
  const OCTAVES = { "-3": "Three octaves down", "-2": "Two octaves down", "-1": "One octave down", 0: "Back to the normal octave", 1: "One octave up", 2: "Two octaves up" };
  function octave(d) {
    const next = S.shift + d; if (next < -3 || next > 2) return;
    toOctave(next);
    status(`${OCTAVES[next]}: keys, chords and MIDI.`, S.ready ? "ok" : "");
  }
  function toOctave(n) {
    if (!S.hold) allOff();
    S.shift = n; keysView(); relineUp();
    tell({ t: "set", k: "shift", v: n });
  }
  const cycle = (arr, cur) => arr[(arr.findIndex((x) => x[0] === cur) + 1) % arr.length][0];
  /** a tab shows its panel (IOS: one panel can belong to two tabs, and the face's rules read the tab from the root) */
  function showTab(tab) {
    S.tab = tab;
    for (const t of root.querySelectorAll("[data-tab]")) t.setAttribute("aria-selected", String(t.dataset.tab === tab));
    for (const p of root.querySelectorAll("[data-panel]")) p.classList.toggle("on", p.dataset.panel.split(" ").includes(tab));
    if (IOS) { root.dataset.tab = tab; resize(); }
    dirty = true;
  }

  syn.addEventListener("click", (e) => {
    if (ctx && ctx.state !== "running") ctx.resume();
    const b = e.target.closest("button"); if (!b || b.matches("[data-key], [data-chord]")) return;
    if (b.dataset.groove) {
      if (b.dataset.groove !== S.groove) { allOff(); S.groove = b.dataset.groove; S.arpI = 0; S.preset = ""; presetView(); grooveView(); if (S.playing) restart(); }
      tapHelp(b.dataset.help); return;
    }
    if (b.dataset.tab) { showTab(b.dataset.tab); return; }
    switch (b.id.slice(3)) {
      case "play": if (S.playing) stop(); else play(); break;
      case "change": {
        let next = S.prog; while (next.join() === S.prog.join()) next = PROGRESSIONS[Math.floor(Math.random() * PROGRESSIONS.length)];
        for (const id of [...S.held.keys()]) if (id[0] === "c") off(id, true);
        S.prog = next; chordsView(); keysView(); tell({ t: "prog", steps: next });
        break;
      }
      case "zeros": { allOff(); set("voices", { 16: 32, 32: 64, 64: 16 }[P.voices] ?? 16); S.preset = ""; presetView(); knobView("height"); dirty = true; tapHelp($(".zk").dataset.help); break; }
      case "aOrder": S.arp.order = cycle(ORDERS, S.arp.order); S.arpI = 0; S.preset = ""; presetView(); grooveView(); tapHelp(b.dataset.help); break;
      case "aRhythm": S.arp.rhythm = cycle(RHYTHMS, S.arp.rhythm); S.preset = ""; presetView(); grooveView(); tapHelp(b.dataset.help); break;
      case "aRate": S.arp.rate = cycle(RATES, S.arp.rate); S.preset = ""; presetView(); grooveView(); tapHelp(b.dataset.help); break;
      case "aOct": S.arp.oct = (S.arp.oct % 3) + 1; S.preset = ""; presetView(); grooveView(); tapHelp(b.dataset.help); break;
      case "hold": S.hold = !S.hold; if (!S.hold) allOff(); b.setAttribute("aria-pressed", String(S.hold)); tell({ t: "hold", on: S.hold }); tapHelp(b.dataset.help); break;
      case "octDn": case "octUp": octave(b.id === "rs-octUp" ? 1 : -1); break;
      case "midi": midi(b); break;
      case "wav": download(); break;
      case "prev": case "next": step(b.id === "rs-next" ? 1 : -1); break;
      case "pname": openList(); break;
      case "why": { const on = b.getAttribute("aria-pressed") !== "true"; b.setAttribute("aria-pressed", String(on)); $("#explain").hidden = !on; S.explain = on; dirty = true; break; }
    }
  });

  // ---------- a MIDI keyboard: notes, and the modulation wheel on Height ----------
  async function midi(button) {
    if (!navigator.requestMIDIAccess) { status("This browser has no MIDI. Chrome, Edge and Firefox do.", "bad"); return; }
    boot();
    try {
      const access = await navigator.requestMIDIAccess();
      const wireMidi = () => { let n = 0; for (const input of access.inputs.values()) { input.onmidimessage = played; n++; } button.setAttribute("aria-pressed", String(n > 0)); status(n === 1 ? "Listening to 1 MIDI input. The modulation wheel moves Height." : n ? fill("Listening to {n} MIDI inputs. The modulation wheel moves Height.", n) : "No MIDI keyboard found. Plug one in; it's picked up by itself.", n ? "ok" : ""); };
      access.onstatechange = wireMidi; wireMidi();
    } catch { status("MIDI was not allowed.", "bad"); }
  }
  function played({ data }) {
    const [st, a, b] = data, kind = st & 0xf0, btn = $("#midi");
    btn.classList.add("hit"); setTimeout(() => btn.classList.remove("hit"), 90);
    // the octave switch moves the note, which keeps its key's name: its note-off ends it wherever the switch is by then.
    // A note the switch takes past MIDI's range (0 to 127) is not played (as in the plugin, Processor.cpp).
    if (kind === 0x90 && b > 0) { const m = a + 12 * S.shift; if (m >= 0 && m <= 127) on(`m${a}`, m, b / 127); }
    else if (kind === 0x80 || (kind === 0x90 && b === 0)) off(`m${a}`);
    else if (kind === 0xb0 && a === 1) { set("height", KN.height.map.to((b / 127) * 1000)); S.preset = ""; S.auto = performance.now() + 900; presetView(); knobView("height"); dirty = true; }
  }

  // ---------- the last 30 seconds as a WAV ----------
  function wav() {
    const n = S.ringLen, sr = ctx ? ctx.sampleRate : 48000, bytes = new DataView(new ArrayBuffer(44 + n * 4));
    const text = (at, s) => { for (let i = 0; i < s.length; i++) bytes.setUint8(at + i, s.charCodeAt(i)); };
    text(0, "RIFF"); bytes.setUint32(4, 36 + n * 4, true); text(8, "WAVEfmt "); bytes.setUint32(16, 16, true); bytes.setUint16(20, 1, true); bytes.setUint16(22, 2, true);
    bytes.setUint32(24, sr, true); bytes.setUint32(28, sr * 4, true); bytes.setUint16(32, 4, true); bytes.setUint16(34, 16, true); text(36, "data"); bytes.setUint32(40, n * 4, true);
    let at = 44;
    for (const [l, r] of S.ring) for (let i = 0; i < l.length; i++) { bytes.setInt16(at, Math.round(clamp(l[i], -1, 1) * 32767), true); bytes.setInt16(at + 2, Math.round(clamp(r[i], -1, 1) * 32767), true); at += 4; }
    return new Uint8Array(bytes.buffer);
  }
  function download() {
    if (!S.ringLen) { status("Nothing played yet. Play something first.", S.ready ? "ok" : ""); return; }
    // the claude.ai preview can't hand over a WAV; brumm.club can
    if (window.claude) { status(`On brumm.club this saves the last ${(S.ringLen / ctx.sampleRate).toFixed(1)} seconds as a stereo WAV. This preview can't hand over the file.`, "ok"); return; }
    const a = document.createElement("a");
    a.href = URL.createObjectURL(new Blob([wav()], { type: "audio/wav" })); a.download = "brumm-riemann-synth.wav";
    document.body.append(a); a.click(); a.remove(); setTimeout(() => URL.revokeObjectURL(a.href), 10000);
    status(fill("Saved {n} seconds, stereo, as brumm-riemann-synth.wav.", tenths(S.ringLen / ctx.sampleRate)), "ok");
  }

  // ---------- the preset list ----------
  const sheet = $("#sheet");
  function openList() {
    const body = $("#sheetBody"); body.textContent = "";
    for (const [cat, title] of CATS) {
      const items = list().filter((x) => x.cat === cat);
      if (!items.length) continue;
      const h = document.createElement("h3"); h.textContent = title; body.append(h);
      const ul = document.createElement("ul");
      for (const it of items) {
        const li = document.createElement("li"), b = document.createElement("button"), name = document.createElement("span");
        b.type = "button"; b.dataset.pick = it.id; if (it.id === S.preset) b.setAttribute("aria-current", "true");
        name.textContent = it.name; b.append(name);
        li.append(b); ul.append(li);
      }
      body.append(ul);
    }
    sheet.hidden = false; $("#sheetClose").focus();
  }
  // the keyboard stays in the list while it is open, and goes back to the button that opened it
  const closeList = () => { const back = sheet.contains(document.activeElement); sheet.hidden = true; if (back) $("#pname").focus({ preventScroll: true }); };
  sheet.addEventListener("click", (e) => {
    const pick = e.target.closest("[data-pick]");
    if (pick) { closeList(); preset(pick.dataset.pick); return; }
    if (e.target === sheet || e.target.closest("#rs-sheetClose")) closeList();
  });
  window.addEventListener("keydown", (e) => {
    if (sheet.hidden) return;
    if (e.key === "Escape") closeList();
    else if (e.key === "Tab") {
      const all = [...sheet.querySelectorAll("button")], first = all[0], last = all[all.length - 1];
      if (document.activeElement === (e.shiftKey ? first : last)) { e.preventDefault(); (e.shiftKey ? last : first).focus(); }
    }
  });

  // ---------- the screen ----------
  const cv = $("#scr"), g = cv.getContext("2d");
  let W = 0, H = 0, lay = null, ruler = null, cur = null, curKey = "";
  let scale = 1, ratio = 1;                               // how large the plugin's window shows the face (NATIVE, fit); 1 on the web page
  let FZ = 1;                                             // IOS: the screen's letters are never under about 10 points (fitIOS)
  const fz = (px) => px * FZ;
  const css = getComputedStyle(root), col = (n) => css.getPropertyValue(n).trim();
  const C = { pear: col("--pear"), ice: col("--ice"), coral: col("--coral"), fg: col("--fg"), sub: col("--sub"), mute: col("--mute"), line: col("--line"), auto: col("--auto"), glass: col("--glass") };
  const FD = "'Bricolage Grotesque', system-ui, sans-serif";
  function resize() {
    ratio = window.devicePixelRatio || 1;
    const dpr = NATIVE ? Math.min(4, ratio * scale) : Math.min(2, ratio);
    W = cv.clientWidth; H = cv.clientHeight;
    cv.width = Math.round(W * dpr); cv.height = Math.round(H * dpr); g.setTransform(dpr, 0, 0, dpr, 0, 0);
    const pad = 12, rB = 44, zT = 54, zH = Math.round((H - zT) * 0.48), tT = zT + zH + 12;
    lay = { pad, rT: 8, rB, zT, zB: zT + zH, tT, tB: H - 8 };
    // IOS: a screen lower than any the web page or a computer's window has: less air, the note's half no smaller than the voices'
    if (IOS && H < 160) { const z = Math.max(0, Math.round((H - 47 - 13) * 0.5)); lay = { pad, rT: 5, rB: 41, zT: 47, zB: 47 + z, tT: 47 + z + 8, tB: H - 5 }; }
    ruler = null; dirty = true;
  }
  const rx = (h) => lay.pad + ((Math.log(h) - Math.log(H_MIN)) / (Math.log(H_MAX) - Math.log(H_MIN))) * (W - 2 * lay.pad);
  const hAt = (x) => Math.exp(Math.log(H_MIN) + ((x - lay.pad) / (W - 2 * lay.pad)) * (Math.log(H_MAX) - Math.log(H_MIN)));
  const cx = (c) => W / 2 + Math.sign(c) * (Math.log10(1 + Math.abs(c)) / Math.log10(1 + 4800)) * (W / 2 - lay.pad);
  function rulerBins() {
    // every zero of zeta on the line, counted per pixel: single strokes at the bell end, a solid band at the top
    const bins = new Float32Array(Math.ceil(W) + 1);
    for (const z of zeros.zeta) { if (z > H_MAX) break; bins[Math.round(rx(z))]++; }
    return bins;
  }
  const KNOBS = ["zeros", "env", "space"];                // the tabs that are a group of knobs: the screen lights their part
  function rr(x, y, w, h, r) { g.beginPath(); g.moveTo(x + r, y); g.arcTo(x + w, y, x + w, y + h, r); g.arcTo(x + w, y + h, x, y + h, r); g.arcTo(x, y + h, x, y, r); g.arcTo(x, y, x + w, y, r); g.closePath(); }
  const sounding = () => S.notes > 0 || S.held.size > 0 || (S.playing && !S.waits);
  function draw() {
    const { pad, rT, rB, zT, zB, tT, tB } = lay, focus = getComputedStyle($(".tabs")).display === "none" || !KNOBS.includes(S.tab) ? "" : S.tab;
    const dimLine = focus && focus !== "zeros" ? 0.55 : 1, dimVoices = focus && focus !== "zeros" ? 0.6 : 1, dimNote = focus === "zeros" ? 0.6 : 1;
    g.globalAlpha = 1; g.fillStyle = C.glass; g.fillRect(0, 0, W, H);
    const h = S.height, mx = rx(h);
    // the line
    g.globalAlpha = dimLine;
    g.fillStyle = "#121813"; g.fillRect(pad - 4, rT, W - 2 * pad + 8, 22);
    if (zeros) {
      ruler = ruler || rulerBins();
      g.fillStyle = C.mute;
      for (let x = 0; x < ruler.length; x++) if (ruler[x]) { g.globalAlpha = dimLine * Math.min(0.9, 0.45 + 0.09 * Math.log2(1 + ruler[x])); g.fillRect(x - 0.5, rT + 3, 1, 16); }
      g.globalAlpha = dimLine;
    }
    g.fillStyle = "rgba(216,246,151,.07)"; g.beginPath(); g.moveTo(mx - 3, rT + 22); g.lineTo(mx + 3, rT + 22); g.lineTo(W - pad, zT); g.lineTo(pad, zT); g.closePath(); g.fill();
    g.strokeStyle = "rgba(216,246,151,.28)"; g.lineWidth = 1; g.beginPath(); g.moveTo(mx - 3, rT + 22); g.lineTo(pad, zT); g.moveTo(mx + 3, rT + 22); g.lineTo(W - pad, zT); g.stroke();
    // the stretches' names, each over its own stretch where there is room; on a phone the bottom's name is wider than
    // its stretch, so the names move apart (and shrink a little) rather than cover each other
    const names = ZONES.map((z) => z[2].toUpperCase()), GAP = 10;
    let ws;
    for (const px of [9.5, 8.5]) {
      g.font = `800 ${fz(px)}px ${FD}`; ws = names.map((n) => g.measureText(n).width);
      if (ws.reduce((a, b) => a + b, 0) + GAP * (names.length - 1) <= W - 2 * pad) break;
    }
    g.textBaseline = "alphabetic"; g.textAlign = "center";
    const at = ZONES.map(([lo, hi]) => (rx(lo) + rx(hi)) / 2);
    for (let i = 0; i < at.length; i++) at[i] = Math.max(at[i], (i ? at[i - 1] + ws[i - 1] / 2 + GAP : pad) + ws[i] / 2);
    for (let i = at.length - 1; i >= 0; i--) at[i] = Math.min(at[i], (i < at.length - 1 ? at[i + 1] - ws[i + 1] / 2 - GAP : W - pad) - ws[i] / 2);
    g.fillStyle = C.line; for (const [lo] of ZONES) if (lo > H_MIN) g.fillRect(Math.round(rx(lo)), rT + 24, 1, 8);
    ZONES.forEach(([lo, hi], i) => {
      g.fillStyle = C.glass; g.fillRect(at[i] - ws[i] / 2 - 4, rB - 13, ws[i] + 8, 12);
      g.fillStyle = h >= lo && h < hi + 1e-9 ? C.pear : C.mute; g.fillText(names[i], at[i], rB - 4);
    });
    g.globalAlpha = 1;
    const auto = performance.now() < S.auto;
    g.fillStyle = "#000"; rr(mx - 5, rT - 3, 13, 30, 4); g.fill();
    g.fillStyle = auto ? C.auto : C.pear; g.strokeStyle = "#0b0e0c"; g.lineWidth = 2; rr(mx - 7, rT - 5, 13, 30, 4); g.fill(); g.stroke();
    g.fillStyle = "#0b0e0c"; for (const dy of [5, 10, 15]) g.fillRect(mx - 3, rT - 5 + dy + 2, 5, 1.5);
    g.font = `800 ${fz(11)}px ${FD}`; g.fillStyle = auto ? C.auto : C.pear; g.textAlign = mx > W - 80 ? "right" : "left";
    g.fillText(fmt(Math.round(h)), mx > W - 80 ? mx - 12 : mx + 12, rT + 16);

    // the voices of one note
    const y0 = (zT + zB) / 2, amp = (zB - zT) / 2 - 4;
    g.globalAlpha = dimVoices;
    g.fillStyle = "#18211a";
    for (const c of [1, 10, 100, 1200]) for (const s of [-1, 1]) g.fillRect(Math.round(cx(s * c)), zT + 12, 1, zB - zT - 12);
    g.font = `700 ${fz(9)}px ${FD}`; g.fillStyle = C.mute; g.textAlign = "center";
    for (const [c, l] of [[10, "10 c"], [100, "100 c"], [1200, "1 oct"]]) g.fillText(l, cx(c), zT + 8);
    g.fillStyle = "#223026"; g.fillRect(pad, Math.round(y0), W - 2 * pad, 1);
    const showF = hz(S.show.midi), tau = nowA() - S.show.at, live = sounding() && tau >= 0 && tau < 30;
    if (zeros) {
      const st = stack(h, P.voices), sideScale = Math.min(1, P.width) * 0.95, top = Math.max(1e-6, ...st.mid.map((v) => v.w));
      const bar = (lst, color, dir, seedOff, scatter) => {
        if (dir < 0 && P.width < 0.02) return;
        g.fillStyle = color;
        lst.forEach((v, j) => {
          const x = cx(v.c), hh = Math.max(2, (v.w / top) * amp * 0.94 * (dir < 0 ? sideScale : 1));
          let b = 0.8;
          if (live) b = 0.3 + 0.7 * (0.5 + 0.5 * Math.cos(TAU * showF * (v.r - 1) * tau + SEEDED[(j + seedOff) % 512] * scatter * TAU));
          g.globalAlpha = dimVoices * b * 0.22; g.fillRect(x - 2.5, dir > 0 ? y0 - hh : y0 + 1, 5, hh);
          g.globalAlpha = dimVoices * b; g.fillRect(x - 1, dir > 0 ? y0 - hh : y0 + 1, 2, hh);
        });
        g.globalAlpha = dimVoices;
      };
      bar(st.mid, C.pear, 1, 0, 1 - P.phase);
      bar(st.side, C.ice, -1, 257, P.late > 0.5 ? 1 - P.phase : 1);
    }
    g.fillStyle = C.fg; g.fillRect(Math.round(W / 2), zT + 10, 1.5, zB - zT - 10);
    g.font = `800 ${fz(9.5)}px ${FD}`; g.textAlign = "left";
    if (zB - zT >= 36) { g.fillStyle = C.pear; g.fillText("MIDDLE", pad, zT + 22); g.fillStyle = C.ice; g.fillText("SIDES", pad, zB - 2); }      // IOS: on the lowest screen the two would lie on each other

    // the note as it plays: left above, right below, the room behind it
    const ty = (tT + tB) / 2, tA = (tB - tT) / 2 - 1, mode = showing(), win = mode.win;
    const tx = (t) => pad + 9 + (t / win) * (W - 2 * pad - 9);
    g.globalAlpha = dimNote;
    g.fillStyle = "#121813"; g.fillRect(pad - 4, tT - 2, W - 2 * pad + 8, tB - tT + 4);
    g.fillStyle = "#223026"; g.fillRect(pad, Math.round(ty), W - 2 * pad, 1);
    g.fillStyle = C.mute;
    for (let s = 1; s < win; s++) g.fillRect(Math.round(tx(s)), tB - 4, 1, 4);
    if (zeros) {
      const key = [h.toFixed(2), P.follow, P.phase, P.width, P.shape, P.attack, P.decay, P.release, P.voices, P.late, P.reverb, P.size, P.echo, P.etime, S.show.midi, S.groove, S.arp.rate, S.arp.rhythm, Math.round(W)].join("|");
      if (key !== curKey) { cur = curve({ ...P, height: heightFor(h, showF) }, showF, win, mode.len, Math.max(120, Math.min(360, Math.round(W)))); curKey = key; }
      let top = 1e-9; for (let i = 0; i < cur.L.length; i++) top = Math.max(top, cur.TL[i], cur.TR[i]);
      const DB = 36, lv = (a) => clamp((20 * Math.log10(Math.max(a, 1e-9) / top) + DB) / DB, 0, 1);
      const N = cur.L.length, dt = win / (N - 1);
      if (P.reverb > 0.005 || P.echo > 0.005) {
        g.beginPath(); g.moveTo(tx(0), ty);
        for (let i = 0; i < N; i++) g.lineTo(tx(i * dt), ty - lv(cur.TL[i]) * tA);
        for (let i = N - 1; i >= 0; i--) g.lineTo(tx(i * dt), ty + lv(cur.TR[i]) * tA);
        g.closePath(); g.fillStyle = C.ice; g.globalAlpha = dimNote * (focus === "space" ? 0.34 : 0.22); g.fill(); g.globalAlpha = dimNote;
      }
      g.beginPath(); g.moveTo(tx(0), ty);
      for (let i = 0; i < N; i++) g.lineTo(tx(i * dt), ty - lv(cur.L[i]) * tA);
      for (let i = N - 1; i >= 0; i--) g.lineTo(tx(i * dt), ty + lv(cur.R[i]) * tA);
      g.closePath(); g.fillStyle = C.pear; g.globalAlpha = dimNote * 0.5; g.fill(); g.globalAlpha = dimNote;
      g.strokeStyle = C.pear; g.lineWidth = 1.2; g.lineJoin = "round"; g.stroke();
      if (P.phase > 0.85) {
        g.font = `800 ${fz(10)}px ${FD}`; g.textAlign = "center";
        for (const n of [2, 3, 4, 5, 7]) {
          const t = (heightFor(h, showF) * Math.log(n)) / (TAU * showF); if (t >= win * 0.97 || tx(t) - tx(0) < 10) continue;
          const i = Math.round(t / dt); let l = 0, r = 0;
          for (let j = Math.max(0, i - 2); j <= Math.min(N - 1, i + 2); j++) { l = Math.max(l, cur.L[j]); r = Math.max(r, cur.R[j]); }
          const d = 20 * Math.log10((l + 1e-9) / (r + 1e-9)), side = d > 6 ? -1 : d < -6 ? 1 : 0;
          g.fillStyle = side < 0 ? C.ice : side > 0 ? C.coral : C.fg; g.fillText(String(n), tx(t), side > 0 ? tB - 1 : tT + 9);
        }
      }
      if (P.echo > 0.05) for (const n of [2, 3, 5, 7]) {
        const t = tauE(P.etime) * Math.log(n); if (t >= win) continue;
        const side = n === 2 ? 0 : n % 4 === 1 ? -1 : 1, x = Math.round(tx(t));
        g.fillStyle = C.ice;
        if (side <= 0) g.fillRect(x, ty - 6, 1.5, 6);
        if (side >= 0) g.fillRect(x, ty + 1, 1.5, 6);
      }
      if (live && tau < win) { g.fillStyle = C.fg; g.fillRect(Math.round(tx(tau)), tT - 2, 1.5, tB - tT + 4); }
    }
    g.globalAlpha = 1;
    g.font = `800 ${fz(9.5)}px ${FD}`; g.textAlign = "right";
    const lab = `${noteName(S.show.midi)} AS IT PLAYS`, cw = g.measureText(lab).width;
    g.fillStyle = "rgba(7,10,8,.85)"; g.fillRect(W - pad - cw - 5, tT - 1, cw + 9, 13);
    g.fillStyle = C.sub; g.fillText(lab, W - pad, tT + 9);
    g.textAlign = "left"; g.fillStyle = C.sub; g.fillText("L", pad - 2, tT + 10); g.fillText("R", pad - 2, tB - 2);
    // with the ? on: the three parts numbered, as in the explanations under the screen
    if (S.explain) for (const [n, x, y] of [[1, pad + 10, rT + 11], [2, pad + 10, (zT + zB) / 2], [3, W - pad - 10, (tT + tB) / 2 + 10]]) {
      g.fillStyle = C.pear; g.strokeStyle = "#0b0e0c"; g.lineWidth = 2; g.beginPath(); g.arc(x, y, 9, 0, TAU); g.fill(); g.stroke();
      g.fillStyle = "#0b0e0c"; g.font = `800 11px ${FD}`; g.textAlign = "center"; g.fillText(String(n), x, y + 4);
    }
  }

  /** the mathematics of the part of the screen under the pointer */
  function screenWhy(x, y) {
    const { rB, zT, zB, tT } = lay;
    if (y < rB + 4) {
      const h = hAt(x);
      if (h < 28) return "Bell: the first zeros are far apart, so one note's voices spread over octaves, like a bell's overtones.";
      if (h < 300) return "Metallic: the zeros sit a quarter tone to semitones apart here. The note keeps the nearest, and a zero standing alone rings as a quiet partial.";
      if (h < 2500) return "Supersaw: here sixteen zeros sit cents apart. The detune of a supersaw, set by zeta instead of by hand.";
      return "One note: so dense here that the voices barely differ. Every tick on the line is a zero of zeta.";
    }
    if (y < (zT + zB) / 2) return "Each line is one zero of zeta, one voice. Its pitch is the note times the zero's height over the window's centre.";
    if (y < tT - 4) return "The sides: zeros of a sister function, the L-function mod 4, from the same stretch. Left is middle plus sides, right minus.";
    if (y < (tT + lay.tB) / 2) return "Started in step, the voices add up to the explicit formula: quiet, except at the log of each prime power.";
    return "Primes one above a multiple of four come in on the left, three above on the right: the sister function's sign.";
  }
  /** where on the screen the pointer is, in the face's own pixels */
  const onScreen = (e) => { const r = cv.getBoundingClientRect(); return [(e.clientX - r.left) / scale, (e.clientY - r.top) / scale]; };
  cv.addEventListener("pointermove", (e) => {
    if (e.pointerType !== "mouse" || (sdrag && sdrag.moved)) return;
    status(screenWhy(...onScreen(e)), "help");
  });
  cv.addEventListener("pointerleave", (e) => { if (e.pointerType === "mouse") unhelp(); });

  // drag the screen sideways to move Height; a tap on the line jumps there
  let sdrag = null;
  cv.addEventListener("pointerdown", (e) => {
    const [x, y] = onScreen(e);
    sdrag = { x: e.clientX, pos: posOf("height"), onLine: y < lay.rB + 4, x0: x, moved: false, id: e.pointerId };
  });
  cv.addEventListener("pointermove", (e) => {
    if (!sdrag || e.pointerId !== sdrag.id) return;
    if (letUp(e)) { sEnd(e); return; }
    const dx = (e.clientX - sdrag.x) / scale;
    if (!sdrag.moved && Math.abs(dx) < 4) return;
    if (!sdrag.moved) { sdrag.moved = true; try { cv.setPointerCapture(e.pointerId); } catch { /* fine */ } status(KN.height.help, "help"); }
    turn("height", sdrag.pos + (dx * 1000) / (W - 2 * lay.pad));
  });
  const sEnd = (e) => {
    if (!sdrag || e.pointerId !== sdrag.id) return;
    if (!sdrag.moved && e.type === "pointerup") {
      if (sdrag.onLine) turn("height", KN.height.map.from(clamp(hAt(sdrag.x0), H_MIN, H_MAX)));
      if (e.pointerType !== "mouse") { status(screenWhy(...onScreen(e)), "help"); clearTimeout(helpT); helpT = setTimeout(unhelp, 6000); }
    }
    sdrag = null; readoutOff();
  };
  cv.addEventListener("pointerup", sEnd); cv.addEventListener("pointercancel", sEnd); onHide(() => sEnd({ pointerId: sdrag?.id }));

  // ---------- Mika: as in Beat + Bass, a squash for the beat and a hop of the hat ----------
  // A nod and a hop are each anchored to the moment they follow (a note heard, a prime arriving), not to the frame the
  // face learns of it: looked ahead, they start on the frame nearest that moment (half a frame either side); a note the
  // plugin tells of late starts its move partway through, as if seen on time.
  const mika = $("#mika"), calm = matchMedia("(prefers-reduced-motion: reduce)");
  let lastNod = -1e9, nodFor = -1e9, primeDone = new Set(), hops = [], frameLen = 1 / 60, lastFrame = 0;
  const AHEAD = 1.5;                                      // frames looked ahead
  function anchored(el, keys, ms, at) {
    const a = el.animate(keys, { duration: ms, easing: "ease-out" });
    if (at !== undefined) a.startTime = Math.max(at - frameLen / 2, nowA() - 0.06) * 1000;
    return a;
  }
  // A note learned of more than OLD seconds late (the page was hidden or stalled: a tab back after an hour has thousands)
  // moves nothing.
  const OLD = 0.2;
  function nod(at) {
    if (calm.matches || at < nowA() - OLD || at - lastNod < 0.14) return; lastNod = at;
    anchored(mika, [{ transform: "translateY(2px) scale(1.06,.93)" }, { transform: "none" }], 200, at);
  }
  let tipT = 0;
  function tip(dir) {
    const t = performance.now(); if (calm.matches || t - tipT < 260) return; tipT = t;
    mika.animate([{ transform: "none" }, { transform: `rotate(${dir * 9}deg)` }, { transform: "none" }], { duration: 420, easing: "ease-in-out" });
  }
  function hop(at) {
    if (calm.matches) return;
    for (const h of mika.querySelectorAll("svg")) hops.push(anchored(h, [{ transform: "translateY(-5px) rotate(-6deg)" }, { transform: "none" }], 190, at));
  }
  /** the hat hops when a prime arrives inside the note on screen: at T · ln p / 2πf after it starts, when the voices start in step */
  function primesArriving(now) {
    if (P.phase < 0.85 || !sounding()) return;
    const f = hz(S.show.midi);
    for (const p of [2, 3, 5, 7]) {
      const t = (heightFor(S.height, f) * Math.log(p)) / (TAU * f), at = S.show.at + t;
      // a prime already passed (Height moved under it) hops at once, as before
      if (t < 4 && at <= now + AHEAD * frameLen && !primeDone.has(p)) { primeDone.add(p); if (now - at < 0.1) hop(at > now - frameLen ? at : undefined); }
    }
  }

  // ---------- NATIVE: the window: its size, and what is new ----------
  // The face is laid out once, 988 by 681, and scaled to whatever viewport the window gives it, centred: plugin/src/
  // Editor.cpp keeps the window's shape, but nothing here relies on it (Reaper on Windows at 125%, Dec 2026: a window of
  // the right size with a page zoomed once more, so the left and the bottom were cut off). Nothing scrolls the page.
  const WIDE = 988, HIGH = 681;
  function fit() {
    const w = innerWidth, h = innerHeight; if (!w || !h) return;
    scale = Math.min(w / WIDE, h / HIGH);
    if (Math.abs(scale - 1) < 1 / HIGH) scale = 1;        // a pixel lost to a host's rounding: as drawn, not resampled
    const x = Math.max(0, Math.floor((w - WIDE * scale) / 2)), y = Math.max(0, Math.floor((h - HIGH * scale) / 2));
    root.style.transform = scale === 1 && !x && !y ? "" : `translate(${x}px, ${y}px) scale(${scale})`;
    root.style.setProperty("--scale", scale);
    resize();
  }
  // ---------- IOS: the face in whatever room a host gives it ----------
  // On an iPad or iPhone the room is the host's: a whole screen, half of one, a strip along the bottom, a phone upright or
  // on its side. One picture scaled would be whole and far too small, so the face has six arrangements of the same parts
  // (plugin/ui/index.html has their rules, by data-form on the root), each laid out in the room it gets and no smaller
  // than fingers need. `s` is how much larger than drawn it is shown: at least 1, unless the room is smaller than any.
  //   full    a large iPad: the computer's picture; more height goes to the screen and the keys
  //   wide    lower than that: the screen beside what plays, the knobs under both
  //   stack   narrow and high (Split View, Slide Over): the web page's phone layout, everything in view
  //   phone   a phone upright: the name, the screen, Play and the presets; keys, groove and knobs behind tabs
  //   strip   wide and low (a phone on its side, a host's strip): Play, the presets and the screen left, the tabs right
  //   mini    the lowest (a phone's strip): Play and the presets, and the screen is a tab too
  const ROOMS = [
    // [form, least width, least height, largest s, the s it likes (of w, h), widest it is drawn]
    ["full", 700, 681, 1.4, null, Infinity],
    ["wide", 900, 540, 1.3, null, Infinity],
    ["stack", 542, 782, 1.3, null, 622],                  // from 520 inside, the presets sit in the name's row
    ["stack", 320, 870, 1.3, (w) => w / 390, 541],        // its keys high enough for + over − beside them
    ["phone", 320, 540, 1.3, (w) => w / 390, 600],
    ["phone", 375, 445, 1.3, (w) => w / 390, 600],        // too low for the name's row
    ["strip", 720, 250, 1.3, (w, h) => h / 300, Infinity],
    ["mini", 375, 250, 1.3, (w) => w / 390, Infinity],
  ];
  function room(w, h) {
    // a room much wider than high is a strip's, whatever else would fit
    const order = w >= 1.6 * h ? [...ROOMS].sort((a, b) => (b[0] === "strip") - (a[0] === "strip") || ROOMS.indexOf(a) - ROOMS.indexOf(b)) : ROOMS;
    for (const [form, w0, h0, most, likes, widest] of order) {
      if (form === "strip" && order !== ROOMS && Math.min(w / 700, h / 540) >= 1) continue;      // high enough for more than a strip
      const top = Math.min(w / w0, h / h0, most); if (top < 1) continue;
      const s = clamp(likes ? likes(w, h) : top, 1, top);
      if (w / s <= widest + 0.5) return { form, s };
    }
    return { form: "mini", s: Math.min(w / 375, h / 250) };      // smaller than any arrangement: the lowest one, whole and small
  }
  const TABS = { stack: ["zeros", "env", "space"], phone: ["keys", "groove", "zeros", "env", "space"], strip: ["keys", "groove", "zeros", "env", "space"], mini: ["screen", "keys", "groove", "zeros", "env", "space"] };
  let shown = "";
  function fitIOS() {
    const frame = root.parentElement, w = frame.clientWidth, h = frame.clientHeight; if (!w || !h) return;
    const { form, s } = room(w, h), bw = w / s, bh = h / s, compact = form === "phone" || form === "strip" || form === "mini";
    scale = s; FZ = clamp(10 / (8.5 * s), 1, 1.18);
    root.style.width = `${bw}px`; root.style.height = `${bh}px`; root.style.transform = s === 1 ? "" : `scale(${s})`;
    root.style.setProperty("--scale", s);
    // the parts that are somewhere else in the small arrangements: Change chords by the chords, and what plays (but Play)
    // a panel among the knobs' panels
    const rest = $(".pd-rest"), change = $("#change");
    if (compact && rest.parentElement !== $(".knobs")) { $(".knobs").insertBefore(rest, $(".grp")); $(".pd-chords").insertBefore(change, $("#hold")); }
    if (!compact && rest.parentElement !== $(".pd")) { $(".pd").append(rest); $(".pd-top").append(change); }
    // how the height is shared out (all in the face's own pixels)
    const set = (k, v) => { if (v === null) delete root.dataset[k]; else root.dataset[k] = v; };
    let whole = false, keys = 44, panel = 0;
    if (form === "full") keys = clamp(44 + 0.3 * (bh - 681), 44, 132);
    if (form === "stack") keys = bw >= 542 ? clamp(44 + 0.3 * (bh - 782), 44, 120) : clamp(84 + 0.3 * (bh - 870), 84, 120);
    const head = form === "phone" && bh >= 540;
    if (form === "phone") panel = clamp(0.44 * (bh - (head ? 263 : 195)), 110, 220);      // the screen's picture and the panel share what is left
    if (form === "strip") { panel = bh - 82; whole = panel >= 256; }
    if (form === "mini") panel = bh - 127;
    set("form", form); set("compact", compact ? "" : null); set("head", head ? "" : null);
    set("keys", compact ? (whole ? "whole" : "split") : null);
    set("oct", (compact ? panel - (whole ? 150 : 50) >= 84 : form === "stack" && bw < 542) ? "stack" : null);      // room for + over − beside the keys
    set("pbar", form === "stack" && bw >= 542 ? "head" : null);
    set("plate", form === "strip" && bw >= 1000 ? "" : null);
    set("narrow", bw < 360 ? "" : null);
    root.style.setProperty("--keys-h", `${keys.toFixed(1)}px`); root.style.setProperty("--panel", `${panel.toFixed(1)}px`);
    root.style.setProperty("--knob", `${clamp(0.42 * (panel - 70), 46, 72).toFixed(1)}px`);
    // the tab: one this arrangement has, and when the arrangement changes, the one it opens with
    const tabs = (TABS[form] ?? TABS.stack).filter((t) => t !== "groove" || !whole);
    const tab = tabs.includes(S.tab) && (shown === form || form !== "mini") ? S.tab : tabs[0];
    shown = form;
    if (tab !== S.tab || root.dataset.tab !== tab) showTab(tab);
    // where the ? panel may unfold: under the screen as far as the cabinet goes, or beside it over what is there
    const scr = $("#screen"), beside = form === "strip" || form === "wide";
    set("why", beside ? "beside" : null);
    const over = beside ? (form === "strip" ? $(".knobs") : $(".pd")) : null;
    root.style.setProperty("--why-max", `${Math.max(60, beside ? scr.offsetHeight : $("#syn").offsetHeight - scr.offsetTop - scr.offsetHeight - 22)}px`);
    root.style.setProperty("--why-wide", `${over ? over.offsetWidth : 0}px`);
    root.style.setProperty("--box-h", `${bh}px`);
    resize(); placeSays();
  }
  /** the corner that resizes the window: it tells the plugin how many times as wide as when it was grabbed, and double-clicked, back to normal */
  function gripCorner() {
    const grip = document.createElement("div"); let from = null, by = 1, frame = 0;
    grip.className = "grip"; grip.dataset.help = "Drag to make the window bigger or smaller. Double-click for its normal size.";
    grip.innerHTML = `<svg viewBox="0 0 12 12" aria-hidden="true"><path d="M11 2 2 11M11 7 7 11"/></svg>`;
    const send = () => { frame = 0; tell({ t: "size", k: "to", v: by }); };
    grip.addEventListener("pointerdown", (e) => {
      if (e.button) return;
      // the pointer's place on the computer's screen: the window's own moves under it while it is resized
      e.preventDefault(); grip.setPointerCapture(e.pointerId); from = { x: e.screenX, y: e.screenY, w: WIDE * scale, h: HIGH * scale }; by = 1;
      tell({ t: "size", k: "grab" });
    });
    grip.addEventListener("pointermove", (e) => {
      if (!from) return;
      if (letUp(e)) { end(); return; }
      // the corner goes to the point on the window's diagonal nearest the pointer; one word a frame is enough
      by = 1 + ((e.screenX - from.x) * from.w + (e.screenY - from.y) * from.h) / (from.w ** 2 + from.h ** 2);
      if (!frame) frame = requestAnimationFrame(send);
    });
    const end = () => { if (!from) return; from = null; if (frame) { cancelAnimationFrame(frame); send(); } tell({ t: "size", k: "drop" }); };
    for (const type of ["pointerup", "pointercancel", "lostpointercapture"]) grip.addEventListener(type, end);
    onHide(end);
    grip.addEventListener("dblclick", () => tell({ t: "size", k: "normal" }));
    grip.addEventListener("pointerleave", (e) => { if (e.pointerType === "mouse") unhelp(); });
    root.append(grip);
  }

  // A small file on brumm.club says which version is the latest, and sometimes a piece of news. The plugin says whether to
  // ask (Settings.h, LastAnswer: the first window in a host, then once a day), what the last answer was and what the
  // player did with each message; the page asks, sending nothing along, and Mika says it, one thing a window. No answer,
  // or an odd one: the last good one stands, nobody hears of it, and the next window asks again.
  // A message comes back in every window that opens until its link is clicked or it was closed three times; from then on
  // Mika wears the number of those, until he is clicked and says them; then it is quiet (the owner, 25 Dec).
  const NEWS = "https://brumm.club/plugin/riemann-synth.json", HOME = "https://brumm.club/learn/riemann-synth";
  const ours = (url) => { try { const u = new URL(url).href; return u.length <= 300 && ["https://brumm.club/", "https://github.com/Breysel/riemann-synth"].some((s) => u.startsWith(s)) ? u : ""; } catch { return ""; } };
  const short = (s, n) => { const t = typeof s === "string" ? s.replace(/\s+/g, " ").trim() : ""; return t.length > n ? `${t.slice(0, n - 1).trimEnd()}…` : t; };
  const isNewer = (a, b) => { const x = a.split(".").map(Number), y = b.split(".").map(Number); for (let i = 0; i < 4; i++) if ((x[i] ?? 0) !== (y[i] ?? 0)) return (x[i] ?? 0) > (y[i] ?? 0); return false; };
  const isVersion = (v) => typeof v === "string" && /^\d{1,5}(\.\d{1,5}){0,3}$/.test(v);
  let version = "", closed = new Map(), hush = false, asked = false, asking = false, saying = "", known = "";
  /** what there is to say of an answer, put away or not: { id, say, link, url } each, a newer version first */
  function allIn(text) {
    let a; try { a = JSON.parse(text); } catch { return []; }
    const l = a?.latest, n = a?.news, out = [];
    if (isVersion(l?.version) && isVersion(version) && isNewer(l.version, version)) out.push({ id: `v${l.version}`, say: `Version ${l.version} is out. ${short(l.say, 70)}`.trim(), link: short(l.link, 24) || "Get it", url: ours(l.url) });
    if (typeof n?.id === "string" && /^[\w.-]{1,60}$/.test(n.id)) out.push({ id: n.id, say: short(n.say, 70), link: short(n.link, 24) || "Have a look", url: ours(n.url) });
    return out.filter((m) => m.say && m.url);
  }
  const OFTEN = 3, SEEN = 9, times = (m) => closed.get(m.id) ?? 0;      // closed so often; SEEN: dealt with
  /** what a window that opens says: of what is not closed three times yet the least closed, a newer version before news */
  const newsIn = (text) => allIn(text).filter((m) => times(m) < OFTEN).sort((a, b) => times(a) - times(b))[0] ?? null;
  const waiting = () => allIn(known).filter((m) => times(m) === OFTEN);
  /** the player closed a message once more, or (seen) clicked its link or looked it up: the plugin keeps that */
  function put(m, seen = false) {
    if (m.id[0] === "@" || times(m) === SEEN) return;       // his own lines are no messages
    closed.set(m.id, seen ? SEEN : Math.min(times(m) + 1, OFTEN)); hush = true; tell({ t: "gone", id: m.id, seen }); count();
  }
  /** the number Mika wears */
  function count() {
    const n = waiting().length, hey = $("#hey"); if (!hey) return;
    if (n) hey.dataset.n = n; else delete hey.dataset.n;
    hey.setAttribute("aria-label", IOS ? (app ? "Write to Daniel, brumm.club, notifications, and the version" : "Write to Daniel, and the version") : `${n ? `${n} new. ` : ""}News, Write to Daniel, and the version`);
  }
  async function askClub() {
    const stop = new AbortController(), t = setTimeout(() => stop.abort(), 4000);
    try {
      const r = await fetch(NEWS, { credentials: "omit", referrerPolicy: "no-referrer", cache: "no-store", signal: stop.signal });
      let text = "";
      // no further than an answer of ours can be long: one without an end is let go, not collected
      if (r.ok && r.body) for (const from = r.body.getReader(), words = new TextDecoder(); text.length <= 4000;) { const { done, value } = await from.read(); if (done) break; text += words.decode(value, { stream: true }); }
      if (text.length > 4000 || !isVersion(JSON.parse(text)?.latest?.version)) return "";
      return JSON.stringify(JSON.parse(text)).replace(/[\u007f-\uffff]/g, (c) => `\\u${c.charCodeAt(0).toString(16).padStart(4, "0")}`);
    } catch { return ""; } finally { clearTimeout(t); stop.abort(); }
  }
  // What stands beside Mika: his answer to a click on him (the owner, 24 Dec: Write to Daniel and the version were too
  // loud on the face; and what was clicked away must be findable again), else the news there is.
  // Clicked while a message stands there, he says it among the rest: that closes it, or it would pop up again behind him.
  const ME = { id: "@me", say: "Something broken, or something you like?", link: "Write to Daniel", url: `${HOME}#write` };
  const MORE = { id: "@more", say: "Find more free synths and tools at", link: "brumm.club", url: "https://brumm.club/" };
  let clicked = false, latest = null;
  // IOS: nothing is asked of brumm.club (the App Store brings a new version). Inside a host his window may carry no
  // promotion (Apple's terms for extensions): there he says how to write to Daniel, and the version. In the app of its
  // own (the plugin says `app`) also where more is, and there notifications are agreed to: he asks once, when something
  // has been played and it is quiet, or when he is tapped; an answer is kept by the app (`push`: ask, on, off, or blocked
  // by the device's settings), and a tap on him shows it and the way to change it, Privacy and Licences.
  let app = false, push = "", pushSaid = false;
  const DEVICE = /iPhone|iPod/.test(navigator.userAgent) ? "iPhone" : "iPad";
  const pushTo = (on) => { tell({ t: "push", on }); if (!on) { push = "off"; clicked = false; report(null); } else { latest = null; clicked = true; answer(true); } };
  const pushLine = () => (push === "ask" ? { id: "@push:ask", say: "Want to hear when there is a new version or another free instrument? I'll send you a note. brumm.club", choice: [["Yes, tell me", () => pushTo(true)], ["No thanks", () => pushTo(false)]] }
    : push === "on" ? { id: "@push:on", say: "Notifications: on.", link: "Turn off", act: () => tell({ t: "push", on: false }) }
    : push === "off" ? { id: "@push:off", say: "Notifications: off.", link: "Turn on", act: () => tell({ t: "push", on: true }) }
    : push === "blocked" ? { id: "@push:blocked", say: `Notifications are off in the ${DEVICE}'s settings.` } : null);
  const lines = () => (IOS ? (app ? [ME, MORE, pushLine()].filter(Boolean) : [ME]) : [...allIn(known), ME, MORE]);
  const answer = (on) => {
    if (on && !clicked) { if (latest) put(latest); latest = null; for (const m of waiting()) put(m, true); }
    clicked = on; bubble(on ? lines() : latest ? [latest] : []);
  };
  const report = (m) => { latest = m; answer(clicked); };
  /** one message, or all he has to say when clicked, the version at the end */
  function bubble(all) {
    const words = all.map((m) => m.id).join(" "), make = (tag, more) => Object.assign(document.createElement(tag), more);
    if (saying === words) return;                           // the host changed something meanwhile: he goes on saying it
    saying = words;
    root.querySelector(".says")?.remove();
    if (!all.length) return;
    const says = make("div", { className: clicked ? "says all" : all[0].say.length + (all[0].link ?? "").length > 66 ? "says long" : "says" }), box = make("div");
    says.setAttribute("role", "status");
    for (const m of all) {
      const p = make("p"), link = make("button", { type: "button", className: "link", textContent: m.link ?? "" });
      link.addEventListener("click", () => { if (m.act) { m.act(); return; } tell({ t: "open", url: m.url }); put(m, true); clicked = false; report(null); });
      if (m === all[0] && !IOS) {                             // IOS: a tap beside it closes it
        const x = make("button", { type: "button", className: "x", innerHTML: `<svg viewBox="0 0 10 10" aria-hidden="true"><path d="m1.5 1.5 7 7m0-7-7 7"/></svg>` });
        x.setAttribute("aria-label", "Close"); x.addEventListener("click", () => { if (!clicked) { put(m); latest = null; } answer(false); }); p.append(x);
      }
      p.append(m.say); if (m.link) p.append(" ", link);
      if (m.choice) {                                         // a question with two answers of the same weight
        const row = make("div", { className: "choice" });
        for (const [text, act] of m.choice) { const b = make("button", { type: "button", textContent: text }); b.addEventListener("click", act); row.append(b); }
        p.append(row);
      }
      box.append(p);
    }
    if (clicked && IOS && app) { const foot = make("p", { className: "foot" }); foot.append(opens("Privacy", "https://brumm.club/privacy"), make("button", { type: "button", textContent: "Licences", onclick: () => tell({ t: "licences" }) })); box.append(foot); }
    if (clicked) box.lastChild.append(make("span", { id: "rs-version", textContent: version }));
    says.append(box); $(".tools").append(says);
    if (IOS) placeSays();
  }
  /** IOS: what he says stays inside the cabinet: as wide as there is room to his left, not above its top (the tail stays
   *  at his mouth), not below its bottom; again when the room changes */
  function placeSays() {
    const says = root.querySelector(".says"); if (!says) return;
    const t = $(".tools").getBoundingClientRect(), r = root.getBoundingClientRect(), up = clamp((t.top - r.top) / scale - 4, 0, 12);
    says.style.setProperty("--says-wide", `${Math.max(150, (t.right - r.left) / scale - 8)}px`);
    says.style.top = `${-up}px`; says.style.setProperty("--tail", `${17 + up}px`);
    says.style.setProperty("--says-max", `${Math.max(120, root.offsetHeight - (says.getBoundingClientRect().top - r.top) / scale - 8)}px`);
  }
  async function heardNews({ ask, text, gone }, opened) {
    if (IOS) return;
    const was = latest && times(latest);
    for (const s of Array.isArray(gone) ? gone : []) { const [, id, n] = /^([\w.-]{1,60})(?::([123]))?$/.exec(s) ?? []; if (id) closed.set(id, Math.max(closed.get(id) ?? 0, n ? +n : SEEN)); }
    if (text) known = text;
    count();
    if (!opened) { if (latest && times(latest) > was) { hush = true; report(null); } return; }      // closed in another window of this host: here too, and nothing new said
    if (asking) return;
    // once per window: after no answer, or a 503, the next window that opens tries again
    if (ask && !asked) { asked = asking = true; const fresh = await askClub(); asking = false; tell({ t: "asked", text: fresh }); text = fresh || text; known = text || known; count(); }
    report(hush ? null : newsIn(text));
  }
  /** a link in the window's text: a button, as the plugin opens it in the browser and the web view stays where it is */
  const opens = (text, url) => { const b = Object.assign(document.createElement("button"), { type: "button", textContent: text }); b.addEventListener("click", () => tell({ t: "open", url })); return b; };
  function windowUp() {
    const hey = Object.assign(document.createElement("button"), { type: "button", id: "rs-hey" });
    if (!IOS) hey.dataset.help = "Click Mika for what is new, to write to Daniel, and for more free synths and tools.";
    hey.addEventListener("click", () => answer(!clicked));
    hey.addEventListener("pointerenter", (e) => { if (e.pointerType === "mouse") hop(); });
    window.addEventListener("pointerdown", (e) => { if (e.target.closest?.(".says, #rs-hey")) return; if (clicked) answer(false); else if (IOS && latest) report(null); }, true);
    mika.removeAttribute("aria-hidden"); mika.append(hey); count();
    const asks = document.createElement("p");
    if (IOS) asks.append("Something broken, or something you like? ", opens("Write to Daniel", ME.url));
    else asks.append("When its window opens, the plugin asks brumm.club whether there is a new version or news. It sends nothing about you or your music. ", opens("Privacy", "https://brumm.club/privacy#plugin-news"), ". Something broken, or something you like? ", opens("Write to Daniel", ME.url));
    $("#explain").append(asks);
    setTimeout(uninvite, 10000);                            // whoever plays a clip never presses Play: it does not call for good (fromPlugin ends it sooner)
    if (IOS) {
      // the host owns the size: no corner. The room is the window's box inside the safe areas, also when only those move.
      fitIOS(); window.addEventListener("resize", fitIOS); new ResizeObserver(fitIOS).observe(root.parentElement);
      if (document.fonts) document.fonts.ready.then(fitIOS);
      // The face makes the click of every tap on a button itself, and takes the touch from the browser, so there is never
      // a second one: WebKit makes none while another finger is down (a key held, then Play or a tab), and loses some of
      // two quick ones. The touched thing itself hears the finger lift too: what a tap takes off the face (what Mika says)
      // no longer tells the window, and the browser clicked on whatever lay under it.
      const down = new Map(); let made = false;
      const take = (e) => { if (made) e.preventDefault(); made = false; }, taking = { passive: false };
      window.addEventListener("touchend", take, { ...taking, capture: true });
      window.addEventListener("pointerdown", (e) => {
        if (e.pointerType !== "touch") return;
        made = false; e.target.addEventListener("touchend", take, taking);
        down.set(e.pointerId, { b: e.target.closest?.("button"), x: e.clientX, y: e.clientY });
      }, true);
      const up = (e) => {
        const d = down.get(e.pointerId); if (!d) return;
        down.delete(e.pointerId);
        if (e.type !== "pointerup" || !d.b || d.b.disabled || d.b.matches("[data-key], [data-chord]") || !root.contains(d.b)) return;
        if (Math.hypot(e.clientX - d.x, e.clientY - d.y) > 14) return;
        made = true; d.b.click();
      };
      window.addEventListener("pointerup", up, true); window.addEventListener("pointercancel", up, true);
      // he asks about notifications once a visit: something was played, and nothing sounds or is touched for a while
      let played = false, quiet = 0;
      window.addEventListener("pointerdown", () => { quiet = performance.now(); }, true);
      setInterval(() => {
        if (sounding()) { played = true; quiet = performance.now(); }
        if (app && push === "ask" && !pushSaid && played && !clicked && performance.now() - quiet > 3000) { pushSaid = true; report(pushLine()); }
      }, 250);
    } else { gripCorner(); fit(); window.addEventListener("resize", fit); }
    // focus, keys and wheels find nothing to scroll (plugin/ui/index.html); whatever still does is put back
    window.addEventListener("scroll", (e) => { const el = e.target === document ? document.scrollingElement : e.target; if (el && !el.matches(".explain, .sheet > div") && (el.scrollLeft || el.scrollTop)) el.scrollTo(0, 0); }, true);
    NATIVE.addEventListener("rs", (m) => {
      if (m.t === "state") version = String(m.version ?? "");
      if (IOS && (m.t === "state" || m.t === "push")) {
        if (m.t === "state") {
          app = m.app === true; for (const [p, el] of onThePage) { if (app) p.append(el); else el.remove(); }
          // without a host the keys are what there is to play: a phone's app opens on them (in a host, on Height)
          if (app && !touched && ["phone", "strip"].includes(root.dataset.form)) showTab("keys");
        }
        push = app && ["ask", "on", "off", "blocked"].includes(m.push) ? m.push : "";
        if (latest?.id === "@push:ask" && push !== "ask") latest = null;
        count(); answer(clicked);
      }
      if (m.news) heardNews(m.news, m.t === "state");
    });
  }

  // ---------- the clock of the picture ----------
  function frame(ts) {
    const now = nowA();
    if (NATIVE && ratio !== window.devicePixelRatio) resize();      // the window went to a screen with other pixels
    if (ts - lastFrame > 4 && ts - lastFrame < 50) frameLen += 0.1 * ((ts - lastFrame) / 1000 - frameLen);
    lastFrame = ts;
    // he nods on each new note (a chord is one), looked ahead to the frame nearest it
    for (const o of S.onsets) {
      if (o.at > now + AHEAD * frameLen) break;
      if (!o.nod) { o.nod = true; if (o.at > nodFor + 0.02) { nodFor = o.at; nod(o.at); } }
    }
    while (S.onsets.length && S.onsets[0].at <= now + 0.005) {
      const o = S.onsets.shift();
      if (o.at > S.show.at + 0.02) {
        S.show = { midi: o.midi, at: o.at }; primeDone = new Set(o.at < now - OLD ? [2, 3, 5, 7] : []);
        for (const a of hops) if (a.startTime > o.at * 1000) a.cancel();      // a prime of the last note, after this one began
        hops = [];
      }
      else if (o.midi > S.show.midi) S.show.midi = o.midi;
      dirty = true;
    }
    primesArriving(now);
    // the keyboard lights what Play and the arp play
    if (S.lit.length) S.lit = S.lit.filter((x) => x.off > now);
    const lit = new Set(S.lit.filter((x) => x.on <= now).map((x) => x.midi));
    for (const b of root.querySelectorAll("[data-key]")) { const on = lit.has(S.octave + +b.dataset.key); if (b.classList.contains("auto") !== on) b.classList.toggle("auto", on); }
    if (S.auto && performance.now() > S.auto) { S.auto = 0; knobView("height"); dirty = true; }
    if (lay && W && (dirty || sounding())) { draw(); dirty = false; }      // W is 0 while the screen is behind a tab (IOS)
    requestAnimationFrame(frame);
  }

  /**
   * For the check (scripts/play-check.mjs) and the listening pages: a preset rendered without a sound card by the same
   * code that plays, room included. Either `notes` (messages for the sound, with their times) or `bars` of the preset's groove
   * over the chords; `set` overrides settings. The hall's noise is the same on every render, so two renders can be compared.
   */
  async function render({ preset: id, set: more = {}, bars = 0, notes = null, seconds = 0, room = true }) {
    if (!zeros) await load();
    const pr = byId(id), p = { ...pr.p, ...more }, events = notes ? notes.map((m) => ({ ...m })) : [];
    if (!notes) {
      // a preset as it is written: the octave switch is the player's, not the preset's
      const keep = { groove: S.groove, arp: S.arp, arpI: S.arpI, arpLast: S.arpLast, voices: P.voices, up: S.up, shift: S.shift };
      S.groove = p.groove; S.arp = { ...p.arp }; S.arpI = 0; P.voices = p.voices; S.up = p.up ?? 0; S.shift = 0;
      let s = 7; const real = Math.random; Math.random = () => ((s = (Math.imul(s, 1664525) + 1013904223) >>> 0) / 4294967296);      // the random arp order, the same on every render
      for (let n = 0; n < bars * 48; n++) tick(n, chordNotes(S.prog[Math.floor(n / 48) % S.prog.length]), false, true, (nid, m, len, v = 0.75) => { const at = 0.05 + n * TK; events.push({ t: "on", id: nid, f: hz(m), v, at }, { t: "off", id: nid, at: at + len }); });
      Math.random = real; Object.assign(S, { groove: keep.groove, arp: keep.arp, arpI: keep.arpI, arpLast: keep.arpLast, up: keep.up, shift: keep.shift }); P.voices = keep.voices;
    }
    const length = seconds || bars * 48 * TK + Math.min(4, p.release + (room ? hall(p.size) * 0.6 : 0)) + 0.3;
    const off = new OfflineAudioContext(2, Math.round(length * 48000), 48000);
    await off.audioWorklet.addModule(`${BASE}riemann-synth-worklet.js`);
    const params = Object.fromEntries(SOUND.map((k) => [k, p[k]]));
    const voice = new AudioWorkletNode(off, "riemann-synth", { numberOfInputs: 0, numberOfOutputs: 1, outputChannelCount: [2], processorOptions: { zeta: zeros.zeta, l4: zeros.l4, params, events } });
    let s = 20261127;
    if (room) wire(off, voice, p, () => ((s = (Math.imul(s, 1664525) + 1013904223) >>> 0) / 4294967296)); else voice.connect(off.destination);
    const buf = await off.startRendering();
    return [buf.getChannelData(0), buf.getChannelData(1)];
  }
  root.synth = { state: S, params: P, presets: PRESETS, stack: (T, v) => stack(T, v), wav, render, boot, allOff, stop, setHeight, preset, get zeros() { return zeros; } };

  // ---------- NATIVE: what the plugin says ----------
  /** is the face still exactly this preset? */
  function isPreset(pr) {
    if (!pr) return false;
    const near = (a, b) => Math.abs(a - b) <= 1e-4 * Math.max(1, Math.abs(a), Math.abs(b));
    return [...SOUND, ...FX].every((k) => near(+P[k], +pr.p[k])) && S.up === pr.p.up && S.groove === pr.p.groove && Object.keys(pr.p.arp).every((k) => S.arp[k] === pr.p.arp[k]);
  }
  let transit = [];
  const holdView = (on) => { S.hold = !!on; $("#hold").setAttribute("aria-pressed", String(S.hold)); };
  function fromPlugin(m) {
    // the host let go of what is held here (it turned Hold off, or pressed another chord): each note is told as let go,
    // so a key that went down while this message was on its way ends too
    if (m.t === "letgo") { for (const id of [...S.held.keys()]) off(id, true); return; }
    applying = true;
    try {
      if (m.t === "state" || m.t === "params") {
        // every setting, or the ones a host moved: by this file's names and values
        for (const [k, v] of Object.entries(m.p ?? {})) {
          if (k === "groove") { if (S.groove !== v) { S.held.clear(); S.latched.clear(); S.groove = v; S.arpI = 0; } }
          else if (k === "order" || k === "rhythm" || k === "rate" || k === "oct") S.arp[k] = v;
          else if (k === "up") S.up = v;
          else if (k === "shift") S.shift = clamp(Math.round(+v) || 0, -3, 2);      // the octave switch, as the project saved it or the host moved it
          else if (k === "hold") holdView(+v);
          else { P[k] = v; if (k === "height") S.height = v; }
        }
        if (m.prog?.length) { S.prog = m.prog; chordsView(); }     // also alone: the host undid Change chords, or loaded a project
        if (m.t === "state") {
          holdView(m.hold);
          S.held = new Map((m.held ?? []).map(([id, midi, v]) => [id, { midi, v }])); S.latched = new Set(S.hold ? S.held.keys() : []);
          S.playing = !!m.playing; S.waits = !!m.waits;
          playView();
        }
        const picked = m.t === "params" && m.preset !== S.last && byId(m.preset);
        if (m.preset !== undefined && byId(m.preset)) { S.last = m.preset; S.base = Object.fromEntries(Object.keys(KN).map((k) => [k, byId(m.preset).p[k]])); }
        S.preset = isPreset(byId(S.last)) ? S.last : "";
        presetView(); grooveView(); allKnobs(); keysView(); dirty = true;
        if (m.t === "state") { linked = true; status(S.playing && S.waits ? WAITING : touched ? sayPreset() : m.app === true ? FIRST_APP : FIRST, "ok", true); }
        else if (picked && ![WAITING, FIRST, FIRST_APP].includes(said.text)) status(picked.say, "ok", true);
      } else if (m.t === "now") {
        // the notes that started since the last word, and where the plugin is
        // `sent` is the plugin's clock: the fastest message of the last 3 s shows what the two clocks are apart, and
        // anything this one took beyond that is taken off its notes' times
        let late = 0;
        if (m.sent !== undefined) {
          const t = performance.now(), off = t - m.sent;
          transit = transit.filter(([at]) => t - at < 3000); transit.push([t, off]);
          late = (off - Math.min(...transit.map(([, o]) => o))) / 1000;
        }
        for (const [midi, wait, len] of m.hits ?? []) onset(midi, undefined, len, nowA() - late + wait);
        S.notes = m.notes;
        if (S.notes > 0 || m.hits?.length || (S.waits && !m.waits)) uninvite();      // the host plays, or its song runs
        if (S.down !== (m.chords ?? 0)) { S.down = m.chords ?? 0; keysView(); }
        if (S.playing !== !!m.playing || S.waits !== !!m.waits) { S.playing = !!m.playing; S.waits = !!m.waits; playView(); }
        if (m.wheel > 0 && Math.abs(m.wheel - S.height) > 1e-6) { tip(m.wheel > S.height ? 1 : -1); S.height = m.wheel; S.preset = ""; S.auto = performance.now() + 900; presetView(); knobView("height"); }
        const bar = Math.floor(Math.max(0, m.tick - 6) / 48), now = S.prog[bar % S.prog.length], hand = (S.held.size > 0 || S.down > 0) && !direct();
        for (const b of root.querySelectorAll("[data-chord]")) b.classList.toggle("now", S.playing && !S.waits && !hand && S.groove !== "one" && +b.dataset.chord === now);
        dirty = true;
      }
    } finally { applying = false; }
  }

  // ---------- start ----------
  preset(PRESETS[0].id, false);
  status("Press Play, or flip through the presets.", "", true);
  // the ? panel links into the page around the synth on brumm.club; away from it, and in the plugin, they lead there
  const onThePage = [];                                   // IOS: these lead to brumm.club, so inside a host they are not there (windowUp)
  for (const a of root.querySelectorAll('a[href^="#"]')) {
    if (IOS) { const more = document.createElement("span"); more.append(" ", opens(a.textContent, HOME + a.getAttribute("href"))); onThePage.push([a.parentElement, more]); a.remove(); }
    else if (NATIVE) a.replaceWith(opens(a.textContent, HOME + a.getAttribute("href")));
    else if (!document.getElementById(a.getAttribute("href").slice(1))) { a.href = HOME + a.getAttribute("href"); a.target = "_blank"; a.rel = "noopener"; }
  }
  if (IOS) {
    // what plays, but Play itself, is one part that the small arrangements show as a panel behind the tabs Keys and Groove;
    // and on the lowest the screen is a tab too (fitIOS)
    const rest = Object.assign(document.createElement("div"), { className: "pd-rest" });
    rest.dataset.panel = "keys groove"; rest.append($("#groove"), $("#arp"), $(".pd-chords"), $(".kb")); $(".pd").append(rest);
    $(".tabs").insertAdjacentHTML("afterbegin", `<button type="button" role="tab" data-tab="screen" aria-selected="false">Screen</button><button type="button" role="tab" data-tab="keys" aria-selected="false">Keys</button><button type="button" role="tab" data-tab="groove" aria-selected="false">Groove</button>`);
  }
  if (NATIVE) {
    // no MIDI or WAV button: the host has both
    $("#midi").hidden = true; $("#wav").hidden = true;
    NATIVE.addEventListener("rs", fromPlugin);
    windowUp();
    S.ready = true;
    // hello, until the plugin has answered: a web view that is still coming up may not carry the first one
    const hello = () => { if (!linked) { NATIVE.emitEvent("rs", { t: "hello" }); setTimeout(hello, 400); } };
    hello();
  }
  keysView();
  new ResizeObserver(resize).observe(cv);
  resize();
  load().then(() => { allKnobs(); dirty = true; }).catch(() => status("The zeros didn't load. Reload the page to try again.", "bad"));
  if (document.fonts) document.fonts.ready.then(() => { dirty = true; });
  requestAnimationFrame(frame);
  }

  for (const root of document.querySelectorAll("[data-synth]")) synth(root);
})();
