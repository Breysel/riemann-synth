// The face under stress, as the plugin's window: a stand-in for the plugin (the same JSON round trip as JUCE's
// WebBrowserComponent: non-finite numbers arrive as null) says what a real plugin, host or user could make it say,
// and the face is watched: does it throw, does it keep drawing, and does what it tells the plugin stay sane?
// The plugin's side of the messages is plugin/src/Editor.cpp; the everyday checks are tests/face.mjs.
//
//   node tests/stress/face-stress.mjs             # everything, headless (about 3 minutes)
//   node tests/stress/face-stress.mjs --quick     # 5 s flood, 10 s soak
//   node tests/stress/face-stress.mjs --strict    # known findings fail the run too
//   options: --flood=30 --soak=60 (seconds), --only=<part of a case name>, --browsers=chromium,webkit
//
// Exit code: 1 only for a page error, console error or crash that is not a known finding, or for the test itself
// breaking. Everything else it finds is printed: KNOWN (listed in KNOWN below) or NEW (not listed: look at it).
import { join } from "node:path";
import { createRequire } from "node:module";
import { execSync } from "node:child_process";
import { ROOT, serve } from "../../scripts/web.mjs";

const arg = (name, dflt) => { const a = process.argv.find((x) => x === `--${name}` || x.startsWith(`--${name}=`)); return a === undefined ? dflt : a.includes("=") ? a.slice(a.indexOf("=") + 1) : true; };
const QUICK = !!arg("quick", false), STRICT = !!arg("strict", false), ONLY = arg("only", "");
const FLOOD_S = +arg("flood", QUICK ? 5 : 30), SOAK_S = +arg("soak", QUICK ? 10 : 60);
const BROWSERS = String(arg("browsers", "chromium,webkit")).split(",");

// ---------- what the face may say, and what is known to be wrong ----------
const KINDS = new Set(["hello", "set", "grab", "drop", "groove", "preset", "on", "off", "alloff", "play", "stop", "prog", "hold"]);
const RANGE = { height: [14.134725, 6000], shape: [0, 1], bright: [200, 16000], phase: [0, 1], attack: [0.002, 2], decay: [0, 8], release: [0.03, 5], width: [0, 2], reverb: [0, 1], size: [0, 1], echo: [0, 1] };
const CHOICE = { etime: [1, 2, 3, 4], voices: [16, 32, 64], late: [0, 1], follow: [0, 1], shift: [-3, -2, -1, 0, 1, 2] };
const KNOBS = new Set([...Object.keys(RANGE), "etime"]);
const GROOVES = ["held", "stabs", "pulse", "arp", "one"], ORDERS = ["up", "down", "updown", "converge", "diverge", "pedal", "random"];
const RHYTHMS = ["straight", "primes", "332", "gallop"], RATES = ["1/4", "1/8.", "1/8", "1/8T", "1/16", "1/16T"];
const ID_BYTES = 15; // the plugin copies an id into char[16] (Processor.h, Ask::id): 15 bytes and the end
let PRESET_IDS = new Set();
const bytes = (s) => Buffer.byteLength(String(s), "utf8");
const fin = (x) => typeof x === "number" && Number.isFinite(x);

/** what is wrong with one message the face sent, as the plugin would read it */
function malformed(m) {
  if (!m || typeof m !== "object") return `not an object: ${JSON.stringify(m)}`;
  if (!KINDS.has(m.t)) return `unknown kind ${JSON.stringify(m.t)}`;
  const near = (v, [lo, hi]) => v >= lo - 1e-9 * Math.max(1, Math.abs(lo)) && v <= hi + 1e-9 * Math.max(1, Math.abs(hi));
  switch (m.t) {
    case "set":
      if (!fin(m.v)) return `set ${m.k} to a non-finite ${String(m.v)} (the plugin reads ${JSON.stringify(m.v) ?? "nothing"} as 0)`;
      if (RANGE[m.k]) return near(m.v, RANGE[m.k]) ? null : `set ${m.k} out of range: ${m.v}`;
      if (CHOICE[m.k]) return CHOICE[m.k].includes(m.v) ? null : `set ${m.k} to ${m.v}, not one of ${CHOICE[m.k]}`;
      return `set of an unknown setting ${JSON.stringify(m.k)}`;
    case "grab": case "drop": return KNOBS.has(m.k) ? null : `${m.t} of an unknown knob ${JSON.stringify(m.k)}`;
    case "groove":
      if (!GROOVES.includes(m.groove)) return `groove ${JSON.stringify(m.groove)} unknown (the plugin takes it as "held")`;
      if (!ORDERS.includes(m.order)) return `order ${JSON.stringify(m.order)} unknown (the plugin takes it as "up")`;
      if (!RHYTHMS.includes(m.rhythm)) return `rhythm ${JSON.stringify(m.rhythm)} unknown (the plugin takes it as "straight")`;
      if (!RATES.includes(m.rate)) return `rate ${JSON.stringify(m.rate)} unknown (the plugin takes it as "1/4")`;
      if (![1, 2, 3].includes(m.oct)) return `oct ${JSON.stringify(m.oct)}`;
      if (!(Number.isInteger(m.up) && m.up >= -2 && m.up <= 3)) return `up ${JSON.stringify(m.up)} (the plugin keeps -2 to 3, whole)`;
      return null;
    case "preset": return PRESET_IDS.has(m.id) ? null : `preset id ${JSON.stringify(m.id)} unknown`;
    case "on":
      if (typeof m.id !== "string" || !m.id) return `on with id ${JSON.stringify(m.id)}`;
      if (bytes(m.id) > ID_BYTES) return `on id ${JSON.stringify(m.id)} is ${bytes(m.id)} bytes: the plugin keeps ${ID_BYTES}`;
      // a chord button goes where Play's chords go: a preset's octave and the octave switch can take it past MIDI's top (Editor.cpp keeps -48 to 175)
      if (!(Number.isInteger(m.midi) && m.midi >= -48 && m.midi <= 175)) return `on ${m.id} with midi ${JSON.stringify(m.midi)}`;
      if (!(fin(m.v) && m.v > 0 && m.v <= 1)) return `on ${m.id} with v ${String(m.v)}`;
      return null;
    case "off":
      if (typeof m.id !== "string" || !m.id) return `off with id ${JSON.stringify(m.id)}`;
      return bytes(m.id) > ID_BYTES ? `off id ${JSON.stringify(m.id)} is ${bytes(m.id)} bytes: the plugin keeps ${ID_BYTES}` : null;
    case "prog": return Array.isArray(m.steps) && m.steps.length >= 1 && m.steps.length <= 8 && m.steps.every((s) => Number.isInteger(s) && s >= 1 && s <= 7) ? null : `prog steps ${JSON.stringify(m.steps)}`;
    case "hold": return typeof m.on === "boolean" ? null : `hold on=${JSON.stringify(m.on)}`;
    default: return null;
  }
}

/** notes the plugin holds for the face, by id, from what the face told it: an id is on or off, alloff lets all go,
 *  and the plugin lets go of everything on a new groove (dsp/player.h, changeGroove) */
function ledger(log, groove) {
  const on = new Map(), kept = new Set(), dup = [], orphan = []; // kept: the plugin's faceHeld (Editor.cpp), given back when the window opens again
  for (const e of log) {
    if (e.plugin === "groove") { if (e.groove !== groove) on.clear(); groove = e.groove; continue; }
    const m = e.m; if (!m) continue;
    if (m.t === "on") { if (on.has(m.id)) dup.push(m.id); on.set(m.id, m.midi); kept.add(m.id); }
    else if (m.t === "off") { if (!on.has(m.id)) orphan.push(m.id); on.delete(m.id); kept.delete(m.id); }
    else if (m.t === "alloff") { on.clear(); kept.clear(); }
    else if (m.t === "groove") { if (m.groove !== groove) on.clear(); groove = m.groove; }
  }
  return { open: [...on.keys()], ghost: [...kept].filter((id) => !on.has(id)), dup: [...new Set(dup)], orphan: [...new Set(orphan)] };
}

