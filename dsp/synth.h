// The Riemann synth's sound, in plain C++ (no framework): a port of the web version's audio worklet
// (web/riemann-synth-worklet.js), line for line where it matters, so both render the same samples.
// tests/parity proves that: the same presets rendered by both, compared.
//
// One note is a stack of voices, one per zero in a window on the critical line: voice k sounds at the note's
// pitch times gamma_k / height, so the window's centre is the note. Zeta's zeros are the middle, the zeros of
// the L-function mod 4 the sides (left = middle + sides).
#pragma once

#include "../zeta/partials.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace riemann
{

/** The settings of the sound, as the web version names them. */
struct Settings
{
    double height = 1000, phase = 0, width = 1, shape = 1, bright = 6000;
    double attack = 0.01, decay = 0, release = 0.3;
    int voices = 16;        // zeros a note: 16, 32 or 64
    bool late = false;      // the sides start in step too, a moment after the pluck (the Primes presets)
    bool follow = false;    // a note's own height rises with its pitch (the knob's is A4's): every note's primes return at the same moments
};

/** Something for the sound to do at a time: a note on or off by its id, or everything off. */
struct Event
{
    enum Kind { on, off, allOff, flush } kind = on;
    double at = -1;         // seconds on the sound's clock; under zero: now
    std::string id;
    double f = 440, v = 0.8;
};

class Synth
{
  public:
    static constexpr int block = 128;               // the web's render quantum: settings and events move once a block

    Synth(const zeta::Zeros &zeros, double sampleRate);

    Settings settings;                              // read at the start of every block
    void post(const Event &e);                      // as the worklet's port: applied at the next block if due
    /** One block of left and right. */
    void render(float *left, float *right);
    void reset();

    double seconds() const { return double(blocks) * block / sr; }
    int notes() const { return int(live.size()); }
    int voices() const { return voiceCount; }
    double heightNow() const;

  private:
    struct Voice
    {
        double ph = 0, w = 0, to = 0, ratio = 1, raw = -1, fade = 1, saw = 1; // saw: under 1, a voice far from the note turns to sine
    };
    using Stack = std::map<int, Voice>;             // by zero: the order the web's Map has too, as zeros only ever enter in order
    struct Note
    {
        std::string id;
        bool hasId = true;
        double f = 440, v = 0.8;
        bool held = true, gone = false, timed = false, fresh = true, dead = false, fading = false;
        double env = 0;
        long long t = 0;
        Stack mid, side, wasMid, wasSide;
    };

    void apply(const Event &e);
    double rand();
    double stack(const std::vector<float> &g, Stack &map, Note &note, double T, double W, double kc, double from, double to, bool side, double reach, double main);
    void voicesInto(Stack &map, double f0, float *buf);

    const zeta::Zeros &zeros;
    std::vector<float> gapZ, gapL;                  // for every zero, the cents to its nearer neighbour
    double sr;
    std::vector<Note> live;
    std::vector<Event> queue;
    std::uint32_t seed = 20261127u;
    double logH, width, shape, bright;
    bool fadeOn = false;
    long long fadeT = 0, fadeN = 1;
    long long blocks = 0;
    int voiceCount = 0;
    float M[block], S[block], nm[block], ns[block], om[block], os[block];
    double lp[4] = {0, 0, 0, 0};
    std::vector<std::vector<float>> saw;            // saw[m] holds 2^(9-m) overtones
    std::vector<float> sine;
};

} // namespace riemann
