// Being tried: the low range of Height (web/riemann-synth-worklet.js, REACH). What can be measured without ears:
//  1. with New wide, the sounds that are liked render as before, sample for sample (and which presets New tight changes);
//  2. down the Height knob, for Old, New wide and New tight: how rough one held note is (Sethares' roughness of its
//     spectral peaks, 0 = one clean tone) and how many tones carry it.
//   node tests/low.mjs
import { ROOT, serve, open } from "../scripts/web.mjs";

const server = await serve(), { page, errors, close } = await open(server.url);
const render = (o) => page.evaluate(async (o) => { const [l, r] = await document.querySelector("[data-synth]").synth.render(o); return [Array.from(l), Array.from(r)]; }, o);
const db = (x) => (x > 0 ? 20 * Math.log10(x) : -Infinity);
function apart(a, b) { let d2 = 0, a2 = 0, peak = 0; for (const c of [0, 1]) for (let i = 0; i < a[c].length; i++) { const d = a[c][i] - b[c][i]; d2 += d * d; a2 += a[c][i] ** 2; peak = Math.max(peak, Math.abs(d)); } return { peak, rel: db(Math.sqrt(d2 / (a2 || 1))) }; }

// ---------- 1. what must not change ----------
const presets = await page.evaluate(() => document.querySelector("[data-synth]").synth.presets.map((p) => ({ id: p.id, name: p.name })));
const liked = [["pad", { height: 4000 }, "One note (the pad at height 4,000)"], ["pad", { height: 1009 }, "Supersaw (the pad at 1,009)"], ["pluck", {}, "Pluck"], ["stabs", {}, "Stabs, scattered"], ["pad", {}, "Supersaw pad"], ["glass", {}, "Glass bell"], ["sinebell", {}, "Sine bell, high"], ["primes", {}, "Primes"]];
let bad = 0;
console.log("New wide against Old, the sounds that are liked:");
for (const [id, set, name] of liked) {
  // without the room: a browser's reverb rounds a little differently on every run (about -147 dB), with or without any change
  const old = await render({ preset: id, bars: 2, set, room: false }), wide = await render({ preset: id, bars: 2, set: { ...set, low: 1 }, room: false }), d = apart(old, wide);
  if (d.peak !== 0) bad++;
  console.log(`  ${d.peak === 0 ? "same samples" : `DIFFERENT (${d.rel.toFixed(0)} dB)`}  ${name}`);
}
const moved = { wide: [], tight: [] };
for (const { id, name } of presets) {
  const old = await render({ preset: id, bars: 1, room: false });
  for (const [mode, low] of [["wide", 1], ["tight", 2]]) { const d = apart(old, await render({ preset: id, bars: 1, room: false, set: { low } })); if (d.peak !== 0) moved[mode].push(`${name} (${d.rel.toFixed(0)} dB)`); }
}
if (moved.wide.length) bad++;
console.log(`New wide changes ${moved.wide.length} of ${presets.length} presets${moved.wide.length ? `: ${moved.wide.join(", ")}` : ""}.`);
console.log(`New tight changes ${moved.tight.length} of ${presets.length}: ${moved.tight.join(", ")}.`);

// ---------- 2. down the knob ----------
function spectrum(x) {
  const N = 1 << 16, re = new Float64Array(N), im = new Float64Array(N);
  for (let i = 0; i < N; i++) re[i] = (x[i] ?? 0) * (0.5 - 0.5 * Math.cos((2 * Math.PI * i) / N));
  for (let i = 0, j = 0; i < N; i++) { if (i < j) { [re[i], re[j]] = [re[j], re[i]]; } let m = N >> 1; while (m >= 1 && j & m) { j ^= m; m >>= 1; } j |= m; }
  for (let len = 2; len <= N; len <<= 1) { const ang = (-2 * Math.PI) / len; for (let i = 0; i < N; i += len) for (let k = 0; k < len / 2; k++) { const wr = Math.cos(ang * k), wi = Math.sin(ang * k), a = i + k, b = a + len / 2, tr = re[b] * wr - im[b] * wi, ti = re[b] * wi + im[b] * wr; re[b] = re[a] - tr; im[b] = im[a] - ti; re[a] += tr; im[a] += ti; } }
  const mag = new Float64Array(N / 2); for (let i = 0; i < N / 2; i++) mag[i] = Math.hypot(re[i], im[i]);
  return mag;
}
/** the tones of a sound: its spectral peaks down to 50 dB under the loudest, [hertz, level] */
function tones(x) {
  const mag = spectrum(x), top = Math.max(...mag.subarray(0, 12000)), out = [];
  for (let i = 3; i < 12000; i++) if (mag[i] > top * 0.003 && mag[i] > mag[i - 1] && mag[i] >= mag[i + 1] && mag[i] > mag[i - 2] && mag[i] > mag[i + 2]) out.push([(i * 48000) / 65536, mag[i] / top]);
  return out;
}
/** Sethares' roughness of a set of tones, against their power: 0 for one tone, about 0.2 to 0.5 for a dense cluster */
function rough(ts) {
  let d = 0, p = 0;
  for (const [, a] of ts) p += a * a;
  for (let i = 0; i < ts.length; i++) for (let j = i + 1; j < ts.length; j++) {
    const [f1, a1] = ts[i], [f2, a2] = ts[j], s = 0.24 / (0.021 * f1 + 19), x = s * (f2 - f1);
    d += a1 * a2 * (Math.exp(-3.5 * x) - Math.exp(-5.75 * x));
  }
  return d / p;
}
const heights = [14.2, 20, 30, 50, 80, 120, 200, 300, 400, 600, 800, 1009];
for (const [id, name] of [["pad", "Supersaw pad (saw, scattered, held)"], ["sinepad", "Sine pad (sine, held)"]]) {
  console.log(`\nOne held A (220 Hz), ${name}: roughness, and tones within 20 dB of the loudest`);
  console.log("  Height    Old           New wide      New tight");
  for (const height of heights) {
    const row = [];
    for (const low of [0, 1, 2]) {
      const [l, r] = await render({ preset: id, set: { height, low, attack: 0.01 }, notes: [{ t: "on", id: "a", f: 220, v: 0.8, at: 0.05 }], seconds: 2.2, room: false });
      const mid = l.map((v, i) => (v + r[i]) / 2).slice(24000, 24000 + 65536), ts = tones(l.slice(24000, 24000 + 65536)).concat([]);
      void mid;
      row.push(`${rough(ts).toFixed(3)}  ${String(ts.filter(([, a]) => a > 0.1).length).padStart(3)}`);
    }
    console.log(`  ${String(height).padStart(6)}    ${row.join("    ")}`);
  }
}
await close(); server.close();
if (errors.length) { console.error(errors.join("\n")); bad++; }
process.exit(bad ? 1 : 0);