// Known findings: the cases that show them, and the kinds of trouble expected there. A case whose trouble is all
// expected prints KNOWN; one that no longer shows it prints "no longer reproduces" (fixed? then take it out).
const F = {
  F1: "an unknown arp order or rhythm in 'state' throws in grooveView (label() of an unknown name): the face never links, says hello forever and tells the plugin nothing",
  F2: "a value the picture can't use stops requestAnimationFrame for good: Height as a string or null (draw: h.toFixed), an unknown rate with the arp on (arpStep: RATES.find(...)[1])",
  F3: "a chord held by hand while the octave of Play's chords (up) changes, by a preset picked on the face or a program the host picks: the release asks for the new octave's ids, the old ones are never let go",
  F4: "'state' arriving while a key is held (the window re-shown) replaces S.held: if the plugin's list lacks the key (its hello raced ahead of the 'on'), the release sends no 'off'",
  F5: "a typed note whose keyup never comes (the window or web view loses focus while the key is down; macOS drops keyups while Cmd is held; Option changes e.key on release) is never let go: no blur handler, and keyup is matched by e.key",
  F6: "a mouse press whose pointerup was lost: the next press with the same pointerId overwrites fingers, the first note can never be released by pointer",
  F7: "a hit whose time is not a number (a short hit array, or numbers as strings) jams the head of S.onsets for good: the picture stops following notes and S.onsets grows without bound; a far-future time does the same for one entry",
  F8: "a bad 'prog' (steps outside 1-7) or a held list with a non-array entry throws while 'state' is put on the face: it never links",
  F9: "garbage from the plugin goes back to it: an out-of-range 'up' makes chord notes with midi over 127; a non-numeric value becomes NaN in 'set' (the plugin reads 0)",
  F10: "the screen's drag sends 'set' height without 'grab'/'drop': each move is its own gesture for the host's automation",
  F11: "two fingers on one key: the first to lift ends the note while the other still holds it (the plugin's ids are a set; nothing sticks)",
  F12: "a knob dragged while 'state' arrives (the window re-shown) keeps turning from where the drag began: the next 'set' undoes what the plugin just said",
  F13: "a focused button keeps the keyboard: Space or Enter after a click on Play, a preset arrow or Hold is that button again (a face Play/Stop, a new preset, Hold), and a knob keeps the arrows, PageUp/Down, Home and End after a turn",
  F14: "a 'now' with a hit far in the future or an endless length keeps it: S.onsets and S.lit hold it for good, a key stays lit",
  F15: "a JSON null message (or a non-object) from the plugin throws in fromPlugin (m.t of null)",
  F16: "the host switches the groove while a key or chord is held on the face: the face drops S.held without a word, the plugin's player lets go by itself, but its faceHeld keeps the ids: the window shows them pressed when it is opened again",
};
const KNOWN = {
  "state-unknown-order": ["F1", "pageerror", "deaf"], "state-unknown-rhythm": ["F1", "pageerror", "deaf"],
  "state-unknown-rate": ["F2", "pageerror", "raf"], "state-numbers-as-strings": ["F2", "pageerror", "raf", "malformed"], "state-height-null": ["F2", "pageerror", "raf"],
  "params-height-null": ["F2", "pageerror", "raf"], "now-wheel-string": ["F2", "pageerror", "raf"],
  "stuck-preset-switch-chord-held-up-changes": ["F3", "stuck"], "stuck-host-program-chord-held-up-changes": ["F3", "stuck"],
  "stuck-state-while-key-held-race": ["F4", "stuck"], "stuck-typed-key-focus-lost": ["F5", "stuck"], "stuck-typed-key-option-release": ["F5", "stuck"], "stuck-typed-key-cmd-swallows-keyup": ["F5", "stuck"],
  "stuck-lost-pointerup-then-press": ["F6", "stuck"],
  "now-hit-short": ["F7", "growth"], "now-hit-strings": ["F7", "growth"], "now-hit-times": ["F14", "growth"], "flood-far-future-hits": ["F14", "growth"],
  "state-bad-prog": ["F8", "pageerror", "deaf"], "state-held-not-arrays": ["F8", "pageerror", "deaf"],
  "params-out-of-range": ["F9", "malformed"], "params-not-numbers": ["F9", "malformed", "pageerror"],
  "knob-screen-drag-height": ["F10", "gesture"], "stuck-two-fingers-one-key": ["F11", "early"],
  "stuck-host-program-key-held-groove-changes": ["F16", "ghost"],
  "knob-drag-while-state": ["F12", "override"], "keyboard-keys": ["F13", "keys"], "now-hits-not-array": ["F15", "pageerror"], "unknown-messages": ["F15", "pageerror"],
};

// ---------- the stand-in plugin, in the page before the face's script ----------
const INIT = () => {
  const listeners = [];
  window.__told = [];
  // the face's own drawing loop, counted: a frame that throws never asks for the next one
  const rafOrig = window.requestAnimationFrame.bind(window);
  window.__rafOrig = rafOrig;
  const R = (window.__raf = { calls: 0, done: 0, work: new Float64Array(1 << 16), n: 0 });
  window.requestAnimationFrame = (cb) => { R.calls++; return rafOrig((t) => { const s = performance.now(); cb(t); R.work[R.n++ & 0xffff] = performance.now() - s; R.done++; }); };
  const fr = CanvasRenderingContext2D.prototype.fillRect;
  window.__draws = 0;
  CanvasRenderingContext2D.prototype.fillRect = function (...a) { window.__draws++; return fr.apply(this, a); };
  // as JUCE's backend (juce_gui_extra/native/javascript): to the plugin as JSON, from it through JSON.parse
  window.__JUCE__ = { backend: {
    emitEvent(eventId, payload) { window.__told.push({ id: eventId, m: payload && typeof payload === "object" ? { ...payload } : payload, json: JSON.stringify({ eventId, payload }), at: performance.now() }); },
    addEventListener(eventId, fn) { listeners.push(fn); return [eventId, listeners.length - 1]; },
    removeEventListener() {},
    emitByBackend(eventId, text) { const o = JSON.parse(text); for (const fn of listeners) fn(o); },
  } };
  // raw: past the JSON (NaN, undefined), which a real plugin can't do
  window.__say = (m, raw = false) => {
    try { if (raw) for (const fn of listeners) fn(m); else window.__JUCE__.backend.emitByBackend("rs", JSON.stringify(m)); }
    catch (e) { setTimeout(() => { throw e; }); } // the face's error, as it is in the web view: the page's, not the plugin's
  };
};

// ---------- the browser ----------
function playwright() {
  const tries = [import.meta.url, process.env.NODE_PATH, (() => { try { return execSync("npm root -g", { stdio: ["ignore", "pipe", "ignore"] }).toString().trim(); } catch { return ""; } })(), "/usr/lib/node_modules"];
  for (const t of tries.filter(Boolean)) { try { return createRequire(t.startsWith("file:") ? t : join(t, "x.js"))("playwright"); } catch { /* the next */ } }
  throw new Error("Playwright not found (npm i playwright, or set NODE_PATH to the global node_modules)");
}
const pw = playwright();
async function launch(name) {
  const type = pw[name];
  try { return await type.launch(); } catch (e) {
    if (name === "chromium" && process.env.PLAYWRIGHT_BROWSERS_PATH) { try { return await type.launch({ executablePath: `${process.env.PLAYWRIGHT_BROWSERS_PATH}/chromium` }); } catch { /* below */ } }
    return String(e.message).split("\n")[0];
  }
}

const server = await serve(ROOT, [join(ROOT, "web"), join(ROOT, "web/fonts")]);
const URL_ = `${server.url}plugin/ui/index.html`;
let browser = null, browserName = "", STATES = null;
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

