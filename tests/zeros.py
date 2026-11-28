#!/usr/bin/env python3
"""Checks the shipped zero tables against independent computation:  python3 tests/zeros.py  (needs numpy and mpmath)

zeta/zeros.f32, zeta/zeros.json and web/zeros.json: the format zeta/README.md gives, the copies identical, every list
ascending and below the height; the counts (zeta's against mpmath's Riemann-von Mangoldt count, both against the
counting formula: a missing or doubled zero moves S(t) = N(t) - theta(t)/pi by one for good); and a sample of values
recomputed with mpmath, each of which must be the nearest 32-bit float to the true height. An optional argument is the
repository's root (default: this file's parent's parent)."""
import base64, json, struct, sys, time
from pathlib import Path
import mpmath, numpy as np

ROOT = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parent.parent
mpmath.mp.dps = 20
started, failed = time.time(), []

def check(ok, what):
    print(('ok    ' if ok else 'FAIL  ') + what, flush=True)
    if not ok: failed.append(what)

# ---------- format and copies ----------
raw = (ROOT / 'zeta/zeros.f32').read_bytes()
nz, nl = struct.unpack('<II', raw[:8])
check(len(raw) == 8 + 4 * (nz + nl), f'zeros.f32: two counts ({nz}, {nl}) and {nz + nl} floats, nothing else')
zeta32 = np.frombuffer(raw, '<f4', nz, 8); l432 = np.frombuffer(raw, '<f4', nl, 8 + 4 * nz)
js = (ROOT / 'zeta/zeros.json').read_bytes(); j = json.loads(js)
check(sorted(j) == sorted(['height', 'zeta', 'l4', 'first', 'zetaZeros', 'l4Zeros']), 'zeros.json: { height, zeta, l4, first, zetaZeros, l4Zeros }')
check(base64.b64decode(j['zetaZeros']) == zeta32.tobytes() and base64.b64decode(j['l4Zeros']) == l432.tobytes()
      and (j['zeta'], j['l4']) == (nz, nl), 'zeros.json holds the same floats and counts as zeros.f32')
check(np.allclose(j['first'], zeta32[:3], rtol=0, atol=2e-6), f'zeros.json first: {j["first"]} (rounded from the exact heights)')
check((ROOT / 'web/zeros.json').read_bytes() == js, 'web/zeros.json is identical to zeta/zeros.json')
H = float(j['height']); zeta, l4 = zeta32.astype(float), l432.astype(float)
for name, g in (('zeta', zeta), ('L4', l4)):
    check(bool(np.all(np.diff(g) > 0)) and 0 < g[0] and g[-1] < H, f'{name}: {len(g)} zeros, strictly ascending, between 0 and {H:g}')

# ---------- counts ----------
# zeta: mpmath's count (Gram points and Rosser's rule) at every 100 up to the height
bad = [T for T in range(100, int(H) + 1, 100) if mpmath.nzeros(T) != np.searchsorted(zeta, T)]
check(not bad, f'zeta: table count = mpmath.nzeros(T) at T = 100, 200, ..., {int(H)}' + (f' (differs at {bad})' if bad else ''))
check(mpmath.zetazero(nz + 1).imag > H, f'zeta: zero number {nz + 1} lies above {H:g}')
# both: S(t) = N(t) - theta(t)/pi (- 1 for zeta's pole) between consecutive zeros has mean 0 over any long stretch and stays
# small; one missing zero would shift it by -1 from there on, a doubled one by +1
theta = {'zeta': lambda t: float(mpmath.siegeltheta(t)) + np.pi,
         'L4': lambda t: float(t / 2 * mpmath.log(4 / mpmath.pi) + mpmath.loggamma(0.75 + 0.5j * t).imag)}
for name, g in (('zeta', zeta), ('L4', l4)):
    mid = (g[1:] + g[:-1]) / 2
    S = np.arange(1, len(g)) - np.array([theta[name](t) for t in mid]) / np.pi
    means = [S[(mid >= a) & (mid < a + 500)].mean() for a in range(0, int(H), 500)]
    check(max(map(abs, means)) < 0.15 and np.abs(S).max() < 1.5,
          f'{name}: |S(t)| between zeros at most {np.abs(S).max():.2f}, its mean over every 500 within {max(map(abs, means)):.3f} of 0')

# ---------- values ----------
def nearest_float(true, table):
    return np.float32(true) == np.float32(table)

def chi4_Z(t):  # Hardy's Z-function of L(s, chi_4): real, zero exactly where L(1/2 + it) is
    th = t / 2 * mpmath.log(4 / mpmath.pi) + mpmath.loggamma(0.75 + 0.5j * t).imag
    return float((mpmath.exp(1j * th) * mpmath.dirichlet(mpmath.mpc(0.5, t), [0, 1, 0, -1])).real)

def chi4_zero(x):  # the zero within half a float's step of x: a sign change there, then the secant method (Illinois)
    a, b = x - 0.0005, x + 0.0005; fa, fb = chi4_Z(a), chi4_Z(b)
    if (fa > 0) == (fb > 0): return None
    for _ in range(30):
        c = b - fb * (b - a) / (fb - fa); fc = chi4_Z(c); step = abs(c - b)
        if (fc > 0) == (fb > 0): fa /= 2
        else: a, fa = b, fb
        b, fb = c, fc
        if step < 1e-9 or fc == 0: break
    return b

def sample(n, *ranges):  # zero numbers (from 1): the first and last few, some around chosen heights, some at random
    rng, picks = np.random.default_rng(1), set(range(1, 6)) | set(range(n - 4, n + 1))
    for g in ranges: picks |= set(range(g - 2, g + 3))
    return sorted(picks | set(int(i) for i in rng.integers(1, n + 1, 10)))

near = lambda g, T: int(np.searchsorted(g, T))
picks = sample(nz, near(zeta, 1000), near(zeta, 1009), near(zeta, 5000), near(zeta, 6000))
true = [float(mpmath.zetazero(k).imag) for k in picks]
check(all(nearest_float(r, zeta[k - 1]) for k, r in zip(picks, true)),
      f'zeta: {len(picks)} zeros from mpmath.zetazero, each the table\'s float; largest difference '
      f'{max(abs(r - zeta[k - 1]) for k, r in zip(picks, true)):.6f}')
picks = sample(nl, near(l4, 1000), near(l4, 5000), near(l4, 6000))
found = [(k, chi4_zero(l4[k - 1])) for k in picks]
check(all(r is not None and nearest_float(r, l4[k - 1]) for k, r in found),
      f'L4: {len(picks)} zeros, a sign change of Z within 0.0005 of each, refined: each the table\'s float; largest difference '
      f'{max(abs(r - l4[k - 1]) for k, r in found if r is not None):.6f}')
ts = np.arange(l4[-1] + 0.01, H, 0.02); zs = [chi4_Z(t) for t in ts]
check(all((a > 0) == (b > 0) for a, b in zip(zs, zs[1:])), f'L4: no sign change of Z between the last zero ({l4[-1]:.4f}) and {H:g}')

print(f'{len(failed)} failed, {time.time() - started:.0f} s')
sys.exit(1 if failed else 0)
