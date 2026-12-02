// mika-timing's runs (mika_timing.cpp) against the truth, one line per case: how early (-) or late (+) Mika's nods and hops
// are in ms, on average / at worst, the spread of the middle 90%, the drift from the first 10 s to the last, the share
// within 15 ms; notes with no nod and primes with no hop, moves with nothing to follow; and how many of the primes he
// hops on fall within 15 ms of a sixteenth.
//   node tests/stress/window/mika-timing.mjs FILE.jsonl
import { readFileSync } from "node:fs";
const H_MIN = 14.134725, H_MAX = 6000;
const hz = (m) => 440 * 2 ** ((m - 69) / 12);

function analyse({ name, info, notes: raw, moves, frames, t0, bpm }) {
  const notes = raw.filter((n) => n.heard > t0 + 300).sort((a, b) => a.heard - b.heard);
  const groups = [];
  for (const n of notes) { const g = groups[groups.length - 1]; if (g && n.heard <= g.at + 20) g.f = Math.max(g.f, n.f); else groups.push({ at: n.heard, f: n.f }); }
  const hopsDue = [];
  if (info.phase >= 0.85) groups.forEach((g, i) => {
    const next = groups[i + 1]?.at ?? Infinity, H = info.follow > 0.5 ? Math.min(Math.max((info.height * g.f) / 440, H_MIN), H_MAX - 100) : info.height;
    for (const p of [2, 3, 5, 7]) { const t = (H * Math.log(p)) / (2 * Math.PI * g.f); if (t < 4 && g.at + t * 1000 < next) hopsDue.push(g.at + t * 1000); }
  });
  const fr = frames.filter((x) => x > t0); const fd = fr.slice(1).map((x, i) => x - fr[i]).sort((a, b) => a - b)[fr.length >> 1] ?? 0;
  const end = Math.max(...fr) - 400, begin = groups.length ? groups[0].at - 70 : t0 + 300;
  const nodMoves = moves.filter((x) => x.kind === "nod" && x.ts > begin && x.ts < end + 200);
  const nodOff = [];
  const nodExtra = nodMoves.filter((x) => { let bd = 1e9, bg = null; for (const g of groups) { const e = x.ts - g.at; if (Math.abs(e) < Math.abs(bd)) { bd = e; bg = g; } } if (Math.abs(bd) < 70) { nodOff.push({ d: bg.at, e: bd }); bg.nod = true; return false; } return true; }).length;
  const nodMissing = groups.filter((g) => g.at < end && !g.nod && !nodMoves.some((x) => x.ts < g.at && x.ts > g.at - 185)).length;
  const hopMoves = moves.filter((x) => x.kind === "hop" && x.ts > begin && x.ts < end + 200), used = new Set(), hopOff = [];
  let hopMissing = 0;
  for (const d of hopsDue.filter((d) => d < end)) {
    let best = -1, bd = 1e9; hopMoves.forEach((x, i) => { const e = Math.abs(x.ts - d); if (!used.has(i) && e < bd) { bd = e; best = i; } });
    if (best >= 0 && bd < 70) { used.add(best); hopOff.push({ d, e: hopMoves[best].ts - d }); } else hopMissing++;
  }
  const stat = (o) => {
    if (!o.length) return null;
    const e = o.map((x) => x.e), av = (a) => a.reduce((x, y) => x + y, 0) / a.length, worst = e.reduce((a, b) => (Math.abs(b) > Math.abs(a) ? b : a), 0);
    const first = o.filter((x) => x.d < o[0].d + 10000).map((x) => x.e), last = o.filter((x) => x.d > o[o.length - 1].d - 10000).map((x) => x.e);
    const sorted = [...e].sort((a, b) => a - b);
    return { n: e.length, mean: +av(e).toFixed(1), worst: +worst.toFixed(1), spread: +(sorted[Math.floor(e.length * 0.95)] - sorted[Math.floor(e.length * 0.05)]).toFixed(1), drift: +(av(last) - av(first)).toFixed(1), within15: +((e.filter((x) => Math.abs(x) <= 15).length / e.length) * 100).toFixed(0) };
  };
  let onGrid = () => null;
  if (bpm > 0 && groups.length) {
    const s16 = 60000 / bpm / 4, origin = groups[0].at;
    onGrid = (arr) => (arr.length ? +((arr.filter((ts) => { const ph = (((ts - origin) % s16) + s16) % s16; return Math.min(ph, s16 - ph) <= 15; }).length / arr.length) * 100).toFixed(0) : null);
  }
  return { name, groove: info.groove, frame: +fd.toFixed(1), notes: notes.length, nod: stat(nodOff), nodMissing, nodExtra, hopsDue: hopsDue.length, hop: stat(hopOff), hopMissing, hopExtra: hopMoves.length - used.size, hopsOn16th: onGrid(hopsDue), notesOn16th: onGrid(groups.map((g) => g.at)) };
}

const f = (s) => (s ? `${s.mean > 0 ? "+" : ""}${s.mean}/${s.worst > 0 ? "+" : ""}${s.worst} spread ${s.spread} drift ${s.drift} ${s.within15}%` : "–");
for (const l of readFileSync(process.argv[2], "utf8").trim().split("\n")) {
  const r = JSON.parse(l), a = analyse({ name: `${r.name} @${r.buffer}`, info: r.info, notes: r.notes.map(([heard, m]) => ({ heard, f: hz(m) })), moves: r.T.moves, frames: r.T.frames, t0: r.start, bpm: r.bpm });
  console.log(a.name.padEnd(40), "nod", f(a.nod).padEnd(36), "hop", f(a.hop).padEnd(36), `missing ${a.nodMissing}/${a.hopMissing} extra ${a.nodExtra}/${a.hopExtra}, primes on a 16th ${a.hopsOn16th ?? "–"}%`);
}