/** the face in a fresh page, linked by a 'state' as the plugin sends it (or not linked: link = null) */
async function face({ link = "pad", touch = false } = {}) {
  const ctx = await browser.newContext({ viewport: { width: 988, height: 681 }, hasTouch: touch, deviceScaleFactor: 1 });
  const page = await ctx.newPage();
  await page.addInitScript(INIT);
  const f = { page, ctx, errors: [], log: [], groove: null, cdp: null };
  page.on("pageerror", (e) => f.errors.push(`page error: ${e.message}`));
  page.on("console", (m) => { if (m.type() === "error") f.errors.push(`console error: ${m.text()}`); });
  page.on("crash", () => f.errors.push("the page crashed"));
  await page.goto(URL_);
  await page.waitForFunction(() => document.querySelector("[data-synth]")?.synth);
  await page.waitForFunction(() => { try { document.querySelector("[data-synth]").synth.stack(1000, 16); return true; } catch { return false; } });
  // a knob's double tap compares with a last tap at 0: a press in the page's first 320 ms counts as one. Let it settle.
  await page.waitForFunction(() => performance.now() > 700);
  if (browserName === "chromium") f.cdp = await ctx.newCDPSession(page);
  if (!STATES) {
    STATES = await page.evaluate(() => Object.fromEntries(document.querySelector("[data-synth]").synth.presets.map((pr) => { const p = pr.p; return [pr.id, { t: "state", p: { height: p.height, shape: p.shape, bright: p.bright, phase: p.phase, attack: p.attack, decay: p.decay, release: p.release, width: p.width, reverb: p.reverb, size: p.size, echo: p.echo, etime: p.etime, voices: p.voices, late: p.late, groove: p.groove, order: p.arp.order, rhythm: p.arp.rhythm, rate: p.arp.rate, oct: p.arp.oct, follow: p.follow, up: p.up }, preset: pr.id, prog: [1, 6, 3, 7], held: [], hold: false, playing: false, build: "stress" }]; })));
    PRESET_IDS = new Set(Object.keys(STATES));
  }
  f.told = async () => { const t = await page.evaluate(() => window.__told.splice(0)); f.log.push(...t); return t; };
  f.say = async (m, raw = false) => { if (m && typeof m === "object" && m.p && "groove" in m.p) { await f.told(); f.log.push({ plugin: "groove", groove: m.p.groove }); } await page.evaluate(([m, raw]) => window.__say(m, raw), [m, raw]); };
  f.S = () => page.evaluate(() => { const s = document.querySelector("[data-synth]").synth.state; return { held: [...s.held.keys()], latched: [...s.latched], onsets: s.onsets.length, lit: s.lit.length, show: s.show, height: s.height, groove: s.groove, up: s.up, preset: s.preset, octave: s.octave, hold: s.hold, playing: s.playing }; });
  f.box = async (sel) => { const b = await page.locator(sel).first().boundingBox(); if (!b) throw new Error(`no box for ${sel}`); return b; };
  f.key = async (st) => { const b = await f.box(`[data-key="${st}"]`); return { x: b.x + b.width / 2, y: b.y + b.height - 6 }; };
  f.at = async (sel) => { const b = await f.box(sel); return { x: b.x + b.width / 2, y: b.y + b.height / 2 }; };
  f.click = (sel) => page.evaluate((sel) => document.querySelector(sel).click(), sel); // another finger, or the keyboard: the face's click handler
  if (link) { f.groove = STATES[link].p.groove; await f.say(STATES[link]); await sleep(50); await f.told(); f.log = []; }
  return f;
}

/** touch through the DevTools protocol: several fingers at once */
function fingers(f) {
  const pts = new Map();
  const send = (type) => f.cdp.send("Input.dispatchTouchEvent", { type, touchPoints: [...pts.values()] });
  return {
    down: async (id, { x, y }) => { pts.set(id, { x, y, id, radiusX: 2, radiusY: 2, force: 1 }); await send("touchStart"); },
    move: async (id, { x, y }) => { pts.set(id, { ...pts.get(id), x, y }); await send("touchMove"); },
    up: async (id) => { const p = pts.get(id); pts.delete(id); await f.cdp.send("Input.dispatchTouchEvent", { type: "touchEnd", touchPoints: [p] }); }, // touchEnd lets go of the points it names
    cancel: async () => { pts.clear(); await f.cdp.send("Input.dispatchTouchEvent", { type: "touchCancel", touchPoints: [] }); },
  };
}

/** is the face still drawing? Its loop asks for frames, and frames finish */
async function alive(f) {
  return f.page.evaluate(() => new Promise((done) => {
    const s = document.querySelector("[data-synth]").synth.state, was = s.notes, r0 = window.__raf.calls, d0 = window.__raf.done, w0 = window.__draws;
    s.notes = 1; // sounding: it draws every frame
    setTimeout(() => { s.notes = was; done({ calls: window.__raf.calls - r0, done: window.__raf.done - d0, draws: window.__draws - w0 }); }, 400);
  }));
}

/** afterwards: turn a knob, press a key and a chord, pick a preset by the arrow and from the list; what is told? */
async function sane(f) {
  const out = [], page = f.page;
  await f.told();
  const d = await f.at('.knob[data-k="width"] .dial');
  await page.mouse.move(d.x, d.y); await page.mouse.down(); await page.mouse.move(d.x + 30, d.y, { steps: 3 }); await page.mouse.up();
  let t = (await f.told()).map((e) => e.m);
  if (!t.length) out.push({ cat: "deaf", text: "a knob turned: the face told the plugin nothing" });
  else if (t[0].t !== "grab" || t.at(-1).t !== "drop" || !t.some((m) => m.t === "set" && m.k === "width")) out.push({ cat: "deaf", text: `a knob turned: ${t.map((m) => m.t).join(",")}` });
  const k = await f.key(0);
  await page.mouse.move(k.x, k.y); await page.mouse.down(); await sleep(30); await page.mouse.up();
  t = (await f.told()).map((e) => e.m);
  const ons = t.filter((m) => m.t === "on"), offs = t.filter((m) => m.t === "off");
  if (!t.length) out.push({ cat: "deaf", text: "a key pressed: the face told the plugin nothing" });
  else if (ons.length !== 1 || offs.length !== 1 || ons[0].id !== offs[0].id) out.push({ cat: "deaf", text: `a key pressed: ${t.map((m) => `${m.t} ${m.id ?? ""}`).join(", ")}` });
  const c = await f.at("[data-chord]");
  await page.mouse.move(c.x, c.y); await page.mouse.down(); await sleep(30); await page.mouse.up();
  await f.told();
  await page.click("#rs-next");
  t = (await f.told()).map((e) => e.m);
  if (!t.length) out.push({ cat: "deaf", text: "the next preset: the face told the plugin nothing" });
  else if (t.at(-1).t !== "preset" || t.filter((m) => m.t === "set").length !== 15) out.push({ cat: "deaf", text: `the next preset: ${t.map((m) => m.t).join(",")}` });
  await page.click("#rs-pname"); await page.click('[data-pick="pad"]');
  t = (await f.told()).map((e) => e.m);
  if (!t.length || t.at(-1).t !== "preset" || t.at(-1).id !== "pad") out.push({ cat: "deaf", text: `a preset from the list: ${t.map((m) => m.t).join(",") || "nothing told"}` });
  return out;
}

/** every message told so far: well formed? every note let go? */
function audit(f, { stuck = true } = {}) {
  const out = [], seen = new Set();
  for (const e of f.log) {
    if (!e.m) continue;
    const bad = malformed(e.m);
    if (bad && !seen.has(bad)) { seen.add(bad); out.push({ cat: "malformed", text: bad }); }
  }
  if (stuck) {
    const l = ledger(f.log, f.groove);
    if (l.open.length) out.push({ cat: "stuck", text: `'on' never let go: ${l.open.join(", ")}` });
    if (l.ghost.length) out.push({ cat: "ghost", text: `the plugin let go of ${l.ghost.join(", ")} on its own (a new groove), but the face never said 'off': its faceHeld keeps them, and the window shows them pressed when it opens again` });
    f.info.push(...(l.dup.length ? [`duplicate 'on' for ${l.dup.join(", ")}`] : []), ...(l.orphan.length ? [`'off' without 'on' for ${l.orphan.join(", ")}`] : []));
  }
  return out;
}

