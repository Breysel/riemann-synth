// The proof that the plugin sounds like the web version: every preset rendered by the web page's own code in a
// headless browser (web/riemann-synth.js, render) and by the plugin's sound code (tests/render.cpp), then compared
// sample by sample. Nobody listens here; the numbers decide.
//
//   node tests/parity.mjs <path to the built render tool> [preset ids...]
//
// For each preset: the groove's notes must be the same list; the sound without the room must be the same samples;
// with reverb and echo the difference must stay under -80 dB of the sound (two different FFTs round differently).
import { execFileSync } from "node:child_process";
import { mkdirSync, readFileSync, writeFileSync } from "node:fs";
import { join } from "node:path";
import { ROOT, serve, open } from "../scripts/web.mjs";

const tool = process.argv[2], only = process.argv.slice(3);
if (!tool) { console.error("node tests/parity.mjs <render tool> [preset ids...]"); process.exit(2); }
const tmp = join(ROOT, ".tmp/parity"); mkdirSync(tmp, { recursive: true });
const zeros = join(ROOT, "zeta/zeros.f32");
const server = await serve(), { page, errors, close } = await open(server.url);

const web = (o) => page.evaluate(async (o) => { const [l, r] = await document.querySelector("[data-synth]").synth.render(o); const b = new Uint8Array(l.length * 8); b.set(new Uint8Array(l.buffer, l.byteOffset, l.length * 4), 0); b.set(new Uint8Array(r.buffer, r.byteOffset, r.length * 4), l.length * 4); let s = ""; for (let i = 0; i < b.length; i += 32768) s += String.fromCharCode(...b.subarray(i, i + 32768)); return btoa(s); }, o)
  .then((b64) => { const buf = Buffer.from(b64, "base64"); return new Float32Array(buf.buffer, buf.byteOffset, buf.length / 4); });
const own = (args) => { const out = join(tmp, "out.f32"); execFileSync(tool, [zeros, out, ...args]); const buf = readFileSync(out); return new Float32Array(buf.buffer.slice(buf.byteOffset, buf.byteOffset + buf.length)); };
const db = (x) => (x > 0 ? 20 * Math.log10(x) : -Infinity);
/** how far apart: the loudest difference, and the difference's level against the sound's */
function apart(a, b) {
  if (a.length !== b.length) return { peak: Infinity, rel: Infinity, note: `lengths ${a.length} and ${b.length}` };
  let peak = 0, d2 = 0, a2 = 0, top = 0;
  for (let i = 0; i < a.length; i++) { const d = a[i] - b[i]; if (Math.abs(d) > peak) peak = Math.abs(d); d2 += d * d; a2 += a[i] * a[i]; if (Math.abs(a[i]) > top) top = Math.abs(a[i]); }
  return { peak, rel: db(Math.sqrt(d2 / (a2 || 1))), top };
}

const presets = (await page.evaluate(() => document.querySelector("[data-synth]").synth.presets.map((p) => ({ id: p.id, name: p.name, groove: p.p.groove })))).filter((p) => !only.length || only.includes(p.id));
// what the web version's grooves play, asked the same way its render does
const webNotes = (id, bars) => page.evaluate(async ({ id, bars }) => {
  const seen = []; const real = window.AudioWorkletNode;
  window.AudioWorkletNode = class extends real { constructor(ctx, name, o) { if (name === "riemann-synth") seen.push(...(o.processorOptions.events ?? [])); super(ctx, name, o); } };
  await document.querySelector("[data-synth]").synth.render({ preset: id, bars, seconds: 0.01, room: false });
  window.AudioWorkletNode = real; return seen;
}, { id, bars });

