// An export of a song whose tempo moves (audit 2026-11-30, first tester): the plugin's processor driven as a host
// exports, with a tempo ramp, against the same song exported at one tempo and played in real time.
//
// What a player expects: the export sounds like the song played. Measured in REAPER 7.50 (Linux, 30 Nov): while the
// tempo moved, the exported echo was missing entirely (the export with Echo at 0 was the same samples), and the export
// ran at about the speed of sound (16 s for 17.5 s of song, against 2.5 s at one tempo). Played in real time, the echo
// was there.
//
//   cmake -S tests/stress -B build-stress -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build-stress --target export-ramp
//   build-stress/export-ramp_artefacts/Release/export-ramp      (exit 1 if a check fails)
//
// Why it went wrong (to 1 Dec): an export made a new echo whenever the tempo moved by 0.005 bpm, on a ramp every block,
// and every new echo started from silence, so no repeat ever came out. Now (plugin/src/Processor.cpp, echoRule) a new
// echo is made at most every 100 ms of the song and only 0.5% away from the last, the same in an export and played;
// and it takes over what the old one has heard and the two cross-fade (dsp/room.cpp), so the repeats carry on.
//
// What must hold: played and exported, the echo after each chord within 2 dB of the export at one tempo; the export
// about as costly as one at one tempo; two exports the same samples. Played runs at the speed of sound.
#include "../../plugin/src/Processor.h"

#include <juce_events/juce_events.h>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <thread>
#include <vector>