// ---------- the cases ----------
const results = [];
const idsSeen = new Map();
async function run(section, name, real, body, { touch = false, link = "pad", chromiumOnly = false } = {}) {
  if (ONLY && !name.includes(ONLY) && !section.includes(ONLY)) return;
  if (chromiumOnly && browserName !== "chromium") { results.push({ browser: browserName, section, name, real, status: "skip", problems: [], info: ["needs the DevTools protocol"] }); return; }
  const r = { browser: browserName, section, name, real, problems: [], info: [], status: "ok" };
  let f = null;
  const t0 = Date.now();
  try {
    f = await face({ link, touch });
    f.info = r.info;
    r.problems.push(...((await body(f, r)) ?? []));
    await sleep(60); await f.told();
    for (const e of f.log) if (e.m && (e.m.t === "on" || e.m.t === "off")) idsSeen.set(e.m.id, Math.max(idsSeen.get(e.m.id) ?? 0, bytes(e.m.id)));
  } catch (e) {
    r.problems.push({ cat: "harness", text: `the test broke: ${String(e.message ?? e).split("\n")[0]}` });
  }
  if (f) {
    for (const e of [...new Set(f.errors)].slice(0, 4)) r.problems.push({ cat: "pageerror", text: e.slice(0, 220) });
    await f.ctx.close().catch(() => {});
  }
  r.ms = Date.now() - t0;
  const known = KNOWN[name], cats = new Set(r.problems.map((p) => p.cat));
  r.finding = known?.[0];
  const expected = new Set(known?.slice(1) ?? []);
  if ([...cats].some((c) => c === "harness")) r.status = browserName === "chromium" ? "FAIL" : "skip";
  else if ([...cats].some((c) => c === "pageerror" && !expected.has(c))) r.status = "FAIL";
  else if ([...cats].some((c) => !expected.has(c))) r.status = "NEW";
  else if (cats.size) r.status = "KNOWN";
  else if (known) r.status = "gone";
  results.push(r);
  const tag = { ok: "ok   ", KNOWN: "KNOWN", NEW: "NEW  ", FAIL: "FAIL ", gone: "ok?  ", skip: "skip " }[r.status];
  console.log(`${tag} ${section} ${name}${r.finding && r.status !== "ok" ? ` [${r.finding}]` : ""}${r.status === "gone" ? ` (known ${r.finding} no longer reproduces: fixed? take it out of KNOWN)` : ""}`);
  for (const p of r.problems) console.log(`        ${p.cat}: ${p.text}`);
  for (const i of r.info) console.log(`        info: ${i}`);
}

/** the usual ending of a message case: still drawing, still telling sane things */
async function after(f) {
  const out = [];
  const a = await alive(f);
  if (a.calls < 3 || a.done < 3) out.push({ cat: "raf", text: `the picture stopped: ${a.calls} frames asked, ${a.done} finished in 0.4 s` });
  out.push(...(await sane(f)));
  const hellos = f.log.filter((e) => e.m?.t === "hello").length;
  if (hellos) f.info.push(`${hellos} hello(s) after the link`);
  out.push(...audit(f));
  return out;
}
const S0 = (id, more = {}, p = {}) => ({ ...STATES[id], ...more, p: { ...STATES[id].p, ...p } });
const stringsOf = (o) => Object.fromEntries(Object.entries(o).map(([k, v]) => [k, typeof v === "number" ? String(v) : v]));

async function messageCases() {
  const M = (name, real, msgs, opts = {}) => run("messages", name, real, async (f) => {
    for (const m of typeof msgs === "function" ? msgs() : msgs) await f.say(m, opts.raw);
    await sleep(250);
    const out = opts.check ? (await opts.check(f)) ?? [] : [];
    return [...out, ...(await after(f))];
  }, { link: opts.link === undefined ? "pad" : opts.link });

  await M("state-missing-fields", false, [{ t: "state" }]);
  await M("state-only-height", false, [{ t: "state", p: { height: 1500 } }]);
  await M("state-empty-p", false, [{ t: "state", p: {} }]);
  await M("state-unknown-preset", false, () => [S0("pad", { preset: "future-preset" })]);
  await M("state-unknown-groove", false, () => [S0("pad", {}, { groove: "swing" })]);
  await M("state-unknown-order", false, () => [S0("trance", {}, { order: "spiral" })], { link: null });
  await M("state-unknown-rhythm", false, () => [S0("trance", {}, { rhythm: "clave" })], { link: null });
  await M("state-unknown-rate", false, () => [S0("trance", {}, { rate: "1/32" })]);
  await M("state-numbers-as-strings", false, () => [{ ...S0("pad"), p: stringsOf(STATES.pad.p) }]);
  await M("state-height-null", false, () => [S0("pad", {}, { height: null })]); // a NaN in the plugin arrives as null (JUCE's JSON)
  await M("state-bad-prog", false, () => [S0("pad", { prog: [0, 9] })], { link: null });
  await M("state-held-odd", false, () => [S0("pad", { held: [["k60"], "k61", [null, 62, 0.8]] })]);
  await M("state-held-not-arrays", false, () => [S0("pad", { held: [5] })], { link: null });
  await M("state-held-long-id", false, () => [S0("pad", { held: [[`c1:${"x".repeat(30)}`, 60, 0.8]], hold: true })], {
    check: async (f) => { await f.told(); await f.click("#rs-change"); const t = (await f.told()).map((e) => e.m); const long = t.filter((m) => m.t === "off" && bytes(m.id) > ID_BYTES); if (long.length) f.info.push(`Change chords sent 'off' for a ${bytes(long[0].id)}-byte id from the plugin's held list (the plugin truncates both its 'on' and this 'off' the same way, so they still meet)`); f.log = f.log.filter((e) => !(e.m?.t === "off" && bytes(e.m.id) > ID_BYTES)); await f.click("#rs-hold"); },
  });
  await M("state-repeated-x300", true, () => Array.from({ length: 300 }, () => S0("pad")));
  await M("params-before-state", false, () => [{ t: "params", p: { bright: 9000, groove: "arp" } }, { t: "params", p: { height: 2000 }, preset: "glass" }], {
    link: null,
    check: async (f) => { await sleep(500); const t = await f.told(); f.info.push(`before 'state': ${t.filter((e) => e.m.t === "hello").length} hello(s), ${t.filter((e) => e.m.t !== "hello").length} other`); f.groove = STATES.pad.p.groove; await f.say(STATES.pad); await sleep(500); f.log = []; await f.told(); },
  });
  await M("params-unknown-keys", false, [{ t: "params", p: { foo: 1, bar: "x", baz: null, nested: { a: 1 }, toString: 5 } }]);
  await M("params-null-values", false, [{ t: "params", p: { bright: null, width: null, attack: null } }]);
  await M("params-height-null", false, [{ t: "params", p: { height: null } }]);
  await M("params-out-of-range", false, [{ t: "params", p: { height: 1e9, width: -5, voices: 7, etime: 9, late: 3, oct: 0, up: 99 } }]);
  await M("params-not-numbers", false, [{ t: "params", p: { width: "wide", bright: "abc", up: "x" } }]);
  await M("params-program-change", true, () => [{ t: "params", p: STATES.glass.p, preset: "glass" }, { t: "params", p: {}, preset: "pluck" }]);
  await M("now-negative-tick", true, [{ t: "now", hits: [], notes: 0, playing: true, tick: -48, wheel: -1 }, { t: "now", hits: [], notes: 0, playing: true, tick: -1e12, wheel: -1 }]);
  await M("now-tick-odd", false, [{ t: "now", hits: [], notes: 0, playing: true, tick: null, wheel: -1 }, { t: "now", hits: [], notes: 0, playing: true, tick: "60", wheel: -1 }, { t: "now", hits: [], notes: 0, playing: true, wheel: -1 }, { t: "now", tick: NaN, playing: true }], { raw: true });
  await M("now-wheel-out-of-range", false, [1e9, 6001, 0.001, 1e-300, 1e308].map((w) => ({ t: "now", hits: [], notes: 0, playing: false, tick: 0, wheel: w })));
  await M("now-wheel-null", false, [{ t: "now", hits: [], notes: 0, playing: false, tick: 0, wheel: null }]);
  await M("now-wheel-string", false, [{ t: "now", hits: [], notes: 0, playing: false, tick: 0, wheel: "2500" }]);
  await M("now-notes-odd", false, [-1, "3", null, 1e9].map((n) => ({ t: "now", hits: [], notes: n, playing: false, tick: 0, wheel: -1 })));
  await M("now-hit-times", false, [{ t: "now", hits: [[60, -5, 0.2], [62, -1e9, 0.2], [64, 1e9, 0.2], [65, 0, -1], [67, 0, 1e9], [69, 0.01, 0]], notes: 1, playing: true, tick: 0, wheel: -1 }], {
    check: async (f) => { await sleep(1000); const s = await f.S(); const lit = await f.page.evaluate(() => [...document.querySelectorAll("[data-key].auto")].map((b) => b.dataset.key)); f.info.push(`after 1 s: S.onsets ${s.onsets}, S.lit ${s.lit}, keys lit ${lit.join(",") || "none"}`); return s.onsets || s.lit ? [{ cat: "growth", text: `hits that never end stay: S.onsets ${s.onsets} (a hit 1e9 s ahead), S.lit ${s.lit} (a hit 1e9 s long; its key stays lit)` }] : []; },
  });
  const jam = (hit) => async (f) => {
    const before = await f.S();
    await f.page.evaluate(() => new Promise((done) => { let i = 0; const go = () => { window.__say({ t: "now", hits: [[60 + (i % 12), 0.01, 0.2]], notes: 1, playing: true, tick: i, wheel: -1 }); if (++i < 40) setTimeout(go, 50); else done(); }; go(); }));
    await sleep(300); const s = await f.S();
    f.info.push(`after one bad hit ${JSON.stringify(hit)} and 40 good ones over 2 s: S.onsets ${s.onsets}, the note shown ${s.show.at === before.show.at ? "never changed" : "changed"}`);
    return s.onsets > 5 ? [{ cat: "growth", text: `S.onsets keeps ${s.onsets} hits that are due: the bad one blocks the head of the queue, the picture stops following notes` }] : [];
  };
  await M("now-hit-short", false, [{ t: "now", hits: [[60]], notes: 1, playing: true, tick: 0, wheel: -1 }], { check: jam([60]) });
  await M("now-hit-strings", false, [{ t: "now", hits: [["60", "0.01", "0.2"]], notes: 1, playing: true, tick: 0, wheel: -1 }], { check: jam(["60", "0.01", "0.2"]) });
  await M("now-hits-not-array", false, [{ t: "now", hits: 5, notes: 1, playing: true, tick: 0, wheel: -1 }, { t: "now", hits: [5], notes: 1, playing: true, tick: 0, wheel: -1 }]);
  await M("now-256-hits", true, () => [{ t: "now", hits: Array.from({ length: 256 }, (_, i) => [36 + (i % 60), (i % 40) / 1000, 0.2]), notes: 8, playing: true, tick: 12, wheel: -1 }]);
  await M("unknown-messages", false, [{ t: "future", x: 1 }, { t: 5 }, {}, null, "text", 7]);
  // 10,000 hits in one message
  await run("messages", "now-10000-hits", false, async (f) => {
    const r = await f.page.evaluate(() => new Promise((done) => {
      const hits = Array.from({ length: 10000 }, (_, i) => [36 + (i * 7) % 60, ((i * 7919) % 500) / 1000, 0.2]);
      const s = performance.now(); window.__say({ t: "now", hits, notes: 8, playing: true, tick: 0, wheel: -1 }); const took = performance.now() - s;
      const S = document.querySelector("[data-synth]").synth.state, n0 = window.__raf.n, peak = { onsets: S.onsets.length, lit: S.lit.length };
      setTimeout(() => { const R = window.__raf, w = Array.from(R.work.slice(n0 & 0xffff, R.n & 0xffff)); done({ took, peak, after: { onsets: S.onsets.length, lit: S.lit.length }, worst: Math.max(0, ...w) }); }, 1500);
    }));
    f.info.push(`handled in ${r.took.toFixed(0)} ms; S.onsets ${r.peak.onsets} and S.lit ${r.peak.lit} at once, ${r.after.onsets} and ${r.after.lit} 1.5 s later; slowest frame of the face ${r.worst.toFixed(1)} ms`);
    const out = [];
    if (r.took > 1000) out.push({ cat: "slow", text: `one 'now' with 10,000 hits took ${r.took.toFixed(0)} ms` });
    if (r.after.onsets || r.after.lit) out.push({ cat: "growth", text: `left over after 1.5 s: ${r.after.onsets} onsets, ${r.after.lit} lit` });
    return [...out, ...(await after(f))];
  });
}

