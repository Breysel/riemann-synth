// Zeros of Riemann's zeta function and of the Dirichlet L-function mod 4, and how a stretch of them becomes the
// partials of a note. Header only, plain C++17, no dependencies: take it into anything.
//
//   zeta::Zeros z = zeta::Zeros::fromBytes(data, size);      // zeta/zeros.f32, made by zeta/zeros/make_table.py
//   auto note = zeta::partials(z, 1009.0, 16);                // 16 zeros around height 1,009
//   for (auto &p : note.middle) play(frequency * p.ratio, p.weight);
//
// The idea: a window of consecutive zeros around a height T on the critical line. Zero gamma_k becomes a partial at
// (note's frequency) * gamma_k / T, so the window's centre is the note. Low on the line the zeros are far apart (a
// bell); they crowd together as T grows, about 2 pi / ln(T / 2 pi) apart, so the same number of zeros spans less and
// less (struck metal, then a unison). The zeros repel each other: two partials almost never sit as close as random detune puts them.
// The sister function's zeros in the same stretch make a second set of partials with the same habits in other places.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace zeta
{

struct Zeros
{
    std::vector<float> zeta; // imaginary parts of zeta's zeros on the critical line, ascending
    std::vector<float> l4;   // the same for the Dirichlet L-function of the character mod 4

    /** zeros.f32: two little-endian 32-bit counts, then zeta's zeros, then the L-function's, as 32-bit floats. */
    static Zeros fromBytes(const void *data, std::size_t size)
    {
        Zeros z;
        const auto *b = static_cast<const unsigned char *>(data);
        auto u32 = [&](std::size_t at) { return std::uint32_t(b[at]) | std::uint32_t(b[at + 1]) << 8 | std::uint32_t(b[at + 2]) << 16 | std::uint32_t(b[at + 3]) << 24; };
        if (size < 8)
            return z;
        const std::size_t nz = u32(0), nl = u32(4);
        if (size < 8 + 4 * (nz + nl))
            return z;
        auto f32 = [&](std::size_t at) { const std::uint32_t u = u32(at); float f; std::memcpy(&f, &u, 4); return f; };
        z.zeta.resize(nz);
        z.l4.resize(nl);
        for (std::size_t i = 0; i < nz; ++i)
            z.zeta[i] = f32(8 + 4 * i);
        for (std::size_t i = 0; i < nl; ++i)
            z.l4[i] = f32(8 + 4 * (nz + i));
        return z;
    }
};

/** Where a height sits among the zeros g, as a fractional index (5.5 = halfway between zero 5 and zero 6). */
inline double place(const std::vector<float> &g, double T)
{
    int lo = 0, hi = int(g.size()) - 1;
    if (T <= g[0])
        return (T - g[0]) / (double(g[1]) - g[0]);
    if (T >= g[size_t(hi)])
        return hi + (T - g[size_t(hi)]) / (double(g[size_t(hi)]) - g[size_t(hi) - 1]);
    while (hi - lo > 1)
    {
        const int mid = (lo + hi) >> 1;
        if (g[size_t(mid)] <= T)
            lo = mid;
        else
            hi = mid;
    }
    return lo + (T - g[size_t(lo)]) / (double(g[size_t(hi)]) - g[size_t(lo)]);
}

/** The height at a fractional index, the inverse of place. */
inline double heightAt(const std::vector<float> &g, double k)
{
    const int n = int(g.size()) - 1;
    if (k <= 0)
        return g[0] + k * (double(g[1]) - g[0]);
    if (k >= n)
        return g[size_t(n)] + (k - n) * (double(g[size_t(n)]) - g[size_t(n) - 1]);
    const int i = int(std::floor(k));
    return g[size_t(i)] + (k - i) * (double(g[size_t(i) + 1]) - g[size_t(i)]);
}

struct Partial
{
    int zero;      // which zero, counted from 0
    double ratio;  // its frequency over the note's
    double weight; // its level; a set's weights have unit power (less, where no zero is near the note)
};

struct Note
{
    std::vector<Partial> middle, sides;
    double spreadCents; // how far `voices` zeros in a row reach here, from the first to the last
};

/**
 * The partials of one note at height T. `voices` is how many zeros it spreads like (a cosine window 0.79 * voices
 * wide on each side spreads like that many equal voices). Far above the note a partial is quieter (it only matters
 * at the bottom of the line). With `frequency` given, the sides lose their bottom under 160 Hz.
 *
 * Down the line the zeros are far apart, and two dozen equal partials over octaves are noise, not a note. So a partial
 * further from the note than the window reaches at height 1,000 (2.5 cents a zero) fades steeply, and from there on only
 * a zero that stands alone, with no neighbour within a few semitones, keeps a quiet partial of its own. The zero nearest
 * the note always sounds in full. From 1,000 up this changes nothing; at the bottom it leaves the note and a few uneven
 * partials (1, 1.49, 1.77, 2.15 ...): struck metal, somewhere between a gong and a detuned church bell.
 */
inline Note partials(const Zeros &z, double T, int voices, double frequency = 0)
{
    const double pi = 3.141592653589793;
    const double W = 0.79 * voices, kc = place(z.zeta, T);
    const double tLo = heightAt(z.zeta, std::max(0.0, kc - W)), tHi = heightAt(z.zeta, kc + W);
    const double jc = place(z.l4, T), jLo = place(z.l4, tLo), jHi = place(z.l4, tHi), Ws = std::max({1.0, jHi - jc, jc - jLo});
    const int k0 = std::min(int(z.zeta.size()) - 1, std::max(0, int(std::floor(kc)))), k9 = std::min(int(z.zeta.size()) - 1, k0 + 1);
    const double reach = 2.5 * W, main = std::min(std::abs(1200 * std::log2(z.zeta[size_t(k0)] / T)), std::abs(1200 * std::log2(z.zeta[size_t(k9)] / T)));
    auto ramp = [](double x, double lo, double hi) { return x <= lo ? 0.0 : x >= hi ? 1.0 : (x - lo) / (hi - lo); };
    auto gap = [](const std::vector<float> &g, int k) { // the cents from a zero to its nearer neighbour
        const double up = k + 1 < int(g.size()) ? 1200 * std::log2(double(g[size_t(k) + 1]) / g[size_t(k)]) : 1e9, down = k > 0 ? 1200 * std::log2(double(g[size_t(k)]) / g[size_t(k) - 1]) : 1e9;
        return std::min(up, down);
    };
    auto part = [&](const std::vector<float> &g, double c, double w, double from, double to, bool side) {
        std::vector<Partial> out;
        double power = 0, most = 0;
        const int lo = std::max(0, int(std::ceil(std::max(from, c - w) + 1e-9))), hi = std::min(int(g.size()) - 1, int(std::floor(std::min(to, c + w) - 1e-9)));
        for (int k = lo; k <= hi; ++k)
        {
            const double ratio = g[size_t(k)] / T, tilt = ratio > 1 ? 1 / ratio : 1;
            double weight = std::cos((pi / 2) * (k - c) / w) * tilt;
            const double off = std::abs(1200 * std::log2(ratio)), far = off - main;
            most = std::max(most, weight * weight);
            if (far > reach)
                weight *= std::pow(reach / far, 4) + ramp(gap(g, k), 60, 300) * ramp(off, 150, 450) * (ratio > 1 ? 0.5 : 0.25);
            power += weight * weight;
            if (side && frequency > 0)
            {
                const double q = std::pow(frequency * ratio / 160, 2);
                weight *= q / std::sqrt(1 + q * q);
            }
            out.push_back({k, ratio, weight});
        }
        power = std::max(power, most); // a set with nothing near the note stays quiet: it is not made as loud as a full stack
        const double norm = power > 0 ? 1 / std::sqrt(power) : 0;
        for (auto &p : out)
            p.weight *= norm;
        return out;
    };
    Note note;
    note.middle = part(z.zeta, kc, W, -1e9, 1e9, false);
    note.sides = part(z.l4, jc, Ws, jLo, jHi, true);
    const double from = std::max(0.0, kc - (voices - 1) / 2.0);
    note.spreadCents = 1200 * std::log2(heightAt(z.zeta, from + voices - 1) / heightAt(z.zeta, from));
    return note;
}

} // namespace zeta
