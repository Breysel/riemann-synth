// The room behind the synth, in plain C++: a hall and the prime echo, as the web version wires them
// (web/riemann-synth.js: hallSound, echoSound, wire), then the soft ceiling of its last stage.
//
//   out = ceiling( dry + echoLevel * echo(dry) + hallLevel * hall(dry + echoLevel * echo(dry)) )
//
// Both are convolutions with a long impulse response. The hall is decaying noise; the echo is one repeat at the
// logarithm of every prime power n up to 60,000, as loud as ln p / n: primes one above a multiple of four answer
// left, three above answer right.
#pragma once

#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

namespace riemann
{

/** A stereo impulse response. */
struct Impulse
{
    std::vector<float> left, right;
};

/** The hall: decaying noise, a different one for each ear, without its bottom and its top. Normalised as a browser does. */
Impulse hallSound(double seconds, double sampleRate);
/** The prime echo; `sixteenths` is where the repeat of 2 lands, in sixteenth notes of `secondsPerSixteenth`. */
Impulse echoSound(double sixteenths, double secondsPerSixteenth, double sampleRate);
inline double hallSeconds(double size) { return 0.6 * std::pow(10.0, size); } // the Size knob, 0 to 1: 0.6 to 6 seconds

/**
 * One channel of convolution with a long response, in equal partitions of 512 samples. It answers 512 samples late,
 * and both responses start with more silence than that, so the silence is cut and nothing arrives late.
 * The work for a partition is spread over the samples before it is due.
 */
class Convolver
{
  public:
    static constexpr int B = 512, N = 2 * B;

    /** `response` without its first B samples (they must be silent) */
    explicit Convolver(const std::vector<float> &response);
    void clear();
    void process(const float *in, float *out, int count);
    static int lead(const std::vector<float> &response); // silent samples at the start

  private:
    void boundary();
    void accumulate(int upTo);

    int K = 0;                    // partitions
    std::vector<float> Hr, Hi;    // the response's partitions, as spectra: K * (B + 1)
    std::vector<float> Xr, Xi;    // the last K input spectra, a ring
    std::vector<float> accR, accI, last, next, outBuf, re, im;
    int p = 0, head = 0, done = 0;
};

class Room
{
  public:
    explicit Room(double sampleRate);
    ~Room();

    // levels as the knobs give them (0 to 1); they move smoothly
    double reverb = 0.23, echo = 0.11;

    /** A new hall or echo, made on any thread but the sound's; the sound takes it at its next block. */
    void setHall(double seconds);
    void setEcho(double sixteenths, double secondsPerSixteenth);
    /** True once the responses asked for are the ones playing. */
    bool settled() const { return !hallNext.load() && !echoNext.load(); }

    /** In place, any number of samples. `smooth` off: levels jump (an offline render, as the web version's). */
    void process(float *left, float *right, int count, bool smooth = true);
    void clear();

  private:
    struct Stereo
    {
        Stereo(const Impulse &i) : l(i.left), r(i.right) {}
        Convolver l, r;
    };
    static bool take(std::atomic<Stereo *> &next, std::unique_ptr<Stereo> &now, std::atomic<Stereo *> &old, float &duck, bool smooth);
    static void hand(std::atomic<Stereo *> &slot, Stereo *s);

    double sr;
    std::unique_ptr<Stereo> hall, echoes;
    std::atomic<Stereo *> hallNext{nullptr}, echoNext{nullptr}, hallOld{nullptr}, echoOld{nullptr};
    double hallLevel = -1, echoLevel = -1;
    float hallDuck = 1, echoDuck = 1;
    bool echoIdle = false, hallIdle = false;
    std::vector<float> el, er, hl, hr;
};

} // namespace riemann