// ---------- notes from the face that might never be let go ----------
async function stuckCases() {
  const P = (name, real, body, opts) => run("stuck", name, real, async (f) => { const out = (await body(f)) ?? []; await sleep(80); await f.told(); const s = await f.S(); if (s.held.length) f.info.push(`the face still shows held: ${s.held.join(", ")}`); return [...out, ...audit(f)]; }, opts);
  const press = async (f, at, ms = 40) => { await f.page.mouse.move(at.x, at.y); await f.page.mouse.down(); await sleep(ms); };
  const release = async (f) => { await f.page.mouse.up(); await sleep(40); };

  await P("stuck-key-click", true, async (f) => { await press(f, await f.key(0)); await release(f); });
  await P("stuck-key-glide", true, async (f) => { await press(f, await f.key(0)); const e = await f.key(7); await f.page.mouse.move(e.x, e.y, { steps: 12 }); await release(f); });
  await P("stuck-key-leave-window-left", true, async (f) => { await press(f, await f.key(0)); await f.page.mouse.move(-40, 640, { steps: 6 }); await release(f); });
  await P("stuck-key-leave-window-below", true, async (f) => { await press(f, await f.key(2)); await f.page.mouse.move(400, 900, { steps: 6 }); await release(f); });
  await P("stuck-key-right-button", true, async (f) => { const k = await f.key(0); await f.page.mouse.move(k.x, k.y); await f.page.mouse.down({ button: "right" }); await sleep(40); await f.page.mouse.up({ button: "right" }); });
  await P("stuck-lost-pointerup-then-press", true, async (f) => {
    // a mouse's pointerId is always 1: if the release of one press never reaches the page, the next press takes its place
    await f.page.evaluate(() => { const ev = (type, el) => { const r = el.getBoundingClientRect(); el.dispatchEvent(new PointerEvent(type, { bubbles: true, cancelable: true, pointerId: 1, pointerType: "mouse", isPrimary: true, clientX: r.x + r.width / 2, clientY: r.y + r.height - 6, button: 0, buttons: type === "pointerup" ? 0 : 1 })); };
      const a = document.querySelector('[data-key="0"]'), b = document.querySelector('[data-key="4"]'); ev("pointerdown", a); ev("pointerdown", b); ev("pointerup", b); });
  });
  await P("stuck-key-pointercancel", true, async (f) => { const t = fingers(f); await t.down(1, await f.key(0)); await sleep(40); await t.cancel(); }, { touch: true, chromiumOnly: true });
  await P("stuck-two-fingers-one-key", true, async (f) => {
    const t = fingers(f), k = await f.key(0);
    await t.down(1, k); await t.down(2, { x: k.x + 4, y: k.y - 4 }); await sleep(40); await t.up(1); await f.told();
    const s = await f.S(), cut = !s.held.includes("k60");
    await sleep(40); await t.up(2);
    return cut ? [{ cat: "early", text: "the first finger to lift ended k60 while the second still held it" }] : [];
  }, { touch: true, chromiumOnly: true });
  await P("stuck-two-fingers-glide-onto-held-key", true, async (f) => { const t = fingers(f); await t.down(1, await f.key(0)); await t.down(2, await f.key(4)); await sleep(30); await t.move(1, await f.key(4)); await sleep(30); await t.up(2); await sleep(30); await t.up(1); }, { touch: true, chromiumOnly: true });
  await P("stuck-two-fingers-two-keys", true, async (f) => { const t = fingers(f); await t.down(1, await f.key(0)); await t.down(2, await f.key(4)); await sleep(30); await t.up(1); await sleep(30); await t.up(2); }, { touch: true, chromiumOnly: true });
  await P("stuck-chord-click", true, async (f) => { await press(f, await f.at('[data-chord="1"]')); await release(f); });
  await P("stuck-chord-hold-on-toggles", true, async (f) => {
    await f.page.click("#rs-hold"); await f.page.click('[data-chord="1"]'); await f.page.click('[data-chord="1"]'); await f.page.click('[data-chord="6"]'); await f.page.click('[data-chord="3"]');
    await f.page.click("#rs-hold");
  });
  await P("stuck-chord-held-then-hold-on-and-off", true, async (f) => { await press(f, await f.at('[data-chord="1"]')); await f.click("#rs-hold"); await release(f); await f.click("#rs-hold"); });
  await P("stuck-key-held-hold-on-then-off-glide", true, async (f) => { await f.click("#rs-hold"); const t = fingers(f); await t.down(1, await f.key(0)); await sleep(30); await f.click("#rs-hold"); await t.move(1, await f.key(4)); await sleep(30); await t.up(1); }, { touch: true, chromiumOnly: true });
  await P("stuck-groove-switch-key-held", true, async (f) => { await press(f, await f.key(0)); await f.click('[data-groove="arp"]'); await release(f); });
  await P("stuck-groove-switch-typed-key-held", true, async (f) => { await f.page.keyboard.down("a"); await f.click('[data-groove="stabs"]'); await f.page.keyboard.up("a"); });
  await P("stuck-preset-switch-key-held", true, async (f) => { await press(f, await f.key(0)); await f.click("#rs-next"); await release(f); }); // pad to trackpad: the same groove, nothing let go by the switch
  await P("stuck-preset-switch-chord-held", true, async (f) => { await press(f, await f.at('[data-chord="1"]')); await f.click("#rs-next"); await release(f); });
  await P("stuck-preset-switch-chord-held-up-changes", true, async (f) => { await press(f, await f.at('[data-chord="1"]')); await f.click("#rs-next"); await release(f); }, { link: "ptop" }); // Prime chime (One A, up 2) to Listen to the primes (One A, up 0)
  await P("stuck-host-program-chord-held-up-changes", true, async (f) => { await press(f, await f.at('[data-chord="1"]')); await f.say({ t: "params", p: STATES.primes.p, preset: "primes" }); await sleep(30); await release(f); }, { link: "ptop" });
  await P("stuck-host-program-key-held-groove-changes", true, async (f) => { await press(f, await f.key(0)); await f.say({ t: "params", p: STATES.trance.p, preset: "trance" }); await sleep(30); await release(f); });
  await P("stuck-state-while-key-held", true, async (f) => { await press(f, await f.key(0)); await f.told(); await f.say(S0("pad", { held: [["k60", 60, 0.8]] })); await sleep(30); await release(f); });
  await P("stuck-state-while-key-held-race", true, async (f) => { await press(f, await f.key(0)); await f.say(S0("pad", { held: [] })); await sleep(30); await release(f); });
  await P("stuck-state-while-chord-held-hold-on", true, async (f) => {
    await f.page.click("#rs-hold"); await f.page.click('[data-chord="1"]'); await f.told();
    const held = await f.page.evaluate(() => [...document.querySelector("[data-synth]").synth.state.held].map(([id, n]) => [id, n.midi, n.v]));
    await f.say(S0("pad", { held, hold: true })); await sleep(30); await f.page.click("#rs-hold");
  });
  await P("stuck-typed-key", true, async (f) => { await f.page.keyboard.down("a"); await sleep(30); await f.page.keyboard.up("a"); });
  await P("stuck-typed-key-octave-change", true, async (f) => { await f.page.keyboard.down("a"); await f.page.keyboard.press("x"); await f.page.keyboard.up("a"); });
  await P("stuck-typed-key-focus-lost", true, async (f) => {
    // the key goes down in the face, then the host takes the focus (a click in its window): the keyup goes there
    await f.page.keyboard.down("a"); await sleep(30);
    await f.page.evaluate(() => { window.dispatchEvent(new FocusEvent("blur")); Object.defineProperty(document, "visibilityState", { value: "hidden", configurable: true }); document.dispatchEvent(new Event("visibilitychange")); });
    await sleep(60);
  });
  await P("stuck-typed-key-option-release", true, async (f) => {
    // on a Mac, Option held when the key comes up makes e.key "å" (e.code stays KeyA)
    await f.page.evaluate(() => { const k = (type, key, alt) => window.dispatchEvent(new KeyboardEvent(type, { key, code: "KeyA", altKey: alt, bubbles: true })); k("keydown", "a", false); k("keydown", "Alt", true); k("keyup", "å", true); k("keyup", "Alt", false); });
  });
  await P("stuck-typed-key-cmd-swallows-keyup", true, async (f) => {
    // macOS sends no keyup for a key released while Cmd is held (keydown a, Cmd down, a up unseen, Cmd up)
    await f.page.evaluate(() => { const k = (type, key, meta) => window.dispatchEvent(new KeyboardEvent(type, { key, code: key === "Meta" ? "MetaLeft" : "KeyA", metaKey: meta, bubbles: true })); k("keydown", "a", false); k("keydown", "Meta", true); k("keyup", "Meta", false); });
  });
  await P("stuck-key-held-octave-button", true, async (f) => { const t = fingers(f); await t.down(1, await f.key(0)); await sleep(30); await f.click("#rs-octUp"); await t.move(1, await f.key(4)); await sleep(30); await t.up(1); }, { touch: true, chromiumOnly: true });
  await P("stuck-key-held-zeros-button", true, async (f) => { await press(f, await f.key(0)); await f.click("#rs-zeros"); await release(f); });
  await P("stuck-chord-held-change-chords", true, async (f) => { await press(f, await f.at('[data-chord="1"]')); await f.click("#rs-change"); await release(f); });
  await P("stuck-touch-key-leaves-window", true, async (f) => { const t = fingers(f); await t.down(1, await f.key(0)); await t.move(1, { x: 300, y: 670 }); await t.move(1, { x: 300, y: 679 }); await sleep(30); await t.up(1); }, { touch: true, chromiumOnly: true });
}

