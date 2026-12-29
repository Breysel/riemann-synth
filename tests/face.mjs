// The face as the plugin's window, in a headless browser with a stand-in for the plugin: what it tells the plugin
// when it is touched, and what it shows when the plugin speaks. The plugin's side of the same messages is
// plugin/src/Editor.cpp. Also: the plain web page still plays by itself.
//
//   node tests/face.mjs
import { join } from "node:path";
import { mkdirSync } from "node:fs";
import { ROOT, serve, open, iosPage } from "../scripts/web.mjs";

let bad = 0;
const check = (what, ok, more = "") => { if (!ok) bad++; console.log(`${ok ? "ok   " : "FAIL "} ${what}${ok || !more ? "" : ` (${more})`}`); };
const shots = join(ROOT, ".tmp/face"); mkdirSync(shots, { recursive: true });
const server = await serve(ROOT, [join(ROOT, "web"), join(ROOT, "web/fonts")]);

// ---------- as the plugin's window ----------
{
  // the stand-in: records what the face says, and lets the test speak as the plugin
  const init = () => {
    const heard = [], listeners = [];
    window.__told = heard;
    window.__say = (m) => { for (const f of listeners) f(m); };
    window.__JUCE__ = { backend: { emitEvent: (id, m) => heard.push({ id, ...m }), addEventListener: (id, f) => { listeners.push(f); return [id, listeners.length]; }, removeEventListener() {} } };
  };
  const { page, errors, close } = await open(`${server.url}plugin/ui/index.html`, { width: 988, height: 681, init });
  const told = () => page.evaluate(() => window.__told.splice(0));
  const say = (m) => page.evaluate((m) => window.__say(m), m);
  const S = () => page.evaluate(() => { const s = document.querySelector("[data-synth]").synth; return { preset: s.state.preset, last: s.state.last, groove: s.state.groove, playing: s.state.playing, height: s.state.height, held: [...s.state.held.keys()], notes: s.state.notes, arp: s.state.arp, p: { ...s.params } }; });

  let t = await told();
  check("on opening it says hello and nothing else", t.length >= 1 && t.every((m) => m.t === "hello"), JSON.stringify(t));
  await page.waitForTimeout(900);
  check("and keeps saying it until the plugin answers", (await told()).filter((m) => m.t === "hello").length >= 2);
  check("no MIDI and no WAV button in the plugin", await page.evaluate(() => document.querySelector("#rs-midi").hidden && document.querySelector("#rs-wav").hidden));

  // the plugin answers with how it is set: a pad, changed by hand
  await say({ t: "state", p: { height: 1500, phase: 0, width: 1.2, shape: 1, bright: 3700, attack: 0.029, decay: 0, release: 0.251, voices: 32, late: 0, reverb: 0.17, size: 0.58, echo: 0.11, etime: 2, groove: "arp", order: "down", rhythm: "straight", rate: "1/8", oct: 2 }, preset: "pad", prog: [1, 4], held: [], hold: false, playing: false });
  let s = await S();
  check("it shows the plugin's settings", s.height === 1500 && s.p.voices === 32 && s.groove === "arp" && s.arp.order === "down" && s.arp.rate === "1/8");
  check("and that the preset was changed by hand", s.preset === "" && s.last === "pad" && await page.evaluate(() => document.querySelector("#rs-pTitle").textContent === "Supersaw pad" && !document.querySelector("#rs-pMod").hidden));
  check("the chords are the plugin's", await page.evaluate(() => [...document.querySelectorAll("[data-chord]")].map((b) => b.textContent).join(" ") === "Fm7 B♭m7"));
  await page.waitForTimeout(900);
  t = await told();
  check("putting that on the face told the plugin nothing, and the hellos stop", t.length === 0, JSON.stringify(t));

  // a preset picked on the face
  await page.click("#rs-next");
  t = await told();
  const sets = t.filter((m) => m.t === "set"), last = t[t.length - 1];
  check("the next preset: every setting, the groove, then its name", sets.length === 15 && t.some((m) => m.t === "groove" && m.groove === "held") && last.t === "preset" && last.id === "trackpad", JSON.stringify(t.slice(-3)));
  check("and nothing starts playing by itself", !(await S()).playing && !t.some((m) => m.t === "play"));

  // Play and Stop
  await page.click("#rs-play", { force: true });
  check("Play tells the plugin to play", (await told()).some((m) => m.t === "play") && (await S()).playing);
  await say({ t: "now", hits: [[60, 0.01, 0.2], [63, 0.01, 0.2]], notes: 2, playing: true, tick: 60, wheel: -1 });
  await page.waitForTimeout(120);
  check("notes the plugin plays light the keyboard", await page.evaluate(() => document.querySelectorAll("[data-key].auto").length === 2));
  check("and the chord of the bar is marked", await page.evaluate(() => document.querySelector("[data-chord].now")?.textContent === "B♭m7"));
  await page.click("#rs-play", { force: true });
  check("Stop tells the plugin to stop", (await told()).some((m) => m.t === "stop") && !(await S()).playing);

  // Play in a host (5 Dec): its chords sound only while the host plays. One button, three states, as the plugin says:
  // Play (off), Stop (on, the host playing), Waiting (on, the host standing still: lit, and the status line says why)
  const button = () => page.evaluate(() => ({ label: document.querySelector("#rs-playLbl").textContent, pressed: document.querySelector("#rs-play").getAttribute("aria-pressed"), status: document.querySelector("#rs-status span").textContent, marked: document.querySelectorAll("[data-chord].now").length }));
  const why = /your DAW's play button/;
  let b = await button();
  check("off, the button reads Play", b.label === "Play" && b.pressed === "false" && !why.test(b.status), JSON.stringify(b));
  await say({ t: "now", hits: [], notes: 0, playing: false, waits: true, tick: 0, wheel: -1 });
  b = await button();
  check("the host standing still changes nothing while Play is off", b.label === "Play" && b.pressed === "false" && !why.test(b.status), JSON.stringify(b));
  await page.click("#rs-play", { force: true });
  t = await told(); b = await button();
  check("Play pressed while the host stands still: the plugin hears it, and the button reads Stop, for it plays", t.some((m) => m.t === "play") && b.label === "Stop" && b.pressed === "true" && !why.test(b.status), JSON.stringify({ b, t }));
  await say({ t: "now", hits: [[60, 0.01, 0.2]], notes: 1, playing: true, waits: false, tick: 10, wheel: -1 });
  b = await button();
  check("it plays by itself: the bar's chord is marked", b.label === "Stop" && b.marked === 1, JSON.stringify(b));
  await say({ t: "now", hits: [], notes: 0, playing: true, waits: true, tick: 60, wheel: -1 });
  b = await button();
  check("on, and the host stopped: the button stays lit and reads Waiting, the status line says the DAW's play button starts it, and no chord is marked as playing", b.label === "Waiting" && b.pressed === "true" && why.test(b.status) && b.marked === 0, JSON.stringify(b));
  await page.screenshot({ path: join(shots, "plugin-waiting.png") });
  await say({ t: "now", hits: [[60, 0.01, 0.2]], notes: 1, playing: true, waits: false, tick: 60, wheel: -1 });
  b = await button();
  check("the host starts: the button reads Stop, the bar's chord is marked, the status line moves on", b.label === "Stop" && b.pressed === "true" && b.marked === 1 && !why.test(b.status), JSON.stringify(b));
  await say({ t: "now", hits: [], notes: 1, playing: true, waits: true, tick: 70, wheel: -1 });
  b = await button();
  check("the host stops: Waiting again, Play still on, the status line says why", b.label === "Waiting" && b.pressed === "true" && b.marked === 0 && why.test(b.status), JSON.stringify(b));
  await page.click("#rs-play", { force: true });
  t = await told(); b = await button();
  check("pressed again, Play is off: the plugin hears Stop, the button reads Play, the status line no longer speaks of the DAW", t.some((m) => m.t === "stop") && b.label === "Play" && b.pressed === "false" && !why.test(b.status), JSON.stringify({ b, t }));
  await say({ t: "now", hits: [], notes: 0, playing: false, waits: false, tick: 70, wheel: -1 });
  check("and nothing was told the plugin for what it said", (await told()).length === 0);

  // a key, a knob, the groove, the chords
  const key = page.locator('[data-key="0"]').first(), box = await key.boundingBox();
  await page.mouse.move(box.x + box.width / 2, box.y + box.height - 6); await page.mouse.down();
  t = await told();
  check("a key down is a note on", t.length === 1 && t[0].t === "on" && t[0].midi === 60 && t[0].id === "k60", JSON.stringify(t));
  await page.mouse.up();
  t = await told();
  check("and up is its note off", t.length === 1 && t[0].t === "off" && t[0].id === "k60", JSON.stringify(t));

  const dial = page.locator('.knob[data-k="width"] .dial'), kb = await dial.boundingBox();
  await page.mouse.move(kb.x + kb.width / 2, kb.y + kb.height / 2); await page.mouse.down(); await page.mouse.move(kb.x + kb.width / 2 + 40, kb.y + kb.height / 2, { steps: 4 }); await page.mouse.up();
  t = await told();
  check("a knob turned: grabbed, set, dropped", t[0].t === "grab" && t[0].k === "width" && t.filter((m) => m.t === "set" && m.k === "width").length >= 1 && t[t.length - 1].t === "drop", JSON.stringify(t.map((m) => m.t)));

  await page.click('[data-groove="arp"]');
  t = await told();
  check("a groove picked: what was held is let go, and the plugin hears the groove", t.some((m) => m.t === "alloff") && t.some((m) => m.t === "groove" && m.groove === "arp"), JSON.stringify(t));
  await page.click("#rs-aOrder");
  check("the arp's order goes to the plugin by name", (await told()).some((m) => m.t === "groove" && m.order === "down"));
  await page.click("#rs-change");
  t = await told();
  check("Change chords sends the new chords", t.some((m) => m.t === "prog" && Array.isArray(m.steps) && m.steps.length >= 2), JSON.stringify(t));

  // a host moves a knob, and switches the program
  await say({ t: "params", p: { bright: 9000 } });
  check("a knob the host moves moves on the face, silently", Math.abs((await S()).p.bright - 9000) < 1e-9 && (await told()).length === 0);
  const first = await page.evaluate(() => { const pr = document.querySelector("[data-synth]").synth.presets[4], p = pr.p; return { id: pr.id, name: pr.name, p: { height: p.height, phase: p.phase, width: p.width, shape: p.shape, bright: p.bright, attack: p.attack, decay: p.decay, release: p.release, voices: p.voices, late: p.late, follow: p.follow, reverb: p.reverb, size: p.size, echo: p.echo, etime: p.etime, groove: p.groove, order: p.arp.order, rhythm: p.arp.rhythm, rate: p.arp.rate, oct: p.arp.oct, up: p.up } }; });
  await say({ t: "params", p: first.p, preset: first.id });
  s = await S();
  check("a program the host picks shows as that preset, unchanged", s.preset === first.id && await page.evaluate((name) => document.querySelector("#rs-pTitle").textContent === name && document.querySelector("#rs-pMod").hidden, first.name));
  const cascade = await page.evaluate(() => { const pr = document.querySelector("[data-synth]").synth.presets.find((x) => x.id === "pcascade"), p = pr.p; return { height: p.height, phase: p.phase, width: p.width, shape: p.shape, bright: p.bright, attack: p.attack, decay: p.decay, release: p.release, voices: p.voices, late: p.late, follow: p.follow, reverb: p.reverb, size: p.size, echo: p.echo, etime: p.etime, groove: p.groove, order: p.arp.order, rhythm: p.arp.rhythm, rate: p.arp.rate, oct: p.arp.oct, up: p.up }; });
  await say({ t: "params", p: cascade, preset: "pcascade" });
  check("a preset's octave and Follow arrive from the plugin too", await page.evaluate(() => { const y = document.querySelector("[data-synth]").synth; return y.state.preset === "pcascade" && y.state.up === 1 && y.params.follow === 1; }));
  await page.click("#rs-next"); await told(); await page.click("#rs-prev"); t = await told();
  check("and go to the plugin when a preset is picked on the face", t.some((m) => m.t === "set" && m.k === "follow" && m.v === 1) && t.some((m) => m.t === "groove" && m.up === 1) && t[t.length - 1].id === "pcascade", JSON.stringify(t.filter((m) => m.t === "groove" || m.k === "follow")));
  await say({ t: "now", hits: [], notes: 0, playing: false, tick: 0, wheel: 2500 });
  check("the modulation wheel moves Height on the face", Math.abs((await S()).height - 2500) < 1e-6 && (await told()).length === 0);

  // the host moves Hold, the octave switch and the chord buttons (a controller, an automation): the face shows it, silently
  const hands = () => page.evaluate(() => ({ hold: document.querySelector("#rs-hold").getAttribute("aria-pressed"), oct: document.querySelector("[data-oct]").textContent, chords: [...document.querySelectorAll("[data-chord]")].map((b) => b.getAttribute("aria-pressed")).join(), held: document.querySelector("[data-synth]").synth.state.held.size }));
  await say({ t: "state", p: { groove: "held", voices: 16, up: 0, shift: 0 }, preset: "pad", prog: [1, 6, 3, 7], held: [], hold: false, playing: false, waits: false });
  const plain = await hands();
  await say({ t: "params", p: { hold: 1, shift: 1 } });
  await say({ t: "now", hits: [], notes: 5, playing: false, chords: 1 << 6, tick: 0, wheel: -1 });
  const moved = await hands();
  check("Hold, the octave switch and Chord 2 moved by the host show on the face: Hold lit, the keys an octave up, the second chord pressed; nothing is told back", plain.hold === "false" && plain.oct === "C4" && plain.chords === "false,false,false,false" && moved.hold === "true" && moved.oct === "C5" && moved.chords === "false,true,false,false" && (await told()).length === 0, JSON.stringify({ plain, moved }));
  const tap = async (sel) => { const b = await page.locator(sel).first().boundingBox(); await page.mouse.move(b.x + b.width / 2, b.y + b.height - 6); await page.mouse.down(); await page.mouse.up(); };
  await tap('[data-chord="6"]');
  t = await told();
  check("with Hold on, that chord pressed on the face lets the host's go, and starts none", t.length === 1 && t[0].t === "alloff", JSON.stringify(t));
  await say({ t: "now", hits: [], notes: 0, playing: false, chords: 0, tick: 0, wheel: -1 });
  await tap('[data-chord="1"]'); await tap('[data-key="0"]'); await told();
  const latched = await hands();
  await say({ t: "letgo" });
  t = await told(); const free = await hands();
  check("what the face latched ends when the host lets it go, each note told once", latched.held === 6 && latched.chords === "true,false,false,false" && free.held === 0 && free.chords === "false,false,false,false" && t.length === 6 && t.every((m) => m.t === "off"), JSON.stringify({ latched, free, t }));
  await page.click("#rs-hold");
  t = await told();
  check("Hold clicked on the face goes to the plugin", t.some((m) => m.t === "hold" && m.on === false) && (await hands()).hold === "false", JSON.stringify(t));

  const size = await page.evaluate(() => { const r = document.querySelector(".syn").getBoundingClientRect(); return { w: Math.round(r.width), h: Math.round(r.height), sw: document.documentElement.scrollWidth, sh: document.documentElement.scrollHeight }; });
  check(`the face fits the plugin's window of 988 by 681 (it is ${size.w} by ${size.h})`, size.w <= 980 && size.h <= 680 && size.sw <= 988 && size.sh <= 681, JSON.stringify(size));
  check("the keys show no computer-keyboard letters in the plugin (typing there belongs to the host)", await page.evaluate(() => [...document.querySelectorAll(".rs .wk .lt")].every((x) => getComputedStyle(x).display === "none")));
  await page.screenshot({ path: join(shots, "plugin-window.png") });
  check("no script error", errors.length === 0, errors.join(" | "));
  await close();
}