namespace
{
/** a host's song: the tempo goes from `from` to `to` bpm in a straight line over `rampSeconds`, then stays */
struct RampHead : juce::AudioPlayHead
{
    double from = 100, to = 140, rampSeconds = 16, sr = 48000;
    long long samples = 0;
    double bpmAt(double t) const { return t >= rampSeconds ? to : from + (to - from) * t / rampSeconds; }
    double ppqAt(double t) const
    {
        const double r = std::min(t, rampSeconds), ramp = (from * r + (to - from) * r * r / (2 * rampSeconds)) / 60;
        return ramp + (t > rampSeconds ? (t - rampSeconds) * to / 60 : 0);
    }
    juce::Optional<PositionInfo> getPosition() const override
    {
        const double t = double(samples) / sr;
        PositionInfo i;
        i.setBpm(bpmAt(t));
        i.setPpqPosition(ppqAt(t));
        i.setIsPlaying(true);
        i.setTimeInSamples(samples);
        i.setTimeSignature(TimeSignature{4, 4});
        i.setPpqPositionOfLastBarStart(std::floor(ppqAt(t) / 4) * 4);
        return i;
    }
};

struct Result
{
    double share[2]{}; // what follows each chord, 0.6 to 3 s after it, against the chord, in dB
    double msPerBlock = 0, songSeconds = 0;
    std::vector<float> out;
};

const double CHORDS[2] = {0.6, 8.0}; // seconds: a short Fm7 at each

Result run(bool exporting, bool ramp)
{
    const double sr = 48000, seconds = 13;
    const int block = 512;
    RampHead head;
    head.sr = sr;
    if (!ramp)
        head.from = head.to = 120;
    RiemannProcessor p;
    p.setPlayHead(&head);
    p.setNonRealtime(exporting);
    p.setCurrentProgram(1); // Primes as an echo
    for (auto *q : p.getParameters())
        if (q->getName(32) == "Reverb")
            q->setValue(0.f); // the hall off: what follows a chord is then the echo alone
    p.setRateAndBufferSizeDetails(sr, block);
    p.prepareToPlay(sr, block);

    std::vector<float> out;
    juce::AudioBuffer<float> buf(2, block);
    juce::MidiBuffer midi;
    const int notes[] = {53, 56, 60, 63};
    double busy = 0;
    const long long total = (long long)(seconds * sr);
    const auto start = std::chrono::steady_clock::now();
    for (long long at = 0; at < total; at += block)
    {
        if (!exporting) // played: at the speed of sound
            std::this_thread::sleep_until(start + std::chrono::microseconds((long long)(at / sr * 1e6)));
        midi.clear();
        for (double c : CHORDS)
            for (int edge = 0; edge < 2; ++edge)
            {
                const long long s = (long long)std::llround((c + edge * 0.1) * sr);
                if (s >= at && s < at + block)
                    for (int m : notes)
                        midi.addEvent(edge ? juce::MidiMessage::noteOff(1, m) : juce::MidiMessage::noteOn(1, m, juce::uint8(100)), int(s - at));
            }
        const auto t0 = std::chrono::steady_clock::now();
        p.processBlock(buf, midi);
        busy += std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        out.insert(out.end(), buf.getReadPointer(0), buf.getReadPointer(0) + block);
        head.samples += block;
    }
    p.releaseResources();

    auto rms = [&](double a, double b) {
        double s = 0;
        const size_t i0 = size_t(a * sr), i1 = std::min(out.size(), size_t(b * sr));
        for (size_t i = i0; i < i1; ++i)
            s += double(out[i]) * out[i];
        return std::sqrt(s / double(std::max<size_t>(1, i1 - i0)));
    };
    Result r;
    for (int k = 0; k < 2; ++k)
        r.share[k] = 20 * std::log10(std::max(rms(CHORDS[k] + 0.6, CHORDS[k] + 3.0), 1e-12) / std::max(rms(CHORDS[k], CHORDS[k] + 0.1), 1e-12));
    r.msPerBlock = busy * 1000 / double(total / block);
    r.songSeconds = busy;
    r.out = std::move(out);
    return r;
}
} // namespace

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    const Result fixedTempo = run(true, false), rampExport = run(true, true), rampExport2 = run(true, true), rampPlayed = run(false, true);
    std::printf("      exported at 120 bpm:      what follows the chords %6.1f dB, %6.1f dB; %.2f ms a block of 512\n", fixedTempo.share[0], fixedTempo.share[1], fixedTempo.msPerBlock);
    std::printf("      played during the ramp:   what follows the chords %6.1f dB, %6.1f dB\n", rampPlayed.share[0], rampPlayed.share[1]);
    std::printf("      exported during the ramp: what follows the chords %6.1f dB, %6.1f dB; %.2f ms a block of 512\n", rampExport.share[0], rampExport.share[1], rampExport.msPerBlock);
    // played against exported during the ramp: not the same samples (the room's thread makes each echo a little later
    // than an export does), shown; and two exports, which must be
    auto apart = [](const std::vector<float> &a, const std::vector<float> &b, double &rel) {
        double d2 = 0, a2 = 0, top = 0, peak = 0;
        for (size_t i = 0; i < std::min(a.size(), b.size()); ++i)
        {
            const double d = double(a[i]) - b[i];
            d2 += d * d;
            a2 += double(a[i]) * a[i];
            peak = std::max(peak, std::abs(d));
            top = std::max(top, std::abs(double(a[i])));
        }
        rel = d2 > 0 ? 10 * std::log10(d2 / std::max(a2, 1e-30)) : -999;
        return peak > 0 ? 20 * std::log10(peak / top) : -999;
    };
    double rel = 0, rel2 = 0;
    const double peak = apart(rampExport.out, rampPlayed.out, rel), peak2 = apart(rampExport.out, rampExport2.out, rel2);
    std::printf("      played against exported during the ramp: %.1f dB apart at the loudest sample, %.1f dB in all\n", peak, rel);
    int failures = 0;
    auto check = [&](bool ok, const char *what) {
        failures += ok ? 0 : 1;
        std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    };
    auto near = [&](const Result &r) { return std::abs(r.share[0] - fixedTempo.share[0]) <= 2 && std::abs(r.share[1] - fixedTempo.share[1]) <= 2; };
    check(near(rampPlayed), "played during a tempo ramp, the echo follows each chord within 2 dB of the export at one tempo");
    check(near(rampExport), "exported during a tempo ramp, the echo follows each chord within 2 dB of the export at one tempo");
    check(rampExport.msPerBlock < 3 * fixedTempo.msPerBlock + 1, "an export during a tempo ramp costs about what one at one tempo does");
    std::printf("%s  two exports of the ramp: %s\n", peak2 <= -999 ? "ok  " : "FAIL", peak2 <= -999 ? "the same samples" : "they differ");
    failures += peak2 <= -999 ? 0 : 1;
    return failures ? 1 : 0;
}