// ---------- the window shown again in the middle of a drag ----------
async function knobCases() {
  await run("knob", "knob-drag-while-state", true, async (f) => {
    const d = await f.at('.knob[data-k="width"] .dial'), page = f.page;
    await page.mouse.move(d.x, d.y); await page.mouse.down(); await page.mouse.move(d.x + 20, d.y, { steps: 2 }); await f.told();
    const mid = (await f.page.evaluate(() => document.querySelector("[data-synth]").synth.params.width));
    await f.say(S0("pad", {}, { width: 0.3 })); // the window re-shown, and the host had set width to 30%
    const shown = await f.page.evaluate(() => document.querySelector("[data-synth]").synth.params.width);
    await page.mouse.move(d.x + 24, d.y, { steps: 1 }); const firstAfter = (await f.told()).map((e) => e.m).find((m) => m.t === "set");
    await page.mouse.move(d.x + 40, d.y, { steps: 2 }); await page.mouse.up(); await f.told();
    const k = f.log.map((e) => e.m).filter((m) => m && (m.t === "grab" || m.t === "drop") && m.k === "width");
    const out = [];
    if (k.filter((m) => m.t === "grab").length !== k.filter((m) => m.t === "drop").length) out.push({ cat: "gesture", text: `grab/drop for width: ${k.map((m) => m.t).join(",")}` });
    f.info.push(`width ${mid.toFixed(3)} mid-drag, the state said 0.300, the face showed ${shown.toFixed(3)}, the next move sent ${firstAfter ? firstAfter.v.toFixed(3) : "nothing"}`);
    if (firstAfter && Math.abs(firstAfter.v - 0.3) > 0.05) out.push({ cat: "override", text: `the first 'set' after the state was ${firstAfter.v.toFixed(3)}: the drag goes on from where it began, not from 0.300` });
    return [...out, ...audit(f)];
  });
  await run("knob", "knob-drag-before-link", true, async (f) => {
    const d = await f.at('.knob[data-k="width"] .dial'), page = f.page;
    await page.mouse.move(d.x, d.y); await page.mouse.down(); await page.mouse.move(d.x + 20, d.y, { steps: 2 });
    f.groove = "held"; await f.say(STATES.pad); await page.mouse.move(d.x + 40, d.y, { steps: 2 }); await page.mouse.up(); await f.told();
    const t = f.log.map((e) => e.m).filter((m) => m && m.t !== "hello");
    f.info.push(`told after the link: ${t.map((m) => m.t).join(",")} (a 'drop' without its 'grab' is ignored by the plugin)`);
    return audit(f);
  }, { link: null });
  await run("knob", "knob-double-tap-and-cancel", true, async (f) => {
    const d = await f.at('.knob[data-k="width"] .dial'), page = f.page;
    await page.mouse.move(d.x, d.y); await page.mouse.down(); await page.mouse.move(d.x + 30, d.y, { steps: 2 }); await page.mouse.up();
    await page.mouse.click(d.x, d.y); await page.mouse.click(d.x, d.y); // a double tap: back to the preset's value
    await page.evaluate(() => { const el = document.querySelector('.knob[data-k="width"] .dial'); el.dispatchEvent(new PointerEvent("pointercancel", { bubbles: true, pointerId: 1, pointerType: "mouse" })); });
    await f.told();
    const k = f.log.map((e) => e.m).filter((m) => m && (m.t === "grab" || m.t === "drop"));
    const g = k.filter((m) => m.t === "grab").length, dr = k.filter((m) => m.t === "drop").length;
    f.info.push(`grab ${g}, drop ${dr}`);
    return g !== dr ? [{ cat: "gesture", text: `grab ${g} against drop ${dr}` }, ...audit(f)] : audit(f);
  });
  await run("knob", "knob-screen-drag-height", true, async (f) => {
    const c = await f.box("#rs-scr"), page = f.page;
    await page.mouse.move(c.x + c.width / 2, c.y + 100); await page.mouse.down(); await page.mouse.move(c.x + c.width / 2 + 120, c.y + 100, { steps: 6 }); await page.mouse.up(); await f.told();
    const t = f.log.map((e) => e.m);
    const sets = t.filter((m) => m.t === "set" && m.k === "height").length, gestures = t.filter((m) => (m.t === "grab" || m.t === "drop") && m.k === "height").length;
    f.info.push(`dragging the screen sent ${sets} 'set' height and ${gestures} grab/drop`);
    return sets && !gestures ? [{ cat: "gesture", text: `${sets} 'set' height without a 'grab': each one is a gesture of its own in the plugin (Editor.cpp change())` }, ...audit(f)] : audit(f);
  });
}

