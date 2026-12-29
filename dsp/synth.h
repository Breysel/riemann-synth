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
#include <memory>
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
    double bend = 0;                                // the pitch wheel, in semitones: moves every voice's pitch, nothing else (the plugin's alone, the web page has no wheel)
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
        int k = 0;              // the zero
        int mip = 0;            // the saw table for the frequency `mipF`
        double ph = 0, w = 0, to = 0, ratio = 1, raw = -1, fade = 1, saw = 1; // saw: under 1, a voice far from the note turns to sine
        double mipF = -1;
    };
    /** A note's voices, by zero: the order the web's Map has too, as zeros only ever enter in order. A sorted list
        whose room is made up front, so a voice that comes in takes no memory on the sound's thread. */
    using Stack = std::vector<Voice>;
    static constexpr int ROOM = 160;                // the most voices one set needs: 151, the sides of 64 zeros a note
    /** What stack() worked out last time, and from what. With nothing it depends on moved since (a held note, no
        decay, the same window, no voice gone), it would work out the very same numbers: they are used as they are. */
    struct Memo
    {
        bool valid = false;
        double T = 0, W = 0, kc = 0, from = 0, to = 0, reach = 0, main = 0, decay = 0, loud = 0;
    };
    struct Note
    {
        std::string id;
        bool hasId = true;
        double f = 440, v = 0.8;
        bool held = true, gone = false, timed = false, fresh = true, dead = false, fading = false;
        double env = 0;
        long long t = 0;
        Stack mid, side, wasMid, wasSide;
        Memo memoMid, memoSide;
    };

    void apply(const Event &e);
    double rand();
    double stack(const std::vector<float> &g, Stack &map, Memo &memo, Note &note, double T, double W, double kc, double from, double to, bool side, double reach, double main);
    void voicesInto(Stack &map, double f0, double f1, float *buf);
    Note *newNote();

    const zeta::Zeros &zeros;
    std::vector<float> gapZ, gapL;                  // for every zero, the cents to its nearer neighbour
    double sr;
    // The notes are made up front and used again, room for their voices and all: playing takes no memory. Only a
    // pile-up past 32 notes at once makes one more (the note limit keeps a player well under that).
    std::vector<std::unique_ptr<Note>> made;
    std::vector<Note *> live, spare;                // the notes sounding, in the order they started; the ones free
    std::vector<Event> queue, due;
    std::uint32_t seed = 20261127u;
    double logH, width, shape, bright, bent;        // bent: where the pitch wheel's glide is, in semitones
    bool fadeOn = false;
    long long fadeT = 0, fadeN = 1;
    long long blocks = 0;
    int voiceCount = 0;
    float M[block], S[block], nm[block], ns[block], om[block], os[block];
    double lp[4] = {0, 0, 0, 0};
    /** The saw tables (saw[m] holds 2^(9-m) overtones) and the sine, as the voices read them: for every place j the
        table's value and the step to the next, as doubles (the very numbers the voice loop worked out from the 32-bit
        tables every sample). The same for every instance: made once. */
    struct Tables
    {
        std::vector<std::vector<double>> saw;
        std::vector<double> sine;
    };
    static const Tables &tables();
    const Tables &tab = tables();
};

} // namespace riemann
