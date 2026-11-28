# zeta: the zeros, and how they become partials

Everything the synth knows about the Riemann zeta function, as files you can take into something else.

## The tables

`zeros.f32` and `zeros.json` hold the same two lists: the imaginary parts of the non-trivial zeros below height 6,100, ascending,

- 5,708 zeros of the Riemann zeta function ζ(s): 14.134725, 21.022040, 25.010858, …
- 7,052 zeros of the Dirichlet L-function L(s, χ₄) of the non-trivial character mod 4 (Dirichlet's beta function): 6.020949, 10.243770, 12.988098, …

as 32-bit floats. At height 6,100 a float is exact to 0.0005, a 2,000th of the average gap between two zeros: plenty for sound.

- `zeros.f32`: two little-endian 32-bit counts (zeta's, the L-function's), then zeta's zeros, then the L-function's.
- `zeros.json`: `{ height, zeta, l4, first, zetaZeros, l4Zeros }`, the two lists as base64 of the same floats.

## How they were computed

`zeros/` has the scripts (Python, `pip install python-flint numpy`):

- `zeta_zeros.py`: zeta's zeros from [Arb](https://arblib.org), which isolates them rigorously.
- `l4_zeros.py`: the L-function's zeros. Signs of its Hardy Z-function on a fine grid, from the Riemann-Siegel main sum where that is surely non-zero and from the exact function (Hurwitz zeta by Euler-Maclaurin) everywhere else; every zero refined on the exact function; samples compared with Arb; the count checked against the counting formula.
- `make_table.py`: the two lists, cut at a height, written as the two files above.

```bash
python3 zeros/zeta_zeros.py 12000 zeta_zeros.npy
python3 zeros/l4_zeros.py 12000
python3 zeros/make_table.py zeta_zeros.npy l4_zeros.npy 6100 .
```

## From zeros to partials: `partials.h`

Header only, C++17, no dependencies.

```cpp
#include "partials.h"

zeta::Zeros z = zeta::Zeros::fromBytes(data, size);       // the bytes of zeros.f32
zeta::Note note = zeta::partials(z, 1009.0, 16);          // 16 zeros around height 1,009
for (auto &p : note.middle) play(440.0 * p.ratio, p.weight);
for (auto &p : note.sides)  play(440.0 * p.ratio, p.weight);   // the L-function's zeros in the same stretch
```

The rule is one line: the zero at height γ, seen from a window centred at height T, is a partial at **frequency × γ / T**. The rest is a window:

- `place(g, T)`: where T sits among the zeros, as a fractional index. `heightAt(g, k)`: the inverse.
- `partials(z, T, voices, frequency)`: the zeros within a cosine window around T, 0.79 × `voices` zeros wide on each side (that wide, it spreads like `voices` equal voices). Each partial has its ratio and a weight; a set's weights have unit power. A partial far above the note is quieter (1 / ratio), which only matters at the bottom of the line, where it makes the bell. `sides` are the L-function's zeros between the same two heights. With `frequency` given, the sides lose their bottom under 160 Hz.
- Down the line a note would be two dozen equal partials over octaves, which is noise. So a partial further from the note than the window reaches at height 1,000 fades steeply, and beyond that only a zero that stands alone (no neighbour within a few semitones) keeps a quiet partial; the zero nearest the note always sounds. From 1,000 up this changes nothing. At the bottom it leaves the note and a few uneven partials, at 1.49, 1.77 and 2.15 times it: struck metal, somewhere between a gong and a detuned church bell.
- `spreadCents`: how far `voices` zeros in a row reach at this height. About 32 cents for 16 zeros at height 1,009; more than two octaves at the bottom of the line; 5 cents at 5,000.

Why it sounds the way it does:

- **The density.** The zeros near height T are on average 2π / ln(T / 2π) apart, so the relative spread of a fixed number of them shrinks like 1 / (T ln T). Height is one knob from bell to unison.
- **The repulsion.** Neighbouring zeros avoid each other (their gaps follow the GUE statistics of random matrices: Montgomery, Odlyzko). No two partials are close enough to beat slowly, which random detune produces all the time.
- **The primes.** Sum cos(γ t) over the zeros and the sum peaks at t = ln pᵏ for every prime power (the explicit formula, read as Fourier duality). Voices started in phase do exactly this sum, so a note comes back at the logarithm of the primes. For the L-function mod 4 the peak at an odd prime carries the character's sign, +1 for primes 4k+1 and −1 for 4k+3: with zeta in the middle and the L-function on the sides, those primes answer from the left and from the right.

The synth around this is `../dsp/synth.cpp`.

## Licence

The code is GPL-3.0-or-later like the rest of the repository. The tables are numbers anyone can compute; use them freely.