// ---------- the keyboard: what the face takes, and what it leaves to the host ----------
async function keyboardCases() {
  await run("keyboard", "keyboard-listeners", true, async (f) => {
    if (!f.cdp) return [];
    const list = async (expr) => { const { result } = await f.cdp.send("Runtime.evaluate", { expression: expr }); const { listeners } = await f.cdp.send("DOMDebugger.getEventListeners", { objectId: result.objectId }); return listeners.filter((l) => /^key/.test(l.type)).map((l) => `${l.type}@${l.lineNumber + 1}`); };
    f.info.push(`window: ${(await list("window")).join(" ") || "none"}; document: ${(await list("document")).join(" ") || "none"}; a dial: ${(await list("document.querySelector('.dial')")).join(" ") || "none"} (line numbers in web/riemann-synth.js)`);
    return [];
  }, { chromiumOnly: true });
  await run("keyboard", "keyboard-keys", true, async (f) => {
    const page = f.page;
    await page.evaluate(() => { window.__keys = []; window.addEventListener("keydown", (e) => window.__keys.push({ key: e.key, prevented: e.defaultPrevented, target: document.activeElement?.id || document.activeElement?.className || document.activeElement?.tagName })); });
    const KEYS = [" ", "Enter", "Tab", "ArrowLeft", "ArrowRight", "ArrowUp", "ArrowDown", "PageUp", "PageDown", "Home", "End", "Escape", "Backspace", "Delete", "a", "w", "z", "x", "l", "1", "Control+z", "Meta+s"];
    const focusOn = {
      "nothing focused": async () => page.evaluate(() => document.activeElement?.blur()),
      "after a click on Play": async () => page.click("#rs-play", { force: true }),
      "after a click on the next preset": async () => page.click("#rs-next", { force: true }),
      "after a click on Hold": async () => page.click("#rs-hold", { force: true }),
      "after turning a knob": async () => { const d = await f.at('.knob[data-k="width"] .dial'); await page.mouse.move(d.x, d.y); await page.mouse.down(); await page.mouse.move(d.x + 5, d.y); await page.mouse.up(); },
    };
    const table = [], taken = new Map();
    for (const [where, set] of Object.entries(focusOn)) {
      for (const key of KEYS) {
        await set(); await sleep(20); await f.told(); await page.evaluate(() => { window.__keys = []; });
        await page.keyboard.press(key); await sleep(40);
        const said = (await f.told()).map((e) => e.m.t), seen = await page.evaluate(() => window.__keys.splice(0));
        const prevented = seen.some((k) => k.prevented);
        if (said.length || prevented) { table.push(`${where}: ${key === " " ? "Space" : key} -> ${said.join(",") || "-"}${prevented ? " (preventDefault)" : ""}`); taken.set(key, true); }
        if (where !== "after turning a knob" && key === "Escape") await page.evaluate(() => { const s = document.querySelector("#rs-sheet"); if (s) s.hidden = true; });
      }
      if (where === "after a click on Hold") { await page.evaluate(() => document.activeElement?.blur()); if ((await f.S()).hold) await page.click("#rs-hold"); }
      if ((await f.S()).playing) await page.evaluate(() => document.querySelector("#rs-play").click());
    }
    for (const row of table) f.info.push(row);
    const host = table.filter((r) => /Space|Enter|Arrow|Page|Home|End/.test(r.split(":")[1]));
    f.log = f.log.filter((e) => e.m?.t !== "on" && e.m?.t !== "off" && e.m?.t !== "alloff"); // the notes typed here are counted in the stuck cases
    return host.length ? [{ cat: "keys", text: `keys a host would want, taken by the face or a focused control: ${host.length} of the rows above` }, ...audit(f)] : audit(f);
  });
}

// ---------- floods and minutes of messages ----------
const FLOOD = ({ seconds, rate, kind }) => new Promise((done) => {
  const S = document.querySelector("[data-synth]").synth.state, raf = window.__rafOrig, R = window.__raf;
  const make = {
    normal: (i) => ({ t: "now", hits: [[48 + (i % 24), (i % 50) / 1000, 0.2], [60 + (i % 12), (i % 37) / 1000, 0.2]], notes: 2 + (i % 3), playing: true, tick: i, wheel: i % 2000 < 1000 ? -1 : 300 + (i % 1000) * 4 }),
    long: (i) => ({ t: "now", hits: [[57 + (i % 12), 0.005, 6.6], [69, 0.005, 6.6]], notes: 2, playing: true, tick: i, wheel: -1 }),
    future: (i) => ({ t: "now", hits: [[60 + (i % 12), 1e6, 0.2]], notes: 1, playing: true, tick: i, wheel: -1 }),
  }[kind];
  const t0 = performance.now(), n0 = R.n, c0 = R.calls, gaps = [], samples = [];
  let sent = 0, last = 0, lastSample = t0;
  const frame = (t) => { if (last) gaps.push(t - last); last = t; if (performance.now() - t0 < seconds * 1000) raf(frame); };
  raf(frame);
  const stats = (a) => { const s = [...a].sort((x, y) => x - y), q = (p) => s[Math.min(s.length - 1, Math.floor(p * s.length))] ?? 0; return { n: s.length, p50: q(0.5), p95: q(0.95), p99: q(0.99), max: s.at(-1) ?? 0 }; };
  const pump = () => {
    const now = performance.now(), el = now - t0, want = Math.min(Math.floor((el * rate) / 1000), seconds * rate);
    while (sent < want) window.__say(make(sent++));
    if (now - lastSample >= 1000) { lastSample = now; samples.push({ s: Math.round(el / 1000), onsets: S.onsets.length, lit: S.lit.length }); }
    if (el < seconds * 1000) setTimeout(pump, 1);
    else setTimeout(() => done({ sent, frames: stats(gaps), work: stats(Array.from(R.work.slice(n0 & 0xffff, R.n & 0xffff))), faceFrames: R.calls - c0, samples, end: { onsets: S.onsets.length, lit: S.lit.length } }), 50);
  };
  pump();
});
async function heap(f) { if (!f.cdp) return null; await f.cdp.send("HeapProfiler.collectGarbage"); const h = await f.cdp.send("Runtime.getHeapUsage"); await f.cdp.send("Performance.enable"); const m = Object.fromEntries((await f.cdp.send("Performance.getMetrics")).metrics.map((x) => [x.name, x.value])); return { mb: h.usedSize / 2 ** 20, nodes: m.Nodes, listeners: m.JSEventListeners }; }
const mb = (h) => (h ? `${h.mb.toFixed(1)} MB, ${h.nodes} nodes, ${h.listeners} listeners` : "n/a");
/** still rising at the end, not settled: a count that grows without bound (a plateau is bounded) */
const growing = (xs) => xs.length >= 4 && xs.at(-1) > 200 && xs.at(-1) > 1.2 * xs.at(-3) + 50;

