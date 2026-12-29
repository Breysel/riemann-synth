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

/** The partition for a rate: a fixed length in time, not in samples (512 samples up to 50 kHz, 1,024 up to 100, 2,048
    up to 200, 4,096 above), so the cost per second grows with the rate, not with its square. */
int partitionFor(double sampleRate);

/**
 * One channel of convolution with a long response, in equal partitions of B samples (the FFT is twice that). It answers
 * B samples late, and the responses start with more silence than that, so the silence is cut and nothing arrives late.
 * A response whose silent start is shorter than the partition asked for gets a smaller one, down to 512 (and only below
 * that, at rates under 44.1 kHz, does it arrive late). The work for a partition is spread over the samples before it is due.
 */
class Convolver
{
  public:
    static constexpr int SMALLEST = 512;

    /** `response` without its first B samples (they must be silent); B is `wanted`, or smaller if the silence is shorter */
    explicit Convolver(const std::vector<float> &response, int wanted = SMALLEST);
    void clear();
    void process(const float *in, float *out, int count);
    int partition() const { return B; }
    /** samples the answer comes late: none, unless even 512 is longer than the response's silent start */
    int late() const { return cut ? 0 : B; }
    static int lead(const std::vector<float> &response); // silent samples at the start
    /** the partition a response gets when `wanted` is asked for */
    static int fit(const std::vector<float> &response, int wanted);
    /** A fresh one takes over what `from` (same partition) has heard, and goes on from there with its own response:
        until the next partition it hands out what `from` would have, then its own answer to all that input. */
    void takeOver(const Convolver &from);

  private:
    struct Fft;
    void boundary();
    void accumulate(int upTo);
    static bool zero(const float *re, const float *im, int count);

    int B = SMALLEST, N = 2 * SMALLEST, cut = 0;
    const Fft *fft = nullptr;
    int K = 0;                    // partitions
    std::vector<float> Hr, Hi;    // the response's partitions, as spectra: K * (B + 1)
    std::vector<float> Xr, Xi;    // the last K input spectra, a ring
    // A partition that is all zeros (the echo's silence before the repeat of 2, and between the first few repeats; an
    // input that was silent) adds a zero to every bin, which leaves the sum as it was: it is left out of the work.
    // (Only a bin whose sum is itself zero could tell, by the sign of that zero, and only with tiny numbers flushed to
    // zero, as in the plugin: no render or check has shown one.)
    std::vector<char> hZero, xZero;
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
    /** The last echo handed over, by number (counting from 1), for `hold`. */
    int echoMade() const { return lastEcho.load(); }
    /** On the sound's thread: the echo of that number (0: none) is silent, made for a tempo the song doesn't have (a
        new instance's guess); it neither sounds nor listens, and the next one comes in through the fade a swap uses. */
    void hold(int echoNumber) { echoHeld = echoNumber; }

    /** In place, any number of samples. `smooth` off: levels jump (an offline render, as the web version's). */
    void process(float *left, float *right, int count, bool smooth = true);
    void clear();

  private:
    struct Stereo
    {
        Stereo(const Impulse &i, int partition, int number) : l(i.left, partition), r(i.right, partition), id(number) {}
        Convolver l, r;
        const int id;
    };
    static bool take(std::atomic<Stereo *> &next, std::unique_ptr<Stereo> &now, std::atomic<Stereo *> &old, float &duck, bool smooth);
    static void hand(std::atomic<Stereo *> &slot, Stereo *s);

    static constexpr int CHUNK = 512; // samples the room works through at a time

    double sr;
    int part;                          // the partition for this rate
    std::unique_ptr<Stereo> hall, echoes;
    std::atomic<Stereo *> hallNext{nullptr}, echoNext{nullptr}, hallOld{nullptr}, echoOld{nullptr};
    std::atomic<int> made{0}, lastEcho{0}, echoHeld{0};
    // A new echo while one plays and listens takes over what it has heard, and the two cross-fade: the old one runs on
    // until its last partition is out and 256 samples more. So the repeats of what was played carry on through a change.
    std::unique_ptr<Stereo> echoFading;
    int fadeAt = 0, fadeLength = 0;
    double hallLevel = -1, echoLevel = -1;
    float hallDuck = 1, echoDuck = 1;
    bool echoIdle = false, hallIdle = false;
    std::vector<float> el, er, hl, hr, fl, fr;
};

} // namespace riemann
