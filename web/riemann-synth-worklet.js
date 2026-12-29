// SPDX-License-Identifier: GPL-3.0-or-later · Copyright (C) 2026 Daniel Breyer · https://github.com/Breysel/riemann-synth
// The sound of brumm.club's Riemann synth (riemann-synth.js beside this file; concept and measurements in Breysel/unsquare,
// research/2026-11-27-riemann-synth-concept.md). One note is a stack of voices, one per zero in a window on the critical
// line: voice k sounds at the note's pitch times gamma_k / height, so the window's centre is the note. Zeta's zeros are
// the middle, the zeros of the L-function mod 4 the sides (left = middle + sides), as on the played Riemann page.
const TAB = 2048, MIPS = 10, TWO_PI = 2 * Math.PI;
const SAW = [];                       // SAW[m] holds 2^(9-m) overtones: the table a voice reads is the richest one that fits under half the sample rate
for (let m = 0; m < MIPS; m++) {
  const t = new Float32Array(TAB + 1), H = 1 << (MIPS - 1 - m);
  for (let h = 1; h <= H; h++) { const a = 2 / Math.PI / h; for (let i = 0; i <= TAB; i++) t[i] += a * Math.sin((TWO_PI * h * i) / TAB); }
  SAW.push(t);
}
const SINE = SAW[MIPS - 1].map((v) => v * (Math.PI / 2));

/** where a height sits among the zeros g, as a fractional index (5.5 = halfway between zero 5 and zero 6) */
function place(g, T) {
  let lo = 0, hi = g.length - 1;
  if (T <= g[0]) return (T - g[0]) / (g[1] - g[0]);
  if (T >= g[hi]) return hi + (T - g[hi]) / (g[hi] - g[hi - 1]);
  while (hi - lo > 1) { const mid = (lo + hi) >> 1; if (g[mid] <= T) lo = mid; else hi = mid; }
  return lo + (T - g[lo]) / (g[hi] - g[lo]);
}
/** the height at a fractional index, the inverse of place */
function heightAt(g, k) {
  const n = g.length - 1;
  if (k <= 0) return g[0] + k * (g[1] - g[0]);
  if (k >= n) return g[n] + (k - n) * (g[n] - g[n - 1]);
  const i = Math.floor(k); return g[i] + (k - i) * (g[i + 1] - g[i]);
}

// ---------- the low range of Height ----------
// Up the line a note's voices sit within cents of each other and fuse. Down the line they spread over semitones and
// octaves, and two dozen equal voices there are noise (the owner's ear, 28 Nov). So, by how far a voice is from the note:
//   near (within reach): it sounds as the window says. With every voice near, this rule does nothing at all.
//   beyond: it fades steeply, turns from saw to sine, and dies sooner.
//   far off, a zero that stands alone (no neighbour within a few semitones) rings as a quiet partial of its own;
//   a zero in a crowd stays silent. At the bottom of the line that leaves the note and a few uneven partials:
//   struck metal, somewhere between a gong and a detuned church bell.
// "Near" is counted from the zero nearest the note, which therefore always sounds in full: the note has a main tone
// even where it falls between two zeros far apart.
// Reach: as far as the stack's zeros reach at height 1,000 (2.14 cents a zero there; 2.5 leaves room), so below 1,000 a
// stack never gets wider than it is there, and from 1,000 up nothing is touched: every preset the owner approved
// renders as it did before the rule (measured, sample for sample). A tighter reach (12 cents) was tried beside it and
// sounded too clean to him: the outer voices are what make the supersaw move.
const REACH = 2.5;                    // cents per zero of the window's half-width
const PARTIAL = 0.5, BELOW = 0.25;    // a lone zero's level as a partial above the note, and below it
/** for every zero, the cents to its nearer neighbour */
function gaps(g) {
  const out = new Float32Array(g.length);
  for (let k = 0; k < g.length; k++) {
    const up = k + 1 < g.length ? 1200 * Math.log2(g[k + 1] / g[k]) : 1e9, down = k > 0 ? 1200 * Math.log2(g[k] / g[k - 1]) : 1e9;
    out[k] = Math.min(up, down, 1e4);
  }
  return out;
}
const ramp = (x, lo, hi) => (x <= lo ? 0 : x >= hi ? 1 : (x - lo) / (hi - lo));

