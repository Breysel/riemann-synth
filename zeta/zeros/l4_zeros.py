# Zeros of the Dirichlet L-function of the character mod 4 (Dirichlet beta) on the critical line, 0 < t < T.
# Signs on a fine grid from the Riemann-Siegel main sum where it is surely non-zero and from the exact function
# (Hurwitz zeta by Euler-Maclaurin, double precision) everywhere else; every zero refined on the exact function;
# samples compared with Arb (python-flint); the count checked against the counting formula.
import numpy as np, flint, time, sys
from flint import arb
T = float(sys.argv[1]) if len(sys.argv) > 1 else 30000.0
START = float(sys.argv[2]) if len(sys.argv) > 2 else 25.0
ch = flint.dirichlet_char(4, 3)
def Zarb(t): return float(ch.hardy_z(arb(float(t))).real.mid())
def theta(t):
    z = 0.75 + 0.5j * np.asarray(t, dtype=float)
    lg = (z - 0.5) * np.log(z) - z + 0.5 * np.log(2 * np.pi) + 1 / (12 * z) - 1 / (360 * z**3) + 1 / (1260 * z**5) - 1 / (1680 * z**7)
    return 0.5 * t * np.log(4 / np.pi) + lg.imag
# Bernoulli numbers B2..B40 over (2j)!
from fractions import Fraction
from math import comb, factorial
B = [Fraction(1)]
for m in range(1, 41): B.append(-sum(comb(m + 1, k) * B[k] for k in range(m)) / (m + 1))
BF = [float(B[2 * j] / factorial(2 * j)) for j in range(1, 21)]
def hurwitz(s, a, N):
    """zeta(s, a) for an array s of similar height: N direct terms, then Euler-Maclaurin"""
    k = np.arange(N) + a
    out = np.exp(-np.outer(s, np.log(k))).sum(axis=1)
    x = N + a; xs = np.exp(-s * np.log(x))
    out += xs * x / (s - 1) + 0.5 * xs
    term = s * xs / x; 
    for j in range(1, 21):
        out += BF[j - 1] * term
        term = term * (s + 2 * j - 1) * (s + 2 * j) / (x * x)
    return out
def Zx(t):
    """the exact Hardy Z of L(s, chi_4) for an array t (t > 20), in batches of similar height"""
    t = np.asarray(t, dtype=float); out = np.empty_like(t); order = np.argsort(t)
    i = 0
    while i < len(t):
        N = int(t[order[i]] / 3) + 30
        size = max(8, int(4e6 / N)); idx = order[i:i + size]
        N = int(t[idx].max() / 3) + 30
        s = 0.5 + 1j * t[idx]
        L = np.exp(-s * np.log(4.0)) * (hurwitz(s, 0.25, N) - hurwitz(s, 0.75, N))
        out[idx] = (np.exp(1j * theta(t[idx])) * L).real
        i += size
    return out
def Z0(t):
    th = theta(t); out = np.zeros_like(t)
    for n in range(1, int(np.sqrt(4 * t.max() / (2 * np.pi))) + 1, 2):
        m = t >= 2 * np.pi * n * n / 4
        out[m] += (1.0 if n % 4 == 1 else -1.0) / np.sqrt(n) * np.cos(th[m] - t[m] * np.log(n))
    return 2 * out
rng = np.random.default_rng(1); ts = np.sort(rng.uniform(max(25, START), T, 400))
ex = np.array([Zarb(t) for t in ts]); mine = Zx(ts); ap = Z0(ts)
print('exact evaluator vs Arb, max abs diff:', np.abs(ex - mine).max(), flush=True)
assert np.abs(ex - mine).max() < 1e-7
err = np.abs(ex - ap); C = 1.8 * (err * ts**0.25).max()
print('main sum max err*t^.25:', (err * ts**0.25).max(), 'margin constant', C, flush=True)
h = 0.004; t0 = time.time()
def refine(a, b, fa, fb):
    for it in range(40):
        c = np.where(it % 3 == 2, 0.5 * (a + b), b - fb * (b - a) / np.where(fb != fa, fb - fa, 1))
        c = np.where((c > np.minimum(a, b)) & (c < np.maximum(a, b)), c, 0.5 * (a + b))
        fc = Zx(c); left = (fa > 0) != (fc > 0)
        b = np.where(left, c, b); fb = np.where(left, fc, fb); a = np.where(left, a, c); fa = np.where(left, fa, fc)
        if np.abs(b - a).max() < 1e-9: break
    return 0.5 * (a + b)
zeros = []
# below 25 the grid is evaluated with Arb directly
tl = np.arange(0.5, 25 + h, h) if START <= 25 else np.arange(0); zl = np.array([Zarb(x) for x in tl])
for i in np.nonzero((zl[:-1] > 0) != (zl[1:] > 0))[0]:
    a, b, fa, fb = tl[i], tl[i + 1], zl[i], zl[i + 1]
    for _ in range(50):
        c = 0.5 * (a + b); fc = Zarb(c)
        if (fa > 0) != (fc > 0): b, fb = c, fc
        else: a, fa = c, fc
    zeros.append(0.5 * (a + b))
lo = START; nweak = 0
while lo < T:
    hi = min(lo + 500.0, T)
    t = np.arange(lo, hi + h, h); z = Z0(t)
    weak = np.abs(z) <= C / t**0.25
    if weak.any(): z[weak] = Zx(t[weak]); nweak += int(weak.sum())
    i = np.nonzero((z[:-1] > 0) != (z[1:] > 0))[0]
    a, b = t[i], t[i + 1]; fa, fb = Zx(a), Zx(b)
    ok = (fa > 0) != (fb > 0)
    if not ok.all(): print('  brackets the exact function does not confirm:', int((~ok).sum()), flush=True)
    zeros += list(refine(a[ok], b[ok], fa[ok], fb[ok]))
    lo = hi
    print(f'{hi:9.1f} zeros {len(zeros)} exact grid points {nweak} {time.time()-t0:6.0f}s', flush=True)
zs = np.array(sorted(zeros)); zs = zs[np.concatenate([[True], np.diff(zs) > 1e-7])]
np.save('l4_zeros.npy' if START <= 25 else f'l4_zeros_{int(START)}_{int(T)}.npy', zs)
cnt = np.arange(1, len(zs)) + (0 if START <= 25 else int(round(theta(np.array([zs[0] - 1e-6]))[0] / np.pi))); mid = 0.5 * (zs[1:] + zs[:-1]); S = cnt - theta(mid) / np.pi
print('zeros', len(zs), 'first', zs[:4], 'last', zs[-1])
print('S mean/min/max:', S.mean(), S.min(), S.max(), 'last-2000 mean', S[-2000:].mean(), 'min gap', np.diff(zs).min())