// and down the line, where a note's voices are far apart and the low range's rule shapes them: a pad, a pluck and a bell
const low = only.length ? [] : [["pad", 14.2], ["pad", 30], ["pad", 100], ["pad", 400], ["pluck", 20], ["pluck", 200], ["sinebell", 14.2], ["primes", 600]];
let bad = 0; const rows = [];
for (const [id, height] of low) {
  const dry = apart(await web({ preset: id, bars: 2, room: false, set: { height } }), own([`preset=${id}`, `height=${height}`, "bars=2", "room=0"]));
  const wet = apart(await web({ preset: id, bars: 2, room: true, set: { height } }), own([`preset=${id}`, `height=${height}`, "bars=2", "room=1"]));
  const ok = dry.rel <= -100 && wet.rel <= -80;
  if (!ok) bad++;
  console.log(`${ok ? "ok  " : "FAIL"} ${`${id} at ${height}`.padEnd(16)} dry: ${dry.peak.toExponential(1)} (${dry.rel.toFixed(0)} dB) · with room: ${wet.peak.toExponential(1)} (${wet.rel.toFixed(0)} dB under the sound)`);
}
// played by hand: a bass held under changing chords, one note more at a time than the preset has (which one makes room)
if (!only.length) for (const id of ["pad", "wide"]) {
  const hz = (m) => 440 * 2 ** ((m - 69) / 12), notes = [{ t: "on", id: "bass", f: hz(36), v: 0.8, at: 0.05 }];
  for (const [k, chord] of [[60, 63, 67, 70], [58, 62, 65, 69], [56, 60, 63, 67], [60, 63, 67, 70]].entries())
    for (const m of chord) notes.push({ t: "on", id: `m${k}-${m}`, f: hz(m), v: 0.8, at: 0.1 + k * 0.5 }, { t: "off", id: `m${k}-${m}`, at: 0.1 + (k + 1) * 0.5 });
  notes.push({ t: "off", id: "bass", at: 3 }); notes.sort((a, b) => a.at - b.at);
  const file = join(tmp, "notes.txt"); writeFileSync(file, notes.map((n) => (n.t === "on" ? `on ${n.id} ${n.f} ${n.v} ${n.at}` : `off ${n.id} ${n.at}`)).join("\n") + "\n");
  const dry = apart(await web({ preset: id, notes, seconds: 4, room: false }), own([`preset=${id}`, `notes=${file}`, "seconds=4", "room=0"])), ok = dry.top > 0.01 && dry.peak <= 1e-6;
  if (!ok) bad++;
  console.log(`${ok ? "ok  " : "FAIL"} ${`${id} by hand`.padEnd(16)} dry: loudest difference ${dry.peak.toExponential(1)}${dry.note ? ` · ${dry.note}` : ""}`);
}
for (const { id, name } of presets) {
  const bars = 2;
  // 1. the groove's notes
  const want = await webNotes(id, bars);
  own([`preset=${id}`, `bars=${bars}`, "seconds=0.01", "room=0", `events=${join(tmp, "events.txt")}`]);
  const got = readFileSync(join(tmp, "events.txt"), "utf8").trim().split("\n").filter(Boolean).map((l) => l.split(" "));
  let notes = want.length === got.length;
  for (let i = 0; notes && i < want.length; i++) {
    const w = want[i], g = got[i];
    notes = w.t === g[0] && w.id === g[1] && (w.t === "on" ? Math.abs(w.f - +g[2]) < 1e-9 && Math.abs(w.v - +g[3]) < 1e-12 && Math.abs(w.at - +g[4]) < 1e-9 : Math.abs(w.at - +g[2]) < 1e-9);
  }
  // 2. the sound without the room, 3. with it
  const dry = apart(await web({ preset: id, bars, room: false }), own([`preset=${id}`, `bars=${bars}`, "room=0"]));
  const wet = apart(await web({ preset: id, bars, room: true }), own([`preset=${id}`, `bars=${bars}`, "room=1"]));
  const ok = notes && dry.peak <= 1e-6 && wet.rel <= -80;
  if (!ok) bad++;
  rows.push({ id, name, notes: want.length, same: notes, dryPeak: dry.peak, dryRel: dry.rel, wetPeak: wet.peak, wetRel: wet.rel, top: wet.top, ok });
  console.log(`${ok ? "ok  " : "FAIL"} ${id.padEnd(11)} notes ${String(want.length).padStart(3)} ${notes ? "same" : "DIFFERENT"} · dry: loudest difference ${dry.peak.toExponential(1)} (${dry.rel.toFixed(0)} dB) · with room: ${wet.peak.toExponential(1)} (${wet.rel.toFixed(0)} dB under the sound, peak ${wet.top?.toFixed(2)})${dry.note ? ` · ${dry.note}` : ""}`);
}
await close(); server.close();
writeFileSync(join(tmp, "parity.json"), JSON.stringify(rows, null, 1));
if (errors.length) { console.error(errors.join("\n")); bad++; }
console.log(bad ? `\n${bad} of ${presets.length + low.length + (only.length ? 0 : 2)} differ.` : `\nAll ${presets.length} presets: the same notes, the same samples without the room, and within -80 dB with it.${low.length ? ` Down the line (${low.length} sounds at heights from 14 to 600): within -100 dB without the room.` : ""}`);
process.exit(bad ? 1 : 0);