const GLIDE = 4;                      // the fastest the window slides along the line, in windows a second (a voice then lives a quarter second); a faster move is a crossfade
const FADE = 0.08;                    // that crossfade, in seconds

class RiemannSynth extends AudioWorkletProcessor {
  constructor(options) {
    super();
    const o = options.processorOptions;
    this.Z = o.zeta; this.L = o.l4;
    this.gapZ = gaps(this.Z); this.gapL = gaps(this.L);
    this.p = { height: 1000, phase: 0, width: 1, shape: 1, bright: 6000, attack: 0.01, decay: 0, release: 0.3, voices: 16, late: 0, follow: 0, ...o.params };
    this.logH = Math.log(this.p.height); this.fade = null;
    this.width = this.p.width; this.shape = this.p.shape; this.bright = this.p.bright;
    this.notes = []; this.queue = [...(o.events ?? [])]; this.seed = 20261127;      // events: notes known ahead, for a render without a sound card
    for (const name of ["M", "S", "nm", "ns", "om", "os"]) this[name] = new Float32Array(128);
    this.lp = [0, 0, 0, 0];
    this.tick = 0;
    this.port.onmessage = (e) => {
      const m = e.data;
      // a note that starts again before its end was due (the tempo rose): the end still lined up is the old one's
      if (m.t === "on" && m.at !== undefined) this.queue = this.queue.filter((q) => q.t !== "off" || q.id !== m.id || q.at <= m.at);
      if (m.at === undefined || m.at <= currentTime) this.on(m); else this.queue.push(m);
    };
  }
  rand() { this.seed = (Math.imul(this.seed, 1664525) + 1013904223) >>> 0; return this.seed / 4294967296; }
  on(m) {
    if (m.t === "on") {
      const cap = this.p.voices <= 16 ? 8 : this.p.voices <= 32 ? 4 : 2;        // the wider the stack, the fewer notes at once
      const live = this.notes.filter((n) => !n.gone);
      for (const old of live.filter((n) => n.id === m.id)) { old.id = null; old.held = false; }
      // one too many: the oldest that is let go makes room, and only if all are held the oldest of those (a bass note held
      // under changing chords was cut by the second chord, for the tail of the first)
      const loud = live.filter((n) => n.held || n.env > 0.05);
      if (loud.length >= cap) { const old = loud.find((n) => !n.held) ?? live[0]; old.gone = true; old.held = false; }
      // And never more than three times that many in all, quiet tails counted: fast notes on a slow attack never grow
      // loud enough to count above, and would pile up without end (35 at once on a pad, and the sound stalls).
      const all = this.notes.filter((n) => !n.gone);
      if (all.length >= 3 * cap) { const old = all.find((n) => !n.held) ?? all[0]; old.gone = true; old.held = false; }
      this.notes.push({ id: m.id, f: m.f, v: 0.35 + 0.65 * (m.v ?? 0.8), held: true, gone: false, timed: m.at !== undefined, env: 0, t: 0, fresh: true, mid: new Map(), side: new Map(), was: null });
    } else if (m.t === "off") { for (const n of this.notes) if (n.id === m.id) { n.held = false; n.id = null; } }
    else if (m.t === "alloff") { for (const n of this.notes) { n.held = false; n.id = null; } }
    else if (m.t === "flush") { this.queue = []; for (const n of this.notes) if (n.timed) { n.held = false; n.id = null; } }   // Stop: what the groove had lined up, and what it holds
    else if (m.t === "set") { this.p[m.k] = m.v; if (m.k === "height" && !this.notes.length) this.logH = Math.log(m.v); }
  }
  /** One window of zeros around the height T: for every zero in it, where its voice should be (weight, pitch ratio, decay). */
  stack(g, map, note, T, W, kc, from, to, side, reach, main) {
    const p = this.p, fresh = note.fresh, inStep = !side || p.late > 0.5, lo = Math.max(0, Math.ceil(Math.max(from, kc - W) + 1e-9)), hi = Math.min(g.length - 1, Math.floor(Math.min(to, kc + W) - 1e-9));
    let power = 0, most = 0;
    const gap = side ? this.gapL : this.gapZ;
    for (const v of map.values()) v.to = 0;
    for (let k = lo; k <= hi; k++) {
      const ratio = g[k] / T, tilt = ratio > 1 ? 1 / ratio : 1;          // far above the note a voice is quieter and dies sooner: a bell at the bottom, no difference up the line
      let w = Math.cos((Math.PI / 2) * (k - kc) / W) * tilt;
      let saw = 1, quick = 1;
      const off = Math.abs(1200 * Math.log2(ratio)), c = off - main;         // main: how far the nearest of zeta's zeros is from the note
      if (w * w > most) most = w * w;
      if (c > reach) {
        const near = (reach / c) ** 4, alone = ramp(gap[k], 60, 300) * ramp(off, 150, 450) * (ratio > 1 ? PARTIAL : BELOW);
        w *= near + alone; saw = (reach / c) ** 2; quick = Math.sqrt(reach / c);
      }
      power += w * w;
      // the sides lose their bottom, so bass stays in the middle. By level per voice, not by a filter: a filter would turn
      // the sides' phase against the middle's and the primes would no longer split left and right
      if (side) { const q = (note.f * ratio / 160) ** 2; w *= q / Math.sqrt(1 + q * q); }
      const fade = p.decay > 0 ? Math.exp(-note.t / sampleRate / (p.decay * Math.pow(tilt, 0.8) * quick)) : 1;
      let v = map.get(k);
      if (!v) {
        // a note's first voices start in step as far as Phase says; the sides only if asked (in step on both, the pluck sits left)
        const scatter = fresh && inStep ? 1 - p.phase : 1;
        v = { ph: this.rand() * scatter * TAB, w: 0, to: 0, ratio: 1 };
        map.set(k, v);
      }
      v.raw = w; v.fade = fade; v.ratio = ratio; v.saw = saw;
    }
    // a set with no voice near the note (the sides at the bottom of the line) keeps its partials quiet: it is not made as loud as a full stack
    if (most > power) power = most;
    const norm = power > 0 ? 1 / Math.sqrt(power) : 0;
    let loud = 0;
    for (const v of map.values()) if (v.raw !== undefined) { v.to = v.raw * norm * v.fade; v.raw = undefined; if (fresh) v.w = v.to; if (v.to > loud) loud = v.to; }
    return loud;
  }
  render(map, f0, buf, n) {
    const all = this.shape, top = 0.45 * sampleRate;
    for (const [k, v] of map) {
      const shape = all * (v.saw ?? 1), mix = shape > 0.001 && shape < 0.999;       // a voice far from the note is a sine (v.saw under 1)
      const f = f0 * v.ratio, dw = (v.to - v.w) / n;
      if (f >= top || (v.w < 1e-5 && v.to < 1e-5)) { if (v.to === 0) map.delete(k); v.w = v.to; v.ph = (v.ph + (f * TAB / sampleRate) * n) % TAB; continue; }
      const saw = SAW[Math.min(MIPS - 1, Math.max(0, MIPS - 1 - Math.floor(Math.log2(top / f))))], one = shape > 0.999 ? saw : SINE;
      const inc = (f * TAB) / sampleRate, a = 1 - shape; let ph = v.ph, w = v.w;
      for (let i = 0; i < n; i++) {
        const j = ph | 0, fr = ph - j;
        buf[i] += w * (mix ? a * (SINE[j] + (SINE[j + 1] - SINE[j]) * fr) + shape * (saw[j] + (saw[j + 1] - saw[j]) * fr) : one[j] + (one[j + 1] - one[j]) * fr);
        w += dw; ph += inc; if (ph >= TAB) ph -= TAB;
      }
      v.ph = ph; v.w = v.to;
      if (v.to === 0) map.delete(k);
    }
  }
  process(_, outputs) {
    const L = outputs[0][0], R = outputs[0][1] ?? outputs[0][0], n = L.length, p = this.p, Z = this.Z, Lz = this.L;
    if (this.queue.length) { const due = this.queue.filter((m) => m.at <= currentTime); if (due.length) { this.queue = this.queue.filter((m) => m.at > currentTime); for (const m of due) this.on(m); } }
    // Height. A slow move slides the window along the line, zero by zero. A fast one would stream hundreds of zeros
    // through it in a moment, which is noise: so a far jump is a short crossfade from the old voices to the new window.
    const W = 0.79 * p.voices, toLog = Math.log(p.height);                // a cosine window this wide spreads like p.voices equal voices
    let x0 = 1, x1 = 1;
    if (this.fade) { const f = this.fade; x0 = f.t / f.n; f.t += n; x1 = Math.min(1, f.t / f.n); if (f.t >= f.n) this.fade = null; }
    else if (toLog !== this.logH) {
      const kNow = place(Z, Math.exp(this.logH)), kTo = place(Z, Math.exp(toLog)), far = Math.abs(kTo - kNow), dir = Math.sign(kTo - kNow);
      const most = (GLIDE * 2 * W * n) / sampleRate, want = far * (1 - Math.exp(-n / (0.06 * sampleRate)));
      if (!this.notes.length || far < 1e-4) this.logH = toLog;
      else if (want <= most) this.logH = Math.log(heightAt(Z, kNow + dir * want));
      else if (far <= 4 * W) this.logH = Math.log(heightAt(Z, kNow + dir * Math.min(far, most)));
      else {
        for (const note of this.notes) { note.was = { mid: note.mid, side: note.side }; note.mid = new Map(); note.side = new Map(); }
        this.logH = toLog; this.fade = { t: n, n: Math.round(FADE * sampleRate) }; x0 = 0; x1 = n / this.fade.n;
      }
    }
    const k1 = 1 - Math.exp(-n / (0.03 * sampleRate));
    this.width += (p.width - this.width) * k1; this.shape += (p.shape - this.shape) * k1; this.bright += (p.bright - this.bright) * k1;
    const T = Math.exp(this.logH);
    /** the window of zeros around a height: where it sits among zeta's zeros and the sister's, and how far "near" reaches */
    const frame = (T) => {
      const kc = place(Z, T), tLo = heightAt(Z, Math.max(0, kc - W)), tHi = heightAt(Z, kc + W);
      const jc = place(Lz, T), jLo = place(Lz, tLo), jHi = place(Lz, tHi), Ws = Math.max(1, jHi - jc, jc - jLo);   // the sides: the sister's zeros in the same stretch of the line
      const reach = REACH * W, k0 = Math.min(Z.length - 1, Math.max(0, Math.floor(kc))), k9 = Math.min(Z.length - 1, k0 + 1);
      const main = Math.min(Math.abs(1200 * Math.log2(Z[k0] / T)), Math.abs(1200 * Math.log2(Z[k9] / T)));
      return { T, kc, tLo, tHi, jc, jLo, jHi, Ws, reach, main };
    };
    const one = frame(T), top = Z[Z.length - 1] - 100;
    const { M, S, nm, ns, om, os } = this;
    M.fill(0); S.fill(0);
    const n0 = Math.sin((Math.PI / 2) * x0), n1 = Math.sin((Math.PI / 2) * x1), o0 = Math.cos((Math.PI / 2) * x0), o1 = Math.cos((Math.PI / 2) * x1);
    let voices = 0;
    for (const note of this.notes) {
      nm.fill(0); ns.fill(0);
      // Follow: the note's own height rises with its pitch (the knob's is A4's), so the primes come back at the same
      // moments on every key: a chord pulses together, and a groove can be timed to them
      const w = p.follow > 0.5 ? frame(Math.min(top, Math.max(Z[0], T * note.f / 440))) : one;
      const loudM = this.stack(Z, note.mid, note, w.T, W, w.kc, -1e9, 1e9, false, w.reach, w.main);
      const loudS = this.stack(Lz, note.side, note, w.T, w.Ws, w.jc, w.jLo, w.jHi, true, w.reach, w.main);
      note.fresh = false;
      this.render(note.mid, note.f, nm, n); this.render(note.side, note.f, ns, n);
      voices += note.mid.size + note.side.size;
      const was = note.was;
      if (was) {
        om.fill(0); os.fill(0);
        for (const v of was.mid.values()) v.to = v.w;
        for (const v of was.side.values()) v.to = v.w;
        this.render(was.mid, note.f, om, n); this.render(was.side, note.f, os, n);
        if (!this.fade) note.was = null;
      }
      // with the sides in step they come in once the pluck is over, so the pluck stays in the middle
      const span = note.f * (w.tHi - w.tLo) / w.T / 2, late = p.late > 0.5 ? p.phase : 0;
      const up = 1 / (Math.max(0.002, p.attack) * sampleRate), down = Math.exp(-6.9 / (Math.max(0.02, note.gone ? 0.02 : p.release) * sampleRate));
      let env = note.env, t = note.t;
      for (let i = 0; i < n; i++) {
        if (note.held) env = Math.min(1, env + up); else env *= down;
        let x = (t / sampleRate) * span / 2.5; if (x > 1) x = 1;
        const g = env * note.v, sister = 1 - late * (1 - x * x);
        if (was) {
          const gn = n0 + ((n1 - n0) * i) / n, go = o0 + ((o1 - o0) * i) / n;
          M[i] += (nm[i] * gn + om[i] * go) * g; S[i] += (ns[i] * gn + os[i] * go) * g * sister;
        } else { M[i] += nm[i] * g; S[i] += ns[i] * g * sister; }
        t++;
      }
      note.env = env; note.t = t;
      if ((!note.held && env < 1e-4) || (note.held && p.decay > 0 && Math.max(loudM, loudS) < 1e-4 && note.t > sampleRate / 10)) note.dead = true;
    }
    if (this.notes.some((x) => x.dead)) this.notes = this.notes.filter((x) => !x.dead);
    // brightness: one 12 dB low-pass on middle and sides alike
    const g = Math.tan(Math.PI * Math.min(this.bright, 0.45 * sampleRate) / sampleRate), kq = 1.4142, a1 = 1 / (1 + g * (g + kq)), a2 = g * a1, a3 = g * a2;
    const lp = this.lp, width = this.width;
    for (let i = 0; i < n; i++) {
      let v3 = M[i] - lp[1], v1 = a1 * lp[0] + a2 * v3, v2 = lp[1] + a2 * lp[0] + a3 * v3; lp[0] = 2 * v1 - lp[0]; lp[1] = 2 * v2 - lp[1]; const m = v2;
      v3 = S[i] * width - lp[3]; v1 = a1 * lp[2] + a2 * v3; v2 = lp[3] + a2 * lp[2] + a3 * v3; lp[2] = 2 * v1 - lp[2]; lp[3] = 2 * v2 - lp[3];
      const s = v2;
      let l = (m + s) * 0.12, r = (m - s) * 0.12;
      // a soft ceiling for the in-phase pluck, which is many times louder than the note it settles into
      const al = Math.abs(l), ar = Math.abs(r);
      if (al > 0.6) l = Math.sign(l) * (0.6 + 0.37 * Math.tanh((al - 0.6) / 0.37));
      if (ar > 0.6) r = Math.sign(r) * (0.6 + 0.37 * Math.tanh((ar - 0.6) / 0.37));
      L[i] = l; if (R !== L) R[i] = r;
    }
    if (++this.tick % 16 === 0) this.port.postMessage({ t: "state", height: T, notes: this.notes.length, voices });
    return true;
  }
}
registerProcessor("riemann-synth", RiemannSynth);

