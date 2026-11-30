// An export of a song whose tempo moves (audit 2026-11-30, first tester): the plugin's processor driven as a host
// exports, with a tempo ramp, against the same song exported at one tempo and played in real time.
//
// What a player expects: the export sounds like the song played. Measured in REAPER 7.50 (Linux, 30 Nov): while the
// tempo moved, the exported echo was missing entirely (the export with Echo at 0 was the same samples), and the export
// ran at about the speed of sound (16 s for 17.5 s of song, against 2.5 s at one tempo). Played in real time, the echo
// was there.
//
//   cmake -S tests/stress -B build-stress -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build-stress --target export-ramp
//   build-stress/export-ramp_artefacts/Release/export-ramp      (exit 1 while the exported ramp loses the echo)
//
// Why it goes wrong today: in an export (isNonRealtime) every processBlock calls roomNow(), which makes a new echo
// whenever the tempo differs from the last one by more than 0.005 bpm (plugin/src/Processor.cpp). On a ramp that is
// every block, and every new echo starts from silence (dsp/room.cpp: the old one is turned down, the new one has heard
// nothing yet), so no repeat ever comes out. Played in real time, the room's thread waits for the tempo to stand still
// and keeps the old echo meanwhile.
#include "../../plugin/src/Processor.h"

#include <juce_events/juce_events.h>

#include <chrono>
#include <cmath>
#include <cstdio>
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
    for (long long at = 0; at < total; at += block)
    {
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
    return r;
}
} // namespace

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    const Result fixedTempo = run(true, false), rampExport = run(true, true), rampPlayed = run(false, true);
    std::printf("      exported at 120 bpm:      what follows the chords %6.1f dB, %6.1f dB; %.2f ms a block of 512\n", fixedTempo.share[0], fixedTempo.share[1], fixedTempo.msPerBlock);
    std::printf("      played during the ramp:   what follows the chords %6.1f dB, %6.1f dB\n", rampPlayed.share[0], rampPlayed.share[1]);
    std::printf("      exported during the ramp: what follows the chords %6.1f dB, %6.1f dB; %.2f ms a block of 512\n", rampExport.share[0], rampExport.share[1], rampExport.msPerBlock);
    int failures = 0;
    auto check = [&](bool ok, const char *what) {
        failures += ok ? 0 : 1;
        std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    };
    check(rampPlayed.share[0] > fixedTempo.share[0] - 6 && rampPlayed.share[1] > fixedTempo.share[1] - 6, "played during a tempo ramp, the echo follows each chord");
    check(rampExport.share[0] > fixedTempo.share[0] - 6 && rampExport.share[1] > fixedTempo.share[1] - 6, "exported during a tempo ramp, the echo follows each chord as it does at one tempo");
    check(rampExport.msPerBlock < 3 * fixedTempo.msPerBlock + 1, "an export during a tempo ramp costs about what one at one tempo does");
    return failures ? 1 : 0;
}
