# zeta: the zeros, and how they become partials

Everything the synth knows about the Riemann zeta function, as files you can take into something else.

## The tables

`zeros.f32` and `zeros.json` hold the same two lists: the imaginary parts of the non-trivial zeros below height 6,100, ascending,

- 5,708 zeros of the Riemann zeta function ζ(s): 14.134725, 21.022040, 25.010858, …
- 7,052 zeros of the Dirichlet L-function L(s, χ₄) of the non-trivial character mod 4 (Dirichlet's beta function): 6.020949, 10.243770, 12.988098, …

as 32-bit floats, each the float nearest to the true height. At 6,100 floats are 0.0005 apart, so a value is within 0.00025 of the truth, under a 3,000th of the average gap between two zeros: plenty for sound.

- `zeros.f32`: two little-endian 32-bit counts (zeta's, the L-function's), then zeta's zeros, then the L-function's.
- `zeros.json`: `{ height, zeta, l4, first, zetaZeros, l4Zeros }`, the two lists as base64 of the same floats.

## How they were computed

`zeros/` has the scripts (Python, `pip install python-flint numpy`):

- `zeta_zeros.py`: zeta's zeros from [Arb](https://arblib.org), which isolates them rigorously.
- `l4_zeros.py`: the L-function's zeros. Signs of its Hardy Z-function on a fine grid, from the Riemann-Siegel main sum where it is far from zero (by a margin fitted to 400 samples compared with Arb) and from the exact function (Hurwitz zeta by Euler-Maclaurin) everywhere else; every zero refined on the exact function; samples compared with Arb; the count printed against the counting formula. This finds the zeros but does not by itself prove that none is missing: `../tests/zeros.py` checks the shipped tables' counts and a sample of their values independently.
- `make_table.py`: the two lists, cut at a height, written as the two files above.

From `zeta/`; `../web/zeros.json` is a copy of `zeros.json`.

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
zeta::Note note = zeta::partials(z, 1009.0, 16);          // a note at height 1,009, as wide as 16 voices
for (auto &p : note.middle) play(440.0 * p.ratio, p.weight);
for (auto &p : note.sides)  play(440.0 * p.ratio, p.weight);   // the L-function's zeros in the same stretch
```

The rule is one line: the zero at height γ, seen from a window centred at height T, is a partial at **frequency × γ / T**. The rest is a window:

- `place(g, T)`: where T sits among the zeros, as a fractional index. `heightAt(g, k)`: the inverse.
- `partials(z, T, voices, frequency)`: the zeros within a cosine window around T, 0.79 × `voices` zeros wide on each side (that wide, its power-weighted width is that of `voices` equal voices). Each partial has its ratio and a weight; a set's weights have unit power (the sides' before their 160 Hz cut; less where no zero is near the note). A partial far above the note is quieter (1 / ratio), which only matters at the bottom of the line, where it makes the bell. `sides` are the L-function's zeros between the same two heights. With `frequency` given, the sides lose their bottom under 160 Hz.
- Down the line a note would be two dozen equal partials over octaves, which is noise. So a partial further from the note than the window reaches at height 1,000 fades steeply, and beyond that only a zero that stands alone (no neighbour within a few semitones) keeps a quiet partial; the zero nearest the note always sounds. From 1,000 up this changes nothing. At the very bottom (height 14.13) it leaves the note, partials at 1.49 and 1.77 times it about 10 dB down, and a quieter group at 2.15, 2.33 and 2.66: struck metal, somewhere between a gong and a detuned church bell.
- `spreadCents`: how far `voices` zeros in a row reach at this height. About 32 cents for 16 zeros at height 1,009; more than two octaves at the bottom of the line; 5 cents at 5,000.

Why it sounds the way it does:

- **The density.** The zeros near height T are on average 2π / ln(T / 2π) apart, so the relative spread of a fixed number of them shrinks like 1 / (T ln T). Height is one knob from bell to unison.
- **The repulsion.** Neighbouring zeros avoid each other (their gaps follow the GUE statistics of random matrices: Montgomery, Odlyzko). No two partials sit much closer than the average gap (the closest two of sixteen are typically 0.4 of it apart), while random detune keeps putting a pair a twentieth of the gap apart, beating about eight times more slowly.
- **The primes.** Sum cos(γ t) over the zeros up to a height T and the sum has a sharp spike at t = ln n for every prime power n = pᵏ, of size about (T / 2π) · ln p / √n, pointing down: the primes enter the explicit formula (in Guinand and Weil's form) with a minus sign. Voices started in phase play a cosine-weighted window of this sum, moved up to the note. The note's envelope is |Σ wₖ e^(iγₖu)| with u = 2πft / T, so it comes back at t = T ln n / 2πf, until n nears T / 2π and the note fills in. For the L-function mod 4 the spike at n is multiplied by χ₄(n): the same as zeta's for n = 4k + 1, the opposite for n = 4k + 3, none at the powers of 2. With zeta in the middle and the L-function on the sides, both started in step, 5, 9 and 13 answer from the left, 3, 7 and 11 from the right, and 2, 4 and 8 from the middle.

The synth around this is `../dsp/synth.cpp`.

## Licence

The code is GPL-3.0-or-later like the rest of the repository. The tables are numbers anyone can compute; use them freely.