// ---------- a window that opens on Play on and waiting (a project reopened with Play on, the host stopped) ----------
{
  const init = () => {
    const listeners = [];
    window.__say = (m) => { for (const f of listeners) f(m); };
    window.__JUCE__ = { backend: { emitEvent() {}, addEventListener: (id, f) => { listeners.push(f); return [id, listeners.length]; }, removeEventListener() {} } };
  };
  const { page, errors, close } = await open(`${server.url}plugin/ui/index.html`, { width: 988, height: 681, init });
  await page.waitForTimeout(300);
  await page.evaluate(() => window.__say({ t: "state", p: { groove: "held" }, preset: "pad", prog: [1, 6, 3, 7], held: [], hold: false, playing: true, waits: true }));
  const look = () => page.evaluate(() => {
    const play = document.querySelector("#rs-play"), row = play.parentElement.getBoundingClientRect(), p = play.getBoundingClientRect(), c = document.querySelector("#rs-change").getBoundingClientRect();
    return { label: document.querySelector("#rs-playLbl").textContent, pressed: play.getAttribute("aria-pressed"), status: document.querySelector("#rs-status span").textContent, fits: play.scrollWidth <= play.clientWidth && p.right <= c.left && c.right <= row.right + 0.5, width: Math.round(p.width) };
  });
  const a = await look();
  check("it shows Waiting and why, and the word fits its button", a.label === "Waiting" && a.pressed === "true" && /your DAW's play button/.test(a.status) && a.fits, JSON.stringify(a));
  await page.evaluate(() => window.__say({ t: "now", hits: [], notes: 0, playing: true, waits: false, tick: 0, wheel: -1 }));
  const b = await look();
  check("the host starts: Stop, in a button as wide as Waiting's", b.label === "Stop" && b.pressed === "true" && b.width === a.width && !/DAW/.test(b.status), JSON.stringify(b));
  check("no script error", errors.length === 0, errors.join(" | "));
  await close();
}

// ---------- the window in any size (plugin/src/Editor.cpp keeps its shape; the page takes what it gets) ----------
// The face is laid out once, 988 by 681, and scaled to the viewport. 790 by 545 at 1.5625 is what a tester's window was
// in Reaper on Windows at 125% (Dec 2026): the right size with a page zoomed once more, cut off at the left and bottom.
/** the plugin's window with a stand-in that records what the face says; `news` is the state's, and brumm.club answers
 *  `answer`; `agent` is the web view it takes itself for, `moving` leaves the animations on; `ios`: the page as an iPad
 *  or iPhone gets it, `touch`: with fingers; `extra`: more script before the page's own */
const plugin = async ({ width = 988, height = 681, scale = 1, state = {}, answer = null, agent = "", moving = false, ios = false, touch = false, extra = "" } = {}) => {
  const init = () => {
    const listeners = []; window.__told = [];
    window.__say = (m) => { for (const f of listeners) f(m); };
    window.__JUCE__ = { backend: { emitEvent: (id, m) => window.__told.push(m), addEventListener: (id, f) => { listeners.push(f); return [id, listeners.length]; }, removeEventListener() {} } };
  };
  const { page, errors, requests, close } = await open(`${server.url}plugin/ui/index.html`, { width, height, scale, ios, touch, init: `(${init})();${extra}${agent && `Object.defineProperty(navigator, "userAgent", { get: () => ${JSON.stringify(agent)} });`}` });
  const asked = [];
  await page.route((url) => url.hostname !== "127.0.0.1", async (route) => { asked.push({ url: route.request().url(), headers: await route.request().allHeaders() }); if (answer) await answer(route); else await route.abort(); });
  if (!moving) await page.emulateMedia({ reducedMotion: "reduce" });
  await page.waitForFunction(() => document.querySelector("[data-synth]").synth.zeros);
  await page.evaluate((m) => window.__say(m), { t: "state", p: { shift: 0 }, preset: "pcascade", prog: [1, 6, 3, 7], held: [], hold: false, playing: false, waits: false, version: "0.1.1", ...state });
  const told = () => page.evaluate(() => window.__told.splice(0).filter((m) => m.t !== "hello"));
  await told();
  return { page, errors, close, asked, told, say: (m) => page.evaluate((m) => window.__say(m), m), away: () => requests.filter((u) => !u.startsWith(server.url)) };
};
for (const [width, height, scale] of [[988, 681, 1], [790, 545, 1.5625], [593, 409, 1], [593, 409, 2], [1976, 1362, 1], [900, 500, 1], [500, 900, 1]]) {
  const { page, errors, close, told } = await plugin({ width, height, scale }), s = Math.min(width / 988, height / 681), what = `at ${width} by ${height}${scale === 1 ? "" : `, ${scale} pixels each`}`;
  await page.waitForTimeout(200);
  const m = await page.evaluate(() => {
    const all = [...document.querySelectorAll(".rs .syn, .rs .syn .knob, .rs .syn .wk, .rs .syn button, .rs .mika, .rs .grip")].filter((e) => e.getClientRects().length), r = all.map((e) => e.getBoundingClientRect()), cv = document.querySelector("canvas"), face = r[0];
    return { n: all.length, left: Math.min(...r.map((x) => x.left)), top: Math.min(...r.map((x) => x.top)), right: Math.max(...r.map((x) => x.right)), bottom: Math.max(...r.map((x) => x.bottom)), wide: face.width, at: [face.left, face.top], canvas: [cv.width, cv.height], css: [cv.clientWidth, cv.clientHeight], dpr: devicePixelRatio };
  });
  check(`${what} the face is ${Math.round(s * 100)}% of its size, in the middle, all ${m.n} controls inside the window`, m.n > 60 && Math.abs(m.wide - 980 * s) < 1 && Math.abs(m.at[0] - (width - 988 * s) / 2) <= 1 && Math.abs(m.at[1] - (height - 681 * s) / 2) <= 1 && m.left >= 0 && m.top >= 0 && m.right <= width + 0.5 && m.bottom <= height + 0.5, JSON.stringify(m));
  check(`${what} the screen is drawn in the window's own pixels (${m.canvas.join(" by ")})`, m.css[0] === 952 && Math.abs(m.canvas[0] - 952 * scale * s) <= 1 && Math.abs(m.canvas[1] - m.css[1] * scale * s) <= 1, JSON.stringify(m));
  // whatever wants to scroll the page
  const still = () => page.evaluate(() => [scrollX, scrollY, ...[document.documentElement, document.body, document.querySelector(".window"), document.querySelector("[data-synth]"), document.querySelector(".syn")].flatMap((e) => [e.scrollLeft, e.scrollTop])]);
  await page.evaluate(() => { const b = [...document.querySelectorAll(".rs button")].filter((e) => e.offsetParent); b[b.length - 1].focus(); document.querySelector('.knob[data-k="etime"] .dial').focus(); });
  for (const k of ["End", "PageDown", "Space", "ArrowDown", "Tab"]) await page.keyboard.press(k);
  await page.mouse.move(width / 2, height / 2); await page.mouse.wheel(300, 900);
  await page.evaluate(() => { document.querySelector(".grip").scrollIntoView(); window.scrollTo(500, 500); document.body.scrollTop = 400; document.querySelector(".window").scrollTop = 400; });
  await page.waitForTimeout(100);
  const put = await still();
  check(`${what} nothing scrolls the page: focus, keys, the wheel, a script`, put.every((x) => x === 0), JSON.stringify(put));
  await page.evaluate(() => document.activeElement.blur()); await told();
  // the hand meets what it sees
  const box = (sel) => page.evaluate((sel) => { const r = document.querySelector(sel).getBoundingClientRect(); return { x: r.left + r.width / 2, y: r.top + r.height / 2, w: r.width, h: r.height, l: r.left, t: r.top }; }, sel);
  const knob = await box('.knob[data-k="width"] .dial');
  await page.mouse.move(knob.x, knob.y); await page.mouse.down(); await page.mouse.move(knob.x + 26, knob.y, { steps: 4 }); await page.mouse.up();
  let t = await told();
  const turned = t.filter((x) => x.t === "set").pop();
  check(`${what} a knob dragged is that knob, a tenth of its way for a tenth of the drag`, t[0]?.t === "grab" && t[0].k === "width" && turned?.k === "width" && Math.abs(turned.v - (1.51 + 0.2)) < 0.02 && t[t.length - 1].t === "drop", JSON.stringify(t));
  const g = await box('[data-key="7"]'), a = await box('[data-key="9"]');
  await page.mouse.move(g.x, g.t + g.h * 0.85); await page.mouse.down(); await page.mouse.move(a.x, a.t + a.h * 0.85, { steps: 6 }); await page.mouse.up();
  t = await told();
  check(`${what} a key pressed and slid to the next plays the two under the pointer`, t.map((x) => `${x.t} ${x.id}`).join(", ") === "on k67, off k67, on k69, off k69", JSON.stringify(t));
  // a tap on the line takes Height there, a drag moves it as far as the pointer goes
  const cv = await box("canvas"), W = 952, pad = 12, hAt = (x) => Math.exp(Math.log(14.134725) + ((x - pad) / (W - 2 * pad)) * Math.log(6000 / 14.134725));
  await page.mouse.move(cv.l + 400 * s, cv.t + 20 * s); await page.mouse.down(); await page.mouse.up();
  const tapped = (await told()).filter((x) => x.k === "height").pop();
  await page.mouse.move(cv.l + 400 * s, cv.t + 100 * s); await page.mouse.down(); await page.mouse.move(cv.l + 500 * s, cv.t + 100 * s, { steps: 5 }); await page.mouse.up();
  const dragged = (await told()).filter((x) => x.k === "height").pop();
  check(`${what} a tap on the line and a drag on the screen take Height where the pointer is`, Math.abs(tapped?.v / hAt(400) - 1) < 0.02 && Math.abs(dragged?.v / hAt(500) - 1) < 0.03, JSON.stringify({ tapped, dragged, want: [hAt(400), hAt(500)] }));
  // the explanation and the list fit, and the list scrolls to its end
  await page.click("#rs-why"); await page.click("#rs-pname");
  const inside = await page.evaluate(() => ["#rs-explain", "#rs-sheet > div"].map((q) => document.querySelector(q).getBoundingClientRect()).every((r) => r.left >= 0 && r.top >= 0 && r.right <= innerWidth + 0.5 && r.bottom <= innerHeight + 0.5));
  const list = await box("#rs-sheet > div");
  await page.mouse.move(list.x, list.y); for (let i = 0; i < 6; i++) await page.mouse.wheel(0, 900); await page.waitForTimeout(150);
  await page.click('[data-pick="dark"]');
  t = await told();
  check(`${what} the explanation and the presets' list are inside the window, and its last preset can be reached and picked`, inside && t[t.length - 1]?.t === "preset" && t[t.length - 1].id === "dark" && (await still()).every((x) => x === 0), JSON.stringify({ inside, last: t[t.length - 1] }));
  check("no script error", errors.length === 0, errors.join(" | "));
  await close();
}
{
  // the window resized under the page: the face follows, and is as it was when the size is
  const { page, close, told } = await plugin();
  const at = () => page.evaluate(() => [...document.querySelectorAll(".rs .syn button, .rs .knob")].map((e) => { const r = e.getBoundingClientRect(); return `${r.left.toFixed(1)},${r.top.toFixed(1)}`; }).join(" "));
  const was = await at(), canvas = await page.evaluate(() => document.querySelector("canvas").width);
  await page.setViewportSize({ width: 1482, height: 1022 }); await page.waitForTimeout(150);
  const big = await page.evaluate(() => ({ w: document.querySelector(".syn").getBoundingClientRect().width, c: document.querySelector("canvas").width }));
  await page.setViewportSize({ width: 988, height: 681 }); await page.waitForTimeout(150);
  check("a window made half as large again and put back: the face and its screen follow, and end as they were", Math.abs(big.w - 1470) < 1 && Math.abs(big.c - 1428) <= 1 && (await at()) === was && (await page.evaluate(() => document.querySelector("canvas").width)) === canvas, JSON.stringify(big));

  // the corner: it tells the plugin how many times as wide as when it was grabbed, at most once a frame
  const c = await page.evaluate(() => { const r = document.querySelector(".grip").getBoundingClientRect(); return { x: r.right - 5, y: r.bottom - 5, focus: document.querySelector(".grip").tabIndex }; });
  await page.mouse.move(c.x, c.y);
  check("over the corner the status line says what it does, and it takes no focus", /Drag to make the window bigger or smaller/.test(await page.evaluate(() => document.querySelector("#rs-status span").textContent)) && c.focus === -1);
  await told(); await page.mouse.down();
  const began = await page.evaluate(() => performance.now());
  await page.mouse.move(c.x - 98.8, c.y - 68.1, { steps: 60 }); await page.waitForTimeout(60);
  const frames = (await page.evaluate(() => performance.now()) - began) / 16;
  let t = await told();
  const sizes = t.filter((m) => m.k === "to");
  check(`the corner dragged a tenth of the window inwards: grabbed, then 0.9 times the width (${sizes.length} words)`, t[0].t === "size" && t[0].k === "grab" && sizes.length >= 1 && sizes.length <= frames + 2 && Math.abs(sizes[sizes.length - 1].v - 0.9) < 0.003, JSON.stringify(t.slice(-3)));
  await page.mouse.move(c.x + 98.8, c.y); await page.mouse.up();
  t = await told();
  check("dragged to the side alone, the corner stays nearest the pointer; let go, it says so", t[t.length - 1].k === "drop" && Math.abs(t[t.length - 2].v - (1 + 0.1 * (988 ** 2 / (988 ** 2 + 681 ** 2)))) < 0.003, JSON.stringify(t));
  await page.mouse.dblclick(c.x, c.y);
  t = await told();
  check("double-clicked: back to the normal size", t[t.length - 1].t === "size" && t[t.length - 1].k === "normal" && !t.some((m) => m.k === "to"), JSON.stringify(t));
  await close();
}

// ---------- what an opened window says first (a tester had not seen that the synth plays his clip's notes) ----------
{
  const FIRST = "Play your own notes from a clip or a keyboard, or press Play for chords.";
  const { page, errors, close, say } = await plugin();
  const line = () => page.evaluate(() => document.querySelector("#rs-status span").textContent);
  const cascade = await page.evaluate(() => document.querySelector("[data-synth]").synth.presets[0].say);
  check("an opened window says that it plays your own notes", await line() === FIRST, await line());
  await page.hover('.knob[data-k="width"]'); const help = await line(); await page.hover(".plate");
  check("a control's help comes and goes, and the line is back", /sister function/.test(help) && await line() === FIRST, await line());
  await page.locator('.knob[data-k="attack"] .dial').click();
  check("something touched: the preset's own sentence", await line() === cascade, await line());
  await say({ t: "state", p: {}, preset: "pcascade", prog: [1, 6], held: [], hold: false, playing: false, version: "0.1.1" });
  check("and it is not said again in that window", await line() === cascade, await line());
  await close();
  const waiting = await plugin({ state: { playing: true, waits: true } });
  const w = () => waiting.page.evaluate(() => document.querySelector("#rs-status span").textContent);
  const a = await w(); await waiting.page.click("#rs-hold");
  check("a window that opens on Play waiting says that first, and goes on saying it", /your DAW's play button/.test(a) && /your DAW's play button/.test(await w()), a);
  check("no script error", errors.length === 0 && waiting.errors.length === 0, [...errors, ...waiting.errors].join(" | "));
  await waiting.close();
}

// ---------- what a host changes under an open window (audit, 23 Dec) ----------
{
  const WAITING = /your DAW's play button/, FIRST = /^Play your own notes/;
  const { page, errors, close, told, say } = await plugin();
  const line = () => page.evaluate(() => document.querySelector("#rs-status span").textContent), chords = () => page.evaluate(() => [...document.querySelectorAll("[data-chord]")].map((b) => b.textContent).join(" "));
  const of = (id) => page.evaluate((id) => { const pr = document.querySelector("[data-synth]").synth.presets.find((x) => x.id === id), { arp, ...p } = pr.p; return { say: pr.say, p: { ...p, ...arp } }; }, id);
  const pad = await of("pad"), glass = await of("glass"), dark = await of("dark"), cascade = await of("pcascade");
  await say({ t: "params", p: {}, prog: [1, 1, 4, 4] });
  const undone = await chords();
  await say({ t: "params", p: { width: 1.3 } });
  check("Change chords undone in the host, or a project loaded: the buttons are its chords, and a knob it moves leaves them", undone === "Fm7 B♭m7" && await chords() === undone && (await told()).length === 0, undone);
  await say({ t: "params", p: pad.p, preset: "pad" });
  check("a preset the host picks before anything was touched leaves the first sentence", FIRST.test(await line()), await line());
  await page.click("#rs-octUp"); const octave = await line();
  await say({ t: "params", p: { bright: 5000 }, preset: "pad" });
  check("a knob the host moves leaves the line under the screen", /octave/.test(octave) && await line() === octave, await line());
  await say({ t: "params", p: glass.p, preset: "glass" });
  check("the sentence under the screen follows a preset the host picks", await line() === glass.say, await line());
  await say({ t: "now", hits: [], notes: 0, playing: true, waits: true, tick: 0, wheel: -1 });
  await say({ t: "params", p: dark.p, preset: "dark" });
  const waits = await line();
  await say({ t: "now", hits: [], notes: 0, playing: true, waits: false, tick: 0, wheel: -1 });
  check("not over the line that says what Play waits for; the preset's comes after it", WAITING.test(waits) && await line() === dark.say, JSON.stringify([waits, await line()]));
  check("no script error", errors.length === 0, errors.join(" | "));
  await close();
}
{
  // a message closed in another window of the same host is gone from this one
  const text = JSON.stringify({ latest: { version: "0.1.2", url: "https://brumm.club/learn/riemann-synth" }, news: { id: "qb", say: "Something new.", link: "Listen", url: "https://brumm.club/learn/quantum-bass" } });
  const { page, close, told, say } = await plugin({ state: { news: { ask: false, text, gone: [] } } });
  const says = () => page.evaluate(() => document.querySelector(".says p")?.childNodes[1].data.trim() ?? "");
  const seen = [await says()], hear = async (t, news) => { await say({ ...(t === "state" ? { version: "0.1.1", prog: [1, 6] } : {}), t, news: { ask: false, text, ...news } }); seen.push(await says()); };
  await hear("news", { gone: ["else:1"] }); await hear("news", { gone: ["else:1", "v0.1.2:1"] }); await hear("state", { gone: ["v0.1.2:1"] }); await hear("news", { gone: ["v0.1.2:2", "qb"] });
  check("a message closed in another window: gone here too, nothing said in its place while this window is open, nothing told back", seen.join("|") === "Version 0.1.2 is out.|Version 0.1.2 is out.|||" && (await told()).length === 0 && await page.evaluate(() => document.querySelector(".says") === null), seen.join("|"));
  await close();
}
{
  // Play calls until something sounds; whoever plays a clip never presses it, and the pulse redraws the window all the while
  const called = (page) => page.evaluate(() => document.querySelector("#rs-play").matches(".invite"));
  const now = { t: "now", hits: [], notes: 0, playing: false, waits: true, tick: 0, wheel: -1 };
  const { page, close, say } = await plugin({ moving: true, state: { waits: true } }), plain = await open(`${server.url}web/index.html`), began = Date.now();
  for (const [what, p] of [["the window", page], ["the web page", plain.page]]) {
    const n = await p.evaluate(() => document.querySelector("#rs-play").getAnimations({ subtree: true }).length), cdp = await p.context().newCDPSession(p), seen = [];
    cdp.on("Tracing.dataCollected", (e) => seen.push(...e.value.map((x) => x.name)));
    await cdp.send("Tracing.start", { categories: "devtools.timeline", transferMode: "ReportEvents" }); await p.waitForTimeout(1000);
    const end = new Promise((done) => cdp.once("Tracing.tracingComplete", done)); await cdp.send("Tracing.end"); await end;
    const painted = seen.filter((x) => x === "Paint").length, frames = seen.filter((x) => x === "FireAnimationFrame").length;
    check(`${what}: Play's pulse is moved, not painted (${painted} paints in ${frames} frames)`, n >= 2 && frames > 10 && painted <= 3, `${n} animations`);
  }
  const ends = {};
  for (const [what, m] of [["a note of the host's", { ...now, hits: [[60, 0.01, 0.2]], notes: 1 }], ["a note too long gone to show", { ...now, notes: 1 }], ["the song running", { ...now, waits: false }]]) {
    const w = await plugin({ state: { waits: true } }); await w.say(now); const before = await called(w.page); await w.say(m); ends[what] = [before, await called(w.page)]; await w.close();
  }
  check("in the plugin it ends at the host's first note, or when its song runs", Object.values(ends).every(([a, b]) => a && !b), JSON.stringify(ends));
  await say(now); await page.waitForTimeout(Math.max(0, 7500 - (Date.now() - began))); const late = await called(page);
  await page.waitForTimeout(Math.max(0, 11000 - (Date.now() - began)));
  check("with neither it ends after ten seconds; on the web page it goes on", late && !await called(page) && await called(plain.page));
  await close(); await plain.close();
}
{
  // notes the page learns of too late (hidden for an hour, a stall): no nod, no hop, so coming back costs nothing
  const { page, close, say } = await plugin({ moving: true, state: { p: { phase: 1, height: 1009, follow: 0, voices: 16 } } });
  await page.evaluate(() => { window.__moved = 0; const mika = document.querySelector("#rs-mika"), real = Element.prototype.animate; Element.prototype.animate = function (...a) { if (mika.contains(this)) window.__moved++; return real.apply(this, a); }; });
  const moved = () => page.evaluate(() => { const n = window.__moved; window.__moved = 0; return n; });
  // A4 at Height 1,009: its primes 2, 3, 5 and 7 come 0.25 to 0.71 s after it starts
  await say({ t: "now", hits: [...Array.from({ length: 5000 }, (_, i) => [69, -1200 + i * 0.2, 0.1]), [69, -0.3, 1]], notes: 1, playing: false, tick: 0, wheel: -1 });
  await page.waitForTimeout(900); const old = await moved();
  await say({ t: "now", hits: [[69, -0.1, 1]], notes: 1, playing: false, tick: 0, wheel: -1 });
  await page.waitForTimeout(900); const fresh = await moved();
  check(`5,001 notes learned of too late move nothing; one 0.1 s old is nodded to, and its primes hopped to (${fresh})`, old === 0 && fresh >= 5, JSON.stringify({ old, fresh }));
  await close();
}

// ---------- hands the page does not see come up: over another window, or on one the host hides (audit, 23 Dec) ----------
{
  const { page, errors, close, told } = await plugin();
  const at = (sel, y = 0.5) => page.evaluate(([sel, y]) => { const r = document.querySelector(sel).getBoundingClientRect(); return [r.left + r.width / 2, r.top + r.height * y]; }, [sel, y]);
  const hidden = (on) => page.evaluate((on) => { Object.defineProperty(document, "hidden", { configurable: true, get: () => on }); document.dispatchEvent(new Event("visibilitychange")); }, on);
  const hands = [["a knob", '.knob[data-k="width"] .dial', 0.5, (m) => m.t === "drop" && m.k === "width"], ["the screen", "canvas", 0.7, null], ["the corner", ".grip", 0.6, (m) => m.t === "size" && m.k === "drop"], ["a key", '[data-key="4"]', 0.85, (m) => m.t === "off" && m.id === "k64"], ["a chord", '[data-chord="6"]', 0.5, (m) => m.t === "off"]];
  for (const [what, sel, y, ends] of hands) for (const how of ["the pointer comes back with no button down", "the window is hidden"]) {
    const [x0, y0] = await at(sel, y);
    await page.mouse.move(x0, y0); await page.mouse.down(); await page.mouse.move(x0 - 12, y0, { steps: 3 }); await page.waitForTimeout(40);
    const held = await told();
    if (how === "the window is hidden") { await hidden(true); await hidden(false); }
    else await page.evaluate(([sel, x, y]) => document.querySelector(sel).dispatchEvent(new PointerEvent("pointermove", { bubbles: true, pointerId: 1, pointerType: "mouse", buttons: 0, clientX: x, clientY: y })), [sel, x0 - 12, y0]);
    const t = await told(), n = await page.evaluate(() => document.querySelector("[data-synth]").synth.state.held.size);
    await page.mouse.move(x0 - 30, y0, { steps: 3 }); await page.waitForTimeout(40);
    const after = await told(); await page.mouse.up(); await told();
    check(`${what} held, and ${how}: it ends there, and the next move does nothing`, held.length > 0 && (!ends || t.some(ends)) && n === 0 && after.length === 0, JSON.stringify({ held: held.length, t, n, after }));
  }
  const [x, y] = await at('[data-key="4"]', 0.85);
  await page.mouse.move(x, y); await page.mouse.down(); await told(); await page.evaluate(() => window.dispatchEvent(new Event("blur")));
  const t = await told(); await page.mouse.up();
  check("a key held while the window loses the keyboard is let go", t.length === 1 && t[0].t === "off" && t[0].id === "k64", JSON.stringify(t));
  check("no script error", errors.length === 0, errors.join(" | "));
  await close();
}

// ---------- the first press after it opened ----------
{
  // the page's clock starts at 0, and a knob's second tap within 0.32 s sets it back: the first press was taken for one
  const { page, close, told } = await plugin();
  await page.evaluate(() => { performance.now = () => 100; });
  const [x, y] = await page.evaluate(() => { const r = document.querySelector('.knob[data-k="width"] .dial').getBoundingClientRect(); return [r.left + r.width / 2, r.top + r.height / 2]; });
  await page.mouse.move(x, y); await page.mouse.down(); const t = await told(); await page.mouse.up();
  check("a knob pressed a tenth of a second after the window opened is held, not set back", t.length === 1 && t[0].t === "grab" && t[0].k === "width", JSON.stringify(t));
  await close();
}

// ---------- Change chords changes them ----------
{
  const { page, close, told } = await plugin();
  // the plugin's chords are a list of its own: the same ones picked again are no change (one press in 14 did nothing)
  await page.evaluate(() => { window.__say({ t: "params", p: {}, prog: [1, 6, 3, 7] }); let n = 0; window.__random = Math.random; Math.random = () => [0.01, 0.01, 0.99][n++] ?? 0.99; });
  await page.click("#rs-change"); const other = await told();
  await page.evaluate(() => { Math.random = window.__random; });
  check("Change chords never picks the ones the plugin has now", other.length === 1 && other[0].t === "prog" && other[0].steps.join() !== "1,6,3,7", JSON.stringify(other));
  await close();
}

// ---------- the window is no browser tab ----------
// A browser's own keys do nothing in it, and what the host should get is left alone. WebView2 has them and passes the host
// none of its keys; a Mac's web view has none, and gives the host what the page leaves (Cmd+S saves the song).
for (const [what, agent, taken, left] of [
  ["Windows", "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/143.0.0.0 Safari/537.36 Edg/143.0.0.0", ["^r", "^p", "^f", "^g", "^s", "^o", "^j", "^h", "^u", "^+", "^-", "^=", "^0", "^R", "F3", "F5", "F7", "~ArrowLeft", "~ArrowRight"], ["^z", "^c", "^a", "^~s", "s", "r", " ", "F1", "F9", "F10", "Escape", "ArrowLeft"]],
  ["a Mac", "Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/605.1.15 (KHTML, like Gecko)", ["^r", "^p", "^f", "^g", "^+", "^-", "^=", "^0"], ["*r", "*p", "*f", "*g", "*s", "*o", "*z", "*+", "*-", "*=", "*0", "^*f", "^s", "F3", "F5", "F7", "~ArrowLeft", " "]],
]) {
  const { page, close } = await plugin({ agent });
  const stopped = (keys) => page.evaluate((keys) => keys.filter((k) => !document.body.dispatchEvent(new KeyboardEvent("keydown", { key: k.replace(/^[\^~*]+(?=.)/, ""), ctrlKey: k.length > 1 && k.includes("^"), altKey: k.length > 1 && k.includes("~"), metaKey: k.length > 1 && k.includes("*"), bubbles: true, cancelable: true }))), keys);
  const a = await stopped(taken), b = await stopped(left);
  check(`on ${what} the browser's keys do nothing (${taken.join(" ")}), and the host's are left alone (${left.map((k) => (k === " " ? "Space" : k)).join(" ")}; ^ Ctrl, ~ Alt, * Cmd)`, a.length === taken.length && b.length === 0, JSON.stringify({ not: taken.filter((k) => !a.includes(k)), too: b }));
  await close();
}
{
  const { page, close } = await plugin();
  const goes = (make) => page.evaluate((make) => document.querySelector(".plate").dispatchEvent(new Function(`return ${make}`)()), make);
  check("no page menu, no zoom by Ctrl and the wheel; the wheel alone is left", !await goes('new MouseEvent("contextmenu", { bubbles: true, cancelable: true })') && !await goes('new WheelEvent("wheel", { deltaY: 100, ctrlKey: true, bubbles: true, cancelable: true })') && await goes('new WheelEvent("wheel", { deltaY: 100, bubbles: true, cancelable: true })'));
  await page.click("#rs-hold"); const clicked = await page.evaluate(() => document.activeElement === document.body);
  await page.focus("#rs-hold"); await page.keyboard.press("Enter");
  check("a clicked button gives the keyboard back, one pressed by the keyboard keeps it", clicked && await page.evaluate(() => document.activeElement.id === "rs-hold"));
  const wide = () => page.evaluate(() => document.querySelector("canvas").width), was = await wide();
  await page.evaluate(() => Object.defineProperty(window, "devicePixelRatio", { configurable: true, get: () => 2 })); await page.waitForTimeout(100);
  check("dragged to a screen with twice the pixels, the picture is drawn in them", was === 952 && await wide() === 1904, `${was}, ${await wide()}`);
  await close();
}

// ---------- by the keyboard and by ear, in the window and on the web page (audit, 23 Dec) ----------
for (const native of [true, false]) {
  const what = native ? "the window:" : "the web page:", w = native ? await plugin() : await open(`${server.url}web/index.html`), { page } = w;
  if (!native) { await page.evaluate(() => document.querySelector("[data-synth]").synth.boot()); await page.click('[data-groove="held"]'); }
  const held = () => page.evaluate(() => [...document.querySelector("[data-synth]").synth.state.held.values()].map((n) => n.midi).join());
  // a chord button: down with the key, up with it; with Hold, on and off
  await page.focus('[data-chord="6"]');
  const got = [];
  for (const key of ["Enter", "Space"]) { await page.keyboard.down(key); got.push(await held()); await page.keyboard.down(key); got.push(await held()); await page.keyboard.up(key); got.push(await held()); }
  await page.focus("#rs-hold"); await page.keyboard.press("Enter"); await page.focus('[data-chord="6"]');
  await page.keyboard.press("Space"); got.push(await held()); await page.keyboard.press("Space"); got.push(await held());
  const down = got[0];
  check(`${what} a chord button plays by Enter and Space as long as it is down, and stays with Hold (${down})`, down.split(",").length >= 4 && got.join("|") === [down, down, "", down, down, "", down, ""].join("|"), got.join("|"));
  await page.focus("#rs-hold"); await page.keyboard.press("Enter");
  const names = () => page.evaluate(() => [0, 1, 12].map((k) => document.querySelector(`[data-key="${k}"]`).getAttribute("aria-label")).join());
  const at = await names(); await page.click("#rs-octUp"); const up = await names(); await page.click("#rs-octDn");
  check(`${what} a piano key is called by its note, also after the octave switch`, at === "C4,C♯4,C5" && up === "C5,C♯5,C6", `${at} ${up}`);
  // the presets' list: the keyboard goes in, stays in, and comes back out to the button that opened it
  const on = () => page.evaluate(() => { const e = document.activeElement; return e.id || e.dataset.pick || e.tagName; }), open_ = () => page.evaluate(() => !document.querySelector("#rs-sheet").hidden), tour = [];
  await page.focus("#rs-pname"); await page.keyboard.press("Enter"); tour.push(await on());
  await page.keyboard.press("Shift+Tab"); tour.push(await on()); await page.keyboard.press("Tab"); tour.push(await on());
  await page.keyboard.press("Tab"); tour.push(await on());
  await page.keyboard.press("Escape"); tour.push(await on(), await open_());
  await page.keyboard.press("Enter"); await page.keyboard.press("Tab"); await page.keyboard.press("Enter"); tour.push(await on(), await open_());
  const [first, last] = await page.evaluate(() => { const p = document.querySelector("[data-synth]").synth.presets; return [p[0].id, [...document.querySelectorAll("[data-pick]")].pop().dataset.pick]; });
  check(`${what} the presets' list keeps the keyboard until it closes, and gives it back`, tour.join() === ["rs-sheetClose", last, "rs-sheetClose", first, "rs-pname", false, "rs-pname", false].join(), tour.join());
  if (native) { await page.click("#rs-pname"); await page.click('[data-pick="glass"]'); check(`${what} a preset picked with the mouse leaves the keyboard to the host`, await on() === "BODY", await on()); }
  check("no script error", w.errors.length === 0, w.errors.join(" | "));
  await w.close();
}
{
  const { page, close } = await open(`${server.url}web/index.html`);
  // the letters of the computer's keys on the piano's can be read: 4.5 to 1
  const ratio = await page.evaluate(() => {
    const L = (c) => { const [r, g, b] = c.match(/[\d.]+/g).map((x) => x / 255).map((x) => (x <= 0.03928 ? x / 12.92 : ((x + 0.055) / 1.055) ** 2.4)); return 0.2126 * r + 0.7152 * g + 0.0722 * b; };
    const key = document.querySelector(".wk .lt"), a = L(getComputedStyle(key).color), b = L(getComputedStyle(key.parentElement).backgroundColor); return (Math.max(a, b) + 0.05) / (Math.min(a, b) + 0.05);
  });
  check(`the typing letters stand out from their keys, ${ratio.toFixed(2)} to 1`, ratio >= 4.5);
  // a typed key ends its note by where it sits, whatever it writes by then (Option pressed meanwhile, Shift)
  await page.evaluate(() => document.querySelector("[data-synth]").synth.boot()); await page.click('[data-groove="held"]');
  const typed = await page.evaluate(() => { const S = document.querySelector("[data-synth]").synth.state, key = (type, key) => window.dispatchEvent(new KeyboardEvent(type, { key, code: "KeyA" })); key("keydown", "a"); const n = S.held.size; key("keyup", "å"); return [n, S.held.size].join(); });
  check("a typed note ends when its key comes up, whatever letter it is by then", typed === "1,0", typed);
  // Hold keeps a key through Play and Stop: lit, and sounding (on a sound that lasts)
  await page.click("#rs-pname"); await page.click('[data-pick="pad"]'); await page.waitForTimeout(300); await page.click("#rs-play"); await page.click("#rs-hold");
  const k = await page.locator('[data-key="0"]').boundingBox(); await page.mouse.click(k.x + k.width / 2, k.y + k.height - 6);
  await page.click("#rs-play"); await page.waitForTimeout(700); await page.click("#rs-play"); await page.waitForTimeout(2500);
  const kept = await page.evaluate(() => { const S = document.querySelector("[data-synth]").synth.state; return { playing: S.playing, notes: S.notes, lit: document.querySelector('[data-key="0"]').classList.contains("on") }; });
  check("a key kept by Hold goes on through Play and Stop, lit and sounding", !kept.playing && kept.notes === 1 && kept.lit, JSON.stringify(kept));
  await close();
}
for (const width of [320, 340, 390]) {
  // the smallest phones: nothing hangs out of its panel, every word fits its button
  const { page, close } = await open(`${server.url}web/index.html`, { width, height: 700 });
  const out = await page.evaluate(async () => {
    await document.fonts.ready; const S = document.querySelector("[data-synth]").synth, bad = new Set();
    for (const prog of [...Array(8).fill([1, 6, 3, 7]), [1, 4, 6, 7], [1, 7, 6, 5]]) {
      for (let i = 0; i < 500 && [...new Set(S.state.prog)].join() !== prog.join(); i++) document.querySelector("#rs-change").click();
      for (const b of ["aOrder", "aRhythm"]) document.querySelector(`#rs-${b}`).click();      // every order and rhythm of the arp comes by
      for (const b of document.querySelectorAll(".pd button, .knobs button, .pbar button, .tools button")) {
        if (!b.getClientRects().length || b.matches("[data-key]")) continue;
        const r = b.getBoundingClientRect(), p = b.closest(".pd, .knobs, .face").getBoundingClientRect(), t = document.createRange(); t.selectNodeContents(b); const w = t.getBoundingClientRect();
        if (r.right > p.right - 2 || r.left < p.left + 2 || (b.textContent.trim() && !b.matches(".pname") && (w.left < r.left - 0.5 || w.right > r.right + 0.5))) bad.add(`${b.textContent.trim()} ${Math.round(r.left)} to ${Math.round(r.right)}, its words ${Math.round(w.left)} to ${Math.round(w.right)}, in ${Math.round(p.left)} to ${Math.round(p.right)}`);
      }
    }
    return { bad: [...bad], wide: document.documentElement.scrollWidth };
  });
  check(`the web page at ${width} pixels: every button inside its panel, every word inside its button`, out.bad.length === 0 && out.wide <= width, JSON.stringify(out));
  await close();
}

// ---------- Write to Daniel, and what is new: one small file on brumm.club, asked when the plugin says so ----------
// The plugin keeps the answer in the host's memory and hands it to the next window; the settings file holds only what the
// player chose (plugin/src/Settings.h, tests/settings_tests.cpp).
{
  const SITE = "https://brumm.club/learn/riemann-synth", GET = `${SITE}#download`;
  const json = (body, status = 200) => (route) => route.fulfill({ status, contentType: "application/json", headers: { "access-control-allow-origin": "*" }, body: typeof body === "string" ? body : JSON.stringify(body) });
  const latest = (version, more = {}) => ({ latest: { version, url: GET, ...more }, news: null });
  const bass = { id: "quantum-bass", say: "Quantum Bass is out: a bass made from an atom.", link: "Listen", url: "https://brumm.club/learn/quantum-bass" };
  const news = (n, version = "0.1.1") => ({ latest: { version, url: GET }, news: n });
  const look = (page) => page.evaluate(() => {
    const b = document.querySelector(".says"), r = b?.getBoundingClientRect(), n = document.querySelector("#rs-next").getBoundingClientRect(), m = document.querySelector(".mika").getBoundingClientRect(), s = document.querySelector(".screen").getBoundingClientRect();
    return { text: b?.querySelector("p").textContent ?? "", say: [...(b?.querySelector("p").childNodes ?? [])].filter((x) => x.nodeType === 3).map((x) => x.data).join("").trim(), link: b?.querySelector(".link").textContent ?? "", rows: [...(b?.querySelectorAll("p") ?? [])].map((p) => p.textContent.trim()), inside: !b || (r.left >= 0 && r.top >= 0 && r.right < m.left && r.bottom <= innerHeight), tags: b?.querySelectorAll("img, b, i").length ?? 0, fits: !b || (r.left > n.right && r.right < m.left && r.top >= 0), clear: !b || (r.left > n.right && r.right < m.left && r.top >= 0 && r.bottom <= s.top + 3), version: document.querySelector("#rs-version")?.textContent ?? "", face: document.querySelector("[data-synth]").textContent.replace(document.querySelector("#rs-explain").textContent, "") };
  });
  /** a window opened on this state and this answer: what it shows, what it told, what it asked */
  const opened = async ({ answer = null, ask = true, text = "", gone = [], version = "0.1.1", wait = 250, then = null, width, height, moving }) => {
    const w = await plugin({ answer, width, height, moving });
    await w.page.evaluate(() => window.__told.splice(0));
    await w.say({ t: "state", p: {}, preset: "pcascade", prog: [1, 6], held: [], hold: false, playing: false, version, news: { ask, text, gone } });
    await w.page.waitForTimeout(wait);
    const l = await look(w.page), t = await w.told(), more = then ? await then(w) : null;
    if (w.errors.length) check("no script error", false, w.errors.join(" | "));
    await w.close();
    return { ...l, told: t, asked: w.asked, more };
  };
  let o = await opened({ ask: false });
  check("nothing new: Mika alone, no word about Daniel or the version on the face, and nobody asked", !o.text && !/Daniel|0\.1\.1/.test(o.face) && o.asked.length === 0 && o.told.length === 0, JSON.stringify(o));
  const WRITE = "Something broken, or something you like?", status = (page) => page.evaluate(() => document.querySelector("#rs-status span").textContent);
  o = await opened({ ask: false, moving: true, then: async ({ page, told }) => {
    await page.evaluate(() => { window.__hops = 0; const animate = Element.prototype.animate; Element.prototype.animate = function (...a) { window.__hops++; return animate.apply(this, a); }; });
    await page.hover("#rs-hey"); const help = await status(page), hops = await page.evaluate(() => window.__hops);
    await page.click("#rs-hey"); const open = await look(page); await page.screenshot({ path: join(shots, "plugin-mika.png") });
    await page.click("#rs-hey"); const again = await look(page);
    await page.click("#rs-hey"); await page.click(".says .x"); const x = await look(page);
    await page.click("#rs-hey"); await page.click("#rs-next"); const elsewhere = await look(page); await told();
    await page.click("#rs-hey"); await page.click(".says p:nth-child(1) .link"); const shut = (await look(page)).text; await page.click("#rs-hey"); await page.click(".says p:nth-child(2) .link");
    return { help, hops, open, shut: [again.text, x.text, elsewhere.text, shut, (await look(page)).text], told: await told() };
  } });
  check("Mika hops under the mouse and says what a click does", /^Click Mika .*write to Daniel.*free synths and tools/.test(o.more.help) && o.more.hops > 0, JSON.stringify([o.more.help, o.more.hops]));
  const MINE = [`${WRITE} Write to Daniel`, "Find more free synths and tools at brumm.club0.1.1"];
  check("clicked, he offers Write to Daniel and brumm.club, with the version at the end, clear of the presets and in the window", o.more.open.rows.join("|") === MINE.join("|") && o.more.open.version === "0.1.1" && o.more.open.inside && o.more.open.fits, JSON.stringify(o.more.open));
  check("clicked again, its x, or a press anywhere else: gone", o.more.shut.join("") === "", JSON.stringify(o.more.shut));
  check("Write to Daniel opens the form on brumm.club through the plugin, the other its home, and nothing else is told", o.more.told.map((m) => `${m.t} ${m.url}`).join("|") === `open ${SITE}#write|open https://brumm.club/`, JSON.stringify(o.more.told));
  o = await opened({ answer: json(latest("0.1.2")), then: async ({ page, told, say }) => {
    await page.click("#rs-hey"); const mine = (await look(page)).rows; await say({ t: "news", news: { ask: false, text: JSON.stringify(latest("0.1.2")), gone: ["v0.1.2:2"] } }); const kept = (await look(page)).rows;
    await page.click("#rs-hey"); return { mine, kept, after: (await look(page)).say, told: await told() };
  } });
  const NEW = ["Version 0.1.2 is out. Get it", ...MINE].join("|");
  check("while there is news: a click shows it above the rest, which closes its bubble; closed in another window meanwhile, it stands here on", o.say === "Version 0.1.2 is out." && o.more.mine.join("|") === NEW && o.more.kept.join("|") === NEW && o.more.after === "" && JSON.stringify(o.more.told.filter((m) => m.t === "gone")) === '[{"t":"gone","id":"v0.1.2","seen":false}]', JSON.stringify(o.more));
  o = await opened({ answer: json(latest("0.1.2")), then: async ({ page }) => { await page.click("#rs-hey"); await page.click("#rs-hey"); return (await look(page)).say; } });
  check("and it does not pop up again behind him in this window", o.more === "", o.more);
  // clicked away, and then: "oh, damn it" (the owner, 24 Dec). A click on Mika has it again
  for (const [width, height] of [[988, 681], [593, 409]]) {
    o = await opened({ width, height, answer: json(news(bass, "0.1.2")), then: async ({ page, told }) => {
      await page.click(".says .x"); const shut = await look(page); await told();
      await page.click("#rs-hey"); const all = await look(page); await page.screenshot({ path: join(shots, `plugin-mika-all-${width}.png`) });
      await page.click(".says p:nth-child(1) .link"); const got = await told(), after = await look(page);
      await page.click("#rs-hey"); await page.click(".says p:nth-child(2) .link"); return { shut: shut.text, all, got, after: after.text, then: await told(), end: (await look(page)).text };
    } });
    check(`at ${width} by ${height}: a version clicked away is there again on a click on Mika, with the news, Write to Daniel and brumm.club, in the window`, o.more.shut === "" && o.more.all.rows.join("|") === ["Version 0.1.2 is out. Get it", `${bass.say} Listen`, ...MINE].join("|") && o.more.all.inside && o.more.all.fits, JSON.stringify(o.more));
    check("its link opens the page, and it is dealt with", o.more.got.map((m) => `${m.t} ${m.url}`).join("|") === `open ${GET}|gone undefined` && o.more.after === "" && o.more.then.map((m) => `${m.t} ${m.url ?? m.id}`).join("|") === `open ${bass.url}|gone quantum-bass` && o.more.end === "", JSON.stringify(o.more));
  }
  // A message comes back in every window that opens until it was closed three times; then Mika wears a number until he is
  // clicked; then it is quiet (the owner, 25 Dec). `windows` opens one after the other and keeps what each tells, as the
  // plugin's settings file does (Settings.h; tests/settings_tests.cpp).
  {
    const badge = (page) => page.evaluate(() => document.querySelector("#rs-hey").dataset.n ?? "");
    const windows = async (text, acts) => {
      let gone = []; const out = [];
      for (const act of acts) {
        const w = await opened({ ask: false, text, gone, then: async ({ page, told }) => {
          const before = await badge(page); await act?.(page);
          return { before, t: await told(), after: await badge(page), says: (await look(page)).rows };
        } });
        for (const m of w.more.t) if (m.t === "gone") { const had = gone.find((s) => s.split(":")[0] === m.id), n = had?.includes(":") ? +had.split(":")[1] : 0; gone = [...gone.filter((s) => s !== had), m.seen || (had && !had.includes(":")) ? m.id : `${m.id}:${Math.min(n + 1, 3)}`]; }
        out.push(`${w.more.before || "-"} ${w.say || "quiet"}${act ? ` > ${w.more.after || "-"} ${w.more.says.length ? w.more.says[0] : "quiet"}` : ""}`);
      }
      return { out, gone };
    };
    const x = (page) => page.click(".says .x"), link = (page) => page.click(".says .link"), mika = (page) => page.click("#rs-hey");
    const B = bass.say, V = "Version 0.1.2 is out.", same = (a, b) => a.join("|") === b.join("|");
    const shoot = (name, act) => async (page) => { await act(page); await page.screenshot({ path: join(shots, name) }); };
    let w = await windows(JSON.stringify(news(bass)), [x, null, x, shoot("plugin-mika-number.png", x), null, mika, null]);
    check("news closed at each start: back each time, left alone it counts nothing; after the third × Mika wears a 1, also in the next window; clicked he says it and the 1 is gone, and from then on it is quiet",
      same(w.out, [`- ${B} > - quiet`, `- ${B}`, `- ${B} > - quiet`, `- ${B} > 1 quiet`, "1 quiet", `1 quiet > - ${B} Listen`, "- quiet"]) && same(w.gone, ["quantum-bass"]), JSON.stringify(w));
    w = await windows(JSON.stringify(news(bass)), [link, null]);
    check("its link clicked the first time: dealt with, no more bubble and no number", same(w.out, [`- ${B} > - quiet`, "- quiet"]) && same(w.gone, ["quantum-bass"]), JSON.stringify(w));
    w = await windows(JSON.stringify(news(bass)), [async (page) => { await mika(page); await page.click(".says .x"); }, null, mika, mika, null]);
    check("Mika clicked while it stands there: that closes it once; the third time he has said it already, so no number", same(w.out, [`- ${B} > - quiet`, `- ${B}`, `- ${B} > - ${B} Listen`, `- ${B} > - ${B} Listen`, "- quiet"]) && same(w.gone, ["quantum-bass"]), JSON.stringify(w));
    w = await windows(JSON.stringify(news(bass, "0.1.2")), [x, x, x, x, x, shoot("plugin-mika-two.png", x), mika, null]);
    check("a version and news: in turn, one a window, then a 2, and one click settles both", same(w.out, [`- ${V} > - quiet`, `- ${B} > - quiet`, `- ${V} > - quiet`, `- ${B} > - quiet`, `- ${V} > 1 quiet`, `1 ${B} > 2 quiet`, `2 quiet > - ${V} Get it`, "- quiet"]) && same(w.gone, ["v0.1.2", "quantum-bass"]), JSON.stringify(w));
    const next = { ...bass, id: "next", say: "Something newer." };
    o = await opened({ ask: false, text: JSON.stringify(news(next)), gone: ["quantum-bass:3"], then: async ({ page }) => badge(page) });
    check("the next news starts fresh, and what is no longer in the file counts for no number", o.say === next.say && o.more === "", JSON.stringify(o));
    for (const gone of [["quantum-bass:7"], ["quantum-bass:"], [5, null, {}], "quantum-bass"]) {
      o = await opened({ ask: false, text: JSON.stringify(news(bass)), gone });
      check(`an odd list of what was closed (${JSON.stringify(gone)}): the news is said`, o.say === B, JSON.stringify(o));
    }
    o = await opened({ width: 593, height: 409, ask: false, text: JSON.stringify(news(bass)), gone: ["quantum-bass:3"], then: async ({ page }) => { await page.screenshot({ path: join(shots, "plugin-mika-number-small.png") }); return page.evaluate(() => [document.querySelector("#rs-hey").getAttribute("aria-label"), getComputedStyle(document.querySelector("#rs-hey"), "::after").content]); } });
    check("the number is there in a small window too, and said to a screen reader", o.more.join("|") === '1 new. News, Write to Daniel, and the version|"1"', JSON.stringify(o.more));
  }
  o = await opened({ ask: false, text: JSON.stringify(news(bass, "0.1.2")), gone: ["v0.1.2", "quantum-bass"], then: async ({ page }) => { await page.click("#rs-hey"); return (await look(page)).rows.length; } });
  check("dealt with in another project: a click here has them too", !o.text && o.more === 4, JSON.stringify(o));

  o = await opened({ answer: json(latest("0.1.2")), then: async ({ page, told }) => { await page.click(".says .link"); return { told: await told(), after: await look(page) }; } });
  check("a newer version: Mika says it, between the presets and himself", o.say === "Version 0.1.2 is out." && o.link === "Get it" && o.clear, JSON.stringify(o));
  const q = o.asked[0] ?? { headers: {} };
  check("the file was asked for once and nothing sent along: no version, no cookie, no page it came from", o.asked.length === 1 && q.url === "https://brumm.club/plugin/riemann-synth.json" && !q.headers.cookie && !q.headers.referer && !/0\.1\.1|riemann/i.test(JSON.stringify(q.headers)), JSON.stringify(o.asked));
  check("the plugin is told the answer, for the host's next window", o.told.length === 1 && o.told[0].t === "asked" && JSON.parse(o.told[0].text).latest.version === "0.1.2", JSON.stringify(o.told));
  check("Get it opens its page through the plugin and puts the message away", o.more.told.map((m) => m.t).join(" ") === "open gone" && o.more.told[0].url === GET && o.more.told[1].id === "v0.1.2" && o.more.told[1].seen === true && !o.more.after.text, JSON.stringify(o.more));

  const kept = JSON.stringify(latest("0.1.2"));
  o = await opened({ ask: false, text: kept, then: async ({ page, told, say }) => { await page.click(".says .x"); const t = await told(); await say({ t: "state", p: {}, preset: "pcascade", prog: [1, 6], held: [], hold: false, playing: false, version: "0.1.1", news: { ask: false, text: kept, gone: [] } }); return { t, after: await look(page) }; } });
  check("a later window in the same host uses that answer and nobody asked", o.say === "Version 0.1.2 is out." && o.asked.length === 0 && o.told.length === 0, JSON.stringify(o));
  check("the × closes it, once, and it stays away in this window", o.more.t.length === 1 && o.more.t[0].t === "gone" && o.more.t[0].id === "v0.1.2" && o.more.t[0].seen === false && !o.more.after.text, JSON.stringify(o.more));
  o = await opened({ ask: false, text: kept, gone: ["v0.1.2"] });
  check("dealt with in another project: not shown here", !o.text, JSON.stringify(o));

  for (const [version, own, shown] of [["0.1.1", "0.1.1", false], ["0.1.0", "0.1.1", false], ["0.1.10", "0.1.9", true], ["0.1.9", "0.1.10", false], ["1.0", "0.9.9", true], ["0.2", "0.2.0", false]]) {
    o = await opened({ answer: json(latest(version)), version: own });
    check(`${version} on brumm.club, ${own} here: ${shown ? "said" : "nothing said"}`, !!o.text === shown, JSON.stringify(o));
  }
  const seventy = "The octave switch moves everything and the window can be any size now.";
  o = await opened({ answer: json(latest("0.1.2", { say: seventy, link: "Get it from brumm.club" })) });
  check("a version's own sentence and link: both said, and it fits", seventy.length === 70 && o.say === `Version 0.1.2 is out. ${seventy}` && o.link === "Get it from brumm.club" && o.clear, JSON.stringify(o));
  o = await opened({ width: 593, height: 409, answer: json(latest("0.1.2", { say: seventy, link: "Get it from brumm.club" })) });
  check("at 60% it hangs over the screen's edge, but not out of the window, nor over the presets' arrow or Mika", o.fits, JSON.stringify(o));
  o = await opened({ answer: json(news(bass)), then: async ({ page, told }) => { await page.click(".says .link"); return told(); } });
  check("no newer version, but news: Mika says it, and its link opens and puts it away", o.say === bass.say && o.link === "Listen" && o.clear && o.more[0].t === "open" && o.more[0].url === bass.url && o.more[1].id === "quantum-bass", JSON.stringify(o));
  o = await opened({ answer: json(news(bass, "0.1.2")) });
  check("both: the version first, and only that", o.say === "Version 0.1.2 is out.", o.text);
  o = await opened({ answer: json(news(bass, "0.1.2")), gone: ["v0.1.2"] });
  check("the version put away: the news", o.say === bass.say, o.text);
  o = await opened({ answer: json(news(bass)), then: async ({ page, told }) => { await page.click(".says .x"); return told(); } });
  check("the × on news closes that one only", o.more.length === 1 && o.more[0].t === "gone" && o.more[0].id === "quantum-bass", JSON.stringify(o.more));
  o = await opened({ answer: json(news({ ...bass, say: "This sentence about something new on brumm.club goes on and on well past its room." })) });
  check(`news too long for the bubble is cut (${o.say.length} letters) and still fits`, o.say.length <= 70 && o.say.endsWith("…") && o.clear, JSON.stringify(o));
  o = await opened({ answer: json(news({ ...bass, say: '<img src=x onerror="document.title=1"><b>Hi</b>', link: "<i>Go</i>" })) });
  check("HTML in the file is shown as the letters it is", o.say.startsWith("<img src=x") && o.link === "<i>Go</i>" && o.tags === 0 && o.fits, JSON.stringify(o));

  for (const [what, answer] of [["no network", (r) => r.abort()], ["a page that isn't there", json("", 404)], ["closed for a while (503)", json(latest("0.1.2"), 503)], ["a web page instead", json("<!doctype html><title>Log in</title>")], ["null", json("null")], ["a list", json([1, 2])], ["no version in it", json({ latest: {}, news: bass })], ["a version that is a number", json({ latest: { version: 9, url: GET } })], ["words for a version", json(latest("newest"))], ["far too much", json({ ...latest("0.1.2"), more: "x".repeat(5000) })]]) {
    o = await opened({ answer });
    check(`${what}: nothing shown, nothing kept`, !o.text && o.told.length === 1 && o.told[0].t === "asked" && o.told[0].text === "", JSON.stringify(o.told));
  }
  o = await opened({ answer: json("", 500), text: kept });
  check("a wrong answer leaves the last good one standing", o.say === "Version 0.1.2 is out." && o.told[0].text === "", JSON.stringify(o));
  o = await opened({ answer: json("", 503), then: async ({ page, say, told }) => {
    for (const preset of ["glass", "pcascade"]) await say({ t: "state", p: {}, preset, prog: [1, 6], held: [], hold: false, playing: false, version: "0.1.1", news: { ask: true, text: "", gone: [] } });
    await page.waitForTimeout(200); return told();
  } });
  check("after a 503 this window doesn't ask again, however often the plugin speaks: the next one that opens does", o.asked.length === 1 && o.more.length === 0, JSON.stringify([o.asked.length, o.more]));
  o = await opened({ answer: () => new Promise(() => {}), wait: 4600 });
  check("no answer at all: given up after four seconds", !o.text && o.told.length === 1 && o.told[0].text === "", JSON.stringify(o.told));
  {
    const w = await plugin();
    await w.page.evaluate(() => { window.__told.splice(0); window.__sent = 0; const part = new TextEncoder().encode(`{"latest":{"version":"0.1.2"},"x":"${"x".repeat(970)}`); window.fetch = async () => new Response(new ReadableStream({ async pull(c) { await new Promise((r) => setTimeout(r, 1)); window.__sent += part.length; c.enqueue(part); } })); });
    await w.say({ t: "state", p: {}, preset: "pcascade", prog: [1, 6], held: [], hold: false, playing: false, version: "0.1.1", news: { ask: true, text: "", gone: [] } });
    await w.page.waitForTimeout(400);
    const sent = await w.page.evaluate(() => window.__sent), t = await w.told(), l = await look(w.page);
    check(`an answer without an end: let go after ${sent} bytes, nothing shown, nothing kept`, sent > 4000 && sent < 12000 && t.length === 1 && t[0].text === "" && !l.text && w.errors.length === 0, JSON.stringify([sent, t, w.errors]));
    await w.close();
  }
  o = await opened({ ask: false, text: "not json {" });
  check("an odd word from the plugin: nothing shown", !o.text, JSON.stringify(o));

  for (const url of ["https://evil.example/", "http://brumm.club/", "https://brumm.club.evil.example/", "https://brumm.club@evil.example/", "https://github.com/Breysel/other", "https://github.com/Breysel/riemann-synth/../../evil/x", "javascript:alert(1)", "file:///etc/passwd", "", undefined, 5]) {
    const a = await opened({ answer: json(latest("0.1.2", { url })) }), b = await opened({ answer: json(news({ ...bass, url })) });
    check(`a link to ${url === "" ? "nothing" : url}: the message is not shown`, !a.text && !b.text, JSON.stringify([a.text, b.text]));
  }
  o = await opened({ answer: json(latest("0.1.2", { url: "https://github.com/Breysel/riemann-synth/releases/tag/v0.1.2" })) });
  check("a link to the synth's own releases is fine", o.say === "Version 0.1.2 is out.", o.text);

  // the ? panel says what it asks, and where the rest is
  o = await opened({ ask: false, then: async ({ page, told }) => { await page.click("#rs-why"); const last = await page.evaluate(() => { const e = document.querySelector("#rs-explain"); return { text: e.lastElementChild.textContent, cut: e.scrollHeight > e.clientHeight + 1 }; }); for (const b of await page.locator("#rs-explain button").all()) await b.click(); return { last, told: await told() }; } });
  check("the ? panel ends with what the plugin asks and what it sends, and Write to Daniel, all of it in view", o.more.last.text === "When its window opens, the plugin asks brumm.club whether there is a new version or news. It sends nothing about you or your music. Privacy. Something broken, or something you like? Write to Daniel" && !o.more.last.cut, JSON.stringify(o.more));
  check("its links open the page, the privacy notice and the form in the browser, through the plugin", o.more.told.every((m) => m.t === "open") && o.more.told.map((m) => m.url.replace("https://brumm.club/", "")).join() === "learn/riemann-synth#knobs,learn/riemann-synth#knobs,learn/riemann-synth#why,privacy#plugin-news,learn/riemann-synth#write", JSON.stringify(o.more.told));

  // the plain web page has none of it
  const { page, close } = await open(`${server.url}web/index.html`);
  const out = []; page.on("request", (r) => { if (!r.url().startsWith(server.url)) out.push(r.url()); });
  await page.reload(); await page.waitForFunction(() => document.querySelector("[data-synth]")?.synth); await page.waitForTimeout(500);
  check("the web page asks nobody, and has no corner, no bubble, no Write to Daniel and no line about the plugin", out.length === 0 && await page.evaluate(() => !document.querySelector("#rs-explain").textContent.includes("plugin asks") && !document.querySelector(".grip, .says, #rs-hey, #rs-version") && document.querySelector("[data-synth]").style.transform === ""), out.join(" "));
  await close();
}

// ---------- what unfolds stays inside the window (a tester, 5 Dec: the ? pushed the bottom row of knobs out of it) ----------
// The window neither grows nor scrolls: with the arp's row, the explanation and the presets' list open, every knob, key and
// button, the explanation and the list are inside it; closing the explanation puts every control back where it was.
for (const h of [681, 596]) {
  const init = () => { window.__JUCE__ = { backend: { emitEvent() {}, addEventListener: () => [0, 0], removeEventListener() {} } }; };
  const { page, errors, close } = await open(`${server.url}plugin/ui/index.html`, { width: 988, height: h, init });
  await page.emulateMedia({ reducedMotion: "reduce" }); await page.waitForTimeout(300);   // Play's invitation pulses: only the layout counts
  const where = () => page.evaluate(() => {
    const all = [...document.querySelectorAll(".rs .syn .knob, .rs .syn .wk, .rs .syn button, #rs-explain, #rs-sheet > div")].filter((e) => e.getClientRects().length);
    const r = all.map((e) => e.getBoundingClientRect()), syn = document.querySelector(".syn").getBoundingClientRect();
    return { n: all.length, face: Math.round(syn.height), top: Math.round(Math.min(...r.map((x) => x.top))), bottom: Math.round(Math.max(...r.map((x) => x.bottom))), right: Math.round(Math.max(...r.map((x) => x.right))), at: r.map((x) => `${Math.round(x.left)},${Math.round(x.top)}`).join(" "), scroll: document.documentElement.scrollHeight };
  });
  await page.click('[data-groove="arp"]');
  const shut = await where();
  await page.click("#rs-why"); await page.click("#rs-pname");
  const unfolded = await where(), shown = await page.evaluate(() => !document.querySelector("#rs-explain").hidden && !document.querySelector("#rs-arp").hidden && !document.querySelector("#rs-sheet").hidden);
  check(`at ${h} high, with the explanation, the arp's row and the presets' list open, all ${unfolded.n} controls are inside the window (lowest ${unfolded.bottom})`, shown && unfolded.n > shut.n + 1 && unfolded.top >= 0 && unfolded.bottom <= h && unfolded.right <= 988 && unfolded.face === shut.face && unfolded.scroll <= h, JSON.stringify({ shut, unfolded }));
  await page.keyboard.press("Escape"); await page.click("#rs-why");
  const back = await where();
  check(`at ${h} high, closing the explanation gives the face back as it was`, back.at === shut.at && back.face === shut.face && errors.length === 0, JSON.stringify({ shut, back }) + errors.join(" | "));
  await close();
}

// ---------- the plain web page ----------
{
  const { page, errors, close } = await open(`${server.url}web/index.html`);
  await page.click("#rs-play", { force: true });
  await page.waitForFunction(() => document.querySelector("[data-synth]").synth.state.ready, null, { timeout: 15000 });
  await page.waitForTimeout(1500);
  const s = await page.evaluate(() => { const st = document.querySelector("[data-synth]").synth.state; return { playing: st.playing, hits: st.hits, notes: st.notes }; });
  check("the web page plays by itself: Play starts the groove", s.playing && s.hits > 0, JSON.stringify(s));
  await page.click("#rs-next"); await page.click("#rs-next");
  check("the next arrow goes forward through the presets", await page.evaluate(() => document.querySelector("[data-synth]").synth.state.preset === document.querySelector("[data-synth]").synth.presets[2].id));
  const oct = await page.evaluate(() => document.querySelector("[data-synth]").synth.state.octave); await page.click("#rs-octUp");
  check("octave up goes up", await page.evaluate((o) => document.querySelector("[data-synth]").synth.state.octave === o + 12, oct));
  // the page's pictures move Height and pick a preset through the hook, while it plays
  const hook = await page.evaluate(() => {
    const y = document.querySelector("[data-synth]").synth;
    y.preset("primecho", false);
    const kept = y.state.playing && y.state.preset === "primecho";
    y.setHeight(20);
    const low = { h: y.state.height, p: y.params.height, preset: y.state.preset, title: document.querySelector("#rs-pMod").hidden, knob: document.querySelector('[data-knob="height"] .kval, #rs-k-height .kval')?.textContent };
    y.setHeight(1e9); const top = y.state.height;
    y.setHeight(NaN);
    return { kept, low, top, still: y.state.height, zeros: y.zeros?.zeta?.length > 1000, playing: y.state.playing };
  });
  check("the hook picks a preset and sets Height as a hand on the knob would, and the groove plays on", hook.kept && Math.abs(hook.low.h - 20) < 1e-9 && Math.abs(hook.low.p - 20) < 1e-9 && hook.low.preset === "" && !hook.low.title && hook.top === 6000 && hook.still === 6000 && hook.zeros && hook.playing, JSON.stringify(hook));
  check("its MIDI and WAV buttons are there", await page.evaluate(() => !document.querySelector("#rs-midi").hidden && !document.querySelector("#rs-wav").hidden));
  check("the ? panel's links lead to brumm.club", await page.evaluate(() => [...document.querySelectorAll(".rs a")].every((a) => a.href.startsWith("https://brumm.club/learn/riemann-synth#"))));
  // no host here: Play plays by itself, its button reads Stop and Play, never Waiting
  const playLook = () => page.evaluate(() => ({ label: document.querySelector("#rs-playLbl").textContent, pressed: document.querySelector("#rs-play").getAttribute("aria-pressed"), playing: document.querySelector("[data-synth]").synth.state.playing, status: document.querySelector("#rs-status span").textContent }));
  const wasOn = await playLook();
  await page.click("#rs-play", { force: true });
  const off = await playLook();
  await page.click("#rs-play", { force: true }); await page.waitForTimeout(300);
  const on = await playLook();
  check("its Play button reads Stop while it plays and Play when stopped, as before", wasOn.label === "Stop" && wasOn.pressed === "true" && off.label === "Play" && off.pressed === "false" && !off.playing && on.label === "Stop" && on.pressed === "true" && on.playing && ![wasOn, off, on].some((x) => /DAW/.test(x.status)), JSON.stringify({ wasOn, off, on }));
  await page.screenshot({ path: join(shots, "web.png") });
  check("no script error", errors.length === 0, errors.join(" | "));
  await close();
}
// ---------- a page in another language: window.brummText gives the face's sentences, never its names ----------
{
  const init = () => { window.brummText = { "Press Play, or flip through the presets.": "Drück Play.", "MIDI keyboard": "MIDI-Keyboard", "Nothing played yet. Play something first.": "Noch nichts gespielt.", "<b>1 · The line.</b> Every tick is a zero of Riemann's zeta function; the hypothesis says they all lie on this one line. They crowd together as you climb, so the same number of zeros spans less and less. Height picks where. <a href=\"#knobs\">More on the page</a>": "<b>1 · Die Gerade.</b> Jeder Strich. <a href=\"#knobs\">Mehr</a>", "Play": "Spielen" }; };
  const { page, errors, close } = await open(`${server.url}web/index.html`, { init });
  const look = await page.evaluate(() => ({ status: document.querySelector("#rs-status span").textContent, midi: document.querySelector("#rs-midi").getAttribute("aria-label"), line: document.querySelector("#rs-explain p").textContent, play: document.querySelector("#rs-playLbl").textContent }));
  await page.click("#rs-wav");
  const after = await page.evaluate(() => document.querySelector("#rs-status span").textContent);
  check("with brummText the status line, the labels and the ? panel speak its words, and a control keeps its name", look.status === "Drück Play." && look.midi === "MIDI-Keyboard" && look.line === "1 · Die Gerade. Jeder Strich. Mehr" && look.play === "Play" && after === "Noch nichts gespielt.", JSON.stringify({ look, after }));
  check("no script error", errors.length === 0, errors.join(" | "));
  await close();
}

// ---------- the web page's grooves by hand follow how hard a key is hit (audit 30 Nov, finding 1) ----------
// A groove's note is its own loudness (0.75, the arp 0.8) times its key's velocity against a key on the face's (0.8),
// at most 1. Played with the computer's keys (what a face key sends) and a stand-in MIDI keyboard; every note the page
// hands its sound is read on its way there.
{
  const init = () => {
    const input = { onmidimessage: null };
    window.__midi = (...msgs) => { for (const data of msgs) input.onmidimessage?.({ data }); };
    navigator.requestMIDIAccess = async () => ({ inputs: new Map([["test", input]]), onstatechange: null });
    window.__sent = [];
    const Real = window.AudioWorkletNode;
    window.AudioWorkletNode = class extends Real {
      constructor(...a) { super(...a); const post = this.port.postMessage.bind(this.port); this.port.postMessage = (m, ...r) => { if (m?.t === "on") window.__sent.push(m); return post(m, ...r); }; }
    };
  };
  const { page, errors, close } = await open(`${server.url}web/index.html`, { init });
  await page.evaluate(() => document.querySelector("[data-synth]").synth.boot());
  await page.click("#rs-midi", { force: true });
  const midiOf = (f) => Math.round(69 + 12 * Math.log2(f / 440));
  /** what the groove played (not the first touch of a key pressed into a running groove): [midi, loudness] */
  const grooveNotes = async (press, release) => {
    await page.evaluate(() => { window.__sent.length = 0; });
    await press(); await page.waitForTimeout(1300);
    const out = await page.evaluate(() => window.__sent.filter((m) => m.id[0] === "p" || m.id[0] === "a").map((m) => [m.f, m.v]));
    await release(); await page.waitForTimeout(400);
    return out.map(([f, v]) => [midiOf(f), v]);
  };
  const midi = (pairs) => () => page.evaluate((p) => window.__midi(...p.map(([m, b]) => [0x90, m, b])), pairs);
  const midiOff = (notes) => () => page.evaluate((n) => window.__midi(...n.map((m) => [0x80, m, 0])), notes);
  const typed = async () => { for (const k of "aeg") await page.keyboard.down(k); };
  const untyped = async () => { for (const k of "aeg") await page.keyboard.up(k); };
  const chord = [60, 63, 67]; // C, E♭ and G: the computer's A, E and G at the page's octave
  for (const [id, groove, own] of [["trance", "arp", 0.8], ["house", "stabs", 0.75], ["pulse", "pulse", 0.75]]) {
    await page.evaluate((id) => document.querySelector("[data-synth]").synth.preset(id, false), id);
    const keyOf = (m, held) => held.filter((k) => k <= m && (m - k) % 12 === 0).sort((a, b) => b - a)[0];
    const face = await grooveNotes(typed, untyped);
    check(`${groove} by hand at a face key's velocity is as loud as before (${own})`, face.length >= 3 && face.every(([m, v]) => chord.includes(keyOf(m, chord)) && v === own), JSON.stringify(face));
    const full = await grooveNotes(midi(chord.map((m) => [m, 100])), midiOff(chord)), half = await grooveNotes(midi(chord.map((m) => [m, 50])), midiOff(chord));
    const at = (notes, m) => notes.filter(([n]) => n === m).map(([, v]) => v);
    check(`${groove} from a MIDI keyboard at velocity 50 is half as loud as at 100, note by note`, full.length >= 3 && half.length >= 3 && full.every(([m, v]) => v === Math.min(1, own * (100 / 127 / 0.8)) && at(half, m).every((w) => w === v / 2)), JSON.stringify({ full, half }));
    const vel = { 60: 127, 63: 64, 67: 32 }, each = await grooveNotes(midi(chord.map((m) => [m, vel[m]])), midiOff(chord));
    check(`${groove}: each note follows its own key (C 127, E♭ 64, G 32), and nothing is louder than 1`, each.length >= 3 && each.every(([m, v]) => v === Math.min(1, own * (vel[keyOf(m, chord)] / 127 / 0.8)) && v <= 1), JSON.stringify(each));
  }
  check("no script error", errors.length === 0, errors.join(" | "));
  await close();
}

// ---------- a chord button sounds what Play sounds for that chord (a tester, 5 Dec: in Stabs, Fm7 came an octave under Play) ----------
// Play's notes in its first bar (Fm7, every progression's first chord), from the page's own scheduler as its render plays
// them, against what the sound is handed while Fm7's button is held: every groove that plays the chords (One A plays
// none), with chords where they are written (Pluck) and an octave or two higher (up: Prime cascade, Prime ladder). In the
// plugin's window the button tells the plugin the notes the page's button hands its groove (the plugin's grooves are the
// page's: tests/parity.mjs). MIDI and the keys stay as played.
{
  const midiOf = (f) => Math.round(69 + 12 * Math.log2(f / 440)), notes = (a) => [...new Set(a)].sort((x, y) => x - y).join(" ");
  const webInit = () => {
    window.__sent = [];
    const Real = window.AudioWorkletNode;
    window.AudioWorkletNode = class extends Real {
      constructor(ctx, name, o) {
        if (ctx instanceof OfflineAudioContext) window.__play = o.processorOptions.events.filter((m) => m.t === "on").map((m) => m.f);
        super(ctx, name, o);
        const post = this.port.postMessage.bind(this.port);
        this.port.postMessage = (m, ...r) => { if (m?.t === "on") window.__sent.push(m.f); return post(m, ...r); };
      }
    };
  };
  const plugInit = () => {
    const listeners = []; window.__told = [];
    window.__say = (m) => { for (const f of listeners) f(m); };
    window.__JUCE__ = { backend: { emitEvent: (id, m) => window.__told.push(m), addEventListener: (id, f) => { listeners.push(f); return [id, listeners.length]; }, removeEventListener() {} } };
  };
  const web = await open(`${server.url}web/index.html`, { init: webInit });
  const plug = await open(`${server.url}plugin/ui/index.html`, { width: 988, height: 681, init: plugInit });
  await web.page.evaluate(() => document.querySelector("[data-synth]").synth.boot());
  /** Fm7's button held for a while: what `read` finds before it is let go */
  const hold = async (page, ms, read) => {
    const b = await page.locator('[data-chord="1"]').first().boundingBox();
    await page.mouse.move(b.x + b.width / 2, b.y + b.height / 2); await page.mouse.down(); await page.waitForTimeout(ms);
    const out = await page.evaluate(read); await page.mouse.up(); await page.waitForTimeout(300); return out;
  };
  for (const [id, groove] of [["pluck", "held"], ["pluck", "stabs"], ["pluck", "pulse"], ["pluck", "arp"], ["pcascade", "held"], ["pcascade", "stabs"], ["pcascade", "pulse"], ["pcascade", "arp"], ["parptop", "arp"]]) {
    const set = await web.page.evaluate(async ({ id, groove }) => {
      const y = document.querySelector("[data-synth]").synth, pr = y.presets.find((x) => x.id === id), p = pr.p;
      await y.render({ preset: id, set: { groove }, bars: 1, seconds: 0.01, room: false });
      y.preset(id, false);
      return { name: pr.name, play: window.__play, p: { height: p.height, phase: p.phase, width: p.width, shape: p.shape, bright: p.bright, attack: p.attack, decay: p.decay, release: p.release, voices: p.voices, late: p.late, follow: p.follow, reverb: p.reverb, size: p.size, echo: p.echo, etime: p.etime, groove, order: p.arp.order, rhythm: p.arp.rhythm, rate: p.arp.rate, oct: p.arp.oct, up: p.up } };
    }, { id, groove });
    await web.page.click(`[data-groove="${groove}"]`);
    await web.page.evaluate(() => { window.__sent.length = 0; });
    const hand = await hold(web.page, groove === "arp" ? 1300 : 300, () => ({ heard: window.__sent.splice(0), held: [...document.querySelector("[data-synth]").synth.state.held.values()].map((n) => n.midi) }));
    await plug.page.evaluate((p) => window.__say({ t: "state", p, preset: "", prog: [1, 6, 3, 7], held: [], hold: false, playing: false }), set.p);
    await plug.page.evaluate(() => { window.__told.length = 0; });
    const told = await hold(plug.page, 50, () => window.__told.filter((m) => m.t === "on").map((m) => m.midi));
    const play = notes(set.play.map(midiOf)), heard = notes(hand.heard.map(midiOf));
    check(`${groove} on ${set.name} (up ${set.p.up}): Fm7's button sounds Play's notes (${play}), on the page and in the plugin's window`, play.length > 0 && heard === play && notes(told) === notes(hand.held) && told.length === hand.held.length, JSON.stringify({ play, heard, held: notes(hand.held), told: notes(told) }));
  }
  check("no script error", web.errors.length === 0 && plug.errors.length === 0, [...web.errors, ...plug.errors].join(" | "));
  await web.close(); await plug.close();
}

// ---------- the octave switch (a tester, 5 Dec: he pressed + and heard Play and his MIDI clip stay where they were) ----------
// − and + move everything the synth plays by whole octaves: the keys, the chord buttons, Play's chords and One A, MIDI.
// In the plugin's window the face moves its keys and chord buttons itself and tells the plugin the switch, which moves
// the host's notes and Play's chords (tests/plugin_tests.cpp); on the web page the face's own scheduler moves Play.
const OCT = { up1: "One octave up: keys, chords and MIDI.", up2: "Two octaves up: keys, chords and MIDI.", down3: "Three octaves down: keys, chords and MIDI.", home: "Back to the normal octave: keys, chords and MIDI." };
const settingsOf = (id) => { const y = document.querySelector("[data-synth]").synth, p = y.presets.find((x) => x.id === id).p; return { height: p.height, phase: p.phase, width: p.width, shape: p.shape, bright: p.bright, attack: p.attack, decay: p.decay, release: p.release, voices: p.voices, late: p.late, follow: p.follow, reverb: p.reverb, size: p.size, echo: p.echo, etime: p.etime, groove: p.groove, order: p.arp.order, rhythm: p.arp.rhythm, rate: p.arp.rate, oct: p.arp.oct, up: p.up }; };
const lookOf = () => { const y = document.querySelector("[data-synth]").synth; return { shift: y.state.shift, label: document.querySelector("[data-oct]").textContent, status: document.querySelector("#rs-status span").textContent }; };
{
  const init = () => {
    const listeners = []; window.__told = [];
    window.__say = (m) => { for (const f of listeners) f(m); };
    window.__JUCE__ = { backend: { emitEvent: (id, m) => window.__told.push(m), addEventListener: (id, f) => { listeners.push(f); return [id, listeners.length]; }, removeEventListener() {} } };
  };
  const { page, errors, close } = await open(`${server.url}plugin/ui/index.html`, { width: 988, height: 681, init });
  const told = () => page.evaluate(() => window.__told.splice(0));
  const say = (m) => page.evaluate((m) => window.__say(m), m);
  const look = () => page.evaluate(lookOf);
  const pluck = await page.evaluate(settingsOf, "pluck");
  await say({ t: "state", p: pluck, preset: "pluck", prog: [1, 6, 3, 7], held: [], hold: false, playing: false });
  await told();
  await page.click("#rs-octUp");
  let t = await told(), l = await look();
  check("the plugin's window: + lets go of what the face holds and tells the plugin the switch at +1; the first key reads C5; the status line says what moved", t.map((m) => m.t).join(" ") === "alloff set" && t[1].k === "shift" && t[1].v === 1 && l.shift === 1 && l.label === "C5" && l.status === OCT.up1, JSON.stringify({ t, l }));
  const press = async (sel, ms = 60) => { const b = await page.locator(sel).first().boundingBox(); await page.mouse.move(b.x + b.width / 2, b.y + b.height - 6); await page.mouse.down(); await page.waitForTimeout(ms); const on = await told(); await page.mouse.up(); return [on, await told()]; };
  let [on, off] = await press('[data-key="0"]');
  check("its first key is a C5 for the plugin (the plugin moves it no further), and lets it go by the same id", on.length === 1 && on[0].midi === 72 && on[0].id === "k72" && off.length === 1 && off[0].t === "off" && off[0].id === "k72", JSON.stringify({ on, off }));
  [on, off] = await press('[data-chord="1"]');
  check("Fm7's button on Stabs sounds Play's Fm7 stab an octave up (F5 C6 A♭5 E♭6)", on.map((m) => m.midi).sort((a, b) => a - b).join(" ") === "77 80 84 87" && off.length === 4, JSON.stringify({ on, off }));
  for (let i = 0; i < 3; i++) await page.click("#rs-octUp");
  t = await told(); l = await look();
  check("+ three times more: up to +2 and no further, the plugin told once, the keys from C6", t.filter((m) => m.t === "set").map((m) => m.v).join(" ") === "2" && l.shift === 2 && l.label === "C6" && l.status === OCT.up2, JSON.stringify({ t, l }));
  for (let i = 0; i < 6; i++) await page.click("#rs-octDn");
  t = await told(); l = await look();
  check("− six times: down to -3 and no further (keys from C1), the plugin told each step", t.filter((m) => m.t === "set").map((m) => m.v).join(" ") === "1 0 -1 -2 -3" && l.shift === -3 && l.label === "C1" && l.status === OCT.down3, JSON.stringify({ t: t.map((m) => `${m.t}${m.v ?? ""}`), l }));
  await page.click("#rs-hold"); await told();
  await page.click("#rs-octUp");
  t = await told();
  check("with Hold on, + keeps what is held: the plugin hears only the switch", t.length === 1 && t[0].t === "set" && t[0].k === "shift" && t[0].v === -2, JSON.stringify(t));
  await page.click("#rs-hold"); await told();
  await say({ t: "params", p: { shift: 1 } });
  l = await look();
  check("the plugin moves it (a project opened under the window): the keys follow, the face tells nothing back", l.shift === 1 && l.label === "C5" && (await told()).length === 0, JSON.stringify(l));
  // a preset loads as it was made (Daniel, 25 Dec: he moved the octave under an arp, and the next preset kept it)
  await page.evaluate(() => document.querySelector("[data-synth]").synth.preset("pad", false));
  t = await told(); l = await look();
  check("a preset picked puts the switch back: the keys from C4, what the face held let go, the plugin told once", l.shift === 0 && l.label === "C4" && t[0].t === "alloff" && t.filter((m) => m.k === "shift").map((m) => m.v).join(" ") === "0", JSON.stringify({ l, t: t.filter((m) => m.t !== "set" || m.k === "shift") }));
  await page.evaluate(() => document.querySelector("[data-synth]").synth.preset("wide", false));
  t = await told();
  check("with the switch at 0 already, a preset lets go of nothing and says nothing of it", !t.some((m) => m.k === "shift"), JSON.stringify(t.filter((m) => m.t !== "set")));
  // what Hold keeps comes along: a chord held an octave up on one arp is where Play has it on the next
  {
    const [a, b] = await page.evaluate(() => document.querySelector("[data-synth]").synth.presets.filter((x) => x.p.groove === "arp" && !x.p.up).slice(0, 2).map((x) => x.id));
    await page.evaluate((id) => document.querySelector("[data-synth]").synth.preset(id, false), a);
    await page.click("#rs-hold"); await page.click("#rs-octUp"); await told();
    const [high] = await press('[data-chord="1"]');
    await page.evaluate((id) => document.querySelector("[data-synth]").synth.preset(id, false), b);
    t = await told(); l = await look();
    const ons = (list) => list.filter((m) => m.t === "on"), low = ons(t), lit = await page.getAttribute('[data-chord="1"]', "aria-pressed");
    check(`Fm7 held at +1 on ${a} (${ons(high).map((m) => m.midi).join(" ")}), then ${b}: the switch at 0 and the chord an octave down (${low.map((m) => m.midi).join(" ")}), its button still lit`,
      l.shift === 0 && low.length === 4 && low.every((m, i) => m.midi === ons(high)[i].midi - 12) && lit === "true" && t.findIndex((m) => m.t === "alloff") < t.indexOf(low[0]), JSON.stringify({ high, low, lit }));
    await page.click('[data-chord="1"]');
    t = await told();
    check("and its button ends it", (await page.evaluate(() => document.querySelector("[data-synth]").synth.state.held.size)) === 0 && t.some((m) => m.t === "alloff"), JSON.stringify(t));
    await page.click("#rs-hold"); await told();
  }
  check("no script error", errors.length === 0, errors.join(" | "));
  await close();

  // a window reopened over a project saved with the switch at −2
  const again = await open(`${server.url}plugin/ui/index.html`, { width: 988, height: 681, init });
  await again.page.evaluate((p) => window.__say({ t: "state", p: { ...p, shift: -2 }, preset: "pluck", prog: [1, 6, 3, 7], held: [], hold: false, playing: false }), pluck);
  await again.page.evaluate(() => window.__told.splice(0));
  const back = await again.page.evaluate(lookOf);
  const k = await again.page.locator('[data-key="0"]').first().boundingBox();
  await again.page.mouse.move(k.x + k.width / 2, k.y + k.height - 6); await again.page.mouse.down();
  const sent = await again.page.evaluate(() => window.__told.splice(0)); await again.page.mouse.up();
  check("a reopened window shows the saved switch: the keys from C2, and the first key is a C2 for the plugin", back.shift === -2 && back.label === "C2" && sent.length === 1 && sent[0].midi === 36 && again.errors.length === 0, JSON.stringify({ back, sent, errors: again.errors }));
  await again.close();
}
{
  // the web page: what its face hands the sound, read on its way there; its MIDI keyboard a stand-in
  const init = () => {
    window.__sent = [];
    const input = { onmidimessage: null };
    window.__midi = (...msgs) => { for (const data of msgs) input.onmidimessage?.({ data }); };
    navigator.requestMIDIAccess = async () => ({ inputs: new Map([["test", input]]), onstatechange: null });
    const Real = window.AudioWorkletNode;
    window.AudioWorkletNode = class extends Real {
      constructor(ctx, name, o) {
        if (ctx instanceof OfflineAudioContext) { if (name === "riemann-synth") window.__play = o.processorOptions.events.filter((m) => m.t === "on").map((m) => [m.at, m.f]); }
        else window.__ctx = ctx;
        super(ctx, name, o);
        const post = this.port.postMessage.bind(this.port);
        this.port.postMessage = (m, ...r) => { if (m?.t) window.__sent.push({ ...m }); return post(m, ...r); };
      }
    };
  };
  const { page, errors, close } = await open(`${server.url}web/index.html`, { init });
  const TK = 60 / 124 / 4 / 3, midiOf = (f) => Math.round(69 + 12 * Math.log2(f / 440));
  const look = () => page.evaluate(lookOf);
  const mark = () => page.evaluate(() => window.__sent.length);
  const sentSince = (i) => page.evaluate((i) => window.__sent.slice(i), i);
  /** Play's notes in the page's render of a bar or two, as [step, midi]: the preset as written, whatever the switch */
  const rendered = (groove) => page.evaluate(async (groove) => { await document.querySelector("[data-synth]").synth.render({ preset: "pluck", set: { groove }, bars: 2, seconds: 0.01, room: false }); return window.__play; }, groove)
    .then((evs) => evs.map(([at, f]) => [Math.round((at - 0.05) / TK), midiOf(f)]));
  /** notes as [step, midi], their steps counted from the first note, which is Play's first in `want` */
  const steps = (notes, want) => notes.map(([at, f]) => [want[0][0] + Math.round((at - notes[0][0]) / TK), midiOf(f)]);
  const same = (a, b) => JSON.stringify([...a].sort((x, y) => x[0] - y[0] || x[1] - y[1])) === JSON.stringify([...b].sort((x, y) => x[0] - y[0] || x[1] - y[1]));
  const playNotes = (msgs) => msgs.filter((m) => m.t === "on" && /^[pa]/.test(m.id)).map((m) => [m.at, m.f]);
  await page.evaluate(() => document.querySelector("[data-synth]").synth.boot());
  await page.click("#rs-octUp");
  let l = await look();
  check("the web page: + moves the keys to C5 and the status line says what moved", l.shift === 1 && l.label === "C5" && l.status === OCT.up1, JSON.stringify(l));
  await page.evaluate(() => document.querySelector("[data-synth]").synth.preset("pluck", false));
  l = await look();
  check("a preset picked puts the switch back, the keys from C4", l.shift === 0 && l.label === "C4", JSON.stringify(l));
  await page.click("#rs-octUp");

  // Play started at +1, every groove: the notes and steps of the preset's Play as written, each an octave up
  for (const groove of ["held", "stabs", "pulse", "arp", "one"]) {
    const want = await rendered(groove);
    await page.click(`[data-groove="${groove}"]`);
    const i = await mark();
    await page.click("#rs-play", { force: true }); await page.waitForTimeout(1300);
    const got = playNotes(await sentSince(i));
    await page.click("#rs-play", { force: true }); await page.waitForTimeout(150);
    const live = got.length ? steps(got, want) : [], last = Math.max(...live.map((x) => x[0]));
    const up = want.filter(([n]) => n <= last).map(([n, m]) => [n, m + 12]);
    check(`Play on ${groove} at +1: ${live.length} notes, each an octave above Play as written at the same step`, live.length > 0 && same(live, up), JSON.stringify({ live: live.slice(0, 12), up: up.slice(0, 12) }));
  }
  // another preset while Play runs an octave up: from there on Play is the new preset's, as written
  {
    const next = await page.evaluate(() => { const y = document.querySelector("[data-synth]").synth; return y.presets.find((x) => x.p.groove === "arp" && !x.p.up && x.id !== y.state.last).id; });
    await page.click('[data-groove="arp"]');
    await page.click("#rs-play", { force: true }); await page.waitForTimeout(700);
    const i = await mark();
    await page.evaluate((id) => document.querySelector("[data-synth]").synth.preset(id), next);
    await page.waitForTimeout(1300);
    const got = playNotes(await sentSince(i));
    await page.click("#rs-play", { force: true }); await page.waitForTimeout(150);
    const want = await page.evaluate(async (id) => { await document.querySelector("[data-synth]").synth.render({ preset: id, bars: 2, seconds: 0.01, room: false }); return window.__play; }, next).then((notes) => notes.map(([at, f]) => [Math.round((at - notes[0][0]) / TK), midiOf(f)]));
    const from = got.map(([at]) => at).findIndex((at, j, a) => j > 0 && at < a[j - 1]);      // what the old one lined up again is flushed; the new one starts over
    const live = steps(got.slice(Math.max(0, from)), want), last = Math.max(...live.map((x) => x[0]));
    check(`Play an octave up on an arp, then ${next}: its own arp from the start, where it is written (${live.length} notes)`, live.length > 3 && same(live, want.filter(([n]) => n <= last)) && (await look()).shift === 0, JSON.stringify({ from, live: live.slice(0, 12), want: want.slice(0, 12) }));
    await page.evaluate(() => document.querySelector("[data-synth]").synth.preset("pluck", false));
    await page.click("#rs-octUp");
  }
  // the switch moved while Play runs: what it had lined up and holds is let go, and from that moment on every step
  // sounds an octave higher, the arp carrying on where it was in its pattern
  for (const groove of ["stabs", "arp"]) {
    const want = await rendered(groove);
    await page.click(`[data-groove="${groove}"]`);
    const i = await mark();
    await page.click("#rs-play", { force: true }); await page.waitForTimeout(900);
    const at = await page.evaluate(() => { const t = window.__ctx.currentTime, k = window.__sent.length; document.querySelector("#rs-octUp").click(); return { t, k }; });
    await page.waitForTimeout(1300);
    const msgs = await sentSince(i), cut = at.k - i;
    await page.click("#rs-play", { force: true }); await page.waitForTimeout(150);
    const before = playNotes(msgs.slice(0, cut)), heard = [...before.filter(([a]) => a <= at.t), ...playNotes(msgs.slice(cut))];
    const live = steps(heard, want), last = Math.max(...live.map((x) => x[0])), first = before[0][0];
    const expect = want.filter(([n]) => n <= last).map(([n, m]) => [n, m + 12 * (first + (n - want[0][0]) * TK > at.t ? 2 : 1)]);
    const after = msgs.slice(cut).map((m) => m.t);
    check(`Play on ${groove}, + pressed while it plays: let go (${after.slice(0, 2).join(", ")}), then every step from that moment on two octaves up, before it one (${live.length} notes)`, after[0] === "alloff" && after[1] === "flush" && same(live, expect), JSON.stringify({ live: live.slice(0, 16), expect: expect.slice(0, 16) }));
    await page.click("#rs-octDn"); await page.waitForTimeout(100);
  }
  // the chord buttons and the keys at +1 (Stabs, Pluck)
  {
    await page.click('[data-groove="stabs"]');
    const want = (await rendered("stabs")).filter(([n]) => n < 48).map(([, m]) => m + 12);
    const b = await page.locator('[data-chord="1"]').first().boundingBox();
    const i = await mark();
    await page.mouse.move(b.x + b.width / 2, b.y + b.height / 2); await page.mouse.down(); await page.waitForTimeout(300); await page.mouse.up(); await page.waitForTimeout(200);
    const heard = (await sentSince(i)).filter((m) => m.t === "on").map((m) => midiOf(m.f));
    check(`Fm7's button at +1 sounds Play's Fm7 an octave up (${[...new Set(want)].sort((x, y) => x - y).join(" ")})`, heard.length > 0 && [...new Set(heard)].sort((x, y) => x - y).join(" ") === [...new Set(want)].sort((x, y) => x - y).join(" "), JSON.stringify({ heard, want }));
    await page.click('[data-groove="held"]');
    const k = await page.locator('[data-key="0"]').first().boundingBox(), j = await mark();
    await page.mouse.move(k.x + k.width / 2, k.y + k.height - 6); await page.mouse.down(); await page.waitForTimeout(80); await page.mouse.up(); await page.waitForTimeout(80);
    const keyed = (await sentSince(j)).filter((m) => m.id === "k72");
    check("and its first key plays C5, and lets it go", keyed.length === 2 && keyed[0].t === "on" && midiOf(keyed[0].f) === 72 && keyed[1].t === "off", JSON.stringify(keyed));
  }
  // MIDI: a note moves with the switch and its note-off ends it; past MIDI's range it is not played; held when the switch moves, it is let go
  {
    await page.click("#rs-midi", { force: true }); await page.waitForTimeout(100);
    let i = await mark();
    await page.evaluate(() => window.__midi([0x90, 60, 100]));
    await page.evaluate(() => window.__midi([0x80, 60, 0]));
    let m = await sentSince(i);
    check("MIDI at +1: C4 sounds C5, and its note-off ends it", m.length === 2 && m[0].t === "on" && m[0].id === "m60" && midiOf(m[0].f) === 72 && m[1].t === "off" && m[1].id === "m60", JSON.stringify(m));
    await page.click("#rs-octUp"); i = await mark();
    await page.evaluate(() => window.__midi([0x90, 103, 100], [0x90, 104, 100], [0x90, 120, 100]));
    await page.evaluate(() => window.__midi([0x80, 103, 0], [0x80, 104, 0], [0x80, 120, 0]));
    m = await sentSince(i);
    check("MIDI at +2: G7 sounds G9; A♭7 and C9, past MIDI's top, are not played", m.length === 2 && m[0].t === "on" && midiOf(m[0].f) === 127 && m[1].t === "off" && m[1].id === "m103", JSON.stringify(m));
    i = await mark();
    await page.evaluate(() => window.__midi([0x90, 60, 100]));
    await page.click("#rs-octDn");
    await page.evaluate(() => window.__midi([0x80, 60, 0]));
    m = await sentSince(i);
    check("a MIDI note held when − is pressed is let go then, and its note-off later finds nothing", m.map((x) => x.t).join(" ") === "on alloff flush" && (await page.evaluate(() => document.querySelector("[data-synth]").synth.state.held.size)) === 0, JSON.stringify(m));
  }
  // the ends
  {
    await page.click("#rs-octUp");
    let i = await mark(); const was = await look();
    await page.click("#rs-octUp"); await page.click("#rs-octUp");
    let l = await look();
    check("at +2 the + button does nothing more", was.shift === 2 && l.shift === 2 && l.label === "C6" && l.status === was.status && (await sentSince(i)).length === 0, JSON.stringify({ was, l }));
    for (let n = 0; n < 5; n++) await page.click("#rs-octDn");
    i = await mark();
    await page.click("#rs-octDn");
    l = await look();
    check("at -3 the − button does nothing more", l.shift === -3 && l.label === "C1" && l.status === OCT.down3 && (await sentSince(i)).length === 0, JSON.stringify(l));
    for (let n = 0; n < 3; n++) await page.click("#rs-octUp");
    check("back at no switch, the status line says so", (await look()).status === OCT.home);
  }
  check("no script error", errors.length === 0, errors.join(" | "));
  await close();
}

// ---------- Mika in time (2 Dec) ----------
// He nods on every note (a chord is one) and hops his hat when a prime arrives inside the note on screen. Both must land
// on the frame nearest the moment he follows: a nod on when the note is heard, a hop on when its prime arrives in the
// sound. A probe records the first animation frame each of his moves is in effect. (Before 2 Dec: on the web page 30 ms
// early, the output's latency left out; in the plugin's window 10 to 20 ms late and as much again either way.)
const PROBE = `(() => {
  const T = (window.__T = { notes: [], moves: [], frames: [] });
  const seen = new WeakSet(), raf = window.requestAnimationFrame.bind(window);
  window.requestAnimationFrame = (cb) => raf((ts) => {
    if (T.frames[T.frames.length - 1]?.ts !== ts) T.frames.push({ ts, ran: performance.now() });
    cb(ts);
    const mika = document.querySelector("#rs-mika"); if (!mika) return;
    for (const a of mika.getAnimations({ subtree: true })) {
      if (seen.has(a) || !(a.startTime === null || a.startTime <= ts + 0.01)) continue;
      seen.add(a);
      const kind = a.effect.target !== mika ? "hop" : a.effect.getKeyframes().some((k) => String(k.transform).includes("rotate")) ? "tip" : "nod", last = T.moves[T.moves.length - 1];
      if (!(last && last.kind === kind && last.ts === ts)) T.moves.push({ kind, ts });
    }
  });
  // the page's notes, when the browser says they reach the speaker (the render quantum they start in)
  const Real = window.AudioWorkletNode;
  if (Real) window.AudioWorkletNode = class extends Real {
    constructor(ctx, ...a) {
      super(ctx, ...a);
      const post = this.port.postMessage.bind(this.port);
      this.port.postMessage = (m, ...r) => {
        if (m?.t === "on" && ctx instanceof AudioContext) {
          const q = 128 / ctx.sampleRate, at = Math.ceil(Math.max(m.at ?? 0, ctx.currentTime) / q - 1e-9) * q, o = ctx.getOutputTimestamp();
          T.notes.push({ f: m.f, at: o.performanceTime + (at - o.contextTime) * 1000, told: performance.now() });
        }
        return post(m, ...r);
      };
    }
  };
})()`;
/** How far each nod and hop is from its moment, in ms: notes [{ f, at, told }] (when it is heard, when the face learned of
 *  it), the browser's own frames [{ ts, ran }], the preset's Height, Follow and Phase. On a busy machine the browser drops
 *  frames, and nobody can move on one that never came: what the frame a move could be on was itself late, in this same
 *  run, is taken off (nothing, while the frames come every 60th of a second), and a moment without a frame until the
 *  face gives it up (a nod after 0.2 s, a hop after 0.1) is not asked for. */
function inTime(notes, moves, frames, { height, follow, phase }, from, to) {
  const groups = [], HALF = 1000 / 60 / 2;
  for (const n of [...notes].sort((a, b) => a.at - b.at)) { const g = groups[groups.length - 1]; if (g && n.at <= g.at + 20) { g.f = Math.max(g.f, n.f); g.told = Math.max(g.told, n.told); } else groups.push({ at: n.at, f: n.f, told: n.told }); }
  const due = { nod: [], hop: [] };
  let last = -1e9;
  groups.forEach((g, i) => {
    if (g.at - last >= 140) { due.nod.push({ at: g.at, told: g.told }); last = g.at; }
    const next = groups[i + 1]?.at ?? Infinity, H = follow > 0.5 ? Math.min(Math.max((height * g.f) / 440, 14.134725), 5900) : height;
    if (phase >= 0.85) for (const p of [2, 3, 5, 7]) { const t = (H * Math.log(p)) / (2 * Math.PI * g.f); if (t < 4 && g.at + t * 1000 < next) due.hop.push({ at: g.at + t * 1000, told: g.told }); }
  });
  const out = {};
  for (const [kind, patience] of [["nod", 200], ["hop", 100]]) {
    const m = moves.filter((x) => x.kind === kind && x.ts > from && x.ts < to + 100).map((x) => x.ts), off = [], late = [];
    let missed = 0;
    for (const { at, told } of due[kind]) {
      if (at <= from + 50 || at >= to - 100) continue;
      const first = frames.find((f) => f.ts >= at - HALF && f.ran >= told); if (!first || first.ran > at + patience - 10) { missed++; continue; }
      const e = m.reduce((b, y) => (Math.abs(y - at) < Math.abs(b) ? y - at : b), 1e9), near = Math.min(...frames.map((f) => Math.abs(f.ts - at)));
      const own = Math.max(0, (e > 0 ? first.ts - at : near) - HALF);
      late.push(own); off.push(Math.sign(e) * Math.max(0, Math.abs(e) - own));
    }
    out[kind] = { due: off.length, missed, made: m.filter((y) => y > from + 50 && y < to - 100).length, mean: off.length ? off.reduce((a, b) => a + b, 0) / off.length : 0, worst: off.reduce((a, b) => (Math.abs(b) > Math.abs(a) ? b : a), 0), within: off.length ? off.filter((e) => Math.abs(e) <= 15).length / off.length : 0, frames: [late.filter((x) => x > 1).length, Math.max(0, ...late)] };
  }
  return out;
}
// on average within 8 ms, nine in ten within 15, none beyond 40
const fine = (r) => Object.values(r).every((k) => Math.abs(k.mean) <= 8 && k.within >= 0.9 && Math.abs(k.worst) <= 40 && k.made >= k.due - 1 && k.made <= k.due + k.missed + 1);
const say = (r) => Object.entries(r).map(([k, v]) => `${k}s ${v.made} of ${v.due}, ${v.mean.toFixed(1)} ms on average, ${Math.round(v.within * 100)}% within 15, at worst ${v.worst.toFixed(1)}${v.frames[0] || v.missed ? `; the browser's own frame late ${v.frames[0]} times, by up to ${v.frames[1].toFixed(0)} ms, and missing ${v.missed} times` : ""}`).join("; ");
{
  // the web page: Play on Pluck (stabs), notes against when the browser says they are heard
  const { page, errors, close } = await open(`${server.url}web/index.html`, { init: PROBE });
  await page.evaluate(() => document.querySelector("[data-synth]").synth.boot());
  const set = await page.evaluate(() => { const y = document.querySelector("[data-synth]").synth; y.preset("pluck", false); return { height: y.params.height, follow: y.params.follow, phase: y.params.phase }; });
  const from = await page.evaluate(() => performance.now());
  await page.click("#rs-play", { force: true });
  await page.waitForTimeout(8000);
  const T = await page.evaluate(() => ({ ...window.__T, to: performance.now() }));
  const r = inTime(T.notes, T.moves, T.frames, set, from, T.to - 300);
  check(`the web page: Mika nods on the notes and hops on the primes as they are heard (${say(r)})`, fine(r) && r.nod.due >= 15 && r.hop.due >= 30, JSON.stringify(r));
  check("no script error", errors.length === 0, errors.join(" | "));
  await close();
}
{
  // the plugin's window: a stand-in plays C5 and E flat 5 on every quarter at 124; its sound card takes buffers of 2048,
  // so each note is made 43 ms before it is heard; it tells the face 120 times a second, and each message is held up
  // 0 to 15 ms on its way (the face must take that off by the plugin's clock, which here is the page's)
  const init = () => {
    const listeners = [];
    window.__say = (m) => { for (const f of listeners) f(m); };
    window.__JUCE__ = { backend: { emitEvent() {}, addEventListener: (id, f) => { listeners.push(f); return [id, listeners.length]; }, removeEventListener() {} } };
  };
  const { page, errors, close } = await open(`${server.url}plugin/ui/index.html`, { width: 988, height: 681, init });
  await page.addScriptTag({ content: PROBE });
  const set = await page.evaluate(() => {
    const y = document.querySelector("[data-synth]").synth, pr = y.presets.find((x) => x.id === "pluck"), p = pr.p;
    window.__say({ t: "state", p: { height: p.height, phase: p.phase, width: p.width, shape: p.shape, bright: p.bright, attack: p.attack, decay: p.decay, release: p.release, voices: p.voices, late: p.late, follow: p.follow, reverb: p.reverb, size: p.size, echo: p.echo, etime: p.etime, groove: p.groove, order: p.arp.order, rhythm: p.arp.rhythm, rate: p.arp.rate, oct: p.arp.oct, up: p.up }, preset: "pluck", prog: [1, 6, 3, 7], held: [], hold: false, playing: true });
    return { height: y.params.height, follow: y.params.follow, phase: y.params.phase };
  });
  const T = await page.evaluate(() => new Promise((done) => {
    const start = performance.now() + 300, beat = 60000 / 124, ahead = 2048 / 48, notes = [], made = [];
    let k = 0, rnd = 7;
    const random = () => ((rnd = (Math.imul(rnd, 1664525) + 1013904223) >>> 0) / 4294967296);
    const sound = setInterval(() => { while (start + k * beat <= performance.now() + ahead) { const at = start + k * beat, m = k % 2 ? 75 : 72, note = { f: 440 * 2 ** ((m - 69) / 12), at, told: Infinity }; made.push([m, at, note]); notes.push(note); k++; } }, 5);
    // between the notes it tells where the song is, twice a second (Editor.cpp, timerCallback); those come straight, so the
    // face knows what the two clocks are apart also where a busy machine holds up every other message
    const song = setInterval(() => window.__say({ t: "now", hits: [], notes: 1, playing: true, tick: 0, wheel: -1, sent: performance.now() }), 480);
    const tell = setInterval(() => {
      if (!made.length) return;
      const sent = performance.now(), told = made.splice(0), hits = told.map(([m, at]) => [m, (at - sent) / 1000, 0.15]);
      setTimeout(() => { for (const [, , note] of told) note.told = performance.now(); window.__say({ t: "now", hits, notes: 1, playing: true, tick: 0, wheel: -1, sent }); }, random() * 15);
    }, 1000 / 120);
    setTimeout(() => { for (const t of [sound, song, tell]) clearInterval(t); done({ notes, moves: window.__T.moves, frames: window.__T.frames, from: start - 100, to: performance.now() - 300 }); }, 8000);
  }));
  const r = inTime(T.notes, T.moves, T.frames, set, T.from, T.to);
  check(`the plugin's window: Mika nods on the plugin's notes and hops on their primes as they are heard (${say(r)})`, fine(r) && r.nod.due > 10 && r.hop.due > 10, JSON.stringify(r));
  // reduced motion keeps him still
  await page.emulateMedia({ reducedMotion: "reduce" }); await page.waitForTimeout(400);       // a nod or hop begun before ends first
  await page.evaluate(() => { window.__T.moves.length = 0; const t = performance.now(); window.__say({ t: "now", hits: [[72, 0.02, 0.2], [75, 0.3, 0.2]], notes: 1, playing: true, tick: 0, wheel: 3000, sent: t }); });
  await page.waitForTimeout(900);
  check("with reduced motion he keeps still", await page.evaluate(() => window.__T.moves.length === 0 && document.querySelector("#rs-mika").getAnimations({ subtree: true }).length === 0));
  check("no script error", errors.length === 0, errors.join(" | "));
  await close();
}

// ---------- on an iPad or iPhone: the face laid out in whatever room a host gives it (riemann-synth.js, fitIOS) ----------
// The plugin puts data-ios on <html> (plugin/src/Editor.cpp, page); the page here gets the very edits that function makes.
// Every room below: the face whole inside it, nothing scrolling, nothing on top of something else, no word cut (with
// the longest preset name, chords and settings there are), every control there behind at most a tab and a finger's size:
// 40 points, measured as the room around its middle where a touch lands on it. The keys are the exception: a white key
// is at least 34 points wide (30 in the two lowest arrangements, where − and + stand left and right of the keys; 27 in
// a room 320 wide), a black one 20 (17). No letter is under 9.5 points, the screen's included, and nothing is asked
// of brumm.club.
{
  const { missed } = await iosPage();
  check("the edits the plugin makes to its page on an iPad or iPhone each find their place in plugin/ui/index.html", missed.length === 0, missed.join(" | "));
}
/** what is wrong with the face as it stands: { out, over, lost, small, tiny, cut } (names), and what is there */
const look = () => {
  const root = document.querySelector("[data-synth]"), s = +getComputedStyle(root).getPropertyValue("--scale") || 1, form = root.dataset.form;
  const box = root.parentElement.getBoundingClientRect(), bad = { out: [], over: [], lost: [], small: [], tiny: [], cut: [] }, there = [];
  const name = (el) => el.id?.replace("rs-", "") || el.closest("[data-k]")?.dataset.k || el.dataset.tab || el.dataset.groove || (el.dataset.key !== undefined ? `key${el.dataset.key}` : "") || (el.dataset.chord ? `chord${el.dataset.chord}` : "") || el.dataset.pick || `${el.tagName.toLowerCase()}.${String(el.className.baseVal ?? el.className).split(" ")[0]}`;
  const seen = (el) => { if (!el.getClientRects().length) return false; for (let e = el; e && e !== root.parentElement; e = e.parentElement) { const c = getComputedStyle(e); if (c.visibility === "hidden" || +c.opacity === 0) return false; } return true; };
  const all = [...root.querySelectorAll("*")].filter(seen);
  if (document.scrollingElement.scrollWidth > innerWidth || document.scrollingElement.scrollHeight > innerHeight || scrollX || scrollY) bad.out.push("the page scrolls");
  for (const el of all) {
    if (el.closest(".explain") && !el.matches(".explain")) continue;      // the ? panel scrolls in its own box
    if (el.closest(".sheet > div") && !el.matches(".sheet > div")) continue;      // as does the list of presets
    if (el.closest(".says > div") && !el.matches(".says > div")) continue;
    const r = el.getBoundingClientRect();
    if (r.width && r.height && (r.left < box.left - 0.6 || r.top < box.top - 0.6 || r.right > box.right + 0.6 || r.bottom > box.bottom + 0.6)) bad.out.push(name(el));
  }
  // what a finger must hit: the room around its middle where a touch lands on it, in points
  const at = (x, y) => { const t = document.elementFromPoint(x, y); return t; };
  const hit = (el, fy = 0.5) => {
    const r = el.getBoundingClientRect(), cx = r.left + r.width / 2, cy = r.top + r.height * fy, is = (x, y) => { const t = at(x, y); return !!t && (t === el || el.contains(t)); };
    if (!is(cx, cy)) return null;
    let l = cx, rt = cx, t = cy, b = cy;
    while (l > 0 && is(l - 1, cy)) l--; while (rt < innerWidth && is(rt + 1, cy)) rt++; while (t > 0 && is(cx, t - 1)) t--; while (b < innerHeight && is(cx, b + 1)) b++;
    return { w: rt - l + 1, h: b - t + 1 };
  };
  const list = !root.querySelector(".sheet").hidden, open = list || !!root.querySelector(".says");
  const inList = (el) => { const b = el.closest(".sheet > div"); if (!b || b === el) return true; const r = el.getBoundingClientRect(), q = b.getBoundingClientRect(); return r.top >= q.top - 1 && r.bottom <= q.bottom + 1; };
  const keys = { white: 1e9, black: 1e9, high: 1e9 };
  for (const el of all.filter((e) => e.matches("button, .dial, canvas"))) {
    if (list ? !el.closest(".sheet") || !inList(el) : open && !el.closest(".says")) continue;      // under the list or the bubble (whose tail lies on Mika's edge), or further down the list
    const n = name(el), white = el.matches(".wk"), h = hit(el, white ? 0.8 : el.matches(".bk") ? 0.4 : 0.5);
    if (!h) { bad.lost.push(n); continue; }
    there.push(n);
    if (el.matches("canvas")) continue;
    if (white) { keys.white = Math.min(keys.white, h.w); keys.high = Math.min(keys.high, el.getBoundingClientRect().height); continue; }
    if (el.matches(".bk")) { keys.black = Math.min(keys.black, h.w); continue; }
    if (Math.min(h.w, h.h) < 39.5) bad.small.push(`${n} ${h.w.toFixed(0)}x${h.h.toFixed(0)}`);
  }
  if (keys.white < 1e9 && (keys.white < (innerWidth < 360 ? 27 : "compact" in root.dataset && !("oct" in root.dataset) ? 30 : 34) || keys.black < (innerWidth < 360 ? 17 : 20) || keys.high < 40)) bad.small.push(`keys ${keys.white.toFixed(0)} wide, black ${keys.black.toFixed(0)}, ${keys.high.toFixed(0)} high`);
  // nothing lies on something else
  const parts = all.filter((e) => e.matches("button, .dial, canvas, .status, .plate, .kname, .kval, .ksub, .mika img, .pair > span, h3") && !e.closest(".sheet, .says") && !(open && !e.closest(".mika")));
  const rects = parts.map((e) => [e, e.getBoundingClientRect()]);
  for (let i = 0; i < rects.length; i++) for (let j = i + 1; j < rects.length; j++) {
    const [a, x] = rects[i], [b, y] = rects[j];
    if (a.contains(b) || b.contains(a) || (a.dataset.key !== undefined && b.dataset.key !== undefined) || (a.closest(".mika") && b.closest(".mika")) || (a.closest(".knob, .zk") && a.closest(".knob, .zk") === b.closest(".knob, .zk") && !a.matches(".dial") && !b.matches(".dial"))) continue;
    if (Math.min(x.right, y.right) - Math.max(x.left, y.left) > 1 && Math.min(x.bottom, y.bottom) - Math.max(x.top, y.top) > 1) bad.over.push(`${name(a)}/${name(b)}`);
  }
  // letters
  let least = 1e9;
  for (const el of all) {
    if (![...el.childNodes].some((n) => n.nodeType === 3 && n.textContent.trim())) continue;
    const px = parseFloat(getComputedStyle(el).fontSize) * s; least = Math.min(least, px);
    if (px < 9.5) bad.tiny.push(`${name(el)} ${px.toFixed(1)}`);
  }
  for (const el of all.filter((e) => e.matches(".chord, .tabs button, .pname b, .play, .chip, .seg button, .lbtn, .tog, .plate, .sheet li button")))
    if (!el.matches(".play.invite") && (el.scrollWidth > el.clientWidth + 1 || (el.matches(".pname b") && el.scrollHeight > el.clientHeight + 1))) bad.cut.push(name(el));      // (Play calling has a ring around it)
  const cv = root.querySelector("canvas");
  return { bad, there, form, s, least, keys, drawn: (window.__letters ?? 1e9) * s, screen: seen(cv) ? [cv.clientWidth, cv.clientHeight] : null, tab: root.dataset.tab, flags: Object.keys(root.dataset).filter((k) => !["synth", "form", "tab"].includes(k)).map((k) => `${k}${root.dataset[k] ? `=${root.dataset[k]}` : ""}`).join(" ") };
};
const EVERY = ["play", "prev", "pname", "next", "hold", "change", "octDn", "octUp", "zeros", "aOrder", "aRhythm", "aRate", "aOct", "hey", "scr", "held", "stabs", "pulse", "arp", "one", "chord1", "chord6", "chord3", "chord7",
  ...[0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12].map((k) => `key${k}`), "height", "shape", "bright", "phase", "attack", "decay", "release", "width", "reverb", "size", "echo", "etime"];
/** the smallest letters the screen is drawn with are noted (the face's own pixels) */
const LETTERS = `{ const d = Object.getOwnPropertyDescriptor(CanvasRenderingContext2D.prototype, "font"); Object.defineProperty(CanvasRenderingContext2D.prototype, "font", { get() { return d.get.call(this); }, set(v) { const px = parseFloat(/([\\d.]+)px/.exec(v)?.[1]); if (px) window.__letters = Math.min(window.__letters ?? 1e9, px); d.set.call(this, v); } }); }`;
const ios = (o = {}) => plugin({ ios: true, touch: true, extra: LETTERS, ...o });
/** fingers on the glass: several at once, each with its own number */
const hands = async (page) => {
  // each call names the one finger that changes (as Puppeteer's touch handles do); the others stay as they are
  const cdp = await page.context().newCDPSession(page);
  const send = (type, id, p) => cdp.send("Input.dispatchTouchEvent", { type, touchPoints: [{ id, x: p.x, y: p.y }] }), at = new Map();
  const mid = async (sel, fy = 0.5) => { const b = await page.locator(sel).first().boundingBox(); return { x: b.x + b.width / 2, y: b.y + b.height * fy }; };
  const down = async (id, p) => { at.set(id, p); await send("touchStart", id, p); }, move = async (id, p) => { at.set(id, p); await send("touchMove", id, p); }, up = async (id) => { const p = at.get(id); at.delete(id); await send("touchEnd", id, p); };
  return { mid, down, move, up, tap: async (sel, fy) => { await down(9, await mid(sel, fy)); await up(9); } };
};
/** the face looked at in every tab it has; what is wrong, and every control that was there in one of them */
const walk = async (page) => {
  const wrong = [], there = new Set(); let first = null;
  const tabs = await page.evaluate(() => [...document.querySelectorAll("[data-synth] .tabs [data-tab]")].filter((b) => b.getClientRects().length).map((b) => b.dataset.tab));
  for (const tab of tabs.length ? tabs : [""]) {
    if (tab) await page.tap(`.tabs [data-tab="${tab}"]`);
    await page.waitForTimeout(60);
    const l = await page.evaluate(look); first ??= l;
    for (const [k, v] of Object.entries(l.bad)) if (v.length) wrong.push(`${tab || "face"}: ${k} ${[...new Set(v)].slice(0, 6).join(", ")}`);
    if (tab && l.tab !== tab) wrong.push(`${tab}: the tab did not come`);
    for (const n of l.there) there.add(n);
  }
  if (tabs.length) await page.tap(`.tabs [data-tab="${first.tab}"]`);
  return { wrong, there, first, tabs };
};
const IOS_ROOMS = [
  // [what, width, height, the arrangement]
  ["an iPad's whole screen, on its side", 1180, 820, "full"], ["an iPad's whole screen, upright", 820, 1180, "full"], ["a 13-inch iPad upright", 1024, 1366, "full"], ["a 13-inch iPad on its side", 1366, 1024, "full"], ["an older iPad on its side", 1024, 768, "full"], ["an iPad mini upright", 744, 1133, "full"],
  ["two thirds of an iPad in Split View", 795, 820, "full"], ["half an iPad in Split View", 590, 820, "stack"], ["half an iPad upright", 507, 1024, "stack"], ["Slide Over", 375, 1024, "stack"], ["a narrow Slide Over", 320, 1024, "stack"], ["half an iPad, lower", 590, 760, "phone"],
  ["a strip along an iPad's bottom, 300 high", 1024, 300, "strip"], ["a strip, 350 high", 1100, 350, "strip"], ["a strip, 400 high", 1180, 400, "strip"], ["a low iPad window", 1180, 500, "strip"], ["a lower half of an iPad", 1180, 600, "wide"], ["an older iPad's lower part", 1024, 600, "wide"],
  ["an iPhone upright, 600 high", 390, 600, "phone"], ["an iPhone upright, 680 high", 390, 680, "phone"], ["an iPhone upright, 760 high", 390, 760, "phone"], ["a small iPhone upright", 375, 600, "phone"], ["a large iPhone, the app of its own", 430, 839, "phone"], ["Slide Over, lower", 375, 900, "stack"], ["an iPhone upright, 480 high", 390, 480, "phone"],
  ["an iPhone on its side, 260 high", 750, 260, "strip"], ["an iPhone on its side, 340 high", 800, 340, "strip"], ["an iPhone on its side, 390 high", 850, 390, "strip"], ["a small iPhone on its side", 667, 375, "mini"],
  ["a phone's strip, 250 high", 390, 250, "mini"], ["a small phone's strip", 375, 250, "mini"], ["a phone's strip, 400 high", 390, 400, "mini"],
];
for (const [what, width, height, form] of IOS_ROOMS) {
  const { page, errors, close, told, say, asked, away } = await ios({ width, height, state: { news: { ask: true, text: JSON.stringify({ latest: { version: "9.9.9", say: "New.", url: "https://brumm.club/plugin" } }), gone: [] } } }), at = `${what} (${width} by ${height})`;
  await page.evaluate(() => document.fonts.ready); await page.waitForTimeout(250);
  // the longest words there are: a long preset's name, three long chords, the arp's longest settings, Play waiting
  await page.evaluate(() => document.querySelector("[data-synth]").synth.preset("primes", false));
  await say({ t: "params", p: { groove: "arp", order: "converge", rhythm: "straight", rate: "1/16T", oct: 3 } });
  await say({ t: "now", hits: [], notes: 0, playing: true, waits: true, tick: 0, wheel: -1 });
  await told();
  const w = await walk(page), f = w.first;
  check(`${at}: the ${form} arrangement, ${f.s.toFixed(2)} times as drawn${f.flags ? ` (${f.flags})` : ""}; whole in its room in every tab, nothing scrolls, nothing lies on something else, no word cut, every control a finger's size, no letter under 9.5 points (the least ${Math.min(f.least, f.drawn).toFixed(1)})`,
    f.form === form && w.wrong.length === 0 && f.drawn >= 9.5 && f.s >= 1, JSON.stringify({ form: f.form, s: f.s, wrong: w.wrong, drawn: f.drawn }));
  const missing = EVERY.filter((n) => !w.there.has(n)), noWhy = form === "mini";
  check(`${at}: every control can be reached${w.tabs.length ? `, behind the tabs ${w.tabs.join(", ")}` : ", all at once"}${noWhy ? " (but the ? and the status line, which the lowest arrangement leaves out)" : ", the ? too"}; no corner to drag, no letters on the keys`,
    missing.length === 0 && w.there.has("why") === !noWhy && await page.evaluate(() => !document.querySelector(".grip") && [...document.querySelectorAll(".wk .lt")].every((e) => !e.getClientRects().length)), `missing ${missing.join(", ")}`);
  // fingers: Play, the next preset, a key, a chord, and a note that stays while another finger turns Height
  const h = await hands(page), show = async (tab) => { if (w.tabs.includes(tab)) { await h.tap(`.tabs [data-tab="${tab}"]`); await page.waitForTimeout(40); } };
  await say({ t: "now", hits: [], notes: 0, playing: false, waits: false, tick: 0, wheel: -1 }); await told();
  await h.tap("#rs-play"); const t1 = await told();
  await h.tap("#rs-next"); const t2 = await told();
  await show("groove"); await h.tap('[data-groove="held"]'); const t3 = await told();
  await show("keys");
  await h.down(1, await h.mid('[data-key="0"]', 0.8)); const t4 = await told();
  // with the note down: the screen dragged sideways moves Height (where the screen is in view), then the knob itself
  let t5 = [], dragged = true;
  if (await page.locator("#rs-scr").isVisible()) { const p = await h.mid("#rs-scr", 0.6); await h.down(2, p); for (const dx of [8, 20, 40]) await h.move(2, { x: p.x + dx, y: p.y }); await h.up(2); t5 = await told(); dragged = t5.some((m) => m.t === "set" && m.k === "height"); }
  await show("zeros");
  const k = await h.mid('.knob[data-k="height"] .dial'); await h.down(2, k); for (const dx of [-10, -25, -45]) await h.move(2, { x: k.x + dx, y: k.y }); await h.up(2);
  const t6 = await told(), still = await page.evaluate(() => [...document.querySelector("[data-synth]").synth.state.held.keys()]);
  await h.up(1); const t7 = await told();
  await show("keys"); await h.tap('[data-chord="6"]'); const t8 = await told();
  check(`${at}: by finger: Play, the next preset, a groove, a key; with the key held a second finger drags the screen and turns Height, and the note stays until its own finger lifts; a chord`,
    t1.some((m) => m.t === "play") && t2.some((m) => m.t === "preset" && m.id === "glass") && t3.some((m) => m.t === "groove" && m.groove === "held") && t4.length === 1 && t4[0].t === "on" && t4[0].id === "k60" && dragged && !t5.some((m) => m.t === "off" || m.t === "alloff")
    && t6.some((m) => m.t === "grab" && m.k === "height") && t6.some((m) => m.t === "set" && m.k === "height") && t6.some((m) => m.t === "drop") && !t6.some((m) => m.t === "off" || m.t === "alloff") && still.join() === "k60" && t7.length === 1 && t7[0].t === "off" && t7[0].id === "k60"
    && t8.filter((m) => m.t === "on").length >= 4 && t8.filter((m) => m.t === "off").length === t8.filter((m) => m.t === "on").length,
    JSON.stringify({ t1: t1.map((m) => m.t), t2: t2.slice(-1), t3: t3.map((m) => m.t), t4, t5: t5.map((m) => m.t), t6: t6.map((m) => m.t), still, t7, t8: t8.map((m) => m.t) }));
  // the list of presets, and Mika
  await page.tap("#rs-pname"); await page.waitForTimeout(60);
  const list = await page.evaluate(look);
  await page.tap('[data-pick="dark"]'); const t9 = await told();
  await page.tap("#rs-hey"); await page.waitForTimeout(60);
  const mika = await page.evaluate(look), says = await page.evaluate(() => document.querySelector(".says")?.innerText.replace(/\s+/g, " ").trim());
  await page.tap("#rs-hey");
  check(`${at}: the list of presets and what Mika says are whole in the room too, a finger's size; a preset picked from the list; inside a host he says how to write to Daniel and the version, nothing else`,
    Object.values(list.bad).every((v) => !v.length) && t9.some((m) => m.t === "preset" && m.id === "dark") && Object.values(mika.bad).every((v) => !v.length) && says === "Something broken, or something you like? Write to Daniel 0.1.1", JSON.stringify({ list: list.bad, mika: mika.bad, says }));
  check(`${at}: nothing was asked of brumm.club, though the plugin said to ask; no message popped up; no script error`, asked.length === 0 && away().length === 0 && !(await told()).some((m) => m.t === "asked") && await page.evaluate(() => !document.querySelector(".says") && !document.querySelector("#rs-hey").dataset.n) && errors.length === 0, JSON.stringify({ asked: asked.map((a) => a.url), errors }));
  await close();
}

// ---------- the device turned, and the room changed, while it runs ----------
{
  const { page, errors, close, told, say } = await ios({ width: 390, height: 680 });
  await page.evaluate(() => document.fonts.ready);
  const h = await hands(page);
  // a chord latched with Hold, Play on: both must come through every turn
  await h.tap('.tabs [data-tab="keys"]'); await h.tap("#rs-hold"); await h.tap('[data-chord="6"]'); await h.tap("#rs-play"); await told();
  const held = () => page.evaluate(() => document.querySelector("[data-synth]").synth.state.held.size);
  const n = await held(), wrong = [], forms = [];
  for (const [w, hh, form] of [[750, 260, "strip"], [390, 680, "phone"], [390, 250, "mini"], [820, 1180, "full"], [1180, 820, "full"], [1180, 350, "strip"], [590, 820, "stack"], [1180, 600, "wide"], [390, 250, "mini"], [1180, 820, "full"], [390, 680, "phone"]]) {
    await page.setViewportSize({ width: w, height: hh }); await page.waitForTimeout(150);
    const r = await walk(page); forms.push(r.first.form);
    if (r.first.form !== form) wrong.push(`${w}x${hh}: ${r.first.form}, not ${form}`);
    for (const x of r.wrong) wrong.push(`${w}x${hh}: ${x}`);
    const missing = EVERY.filter((k) => !r.there.has(k)); if (missing.length) wrong.push(`${w}x${hh}: missing ${missing.join(", ")}`);
    if ((await held()) !== n) wrong.push(`${w}x${hh}: the chord was let go`);
  }
  const t = await told();
  check(`a phone turned on its side and back, a strip, an iPad turned, Split View, and back (${forms.join(", ")}): each time the arrangement of that room, whole, with every control; the chord Hold keeps and Play stay on, and the plugin hears nothing of it`,
    wrong.length === 0 && n >= 4 && t.length === 0 && await page.evaluate(() => document.querySelector("#rs-play").getAttribute("aria-pressed") === "true" && document.querySelector("#rs-hold").getAttribute("aria-pressed") === "true"), JSON.stringify({ wrong: wrong.slice(0, 8), n, t: t.slice(0, 4) }));
  // the click of a tap is the face's own, and it takes the touch, so the browser makes none: with a key held Play answers a
  // second finger, and two quick taps are two, also right after
  await page.evaluate(() => { window.__taken = []; window.addEventListener("touchend", (e) => window.__taken.push(e.defaultPrevented)); });
  const taken = () => page.evaluate(() => window.__taken.splice(0)), kinds = async () => (await told()).map((m) => m.t).filter((k) => k !== "off" && k !== "alloff").join();
  if (await page.evaluate(() => document.querySelector("#rs-hold").getAttribute("aria-pressed") === "true")) await h.tap("#rs-hold");
  if (await page.evaluate(() => document.querySelector("#rs-play").getAttribute("aria-pressed") === "true")) await h.tap("#rs-play");
  await h.tap('.tabs [data-tab="keys"]'); await told(); await taken();
  await h.down(1, await h.mid('[data-key="4"]', 0.8)); await h.tap("#rs-play"); const second = await kinds(), took = await taken();
  await h.up(1); await h.tap("#rs-play"); await h.tap("#rs-play"); const quick = await kinds(), left = await taken();
  check("a key held and Play tapped with a second finger: Play starts, once; two quick taps right after it stop and start it", second === "on,play" && took.join() === "true" && quick === "stop,play" && left.join() === "false,true,true", JSON.stringify({ second, took, quick, left }));
  // a finger that scrolls the list of presets, or slides off a button, picks nothing
  await h.tap("#rs-pname"); await page.waitForTimeout(60);
  const item = await h.mid('[data-pick="dark"]'); await h.down(1, item); for (const dy of [-10, -30, -60]) { await h.move(1, { x: item.x, y: item.y + dy }); await page.waitForTimeout(20); } await h.up(1);
  const scrolled = await told(), open = await page.evaluate(() => !document.querySelector("#rs-sheet").hidden);
  await h.tap("#rs-sheetClose"); const next = await h.mid("#rs-next"); await h.down(1, next); await h.move(1, { x: next.x, y: next.y + 60 }); await h.up(1);
  const slid = await told(); for (let i = 0; i < 3; ++i) await h.tap("#rs-next"); const flipped = (await told()).filter((m) => m.t === "preset").length;
  check("a finger that scrolls the list of presets, or slides off the arrow, picks nothing; three quick taps on the arrow are three presets on", scrolled.length === 0 && open && slid.length === 0 && flipped === 3, JSON.stringify({ scrolled, open, slid, flipped }));
  await h.tap("#rs-hold");
  // a finger on a key while the phone turns: the note ends when the finger lifts, wherever the key is by then
  await h.tap("#rs-hold"); await h.tap("#rs-play"); await h.tap('.tabs [data-tab="keys"]'); await told();
  await h.down(1, await h.mid('[data-key="4"]', 0.8));
  await page.setViewportSize({ width: 750, height: 260 }); await page.waitForTimeout(150);
  const mid = await told(); await h.up(1); const end = await told();
  check("a key held while the phone turns sounds on, and ends when its finger lifts", mid.filter((m) => m.t === "on").length === 1 && !mid.some((m) => m.t === "off" || m.t === "alloff") && end.length === 1 && end[0].t === "off" && end[0].id === "k64", JSON.stringify({ mid, end }));
  // the tab a turn opens with: one the new arrangement has
  await page.setViewportSize({ width: 390, height: 250 }); await page.waitForTimeout(150);
  const mini = await page.evaluate(() => document.querySelector("[data-synth]").dataset.tab);
  await page.tap('.tabs [data-tab="groove"]');
  await page.setViewportSize({ width: 1180, height: 500 }); await page.waitForTimeout(150);
  const whole = await page.evaluate(() => ({ tab: document.querySelector("[data-synth]").dataset.tab, keys: document.querySelector("[data-synth]").dataset.keys, on: [...document.querySelectorAll("[data-panel].on")].length, sel: [...document.querySelectorAll('[role="tab"][aria-selected="true"]')].map((b) => b.dataset.tab).join() }));
  check("the lowest arrangement opens on the screen; a room with no Groove tab (the groove is with the keys there) shows Keys for it: always one tab chosen, one panel open", mini === "screen" && whole.tab === "keys" && whole.keys === "whole" && whole.on === 1 && whole.sel === "keys", JSON.stringify({ mini, whole }));
  check("turning: no script error", errors.length === 0, errors.join(" | "));
  await close();
}

// ---------- the app of its own on a phone with a notch and a home bar: the face keeps inside the safe areas ----------
for (const [what, width, height, sa] of [["upright", 393, 852, [59, 0, 34, 0]], ["on its side", 852, 393, [0, 59, 21, 59]]]) {
  const { page, errors, close } = await ios({ width, height });
  // a headless browser has no notch: the same four lengths the page reads from env(safe-area-inset-*), set by hand
  await page.evaluate(([t, r, b, l]) => { const s = document.documentElement.style; s.setProperty("--sa-t", `${t}px`); s.setProperty("--sa-r", `${r}px`); s.setProperty("--sa-b", `${b}px`); s.setProperty("--sa-l", `${l}px`); }, sa);
  await page.evaluate(() => window.__say({ t: "now", hits: [], notes: 0, playing: true, waits: true, tick: 0, wheel: -1 }));
  await page.waitForTimeout(200);
  const r = await walk(page), box = await page.evaluate(() => { const b = document.querySelector(".syn").getBoundingClientRect(); return [b.top, innerWidth - b.right, innerHeight - b.bottom, b.left]; });
  check(`a phone with a notch ${what}: the page uses the whole screen (viewport-fit=cover) and its own rules read the safe areas; the cabinet stays ${sa.join(", ")} points clear of top, right, bottom and left, whole, with every control (${r.first.form})`,
    r.wrong.length === 0 && box.every((v, i) => v >= sa[i] - 0.6 && v < sa[i] + 12) && EVERY.every((k) => r.there.has(k)) && await page.evaluate(() => /viewport-fit=cover/.test(document.querySelector('meta[name="viewport"]').content) && getComputedStyle(document.documentElement).getPropertyValue("--sa-t") !== "" ) && errors.length === 0, JSON.stringify({ wrong: r.wrong, box }));
  await close();
}
{
  const html = (await iosPage()).html;
  check("the safe areas are the device's own: env(safe-area-inset-*), each with 0 where there is none", ["top", "right", "bottom", "left"].every((s) => html.includes(`env(safe-area-inset-${s}, 0px)`)));
}

// ---------- Mika on an iPad or iPhone ----------
// Inside a host (an extension) his window may carry no promotion (Apple's terms): how to write to Daniel, the version.
const PROMO = /brumm\.club|free|news|notif|new version|instrument|synths and tools|more on the page|why it's wide|why the primes|privacy|licen/i;
const words = () => { const r = document.querySelector("[data-synth]"); return [r.innerText, ...[...r.querySelectorAll("*")].flatMap((e) => [e.getAttribute("aria-label"), e.getAttribute("title"), e.dataset.help])].filter(Boolean).join(" \n "); };
{
  const { page, errors, close, told, asked, away } = await ios({ width: 1180, height: 820, state: { version: "1.0.0", push: "ask" } });      // no word of `app`: inside a host
  await page.tap("#rs-why"); await page.tap("#rs-hey");
  const all = await page.evaluate(words), hit = PROMO.exec(all);
  check("inside a host: with the ? panel and Mika's bubble open, no word on the face, in a label or in a help text speaks of brumm.club, news, notifications, other instruments, privacy or licences", !hit, hit ? all.slice(Math.max(0, hit.index - 60), hit.index + 60) : "");
  check("inside a host Mika says: Something broken, or something you like? Write to Daniel, and the version", await page.evaluate(() => document.querySelector(".says").innerText.replace(/\s+/g, " ").trim() === "Something broken, or something you like? Write to Daniel 1.0.0" && document.querySelectorAll(".says button").length === 1));
  await told(); await page.tap(".says .link");
  const t = await told();
  check("Write to Daniel is opened by the plugin, in the browser; the bubble closes", t.length === 1 && t[0].t === "open" && t[0].url === "https://brumm.club/learn/riemann-synth#write" && await page.evaluate(() => !document.querySelector(".says")), JSON.stringify(t));
  // played, then quiet: he asks nothing there
  await page.evaluate(() => { window.__say({ t: "now", hits: [[60, 0, 0.2]], notes: 1, playing: false, waits: false, tick: 0, wheel: -1 }); setTimeout(() => window.__say({ t: "now", hits: [], notes: 0, playing: false, waits: false, tick: 0, wheel: -1 }), 600); });
  await page.waitForTimeout(4300);
  check("inside a host he never asks about notifications, also after something was played and it is quiet", await page.evaluate(() => !document.querySelector(".says")) && !(await told()).some((m) => m.t === "push") && asked.length === 0 && away().length === 0 && errors.length === 0);
  await close();
}
// In the app of its own he may say all of it, and notifications are agreed to there: asked once, two answers of one
// weight, the answer kept by the app, a line with the state and the way to change it, Privacy and Licences.
{
  const Q = "Want to hear when there is a new version or another free instrument? I'll send you a note. brumm.club";
  const { page, errors, close, told, say, asked, away } = await ios({ width: 390, height: 760, state: { version: "1.0.0", app: true, push: "ask" } });
  const opened = () => page.evaluate(() => [document.querySelector("#rs-status span").textContent, document.querySelector('[data-tab][aria-selected="true"]').dataset.tab]);
  const o1 = (await opened()).join("|");
  await page.tap('[data-tab="space"]'); await say({ t: "state", p: {}, preset: "pcascade", prog: [1, 6], held: [], hold: false, playing: false, version: "1.0.0", app: true, push: "ask" });
  const o2 = (await opened())[1];
  check("the app of its own opens on the keys and speaks of them, not of clips; a tab chosen by hand stays", o1 === "Play the keys, or press Play for chords.|keys" && o2 === "space", JSON.stringify({ o1, o2 }));
  const says = () => page.evaluate(() => { const s = document.querySelector(".says"); return s ? { text: s.innerText.replace(/\s+/g, " ").trim(), buttons: [...s.querySelectorAll("button")].map((b) => b.textContent) } : null; });
  await page.waitForTimeout(4300);
  check("the app of its own, just opened and nothing played: he asks nothing yet", (await says()) === null);
  await page.evaluate(() => window.__say({ t: "now", hits: [[60, 0, 0.2]], notes: 1, playing: false, waits: false, tick: 0, wheel: -1 }));
  await page.waitForTimeout(4300);
  check("nor over the sound: while a note sounds he waits", (await says()) === null);
  await page.evaluate(() => window.__say({ t: "now", hits: [], notes: 0, playing: false, waits: false, tick: 0, wheel: -1 }));
  await page.waitForTimeout(1500);
  const soon = await says();
  await page.waitForTimeout(2800);
  let s = await says();
  const sizes = await page.evaluate(() => [...document.querySelectorAll(".says .choice button")].map((b) => { const r = b.getBoundingClientRect(), c = getComputedStyle(b); return `${r.width.toFixed(0)}x${r.height.toFixed(0)} ${c.backgroundColor} ${c.color} ${c.fontSize} ${c.fontWeight}`; }));
  check("something was played and it has been quiet for three seconds: he asks, who sends what, with two answers of the same size and look", soon === null && s?.text === `${Q} Yes, tell me No thanks` && s.buttons.join("|") === "Yes, tell me|No thanks" && sizes.length === 2 && sizes[0] === sizes[1], JSON.stringify({ soon, s, sizes }));
  const l1 = await page.evaluate(look);
  check("the question is whole in the room, its answers a finger's size", l1.bad.out.length === 0 && l1.bad.small.length === 0 && l1.bad.tiny.length === 0, JSON.stringify(l1.bad));
  // put aside without an answer: not asked again this visit, but there on a tap on him
  await page.tap("#rs-pname"); await page.tap("#rs-sheetClose");
  await page.evaluate(() => { window.__say({ t: "now", hits: [[60, 0, 0.2]], notes: 1, playing: false, waits: false, tick: 0, wheel: -1 }); setTimeout(() => window.__say({ t: "now", hits: [], notes: 0, playing: false, waits: false, tick: 0, wheel: -1 }), 600); });
  await page.waitForTimeout(4300);
  check("a tap somewhere else puts the question aside, and he does not ask a second time by himself; nothing was told the app for it", (await says()) === null && !(await told()).some((m) => m.t === "push"));
  await page.tap("#rs-hey");
  s = await says();
  check("a tap on him: Write to Daniel, where more is, the question again, Privacy, Licences and the version", s?.text === `Something broken, or something you like? Write to Daniel Find more free synths and tools at brumm.club ${Q} Yes, tell me No thanks Privacy Licences 1.0.0`, JSON.stringify(s));
  const l2 = await page.evaluate(look);
  check("all he says is whole in the room, each link a finger's size", l2.bad.out.length === 0 && l2.bad.small.length === 0 && l2.bad.tiny.length === 0 && l2.bad.lost.length === 0, JSON.stringify(l2.bad));
  for (const [w, h] of [[750, 260], [390, 250], [1180, 820], [390, 760]]) {
    await page.setViewportSize({ width: w, height: h }); await page.waitForTimeout(200);
    const l = await page.evaluate(look), fits = await page.evaluate(() => { const b = document.querySelector(".says > div"); return b.scrollHeight <= b.clientHeight + 1; });
    check(`the same in a room of ${w} by ${h}: all of it at once, nothing of it to scroll to`, fits && Object.values(l.bad).every((v) => !v.length), JSON.stringify({ fits, bad: l.bad }));
  }
  await told(); await page.tap('.says .choice button:has-text("Yes, tell me")');
  let t = await told();
  check("Yes, tell me: the app hears it (it asks the system then)", t.length === 1 && t[0].t === "push" && t[0].on === true, JSON.stringify(t));
  await say({ t: "push", push: "on" });
  s = await says();
  check("the app says they are on: he shows it, and the way to turn them off", s?.text === "Something broken, or something you like? Write to Daniel Find more free synths and tools at brumm.club Notifications: on. Turn off Privacy Licences 1.0.0", JSON.stringify(s));
  await page.tap('.says .link:has-text("Turn off")'); t = await told();
  await say({ t: "push", push: "off" }); s = await says();
  check("Turn off: the app hears it, and he shows them off with the way to turn them on", t.length === 1 && t[0].t === "push" && t[0].on === false && /Notifications: off\. Turn on/.test(s?.text ?? ""), JSON.stringify({ t, s }));
  await page.tap('.says .link:has-text("Turn on")'); t = await told();
  await say({ t: "push", push: "blocked" }); s = await says();
  check("Turn on, but the device's settings block them: he says so, with nothing to press for it", t.length === 1 && t[0].on === true && /Notifications are off in the iPad's settings\. Privacy/.test(s?.text ?? "") && !s.buttons.some((b) => /Turn/.test(b)), JSON.stringify({ t, s }));
  await page.tap('.says .foot button:has-text("Licences")'); t = await told();
  check("Licences: the app is asked for its licence page", t.length === 1 && t[0].t === "licences", JSON.stringify(t));
  await page.tap('.says .foot button:has-text("Privacy")'); t = await told();
  check("Privacy opens brumm.club's privacy page", t.length === 1 && t[0].t === "open" && t[0].url === "https://brumm.club/privacy", JSON.stringify(t));
  await page.tap("#rs-hey"); if (await says()) await page.tap("#rs-hey");
  await page.tap("#rs-why");
  check("in the app the ? panel has its ways to the page on brumm.club", await page.evaluate(() => /More on the page/.test(document.querySelector("#rs-explain").innerText) && /Why the primes/.test(document.querySelector("#rs-explain").innerText)));
  check("the app of its own: nothing asked of brumm.club, no script error", asked.length === 0 && away().length === 0 && errors.length === 0, JSON.stringify({ asked: asked.map((a) => a.url), errors }));
  await close();
}
{
  // answered before: never asked again, on an iPhone the words name it
  const { page, errors, close, say, told } = await ios({ width: 390, height: 760, state: { version: "1.0.0", app: true, push: "off" }, agent: "Mozilla/5.0 (iPhone; CPU iPhone OS 18_0 like Mac OS X) AppleWebKit/605.1.15 (KHTML, like Gecko) Mobile/15E148" });
  await page.evaluate(() => { window.__say({ t: "now", hits: [[60, 0, 0.2]], notes: 1, playing: false, waits: false, tick: 0, wheel: -1 }); setTimeout(() => window.__say({ t: "now", hits: [], notes: 0, playing: false, waits: false, tick: 0, wheel: -1 }), 600); });
  await page.waitForTimeout(4300);
  const quiet = await page.evaluate(() => !document.querySelector(".says"));
  await say({ t: "push", push: "blocked" }); await page.tap("#rs-hey");
  check("after an answer he never asks again; blocked on an iPhone, he names the iPhone's settings", quiet && await page.evaluate(() => /Notifications are off in the iPhone's settings\./.test(document.querySelector(".says").innerText)) && !(await told()).some((m) => m.t === "push") && errors.length === 0);
  await close();
}
{
  // asked on a tap, before anything was played; No thanks
  const { page, errors, close, told } = await ios({ width: 750, height: 260, state: { version: "1.0.0", app: true, push: "ask" } });
  await page.tap("#rs-hey");
  const l = await page.evaluate(look), has = await page.evaluate(() => /Want to hear when there is a new version/.test(document.querySelector(".says").innerText));
  await page.evaluate(() => { window.__beneath = []; window.addEventListener("click", (e) => { if (e.isTrusted) window.__beneath.push(e.target.tagName); }, true); });
  await told(); await page.tap('.says .choice button:has-text("No thanks")');
  const t = await told();
  await page.tap("#rs-hey");
  check("tapped before anything was played, he asks then, whole in a phone's low room; No thanks: the app hears it, the bubble closes, and from then on he shows them off with the way to turn them on", has && l.bad.out.length === 0 && l.bad.small.length === 0 && t.length === 1 && t[0].t === "push" && t[0].on === false && await page.evaluate(() => /Notifications: off\. Turn on/.test(document.querySelector(".says").innerText) && !/Want to hear/.test(document.querySelector(".says").innerText)) && errors.length === 0, JSON.stringify({ has, bad: l.bad, t }));
  const beneath = await page.evaluate(() => window.__beneath);
  check("a tap that takes what he says away does not go on to what lay beneath", beneath.length === 0, beneath.join());
  await close();
}

// the zeros the web version loads are the library's table
{
  const { readFileSync } = await import("node:fs");
  check("web/zeros.json is zeta/zeros.json", readFileSync(join(ROOT, "web/zeros.json")).equals(readFileSync(join(ROOT, "zeta/zeros.json"))));
}
server.close();
console.log(bad ? `\n${bad} failed.` : "\nAll passed.");
process.exit(bad ? 1 : 0);
