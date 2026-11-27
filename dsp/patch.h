// A sound, whole: the synth's settings, the room's, and what plays it. And the knobs: every one is a position from
// 0 to 1 that maps to its value the way the web version's knob does (web/riemann-synth.js, KN), so a host's
// automation moves a knob the way a hand does.
#pragma once

#include "player.h"
#include "synth.h"

#include <cmath>

namespace riemann
{

struct Patch
{
    Settings sound;
    double reverb = 0.23, size = 0.5836, echo = 0.11; // amounts 0 to 1; size 0 to 1 is a hall of 0.6 to 6 seconds
    int etime = 2;                                    // where the echo's repeat of 2 lands, in sixteenths: 1 to 4
    GrooveSettings groove;
};

struct Preset
{
    const char *id, *category, *name;
    Patch patch;
};

namespace knob
{
struct Log
{
    double lo, hi;
    double to(double x) const { return lo * std::pow(hi / lo, x); }
    double from(double v) const { return std::log(v / lo) / std::log(hi / lo); }
};
struct Lin
{
    double lo, hi;
    double to(double x) const { return lo + (hi - lo) * x; }
    double from(double v) const { return (v - lo) / (hi - lo); }
};
/** Decay: 50 ms to 8 s, and at the very top the note holds (0). */
struct Decay
{
    double to(double x) const { return x >= 1 ? 0 : 0.05 * std::pow(160.0, x * 1000 / 999); }
    double from(double v) const { return v <= 0 ? 1 : 0.999 * std::log(v / 0.05) / std::log(160.0); }
};
constexpr Log height{14.134725, 6000}, bright{200, 16000}, attack{0.002, 2}, release{0.03, 5};
constexpr Lin shape{0, 1}, phase{0, 1}, width{0, 2}, amount{0, 1};
constexpr Decay decay{};
} // namespace knob

} // namespace riemann