async function floodCases() {
  const FL = (name, real, kind, seconds) => run("flood", name, real, async (f) => {
    const h0 = await heap(f);
    const peaks = []; let polling = !!f.cdp;
    const poll = (async () => { while (polling) { try { peaks.push((await f.cdp.send("Runtime.getHeapUsage")).usedSize / 2 ** 20); } catch { /* closing */ } await sleep(1000); } })();
    const r = await f.page.evaluate(FLOOD, { seconds, rate: 1000, kind });
    polling = false; await poll;
    await sleep(1000);
    const h1 = await heap(f), s = await f.S();
    f.info.push(`${r.sent} 'now' in ${seconds} s; browser frames p50 ${r.frames.p50.toFixed(1)} ms, p95 ${r.frames.p95.toFixed(1)}, p99 ${r.frames.p99.toFixed(1)}, max ${r.frames.max.toFixed(1)}; the face's frame() p50 ${r.work.p50.toFixed(2)} ms, p99 ${r.work.p99.toFixed(2)}, max ${r.work.max.toFixed(1)} (${r.faceFrames} frames)`);
    f.info.push(`heap after GC ${mb(h0)} before, ${mb(h1)} after${peaks.length ? `, peak ${Math.max(...peaks).toFixed(1)} MB` : ""}`);
    f.info.push(`S.onsets/S.lit each second: ${r.samples.map((x) => `${x.onsets}/${x.lit}`).join(" ")}; 1 s after the flood ${s.onsets}/${s.lit}`);
    const out = [];
    if (growing(r.samples.map((x) => x.onsets)) || growing(r.samples.map((x) => x.lit))) out.push({ cat: "growth", text: `S.onsets/S.lit grow while the flood lasts: ${r.samples.at(0)?.onsets}/${r.samples.at(0)?.lit} to ${r.end.onsets}/${r.end.lit}` });
    if (s.onsets > 100) out.push({ cat: "growth", text: `1 s after the flood S.onsets still holds ${s.onsets} hits that will never be due` });
    if (h0 && h1 && h1.mb - h0.mb > 20) out.push({ cat: "growth", text: `the heap grew ${(h1.mb - h0.mb).toFixed(1)} MB` });
    if (r.frames.p95 > 50) out.push({ cat: "slow", text: `p95 frame ${r.frames.p95.toFixed(1)} ms under 1,000 messages a second` });
    return [...out, ...(await after(f))];
  });
  await FL("flood-now-1000-a-second", false, "normal", FLOOD_S);
  await FL("flood-long-hits", false, "long", Math.min(10, FLOOD_S));
  await FL("flood-far-future-hits", false, "future", Math.min(5, FLOOD_S));

  // minutes of what the plugin really sends, at its rates, while someone plays
  await run("flood", "soak-plugin-traffic", true, async (f) => {
    const h0 = await heap(f), page = f.page;
    const gen = page.evaluate(({ seconds }) => new Promise((done) => {
      const y = document.querySelector("[data-synth]").synth, S = y.state, pad = y.presets.find((x) => x.id === "pad").p;
      const st = () => ({ t: "state", p: { height: S.height, shape: y.params.shape, bright: y.params.bright, phase: y.params.phase, attack: y.params.attack, decay: y.params.decay, release: y.params.release, width: y.params.width, reverb: y.params.reverb, size: y.params.size, echo: y.params.echo, etime: y.params.etime, voices: y.params.voices, late: y.params.late, groove: S.groove, order: S.arp.order, rhythm: S.arp.rhythm, rate: S.arp.rate, oct: S.arp.oct, follow: y.params.follow, up: S.up }, preset: S.last || "pad", prog: S.prog, held: [...S.held].map(([id, n]) => [id, n.midi, n.v]), hold: S.hold, playing: S.playing, build: "stress" });
      const t0 = performance.now(); let i = 0, states = 0, params = 0;
      const tick = () => {
        const el = performance.now() - t0; i++;
        const hits = i % 4 === 0 ? [[48 + (i % 24), 0.03, 0.18]] : [];
        window.__say({ t: "now", hits, notes: hits.length ? 3 : 2, playing: true, tick: Math.floor(el / 40), wheel: (i % 600) < 300 ? -1 : 500 + (i % 300) * 10 });
        if (i % 15 === 0) { params++; window.__say({ t: "params", p: { bright: 200 + ((i * 37) % 15800), release: 0.03 + ((i * 13) % 497) / 100 } }); }
        if (i % 150 === 0) { states++; window.__say(st()); }
        if (el < seconds * 1000) setTimeout(tick, 33); else done({ nows: i, params, states, pad: !!pad });
      };
      tick();
    }), { seconds: SOAK_S });
    const t0 = Date.now(), mids = [];
    let acts = 0;
    while (Date.now() - t0 < SOAK_S * 1000 - 1500) {
      const k = await f.key([0, 2, 4, 5, 7][acts % 5]);
      await page.mouse.move(k.x, k.y); await page.mouse.down(); await sleep(120); await page.mouse.up();
      if (acts % 3 === 0) { const d = await f.at('.knob[data-k="width"] .dial'); await page.mouse.move(d.x, d.y); await page.mouse.down(); await page.mouse.move(d.x + (acts % 2 ? 15 : -15), d.y, { steps: 3 }); await page.mouse.up(); }
      if (acts % 10 === 9) await page.click("#rs-next");
      await f.told(); acts++;
      if (acts % 20 === 0 && f.cdp) mids.push((await heap(f)).mb);
      await sleep(400);
    }
    const g = await gen;
    await sleep(300);
    const h1 = await heap(f), s = await f.S();
    f.info.push(`${SOAK_S} s: ${g.nows} 'now', ${g.params} 'params', ${g.states} 'state' (re-shown), ${acts} rounds of playing (a key, a knob every third, a preset every tenth)`);
    f.info.push(`heap after GC ${mb(h0)} at the start, ${mb(h1)} at the end${mids.length ? `; after GC in between ${mids.map((x) => x.toFixed(1)).join(", ")} MB` : ""}; S.onsets ${s.onsets}, S.lit ${s.lit}`);
    const out = [];
    if (h0 && h1 && (h1.mb - h0.mb > 10 || h1.nodes - h0.nodes > 500 || h1.listeners - h0.listeners > 200)) out.push({ cat: "growth", text: `grew over ${SOAK_S} s: ${mb(h0)} to ${mb(h1)}` });
    return [...out, ...(await after(f))];
  });
}

// ---------- run ----------
const tried = [];
for (const name of BROWSERS) {
  const b = await launch(name);
  if (typeof b === "string") { tried.push(`${name}: not available (${b})`); console.log(`\n${name}: not available, skipped (${b})`); continue; }
  browser = b; browserName = name; tried.push(`${name} ${b.version()}`);
  console.log(`\n=== ${name} ${b.version()} ===`);
  try {
    await messageCases();
    await stuckCases();
    await knobCases();
    await keyboardCases();
    await floodCases();
  } finally { await b.close(); }
}
server.close();

// ---------- the summary ----------
const by = (s) => results.filter((r) => r.status === s);
console.log(`\n${tried.join("; ")}`);
console.log(`ids the face sent in 'on'/'off': ${idsSeen.size}, the longest ${Math.max(0, ...idsSeen.values())} bytes (the plugin keeps ${ID_BYTES})`);
const knownHit = new Map();
for (const r of results) if (r.finding && (r.status === "KNOWN" || r.status === "NEW" || r.status === "FAIL")) knownHit.set(r.finding, [...(knownHit.get(r.finding) ?? []), `${r.name}${r.real ? "" : " (beyond what this plugin sends)"}`]);
if (knownHit.size) {
  console.log("\nKnown findings, reproduced (they do not fail the run; --strict makes them):");
  for (const [id, where] of [...knownHit].sort((a, b) => +a[0].slice(1) - +b[0].slice(1))) console.log(`  ${id} ${F[id]}\n      in: ${[...new Set(where)].join(", ")}`);
}
if (by("gone").length) console.log(`\nKnown findings that no longer reproduce: ${by("gone").map((r) => `${r.name} [${r.finding}]`).join(", ")}`);
if (by("NEW").length) console.log(`\nNEW (not in KNOWN, look at them): ${by("NEW").map((r) => r.name).join(", ")}`);
if (by("FAIL").length) console.log(`\nFAIL (page errors, crashes or a broken test): ${by("FAIL").map((r) => r.name).join(", ")}`);
const bad = by("FAIL").length + (STRICT ? by("KNOWN").length + by("NEW").length : 0);
console.log(`\n${results.length} cases: ${by("ok").length + by("gone").length} ok, ${by("KNOWN").length} known, ${by("NEW").length} new, ${by("FAIL").length} failed, ${by("skip").length} skipped.${bad ? "" : " Exit 0."}`);
process.exit(bad ? 1 : 0);