/** The end of the chain, behind reverb and echo: a soft ceiling, and what was heard goes back to the page for the WAV. */
class Tap extends AudioWorkletProcessor {
  constructor() { super(); this.l = new Float32Array(4096); this.r = new Float32Array(4096); this.n = 0; this.quiet = 1e9; }
  process(inputs, outputs) {
    const input = inputs[0], L = outputs[0][0], R = outputs[0][1] ?? L, n = L.length, a = input[0], b = input[1] ?? input[0];
    let peak = 0;
    for (let i = 0; i < n; i++) {
      let l = a ? a[i] : 0, r = b ? b[i] : 0; const al = Math.abs(l), ar = Math.abs(r);
      if (al > 0.7) l = Math.sign(l) * (0.7 + 0.28 * Math.tanh((al - 0.7) / 0.28));
      if (ar > 0.7) r = Math.sign(r) * (0.7 + 0.28 * Math.tanh((ar - 0.7) / 0.28));
      L[i] = l; if (R !== L) R[i] = r;
      if (al > peak) peak = al; if (ar > peak) peak = ar;
    }
    this.quiet = peak > 1e-4 ? 0 : this.quiet + n;      // only while there is something to hear
    if (this.quiet < sampleRate / 2) {
      this.l.set(L, this.n); this.r.set(R, this.n); this.n += n;
      if (this.n >= this.l.length) { this.port.postMessage({ t: "tap", l: this.l.slice(), r: this.r.slice() }); this.n = 0; }
    } else if (this.n) { this.port.postMessage({ t: "tap", l: this.l.slice(0, this.n), r: this.r.slice(0, this.n) }); this.n = 0; }
    return true;
  }
}
registerProcessor("riemann-tap", Tap);
