// The plugin's own code, driven as a host would but without one: its programs and saved state, its knobs' texts,
// MIDI in, a preset played through processBlock against the same notes through the plain instrument, Play against the
// host's transport, and Play, Hold, the octave switch and the chord buttons as the host's parameters.
#include "../plugin/src/Processor.h"

#include <juce_events/juce_events.h>

#include <algorithm>
#include <cstring>
#include <fstream>
#include <iostream>
#include <set>

using namespace riemann;

static int failures = 0;
static void check(const juce::String &what, bool ok)
{
    if (!ok)
        ++failures;
    std::cout << (ok ? "ok    " : "FAIL  ") << what << std::endl;
}

/** `seconds` of the plugin's sound in blocks of `size`, with notes on at `from` and off at `to` (in samples) */
static std::vector<float> play(RiemannProcessor &p, double sr, int size, double seconds, const std::vector<int> &notes, int from, int to)
{
    p.setRateAndBufferSizeDetails(sr, size);
    p.prepareToPlay(sr, size);
    const int total = int(seconds * sr);
    std::vector<float> out(size_t(total) * 2);
    juce::AudioBuffer<float> buffer(2, size);
    for (int at = 0; at < total; at += size)
    {
        const int n = std::min(size, total - at);
        juce::AudioBuffer<float> part(buffer.getArrayOfWritePointers(), 2, n);
        juce::MidiBuffer midi;
        for (int note : notes)
        {
            if (from >= at && from < at + n)
                midi.addEvent(juce::MidiMessage::noteOn(1, note, juce::uint8(100)), from - at);
            if (to >= at && to < at + n)
                midi.addEvent(juce::MidiMessage::noteOff(1, note), to - at);
        }
        p.processBlock(part, midi);
        std::copy(part.getReadPointer(0), part.getReadPointer(0) + n, out.begin() + at);
        std::copy(part.getReadPointer(1), part.getReadPointer(1) + n, out.begin() + total + at);
    }
    return out;
}

/** a host's song, playing at 124 bpm */
struct Song : juce::AudioPlayHead
{
    double ppq = 0;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo i;
        i.setBpm(124);
        i.setPpqPosition(ppq);
        i.setIsPlaying(true);
        i.setTimeSignature(TimeSignature{4, 4});
        return i;
    }
};

/** a MIDI clip in a playing song: `notes` from its start for two bars at `velocity`, four seconds of the plugin's sound */
static std::vector<float> clip(const char *preset, const std::vector<int> &notes, int velocity)
{
    const double sr = 48000;
    const int size = 512, total = int(4 * sr), end = int(8 * 60.0 / 124 * sr);
    RiemannProcessor p;
    for (size_t i = 0; i < presets().size(); ++i)
        if (std::string(presets()[i].id) == preset)
            p.setCurrentProgram(int(i));
    Song song;
    p.setPlayHead(&song);
    p.setRateAndBufferSizeDetails(sr, size);
    p.prepareToPlay(sr, size);
    std::vector<float> out(size_t(total) * 2);
    juce::AudioBuffer<float> buffer(2, size);
    for (int at = 0; at < total; at += size)
    {
        song.ppq = at / sr * 124 / 60;
        juce::MidiBuffer midi;
        for (int note : notes)
        {
            if (at == 0)
                midi.addEvent(juce::MidiMessage::noteOn(1, note, juce::uint8(velocity)), 0);
            if (end >= at && end < at + size)
                midi.addEvent(juce::MidiMessage::noteOff(1, note), end - at);
        }
        p.processBlock(buffer, midi);
        std::copy(buffer.getReadPointer(0), buffer.getReadPointer(0) + size, out.begin() + at);
        std::copy(buffer.getReadPointer(1), buffer.getReadPointer(1) + size, out.begin() + total + at);
    }
    return out;
}

static int presetAt(const char *id)
{
    for (size_t i = 0; i < presets().size(); ++i)
        if (std::string(presets()[i].id) == id)
            return int(i);
    return 0;
}

/** a host's transport as a test moves it: no position at all (absent), a position without a song (no place in quarter
    notes, as JUCE's standalone app gives), or a song that runs or stands still */
struct Host : juce::AudioPlayHead
{
    bool absent = false, song = true, playing = false;
    double bpm = 124, ppq = 0, loopTo = 0; // loopTo: it loops from the song's start to there, its buffers run over the end
    juce::Optional<PositionInfo> getPosition() const override
    {
        if (absent)
            return {};
        PositionInfo i;
        i.setBpm(bpm);
        if (song)
        {
            i.setPpqPosition(ppq);
            i.setIsPlaying(playing);
            i.setTimeSignature(TimeSignature{4, 4});
            i.setIsLooping(loopTo > 0);
            i.setLoopPoints(LoopPoints{0, loopTo});
        }
        return i;
    }
};

/** one instance on a host's track, in calls of `size` samples at 48 kHz, the song moved on while it runs: every note
    the groove starts (seconds from the first call, which note) */
struct Track
{
    std::unique_ptr<RiemannProcessor> p = std::make_unique<RiemannProcessor>();
    Host host;
    const double sr = 48000;
    const int size;
    long long at = 0;
    juce::AudioBuffer<float> buffer;
    std::vector<std::pair<double, int>> hits;
    std::vector<float> sound; // every sample made, each call's left then its right

    /** `dry`: no hall and no echo, so what is left after the notes is silence */
    Track(const char *preset, int block, bool dry = false) : size(block), buffer(2, block)
    {
        p->setCurrentProgram(presetAt(preset));
        if (dry)
        {
            p->setByName("reverb", 0);
            p->setByName("echo", 0);
        }
        p->setPlayHead(&host);
        prepare();
    }
    void prepare()
    {
        p->setRateAndBufferSizeDetails(sr, size);
        p->prepareToPlay(sr, size);
    }
    double now() const { return double(at) / sr; }
    /** `seconds` of sound, `midi` in the first call: the loudest sample */
    float run(double seconds, juce::MidiBuffer midi = {})
    {
        float top = 0;
        for (const long long end = at + (long long)std::llround(seconds * sr); at < end; at += size)
        {
            p->processBlock(buffer, midi);
            midi.clear();
            Shown s;
            while (p->hits.pop(s)) // the synth's own second: the song's samples since prepare()
                hits.push_back({s.at, s.midi});
            top = std::max({top, buffer.getMagnitude(0, 0, size), buffer.getMagnitude(1, 0, size)});
            for (int c = 0; c < 2; ++c)
                sound.insert(sound.end(), buffer.getReadPointer(c), buffer.getReadPointer(c) + size);
            if (host.playing)
                host.ppq += size / sr * host.bpm / 60;
            if (host.loopTo > 0 && host.ppq >= host.loopTo && !p->isNonRealtime())
                host.ppq -= host.loopTo;
        }
        return top;
    }
    int hitsSince(double t) const { return int(std::count_if(hits.begin(), hits.end(), [&](auto &h) { return h.first >= t - 1e-9; })); }
};

/** one key, down or up */
static juce::MidiBuffer key(int n, bool on)
{
    juce::MidiBuffer m;
    m.addEvent(on ? juce::MidiMessage::noteOn(1, n, juce::uint8(100)) : juce::MidiMessage::noteOff(1, n), 0);
    return m;
}

static juce::MidiBuffer chord(bool on)
{
    juce::MidiBuffer m;
    for (int n : {53, 56, 60, 63})
        m.addEvent(on ? juce::MidiMessage::noteOn(1, n, juce::uint8(100)) : juce::MidiMessage::noteOff(1, n), 0);
    return m;
}

/** Play in a host (5 Dec: testers found a synth that played on after the DAW stopped hard to handle). Play means "play
    the chords": they sound while the host's transport runs, and stop with it; pressed on the face with the host
    stopped, they sound right away (the owner, 24 Dec). Notes
    held by hand keep the own clock; a host with no transport leaves Play to it. */
static void playFollowsTheHost()
{
    const double sr = 48000;
    {
        // switched on by the host while it stands still: on, waiting, and silent
        Track a("pad", 512, true);
        a.p->setByName("play", 1);
        const float level = a.run(2);
        check("Play switched on by the host, stopped: on and waiting (" + juce::String(int(a.p->playing())) + ", " + juce::String(a.p->waits.load()) + "), no note in 2 s (" + juce::String(int(a.hits.size())) + "), silent (peak " + juce::String(level, 7) + ")",
              a.p->playing() && a.p->waits == 1 && a.hits.empty() && level < 1e-6f);
    }
    for (const char *preset : {"pad", "trance"})
    {
        // pressed on the face while the host stands still: it plays right away, from the first chord. The host starts: the
        // chord of the own clock ends, the song's play. The host stops: silence, Play waits. Pressed off and on: plays again.
        Track a(preset, 512);
        a.host.ppq = 9; // the pad's next chord is three quarters away, 1.45 s
        auto press = [&] {
            a.p->setByName("play", 1);
            a.p->playPressed(); // Editor.cpp
        };
        press();
        const bool shown = !a.p->waiting();
        a.run(1);
        const int alone = int(a.hits.size()), sounds = a.p->notes.load(), first = alone ? a.hits[0].second % 12 : -1;
        const double began = alone ? a.hits[0].first : 9;
        const bool plays = a.p->waits == 0 && !a.p->waiting();
        a.host.playing = true;
        a.run(1.4);
        const int left = a.p->notes.load();
        a.run(1);
        const int song = int(a.hits.size()) - alone;
        a.host.playing = false;
        const size_t before = a.hits.size();
        a.run(2);
        const size_t after = a.hits.size();
        const bool waits = a.p->playing() && a.p->waits == 1;
        a.p->setByName("play", 0);
        a.run(0.1);
        press();
        a.run(1);
        check(juce::String("Play pressed on the face with the host stopped (") + preset + "): it plays at once (" + juce::String(alone) + " notes in 1 s, the first after " + juce::String(began * 1000, 1) + " ms), then the host's song takes over (" + juce::String(song) + " notes in 2.4 s, " + juce::String(left) + " sounding before the next bar), the host stops: " + juce::String(int(after - before)) + " more, waiting; off and pressed again: " + juce::String(int(a.hits.size() - after)),
              shown && alone >= 4 && sounds > 0 && first == 5 && began < 0.035 && plays && song >= 4 && (left == 0 || juce::String(preset) != "pad") && after == before && waits && a.hits.size() > after);
    }
    {
        // the host's own word with the song stopped is no press: a project, an undo, automation passed over
        Track a("trance", 512, true);
        a.p->setByName("play", 1);
        a.p->playPressed();
        a.run(0.5);
        juce::MemoryBlock saved;
        a.p->getStateInformation(saved);
        Track b("trance", 512, true);
        b.p->setStateInformation(saved.getData(), int(saved.getSize()));
        const float level = b.run(1);
        check("saved while it played like that, opened again: Play is on and waits, silent", b.p->playing() && b.p->waits == 1 && b.hits.empty() && level < 1e-6f);
    }
    {
        // the host starts in the middle of bar 2: the chords from there on, on the song's sixteenths (an arp in sixteenths)
        Track b("trance", 128);
        b.p->setByName("play", 1);
        b.run(1);
        const size_t waited = b.hits.size();
        const double from = b.now(), start = 6.37;
        b.host.ppq = start;
        b.host.playing = true;
        b.run(4);
        int off = 0;
        double first = -1;
        for (auto &[when, midi] : b.hits)
        {
            const double q = start + (when - from) * 124 / 60, late = (q - std::floor(q * 4 + 1e-4) / 4) * 60 / 124;
            if (late < -1 / sr || late > 128 / sr + 1e-9) // a step sounds at the first block that starts on or after it
                ++off;
            if (first < 0)
                first = q;
        }
        const int n = int(b.hits.size()), expected = int(std::floor((start + 4 * 124.0 / 60) * 4) - std::floor(start * 4));
        check("the host starts at quarter 6.37: " + juce::String(n) + " arp notes in 4 s (its sixteenths: " + juce::String(expected) + "), " + juce::String(off) + " off its grid, the first at quarter " + juce::String(first, 3) + " on bar 2's chord (" + (b.hits.empty() ? juce::String("none") : juce::MidiMessage::getMidiNoteName(b.hits[0].second, true, true, 4)) + "), none while it waited",
              waited == 0 && std::abs(n - expected) <= 1 && off == 0 && std::abs(first - 6.5) < 128 / sr * 124 / 60 && !b.hits.empty() && b.hits[0].second % 12 == 1);
    }
    {
        // the host stops in the middle of a held chord (Supersaw pad: each chord lasts almost a bar), in host buffers of
        // 512: the chord is let go at once and its tail rings out; then nothing; Play stays on, and plays again with the song
        Track c("pad", 512, true);
        c.p->setByName("play", 1);
        c.host.playing = true;
        c.run(3); // bar 2's chord began at 1.94 s and would sound until 3.8 s
        const size_t before = c.hits.size();
        const int sounding = c.p->notes.load();
        c.host.playing = false;
        const double stop = c.now(), release = presets()[size_t(presetAt("pad"))].patch.sound.release;
        c.run(2 * 512 / sr + 1.4 * release);
        const int left = c.p->notes.load();
        const double gone = c.now() - stop;
        c.run(1);
        const float tail = c.run(2);
        check("the host stops in the middle of a chord: " + juce::String(sounding) + " notes sounding, " + juce::String(left) + " left " + juce::String(juce::roundToInt(gone * 1000)) + " ms later (two buffers and the release), " + juce::String(int(c.hits.size() - before)) + " new notes in 3 s, then silence (peak " + juce::String(tail, 7) + "), Play still on and waiting",
              sounding > 0 && left == 0 && c.hits.size() == before && tail < 1e-6f && c.p->playing() && c.p->waits == 1);
        const double ppq = c.host.ppq, again = c.now();
        c.host.playing = true;
        c.run(2.5);
        const double bar = 4 * std::ceil(ppq / 4 - 1e-9), at = c.hitsSince(again) ? ppq + (c.hits[before].first - again) * 124 / 60 : -1;
        check("and starts again with the host, from the song's place: the next chord on the next bar line (quarter " + juce::String(at, 3) + ", the bar at " + juce::String(bar, 0) + ")",
              c.hitsSince(again) > 0 && at >= bar - 1 / sr * 124 / 60 && at < bar + 128 / sr * 124 / 60 && c.p->waits == 0);
    }
    for (bool on : {false, true})
    {
        // notes held by hand with a groove play on the own clock while the host stands still, Play on or off; let go, quiet
        Track d("trance", 128);
        d.p->setByName("play", on ? 1 : 0);
        d.run(0.5);
        d.run(2, chord(true));
        const int held = int(d.hits.size());
        d.run(0.1, chord(false));
        const size_t after = d.hits.size();
        d.run(2);
        check(juce::String("a chord held by hand on an arp, the host stopped, Play ") + (on ? "on (waiting)" : "off") + ": " + juce::String(held) + " arp notes in 2 s, " + juce::String(int(d.hits.size() - after)) + " after it is let go",
              held >= 15 && d.hits.size() == after);
    }
    for (int kind : {0, 1, 2})
    {
        // a host that gives no transport at all: Play runs by itself, or it could never sound
        Track e("trance", 128);
        if (kind == 0)
            e.p->setPlayHead(nullptr);
        else if (kind == 1)
            e.host.absent = true;
        else
            e.host.song = false;
        e.p->setByName("play", 1);
        e.run(2);
        check(juce::String(kind == 0 ? "no playhead" : kind == 1 ? "a playhead with no position" : "a position with no song in it (JUCE's standalone)") + ", Play on: it runs by itself, " + juce::String(int(e.hits.size())) + " arp notes in 2 s, not waiting",
              e.hits.size() >= 15 && e.p->waits == 0);
    }
    {
        // saved with the project: Play on comes back on (waiting while the host stands still, playing once it runs, and
        // through a new prepareToPlay); a project from before 5 Dec has no Play in it and loads with Play off
        Track f("pad", 512);
        f.p->setByName("play", 1);
        juce::MemoryBlock saved;
        f.p->getStateInformation(saved);
        Track g("trance", 512); // the instance was something else before
        g.p->setStateInformation(saved.getData(), int(saved.getSize()));
        g.prepare();
        const bool back = g.p->playing() && g.p->getCurrentProgram() == presetAt("pad");
        g.run(1);
        const size_t quiet = g.hits.size();
        g.host.playing = true;
        g.run(2.5);
        const size_t playing = g.hits.size();
        g.prepare(); // the host changes its buffer
        g.run(2.5);
        check("a project saved with Play on reopens with it on: " + juce::String(int(quiet)) + " chords while the host stands still, " + juce::String(int(playing - quiet)) + " once it plays, " + juce::String(int(g.hits.size() - playing)) + " after a new prepareToPlay",
              back && quiet == 0 && playing > quiet && g.hits.size() > playing);

        auto xml = juce::AudioProcessor::getXmlFromBinary(saved.getData(), int(saved.getSize()));
        const bool had = xml && xml->getIntAttribute("play", -1) == 1;
        juce::MemoryBlock old;
        if (xml)
        {
            xml->removeAttribute("play");
            juce::AudioProcessor::copyXmlToBinary(*xml, old);
        }
        Track h("pad", 512);
        h.p->setByName("play", 1); // on in the instance before
        h.p->setStateInformation(old.getData(), int(old.getSize()));
        h.host.playing = true;
        h.run(3);
        check("a project saved without Play loads with Play off, and the host starting does not start the chords (" + juce::String(int(h.hits.size())) + " notes in 3 s)",
              had && !h.p->playing() && h.hits.empty());
    }
    {
        // an export (faster than real time) plays what playing plays: Play on, the host standing still, then from bar 1
        auto bounce = [](bool offline) {
            Track x("trance", 512);
            x.p->setNonRealtime(offline);
            x.p->setByName("play", 1);
            x.run(0.5);
            x.host.playing = true;
            x.run(4);
            return x.hits;
        };
        const auto live = bounce(false), exported = bounce(true);
        check("Play exported and Play played: the same " + juce::String(int(exported.size())) + " notes at the same samples", live.size() > 20 && live == exported);
    }
}

static juce::String names(const std::vector<std::pair<double, int>> &hits)
{
    juce::StringArray out;
    for (auto &h : hits)
        out.add(juce::MidiMessage::getMidiNoteName(h.second, true, true, 4));
    return out.joinIntoString(" ");
}
static bool finite(const std::vector<float> &x)
{
    return std::all_of(x.begin(), x.end(), [](float v) { return std::isfinite(v); });
}
static float loudest(const std::vector<float> &x)
{
    float top = 0;
    for (float v : x)
        top = std::max(top, std::abs(v));
    return top;
}

/** The octave switch (5 Dec: a tester pressed + and heard Play and his clip stay where they were). The face's − and +
    move everything the synth plays by whole octaves; in the plugin the host's notes and Play's chords move here (the
    face sends its keys and chord buttons already moved), and what sounds when it moves is let go. */
static void octaveSwitch()
{
    const double sr = 48000, release = presets()[size_t(presetAt("pad"))].patch.sound.release;
    {
        // a host's C4 with the switch at +1, against C5 with none: the same samples; its note-off ends it
        Track a("pad", 512, true), b("pad", 512, true);
        a.p->setByName("shift", 1);
        a.run(0.1);
        b.run(0.1);
        a.run(1, key(60, true));
        b.run(1, key(72, true));
        const int sounding = a.p->notes.load();
        a.run(1.1, key(60, false));
        b.run(1.1, key(72, false));
        const int left = a.p->notes.load();
        const float tail = a.run(0.5);
        b.run(0.5);
        float apart = 0;
        for (size_t i = 0; i < a.sound.size(); ++i)
            apart = std::max(apart, std::abs(a.sound[i] - b.sound[i]));
        check("the switch at +1: the host's C4 sounds " + names(a.hits) + ", the same samples as C5 with no switch (peak " + juce::String(loudest(a.sound), 2) + ", apart " + juce::String(apart) + "), and its note-off ends it (" + juce::String(left) + " notes 1.1 s later, then silence: peak " + juce::String(tail, 7) + ")",
              a.hits.size() == 1 && a.hits[0].second == 72 && sounding == 1 && loudest(a.sound) > 0.05f && apart == 0 && left == 0 && tail < 1e-6f);
    }
    {
        // Play in every groove, with the host playing and with no transport at all: at +1 the same notes at the same
        // moments, each an octave higher. Prime cascade sits an octave up of its own (up 1): the switch goes on top.
        bool all = true;
        juce::String said;
        const std::pair<const char *, const char *> cases[] = {{"pad", "Held"}, {"pluck", "Stabs"}, {"pulse", "Pulse"}, {"trance", "Arp"}, {"primes", "One A"}, {"pcascade", "Arp, up 1"}};
        for (bool transport : {true, false})
            for (auto &[id, groove] : cases)
            {
                auto run = [&, id = id](int shift) {
                    Track t(id, 512, true);
                    t.p->setByName("shift", shift);
                    t.host.absent = !transport;
                    t.host.playing = transport;
                    t.p->setByName("play", 1);
                    t.run(4.5);
                    return t.hits;
                };
                const auto base = run(0), moved = run(1);
                bool same = !base.empty() && base.size() == moved.size();
                for (size_t i = 0; same && i < base.size(); ++i)
                    same = base[i].first == moved[i].first && moved[i].second == base[i].second + 12;
                all = all && same;
                said << groove << " " << int(moved.size()) << (same ? "" : " (DIFFERENT)") << ", ";
            }
        check("Play at +1, the host's song and the own clock: every note an octave higher at the same moment (" + said.dropLastCharacters(2) + " notes)", all);
    }
    {
        // the switch moved while the host holds a note (and with the pedal holding it): let go at once, its tail rings
        // out, nothing is left; the note-off that comes later finds nothing
        for (bool pedal : {false, true})
        {
            Track c("pad", 512, true);
            juce::MidiBuffer down = key(60, true);
            if (pedal)
                down.addEvent(juce::MidiMessage::controllerEvent(1, 64, 127), 0);
            c.run(1, down);
            if (pedal)
                c.run(0.1, key(60, false));
            const int sounding = c.p->notes.load();
            c.p->setByName("shift", 1);
            c.run(2 * 512 / sr + 1.4 * release);
            const int left = c.p->notes.load();
            juce::MidiBuffer up = pedal ? juce::MidiBuffer() : key(60, false);
            if (pedal)
                up.addEvent(juce::MidiMessage::controllerEvent(1, 64, 0), 0);
            c.run(0.1, up);
            const float tail = c.run(1);
            check(juce::String("the switch moved while the host holds C4") + (pedal ? " on the pedal" : "") + ": " + juce::String(sounding) + " sounding, " + juce::String(left) + " left after the release, " + juce::String(c.p->held.load()) + " held, silence after its note-off (peak " + juce::String(tail, 7) + ")",
                  sounding == 1 && left == 0 && c.p->held == 0 && tail < 1e-6f && c.hits.size() == 1);
        }
        // a chord held on an arp, the host stopped: the arp stops at the switch; pressed again it plays an octave down
        Track d("trance", 128, true);
        d.run(1, chord(true));
        const size_t before = d.hits.size();
        d.p->setByName("shift", -1);
        d.run(1);
        const size_t after = d.hits.size();
        const int left = d.p->notes.load();
        d.run(0.1, chord(false));
        d.run(0.5);
        d.run(1, chord(true));
        int lo = 999, hi = -999;
        for (size_t i = after; i < d.hits.size(); ++i)
        {
            lo = std::min(lo, d.hits[i].second);
            hi = std::max(hi, d.hits[i].second);
        }
        check("a chord held on an arp when the switch moves to -1: " + juce::String(int(before)) + " arp notes, " + juce::String(int(after - before)) + " after the switch, " + juce::String(left) + " sounding; pressed again it runs " + juce::MidiMessage::getMidiNoteName(lo, true, true, 4) + " to " + juce::MidiMessage::getMidiNoteName(hi, true, true, 4) + " (an octave under F3 to D#5)",
              before >= 7 && after == before && left == 0 && d.hits.size() > after + 6 && lo == 41 && hi == 63);
    }
    {
        // Play's chord ringing when the switch moves (Supersaw pad, the host playing): let go at once; the next bar's
        // chord comes an octave up
        Track e("pad", 512, true);
        e.p->setByName("play", 1);
        e.host.playing = true;
        e.run(3); // bar 2's chord began at 1.94 s and would ring until 3.8 s
        const size_t before = e.hits.size();
        const int sounding = e.p->notes.load();
        e.p->setByName("shift", 1);
        e.run(2 * 512 / sr + 1.4 * release);
        const int left = e.p->notes.load();
        const size_t quiet = e.hits.size();
        e.run(1); // bar 3, A♭maj7, at 3.87 s
        std::vector<int> got, want;
        for (size_t i = quiet; i < e.hits.size(); ++i)
            got.push_back(e.hits[i].second);
        for (int m : chordNotes(3))
            want.push_back(m + 12);
        std::sort(got.begin(), got.end());
        std::sort(want.begin(), want.end());
        check("Play's chord ringing when the switch moves to +1: " + juce::String(sounding) + " notes sounding, " + juce::String(left) + " after the release; the next bar's A♭maj7 comes an octave up (" + names(std::vector<std::pair<double, int>>(e.hits.begin() + long(quiet), e.hits.end())) + ")",
              sounding == 5 && left == 0 && quiet == before && got == want);
    }
    {
        // saved with the project and back with it, also on the window (settings, positions); a project from before
        // 5 Dec has no switch in it and loads with none, also into an instance that had one, while it runs
        Track f("pad", 512, true);
        f.p->setByName("shift", -2);
        juce::MemoryBlock saved;
        f.p->getStateInformation(saved);
        Track g("trance", 512, true);
        g.p->setStateInformation(saved.getData(), int(saved.getSize()));
        g.prepare();
        g.run(0.5, key(60, true));
        const bool back = g.p->shift() == -2 && int(g.p->settings()["shift"]) == -2 && g.p->positions()[21] == -2.f && g.p->getCurrentProgram() == presetAt("pad");
        check("a project saved with the switch at -2 reopens with it (" + juce::String(g.p->shift()) + ", the window told " + g.p->settings()["shift"].toString() + "): the host's C4 sounds " + names(g.hits),
              back && g.hits.size() == 1 && g.hits[0].second == 36);

        // a preset loads as it was made (the owner, 25 Dec), in the host's list too; the host naming the one it has changes nothing
        g.hits.clear();
        g.p->setCurrentProgram(presetAt("pad"));
        const int kept = g.p->shift();
        g.p->setCurrentProgram(presetAt("wide"));
        g.run(0.5, key(60, true));
        check("another preset puts the switch back to " + juce::String(g.p->shift()) + " (the same one again leaves it at " + juce::String(kept) + "): the host's C4 sounds " + names(g.hits),
              kept == -2 && g.p->shift() == 0 && int(g.p->settings()["shift"]) == 0 && g.hits.size() == 1 && g.hits[0].second == 60);

        auto xml = juce::AudioProcessor::getXmlFromBinary(saved.getData(), int(saved.getSize()));
        const bool had = xml && xml->getIntAttribute("shift", 99) == -2;
        juce::MemoryBlock old;
        if (xml)
        {
            xml->removeAttribute("shift");
            juce::AudioProcessor::copyXmlToBinary(*xml, old);
        }
        Track h("pad", 512, true);
        h.p->setByName("shift", 1);
        h.run(0.2);
        h.p->setStateInformation(old.getData(), int(old.getSize()));
        h.run(0.5, key(60, true));
        check("a project saved without the switch loads with none (" + juce::String(h.p->shift()) + "), also over an instance at +1 that is running: C4 sounds " + names(h.hits),
              had && h.p->shift() == 0 && h.hits.size() == 1 && h.hits[0].second == 60);
    }
    {
        // the switch takes a host's note past MIDI's range: it is not played, no other note sounds in its place, its
        // note-off finds nothing; the notes still inside sound where the switch puts them. No wrong numbers.
        Track t("pad", 512, true);
        t.p->setByName("shift", 2);
        juce::MidiBuffer high;
        for (int n : {103, 104, 120, 127})
            high.addEvent(juce::MidiMessage::noteOn(1, n, juce::uint8(100)), 0);
        t.run(0.5, high);
        const auto top = t.hits;
        juce::MidiBuffer highOff;
        for (int n : {103, 104, 120, 127})
            highOff.addEvent(juce::MidiMessage::noteOff(1, n), 0);
        t.run(1.1, highOff);
        const int leftTop = t.p->notes.load();
        t.p->setByName("shift", -3);
        t.run(0.1);
        juce::MidiBuffer low;
        for (int n : {36, 35, 0})
            low.addEvent(juce::MidiMessage::noteOn(1, n, juce::uint8(100)), 0);
        t.run(0.5, low);
        const auto bottom = std::vector<std::pair<double, int>>(t.hits.begin() + long(top.size()), t.hits.end());
        juce::MidiBuffer lowOff;
        for (int n : {36, 35, 0})
            lowOff.addEvent(juce::MidiMessage::noteOff(1, n), 0);
        t.run(1.1, lowOff);
        const float tail = t.run(0.5);
        check("past MIDI's range: at +2 the host's G7, G#7, C9 and G9 sound only " + names(top) + "; at -3 C2, B1 and C-1 sound only " + names(bottom) + "; nothing left (" + juce::String(leftTop) + ", " + juce::String(t.p->notes.load()) + "), silence, no wrong numbers",
              top.size() == 1 && top[0].second == 127 && bottom.size() == 1 && bottom[0].second == 0 && leftTop == 0 && t.p->notes == 0 && tail < 1e-6f && finite(t.sound));

        // Play at both ends, the presets that sit highest (an octave or two up of their own) and lowest: no wrong numbers
        juce::String said;
        bool fine = true;
        const std::pair<const char *, int> ends[] = {{"prain", 2}, {"parptop", 2}, {"ptop", 2}, {"pad", -3}, {"dark", -3}};
        for (auto &[id, shift] : ends)
        {
            Track x(id, 512);
            x.p->setByName("shift", shift);
            x.p->setByName("play", 1);
            x.host.playing = true;
            x.run(4);
            const float peak = loudest(x.sound);
            fine = fine && finite(x.sound) && peak <= 1.f && !x.hits.empty();
            said << id << " " << juce::String(peak, 2) << ", ";
        }
        check("Play at +2 and -3, the highest and lowest presets: sound, no wrong numbers, under the ceiling (peaks " + said.dropLastCharacters(2) + ")", fine);
    }
}

/** a parameter moved as a host's automation moves it: on the sound's thread, before the block */
static void automate(RiemannProcessor &p, const char *id, float x)
{
    auto *q = p.params.getParameter(id);
    q->setValue(x);
    q->sendValueChangedMessageToListeners(x);
}
static void ask(RiemannProcessor &p, RiemannProcessor::Ask::Kind kind, const juce::String &id = {}, int midi = 69, float v = 0.75f)
{
    RiemannProcessor::Ask a;
    a.kind = kind;
    id.copyToUTF8(a.id, sizeof(a.id));
    a.midi = midi;
    a.v = v;
    p.ask(a);
}

/** Play, the chord buttons, Hold and the octave switch as the host's parameters (testers, Dec: to map a controller to
    them and to automate them). A chord parameter does what the face's button does, with the window closed. */
static void hands()
{
    const auto &chordIds = ids::hands + 3;
    {
        RiemannProcessor p;
        juce::StringArray got, want{"height", "shape", "bright", "phase", "attack", "decay", "release", "width", "reverb", "size", "echo", "etime", "voices", "late", "groove", "order", "rhythm", "rate", "oct", "play", "hold", "octave", "chord1", "chord2", "chord3", "chord4"};
        bool hints = true;
        for (auto *q : p.getParameters())
        {
            auto *w = dynamic_cast<juce::AudioProcessorParameterWithID *>(q);
            got.add(w->paramID);
            hints = hints && w->getVersionHint() == (got.size() > 19 ? 2 : 1);
        }
        check("the first beta's 19 parameters in their order, then Play, Hold, Octave and Chord 1 to 4 (" + juce::String(got.size()) + ")", got == want && hints);
    }
    {
        // against the face's own notes (web/riemann-synth.js, handChord, sent as the window sends them), sample by sample
        juce::String bad;
        int tried = 0;
        const std::vector<int> progression{1, 1, 4, 4, 6, 6, 7, 7}, steps{1, 4, 6, 7};
        for (int g = 0; g < 5; ++g)
            for (int voices : {16, 64})
                for (int shift : {0, -1})
                    for (int n = 0; n < 4; ++n)
                    {
                        if (n > 0 && (voices == 64 || shift != 0) && n != 2)
                            continue;
                        const int up = n % 2, cap = voices == 16 ? 8 : 2, count = g == 0 || g == 4 ? std::min(cap, 5) : 4;
                        auto run = [&](bool face) {
                            Track t("pad", 512, true);
                            t.p->setChords(progression);
                            t.p->setByName("groove", g);
                            t.p->setByName("voices", voices);
                            t.p->setByName("up", up);
                            t.p->setByName("shift", shift);
                            t.run(0.1);
                            for (bool down : {true, false})
                            {
                                if (!face)
                                    automate(*t.p, chordIds[n], down ? 1.f : 0.f);
                                else
                                    for (int i = 0; i < count; ++i)
                                    {
                                        const int m = chordNotes(steps[size_t(n)])[size_t(i)] + 12 * (up + shift + (g == 1 ? 1 : 0));
                                        ask(*t.p, down ? RiemannProcessor::Ask::noteOn : RiemannProcessor::Ask::noteOff, "c" + juce::String(steps[size_t(n)]) + ":" + juce::String(m), m);
                                    }
                                t.run(1);
                            }
                            return std::move(t.sound);
                        };
                        const auto a = run(false), b = run(true);
                        ++tried;
                        if (a != b || loudest(a) < 0.01f)
                            bad << " groove " << g << ", " << voices << " zeros, shift " << shift << ", chord " << n + 1;
                    }
        check("Chord 1 to 4 sound the same samples as the face's buttons, in every groove, two numbers of zeros, up and shifted (" + juce::String(tried) + " tried)" + bad, bad.isEmpty());
    }
    {
        Track t("pad", 512, true);
        t.p->setChords({1, 7});
        t.run(0.1);
        automate(*t.p, "chord3", 1);
        t.run(0.5);
        const bool none = t.hits.empty() && t.p->held == 0;
        automate(*t.p, "chord2", 1);
        t.run(0.5);
        check("with two chords on the face Chord 3 does nothing; Chord 2 is the second (" + names(t.hits) + "), its button lit", none && t.hits.size() == 5 && t.hits[0].second == chordNotes(7)[0] && t.p->chordsDown == 1 << 7);
    }
    {
        // whatever moves while it sounds, letting go ends what was started: nothing held, nothing sounding
        juce::String left;
        for (auto &[what, move] : std::vector<std::pair<const char *, std::function<void(RiemannProcessor &)>>>{
                 {"another preset", [](RiemannProcessor &p) { p.setCurrentProgram(presetAt("wide")); }},
                 {"an arp preset", [](RiemannProcessor &p) { p.setCurrentProgram(presetAt("trance")); }},
                 {"the groove", [](RiemannProcessor &p) { p.setByName("groove", 1); }},
                 {"the octave switch", [](RiemannProcessor &p) { p.setByName("shift", 1); }},
                 {"the preset's octave", [](RiemannProcessor &p) { p.setByName("up", 1); }},
                 {"the chords", [](RiemannProcessor &p) { p.setChords({1, 5}); }},
                 {"the zeros a note", [](RiemannProcessor &p) { p.setByName("voices", 64); }},
                 {"Hold", [](RiemannProcessor &p) { p.setByName("hold", 1); }}})
            for (const char *preset : {"pad", "trance"})
            {
                Track t(preset, 512, true);
                automate(*t.p, "chord2", 1);
                t.run(0.5);
                const int before = t.p->held.load();
                move(*t.p);
                t.run(0.2);
                automate(*t.p, "chord2", 0);
                t.run(0.1);
                const int held = t.p->held.load();
                t.run(8);
                if (before == 0 || held != 0 || t.p->notes != 0 || t.p->chordsDown != 0)
                    left << " " << what << " on " << preset << " (" << before << ", " << held << ", " << t.p->notes.load() << ")";
            }
        check("a chord let go ends as it began, whatever moved in between" + left, left.isEmpty());
    }
    {
        // Hold, by parameter alone: a press latches, letting go does nothing, the same again lets it go, another replaces it
        Track t("pad", 512, true);
        auto tap = [&](const char *id) {
            automate(*t.p, id, 1);
            t.run(0.1);
            automate(*t.p, id, 0);
            t.run(0.1);
            return t.p->chordsDown.load();
        };
        automate(*t.p, "hold", 1);
        const int one = tap("chord1"), off = tap("chord1"), again = tap("chord1"), two = tap("chord2");
        const int held = t.p->held.load();
        automate(*t.p, "hold", 0);
        t.run(0.1);
        check("Hold on: Chord 1 tapped stays, tapped again ends, tapped once more stays, Chord 2 takes its place (" + juce::String(held) + " notes); Hold off ends it (" + juce::String(t.p->held.load()) + ")",
              one == 1 << 1 && off == 0 && again == 1 << 1 && two == 1 << 6 && held == 5 && t.p->held == 0 && t.p->chordsDown == 0);
    }
    {
        // the face and the host at the same chord, the window open or closed: what the face latched the host lets go
        Track t("pad", 512, true);
        auto latch = [&] { // as the window tells it: the chord's notes on, and its list of what is held
            for (int m : chordNotes(1))
            {
                const juce::String id = "c1:" + juce::String(m);
                ask(*t.p, RiemannProcessor::Ask::noteOn, id, m);
                t.p->faceHeld.emplace_back(id.toStdString(), m, 0.75f);
            }
            t.run(0.1);
        };
        t.p->setByName("hold", 1);
        t.run(0.1);
        latch();
        ask(*t.p, RiemannProcessor::Ask::noteOn, "k72", 72);
        t.run(0.1, key(48, true));
        const int before = t.p->held.load();
        const bool quiet = !t.p->letGoOfFace();
        automate(*t.p, "chord1", 1);
        t.run(0.1);
        const int same = t.p->held.load();
        const bool told = t.p->letGoOfFace() && t.p->faceHeld.empty() && !t.p->letGoOfFace();
        automate(*t.p, "chord1", 0);
        latch();
        automate(*t.p, "chord2", 1);
        t.run(0.1);
        const int other = t.p->held.load();
        automate(*t.p, "chord2", 0);
        t.p->letGoOfFace();
        ask(*t.p, RiemannProcessor::Ask::noteOn, "k72", 72);
        t.run(0.1);
        automate(*t.p, "hold", 0);
        t.run(0.1);
        const int after = t.p->held.load();
        const bool toldToo = t.p->letGoOfFace();
        t.run(0.1, key(48, false));
        check("a chord and a key latched on the face, the host's C3 held (" + juce::String(before) + "): Chord 1 lets both go (" + juce::String(same) + " left, the face told), Chord 2 replaces the face's chord (" + juce::String(other) + "), Hold off ends all but the host's note (" + juce::String(after) + ")",
              before == 7 && quiet && same == 1 && told && other == 6 && after == 1 && toldToo && t.p->held == 0);
    }
    {
        // a program is the sound's: it leaves the hands alone, but for the octave switch, which goes back to 0 (the owner, 25 Dec)
        RiemannProcessor p;
        p.prepareToPlay(48000, 512);
        p.setByName("play", 1);
        p.setByName("hold", 1);
        automate(p, "chord3", 1);
        bool same = true;
        for (int i = 0; i < p.getNumPrograms(); ++i)
        {
            const bool other = i != p.getCurrentProgram();
            p.setByName("shift", -2);
            p.setCurrentProgram(i);
            same = same && p.playing() && p.holding() && p.shift() == (other ? 0 : -2) && p.params.getParameter("chord3")->getValue() == 1;
        }
        check("every program leaves Play, Hold and a pressed chord as they are, and puts the octave switch back", same);
    }
    {
        // a project: Play and the switch come back, Hold and the chords open off, also if a file says otherwise; and one
        // from the first beta, which has Play and the switch by name and none of the parameters
        Track a("pad", 512, true);
        a.p->setByName("play", 1);
        a.p->setByName("shift", 2);
        a.p->setByName("hold", 1);
        automate(*a.p, "chord1", 1);
        a.run(0.2);
        juce::MemoryBlock saved;
        a.p->getStateInformation(saved);
        const auto xml = juce::AudioProcessor::getXmlFromBinary(saved.getData(), int(saved.getSize()));
        auto opened = [&](const juce::XmlElement &from) {
            juce::MemoryBlock state;
            juce::AudioProcessor::copyXmlToBinary(from, state);
            auto t = std::make_unique<Track>("trance", 512, true);
            t->run(0.2);
            automate(*t->p, "chord2", 1); // the instance was in the middle of something
            t->run(0.2);
            t->p->setStateInformation(state.getData(), int(state.getSize()));
            t->run(0.1);
            t->hits.clear();
            t->run(1);
            return t;
        };
        auto fine = [&](Track &t, bool on, int shift) {
            bool off = !t.p->holding();
            for (int i = 0; i < 4; ++i)
                off = off && t.p->params.getParameter(chordIds[i])->getValue() == 0;
            const bool silent = t.hits.empty() && t.p->held == 0 && t.p->notes == 0;
            automate(*t.p, "chord1", 1);
            t.run(0.2);
            return off && silent && t.p->playing() == on && t.p->shift() == shift && t.hits.size() == 5 && t.hits[0].second == 53 + 12 * shift;
        };
        const bool now = fine(*opened(*xml), true, 2);
        juce::XmlElement parked(*xml), beta(*xml), older(*xml);
        for (auto *c : parked.getChildIterator())
            if (c->getStringAttribute("id").startsWith("chord") || c->getStringAttribute("id") == "hold")
                c->setAttribute("value", 1.0);
        for (auto *id : ids::hands)
            beta.removeChildElement(beta.getChildByAttribute("id", id), true);
        older = beta;
        older.removeAttribute("play");
        older.removeAttribute("shift");
        const bool said = fine(*opened(parked), true, 2), old = fine(*opened(beta), true, 2), oldest = fine(*opened(older), false, 0);
        check("a project opens with Play on, the switch at +2, Hold and the chords off, silent until a chord is pressed; also one that says a chord is pressed, one from the first beta, and one from before 5 Dec (Play off, no switch)",
              beta.getNumChildElements() == 19 && xml->getIntAttribute("play") == 1 && xml->getIntAttribute("shift") == 2 && now && said && old && oldest);
    }
    {
        // An automation plays the same every time: played and exported, wherever the parameters stood before (the song
        // stopped on a pressed chord), after a new prepareToPlay or a reset. Chord 1 stands on On from the song's start.
        auto song = [](bool offline, int before) {
            Track t("trance", 512);
            t.p->setNonRealtime(offline);
            if (before > 0) // the song played before, and stopped in the middle of the first chord
            {
                automate(*t.p, "chord1", 1);
                t.host.playing = true;
                t.run(0.6);
                t.host.playing = false;
                t.run(0.5);
            }
            if (before == 2)
                t.p->reset();
            else
                t.prepare();
            t.run(8 * 512 / 48000.0);
            t.host.ppq = 0;
            t.host.playing = true;
            const double from = t.now();
            t.hits.clear();
            std::vector<std::pair<long long, int>> out;
            for (int b = 0; b < 400; ++b)
            {
                for (auto &[at, id, x] : std::vector<std::tuple<int, const char *, float>>{{0, "chord1", 1.f}, {90, "chord1", 0.f}, {90, "chord2", 1.f}, {180, "chord2", 0.f}, {180, "hold", 1.f}, {200, "chord3", 1.f}, {210, "chord3", 0.f}, {300, "hold", 0.f}, {320, "octave", 0.8f}, {330, "chord4", 1.f}, {390, "chord4", 0.f}})
                    if (at == b)
                        automate(*t.p, id, x);
                t.run(512 / 48000.0);
            }
            // a reset in an export starts the synth's clock over, as a new prepareToPlay does; one while playing leaves it
            const long long start = before == 2 && !offline ? (long long)std::llround(from * 48000) : (long long)std::llround(8 * 512.0);
            for (auto &[at, m] : t.hits)
                out.push_back({(long long)std::llround(at * 48000) - start, m});
            return out;
        };
        const auto first = song(false, 0);
        bool same = true;
        for (bool offline : {false, true})
            for (int before : {0, 1, 2})
                same = same && song(offline, before) == first;
        check("chords, Hold and the octave automated: the same " + juce::String(int(first.size())) + " notes at the same samples played and exported, wherever the parameters stood before", first.size() > 25 && same);
    }
    {
        // the host stops on a pressed chord: it is let go; the host starts: it is pressed again. Off while it stands still: nothing
        Track t("pad", 512, true);
        t.host.playing = true;
        automate(*t.p, "chord1", 1);
        t.run(0.5);
        const int on = t.p->held.load();
        t.host.playing = false;
        t.run(0.1);
        const int stopped = t.p->held.load();
        t.host.playing = true;
        t.run(0.1);
        const int again = t.p->held.load();
        t.host.playing = false;
        t.run(0.1);
        automate(*t.p, "chord1", 0);
        t.host.playing = true;
        t.run(0.1);
        const int off = t.p->held.load();
        t.host.playing = false;
        automate(*t.p, "chord1", 1); // by hand, the song standing still: it sounds
        t.run(0.1);
        automate(*t.p, "chord1", 0);
        t.run(0.1);
        automate(*t.p, "chord1", 1);
        t.run(0.1);
        const int hand = t.p->held.load();
        t.run(0.1, [] { juce::MidiBuffer m; m.addEvent(juce::MidiMessage::allNotesOff(1), 0); return m; }());
        const int panic = t.p->held.load();
        t.prepare();
        t.run(0.1);
        check("the host stopping lets a pressed chord go (" + juce::String(on) + ", " + juce::String(stopped) + "), starting presses it again (" + juce::String(again) + "); pressed with the song standing still it sounds (" + juce::String(hand) + "), until a panic (" + juce::String(panic) + "), and not after a new prepareToPlay",
              on == 5 && stopped == 0 && again == 5 && off == 0 && hand == 5 && panic == 0 && t.p->held == 0);
    }
    {
        // The host goes round one bar: every pass has bar 1's chord (a tick on the loop's end was bar 2's in most hosts'
        // buffers). An export with the loop switched on runs through it: bar 2 has its own.
        const auto second = [](bool offline) {
            Track t("pad", 512, true);
            automate(*t.p, "play", 1);
            t.p->setNonRealtime(offline);
            t.host.loopTo = 4;
            t.host.playing = true;
            t.run(4 * 60.0 / 124 * 2.5);
            std::set<int> bars[3];
            for (auto &[at, m] : t.hits)
                bars[std::min(2, int((at + 0.02) / (4 * 60.0 / 124)))].insert(m);
            return std::pair{bars[1] == bars[0] && bars[2] == bars[0], bars[0].size() == 5 && bars[1].size() == 5 && bars[2].size() == 5};
        };
        const auto [round, full] = second(false);
        const auto [same, fullToo] = second(true);
        check("a loop of one bar: bar 1's chord on every pass; exported, the song goes on past it", round && full && !same && fullToo);
    }
    {
        // Hall size moves under a song: the hall sounds on until it rests, exported as played (an export made a new one every
        // block, each from silence: no tail at all while it moved)
        const auto tail = [](bool offline, bool moves) {
            Track t("pad", 512);
            t.p->setByName("release", 0.05);
            t.p->setByName("echo", 0);
            t.p->setNonRealtime(offline);
            t.host.playing = true;
            t.run(1);
            double sum = 0;
            for (int i = 0; i < 200; ++i)
            {
                if (moves)
                    automate(*t.p, "size", 0.4f + 0.002f * float(i));
                t.sound.clear();
                t.run(512 / 48000.0, i % 50 == 0 ? key(69, true) : i % 50 == 5 ? key(69, false) : juce::MidiBuffer{});
                if (i % 50 > 35)
                    for (float x : t.sound)
                        sum += double(x) * x;
            }
            return 10 * std::log10(sum + 1e-20);
        };
        const double still = tail(true, false), moved = tail(true, true), live = tail(false, true);
        check("Hall size moves: the tail stays, exported (" + juce::String(moved, 1) + " dB) as played (" + juce::String(live, 1) + "), as loud as with a hall that stands still (" + juce::String(still, 1) + ")",
              still > -40 && std::abs(moved - still) < 3 && std::abs(live - moved) < 1);
    }
    {
        // the face lets go (Hold off, another chord under Hold, Zeros a note): its own notes end, a clip's plays on
        Track t("pad", 512, true);
        t.host.playing = true;
        t.run(0.2, key(48, true));
        ask(*t.p, RiemannProcessor::Ask::noteOn, "k60", 60);
        t.run(0.2);
        const int both = t.p->held;
        ask(*t.p, RiemannProcessor::Ask::allOff);
        t.run(3);
        const int one = t.p->held;
        const float level = t.run(0.1);
        check("the face lets go of its notes: the host's own plays on", both == 2 && one == 1 && level > 0.01f);
    }
    {
        // the modulation wheel up, then a new prepareToPlay: the window shows the Height that sounds, the knob's
        Track t("pad", 512, true);
        juce::MidiBuffer wheel;
        wheel.addEvent(juce::MidiMessage::controllerEvent(1, 1, 127), 0);
        t.run(0.1, wheel);
        const bool up = t.p->wheelHeight > 0;
        t.prepare();
        t.run(0.1);
        check("the wheel's Height is forgotten with the instrument it was for, in the window too", up && t.p->wheelHeight < 0);
    }
    {
        // The song jumps back in the middle of Play's chord, while it runs: the first chord sounds as long as it did the
        // first time (its predecessor's end, lined up already, cut it off after a second)
        Track t("pad", 512, true);
        t.p->setByName("release", 0.05);
        automate(*t.p, "play", 1);
        t.host.playing = true;
        const auto level = [](const Track &t, double from, double to) {
            double sum = 0;
            const size_t a = size_t(from * t.sr) * 2 / size_t(t.size * 2) * size_t(t.size * 2), b = size_t(to * t.sr) * 2 / size_t(t.size * 2) * size_t(t.size * 2);
            for (size_t i = a; i < b; ++i)
                sum += double(t.sound[i]) * t.sound[i];
            return 10 * std::log10(sum / double(b - a) + 1e-20);
        };
        t.run(9.2); // bar 5 began at 7.74 s and holds the first bar's chord again
        const double first = level(t, 0.7, 1.8);
        t.host.ppq = 0;
        t.sound.clear();
        t.run(2);
        const double after = level(t, 0.7, 1.8);
        check("the song jumps back while Play's chord sounds: the first chord is as loud after a second as at the start (" + juce::String(first, 1) + ", then " + juce::String(after, 1) + " dB)", first > -40 && std::abs(first - after) < 1);
    }
    {
        // the tempo changes while the synth is bypassed, long into a song: the echo is the new tempo's at once
        const auto note = [](Track &t) {
            t.sound.clear();
            t.run(3, key(60, true));
            return t.sound;
        };
        Track was("pluck", 512), fresh("pluck", 512);
        for (Track *t : {&was, &fresh})
        {
            t->p->setNonRealtime(true);
            t->p->setByName("echo", 0.6);
        }
        was.run(4, key(60, true));
        was.host.bpm = 110; // the last new echo is asked for at 4 s
        was.run(1);
        juce::MidiBuffer none;
        for (int i = 0; i < 20; ++i)
            was.p->processBlockBypassed(was.buffer, none);
        was.host.bpm = fresh.host.bpm = 93;
        const auto after = note(was), ought = note(fresh);
        check("a tempo changed during a bypass: the echo has the new one at once, sample for sample as in a new synth", after == ought);
    }
    {
        // One export after another, as REAPER makes them: a reset between them, the transport never seen to stop, no new
        // prepareToPlay. Sample for sample the same, with hall and echo, also where chance picks the arp's notes.
        juce::String wrong;
        for (const char *id : {"pad", "pcascade", "trance", "primes"})
            for (const bool chance : {false, true})
            {
                Track t("glass", 512);
                t.p->setCurrentProgram(presetAt(id)); // picked after prepareToPlay, no sound since
                if (chance)
                {
                    t.p->setByName("groove", 3);
                    t.p->setByName("order", 6);
                }
                automate(*t.p, "play", 1);
                t.p->setNonRealtime(true);
                t.host.playing = true;
                std::vector<float> first;
                for (int pass = 0; pass < 3; ++pass)
                {
                    t.p->reset();
                    t.host.ppq = 0;
                    t.sound.clear();
                    t.run(5.3);
                    if (pass == 0)
                        first = t.sound;
                    else if (t.sound != first)
                        wrong << " " << id << (chance ? " (random arp)" : "") << " pass " << pass + 1;
                }
            }
        check("the same song exported three times in a row is the same three times" + (wrong.isEmpty() ? wrong : ": not" + wrong), wrong.isEmpty());
    }
    {
        // A bypass, as an automation makes one in the middle of a song: silence and no notes while it lasts, then Play
        // goes on at the song's place, and it is still on in the project. The song a second time sounds the same.
        const auto pass = [](Track &t) {
            juce::MidiBuffer none;
            std::array<size_t, 3> n{};
            t.host.playing = false;
            t.run(2);
            t.host.playing = true;
            t.host.ppq = 0;
            t.hits.clear();
            t.run(2);
            n[0] = t.hits.size();
            float level = 0;
            for (int i = 0; i < 100; ++i)
            {
                t.p->processBlockBypassed(t.buffer, none);
                level = juce::jmax(level, t.buffer.getMagnitude(0, t.size));
                t.host.ppq += t.size / t.sr * t.host.bpm / 60;
            }
            n[1] = t.hits.size() - n[0] + (level > 0 ? 1000 : 0);
            t.run(4);
            n[2] = t.hits.size() - n[0];
            return n;
        };
        Track t("trance", 512, true);
        automate(*t.p, "play", 1);
        const auto first = pass(t);
        juce::MemoryBlock saved;
        t.p->getStateInformation(saved);
        const auto xml = juce::AudioProcessor::getXmlFromBinary(saved.getData(), int(saved.getSize()));
        const bool on = t.p->playing() && xml->getIntAttribute("play", -1) == 1 && xml->getChildByAttribute("id", "play")->getDoubleAttribute("value", -1) == 1;
        const auto second = pass(t);
        check("a bypass in the middle of a song with Play on: " + juce::String(int(first[0])) + " notes, " + juce::String(int(first[1])) + " while it lasts, " + juce::String(int(first[2])) + " after it, Play still on; the song again: " + juce::String(int(second[0])) + ", " + juce::String(int(second[1])) + ", " + juce::String(int(second[2])),
              first[0] > 8 && first[1] == 0 && first[2] > 16 && on && second == first);
    }
}

/** The pitch wheel (a tester, Dec: it did nothing): two semitones up and down, and back in the middle after "reset all
    controllers", a stop, a bypass and a new prepareToPlay. The bend itself is dsp-tests' */
static void pitchWheel()
{
    auto wheel = [](int at) {
        juce::MidiBuffer m;
        m.addEvent(juce::MidiMessage::pitchWheel(1, at), 0);
        return m;
    };
    // a note after the wheel was moved and `back` done, against one with the wheel never touched
    auto after = [&](int at, const std::function<void(Track &)> &back) {
        Track t("pad", 512, true);
        t.run(0.1);
        if (at >= 0)
            t.run(0.1, wheel(at));
        else
            t.run(0.1);
        back(t);
        t.sound.clear();
        t.run(1, key(69, true));
        return std::move(t.sound);
    };
    auto send = [](Track &t, const juce::MidiMessage &m) {
        juce::MidiBuffer b;
        b.addEvent(m, 0);
        t.run(0.1, b);
    };
    const auto nothing = [](Track &) {};
    juce::String wrong;
    for (auto &[what, back] : std::vector<std::pair<const char *, std::function<void(Track &)>>>{
             {"the wheel let go", [&](Track &t) { t.run(0.1, wheel(8192)); }},
             {"reset all controllers", [&](Track &t) { send(t, juce::MidiMessage::allControllersOff(1)); }},
             {"a reset", [](Track &t) { t.p->reset(); t.run(0.1); }},
             {"a new prepareToPlay", [](Track &t) { t.prepare(); }},
             {"a bypass", [](Track &t) { juce::MidiBuffer none; t.p->processBlockBypassed(t.buffer, none); }}})
        if (after(16383, back) != after(-1, back))
            wrong << " " << what;
    const bool bends = after(16383, nothing) != after(-1, nothing) && after(0, nothing) != after(-1, nothing) && after(8192, nothing) == after(-1, nothing);
    check("the pitch wheel bends a note, and is back in the middle, sample for sample, after it is let go, reset all controllers, a reset, a new prepareToPlay and a bypass" + (wrong.isEmpty() ? wrong : ": not after" + wrong), bends && wrong.isEmpty());
}

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    playFollowsTheHost();
    octaveSwitch();
    hands();
    pitchWheel();
    {
        RiemannProcessor p;
        check("33 programs, the first is Prime cascade", p.getNumPrograms() == 33 && p.getProgramName(0) == "Prime cascade");

        // every knob says something, and reads its own words back
        bool texts = true;
        for (auto *q : p.getParameters())
            for (float x : {0.f, 0.31f, 0.77f, 1.f})
            {
                const auto t = q->getText(x, 64);
                texts = texts && t.isNotEmpty();
                if (dynamic_cast<juce::AudioParameterFloat *>(q))
                    texts = texts && std::abs(q->getValueForText(t) - x) < 0.06f;
            }
        check("every knob shows its value in words and reads them back", texts);

        // every program survives a save and a load, in another instance
        bool same = true;
        for (int i = 0; i < p.getNumPrograms(); ++i)
        {
            p.setCurrentProgram(i);
            juce::MemoryBlock saved;
            p.getStateInformation(saved);
            RiemannProcessor other;
            other.setStateInformation(saved.getData(), int(saved.getSize()));
            same = same && other.getCurrentProgram() == i && other.follow.load() == p.follow.load() && other.up.load() == p.up.load();
            same = same && (p.follow.load() != 0) == presets()[size_t(i)].patch.sound.follow && p.up.load() == presets()[size_t(i)].patch.groove.up;
            for (int k = 0; k < p.getParameters().size(); ++k)
                same = same && p.getParameters()[k]->getValue() == other.getParameters()[k]->getValue();
        }
        check("a saved state comes back as it was, for every program", same);
    }
    {
        // A project as the released beta 2 wrote it, letter for letter (23 Dec, from its VST3: program 22, six knobs moved
        // at random). It has no Play, Hold, octave or chords in it.
        const juce::String beta =
            R"(<?xml version="1.0" encoding="UTF-8"?> <riemann program="22" follow="0" up="0" tempo="124.0" chords="1,6,3,7"><PARAM id="attack" value="0.0"/>)"
            R"(<PARAM id="bright" value="1.0"/><PARAM id="decay" value="0.4894581735134125"/><PARAM id="echo" value="0.1700000017881393"/>)"
            R"(<PARAM id="etime" value="1.0"/><PARAM id="groove" value="3.0"/><PARAM id="height" value="0.9554682970046997"/><PARAM id="late" value="0.0"/>)"
            R"(<PARAM id="oct" value="2.0"/><PARAM id="order" value="5.0"/><PARAM id="phase" value="0.1537391692399979"/><PARAM id="rate" value="5.0"/>)"
            R"(<PARAM id="release" value="0.2592242956161499"/><PARAM id="reverb" value="0.3100000023841858"/><PARAM id="rhythm" value="0.0"/>)"
            R"(<PARAM id="shape" value="0.6846289038658142"/><PARAM id="size" value="0.7132104635238647"/><PARAM id="voices" value="2.0"/>)"
            R"(<PARAM id="width" value="0.4449999928474426"/></riemann>)";
        const auto xml = juce::parseXML(beta);
        juce::MemoryBlock b;
        juce::AudioProcessor::copyXmlToBinary(*xml, b);
        RiemannProcessor p;
        p.setCurrentProgram(3);
        for (const char *id : {"play", "hold"})
            p.setByName(id, 1);
        p.setByName("shift", 2);
        p.setStateInformation(b.getData(), int(b.getSize()));
        juce::MemoryBlock again;
        p.getStateInformation(again);
        const auto now = juce::AudioProcessor::getXmlFromBinary(again.getData(), int(again.getSize()));
        int kept = 0;
        for (auto *was : xml->getChildIterator())
            if (auto *is = now->getChildByAttribute("id", was->getStringAttribute("id")))
                kept += std::abs(is->getDoubleAttribute("value", -9) - was->getDoubleAttribute("value")) < 1e-6 ? 1 : 0;
        check("a project beta 2 saved opens with all its knobs where they were (" + juce::String(kept) + " of 19), Play and Hold off and no octave shift",
              kept == 19 && p.getCurrentProgram() == 22 && p.follow == 0 && p.up == 0 && !p.playing() && !p.holding() && p.shift() == 0);
    }
    {
        // A project or a preset from a stranger. Each of these ended the host: tags inside tags until the stack is full,
        // an entity that names itself. They are not read at all, and the plugin stays as it was.
        RiemannProcessor p;
        p.setCurrentProgram(9);
        juce::MemoryBlock before, after;
        p.getStateInformation(before);
        const auto wrapped = [](const juce::String &xml, const char *raw = nullptr) {
            const juce::String u = xml;
            const char *text = raw != nullptr ? raw : u.toRawUTF8();
            const auto n = juce::uint32(std::strlen(text)), magic = juce::uint32(0x21324356);
            juce::MemoryBlock b;
            b.append(&magic, 4);
            b.append(&n, 4);
            b.append(text, n + 1);
            return b;
        };
        const auto deep = [](int n) { return "<riemann>" + juce::String::repeatedString("<a>", n) + juce::String::repeatedString("</a>", n) + "</riemann>"; };
        int unread = 0, bytes = 0;
        for (const auto &b : {wrapped("<!DOCTYPE r [<!ENTITY a \"&xa;\">]><riemann>&a;</riemann>"), wrapped("<!DOCTYPE r [ <!ENTITY a \"xx&a;xx&a;\"> ]><riemann x=\"&a;\"/>"),
                              wrapped({}, "\xc0\xbc!DOCTYPE r [<!ENTITY a \"&xa;\">]><riemann>&a;</riemann>"), // the first < written the long way
                              wrapped(deep(200000)), wrapped(deep(15000)), wrapped(deep(1000)), wrapped("<riemann chords=\"" + juce::String::repeatedString("3,", 500000) + "\"/>")})
        {
            p.setStateInformation(b.getData(), int(b.getSize()));
            after.reset();
            p.getStateInformation(after);
            unread += before == after ? 1 : 0;
        }
        for (const char *odd : {"", "V", "VC2!", "VC2!\xff\xff\xff\xff<", "VC2!\x05"})
            p.setStateInformation(odd, int(std::strlen(odd)));
        after.reset();
        p.getStateInformation(after);
        // a real one is far inside what is read, whichever preset it is
        for (int i = 0; i < p.getNumPrograms(); ++i)
        {
            juce::MemoryBlock b;
            p.setCurrentProgram(i);
            p.getStateInformation(b);
            bytes = juce::jmax(bytes, int(b.getSize()));
        }
        check("projects made to end the host: " + juce::String(unread) + " of 7 left unread, the plugin as it was; a real one is " + juce::String(bytes) + " bytes at most", unread == 7 && before == after && bytes < 8192);
    }
    {
        // the Supersaw pad, four notes held for a second: the plugin against the plain instrument
        const double sr = 48000;
        const std::vector<int> chord{53, 56, 60, 63};
        RiemannProcessor p;
        int padAt = 0;
        for (size_t i = 0; i < presets().size(); ++i)
            if (std::string(presets()[i].id) == "pad")
                padAt = int(i);
        p.setCurrentProgram(padAt);
        const auto got = play(p, sr, 512, 3, chord, 1000, 49000);

        std::ifstream f(ZEROS_FILE, std::ios::binary);
        std::vector<char> bytes{std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
        const auto zeros = zeta::Zeros::fromBytes(bytes.data(), bytes.size());
        Instrument inst(zeros, sr);
        const Patch pad = presets()[size_t(padAt)].patch;
        inst.patch = pad;
        inst.synth.settings = pad.sound;
        inst.synth.reset();
        inst.room.setHall(hallSeconds(pad.size));
        inst.room.setEcho(pad.etime, 60.0 / 124 / 4);
        const int total = int(3 * sr);
        std::vector<float> want(size_t(total) * 2);
        inst.process(&want[0], &want[size_t(total)], 1000);
        for (int n : chord)
            inst.noteOn("m" + std::to_string(n), n, juce::MidiMessage::noteOn(1, n, juce::uint8(100)).getFloatVelocity());
        inst.process(&want[1000], &want[size_t(total) + 1000], 48000);
        for (int n : chord)
            inst.noteOff("m" + std::to_string(n));
        inst.process(&want[49000], &want[size_t(total) + 49000], total - 49000);
        float worst = 0, peak = 0;
        for (size_t i = 0; i < want.size(); ++i)
        {
            worst = std::max(worst, std::abs(want[i] - got[i]));
            peak = std::max(peak, std::abs(want[i]));
        }
        check("a preset through the plugin is the same samples as through the plain instrument (peak " + juce::String(peak, 2) + ", apart " + juce::String(worst, 9) + ")", peak > 0.05f && worst < 1e-6f);

        // other block sizes and sample rates: sound, no wrong numbers, silence at the end
        bool fine = true;
        for (double rate : {44100.0, 96000.0})
            for (int size : {64, 1024})
            {
                RiemannProcessor q;
                q.setCurrentProgram(12); // Pluck
                const auto out = play(q, rate, size, 6, chord, 300, int(rate));
                float top = 0, tail = 0;
                for (size_t i = 0; i < out.size(); ++i)
                {
                    fine = fine && std::isfinite(out[i]);
                    top = std::max(top, std::abs(out[i]));
                }
                for (size_t i = size_t(5.9 * rate); i < size_t(6 * rate); ++i)
                    tail = std::max(tail, std::abs(out[i]));
                fine = fine && top > 0.05f && top <= 1.f && tail < 2e-3f;
            }
        check("at 44.1 and 96 kHz, in blocks of 64 and 1,024: sound, then silence", fine);
    }
    {
        // A clip played harder sounds louder on the grooves too (audit 30 Nov, finding 1: the Trance arp at velocity 30
        // and 127 was the same samples). By hand, a groove's note is its own loudness times the key's velocity against a
        // key on the face's: 30 is 0.24 of the arp's 0.8, 127 is 1. Each note sounds at 0.35 + 0.65 times its loudness,
        // so about 6 dB apart; a held pad, which always followed velocity, as much.
        auto rms = [](const std::vector<float> &x) { double s = 0; for (float v : x) s += double(v) * v; return std::sqrt(s / double(x.size())); };
        auto apart = [&](const char *preset, const std::vector<int> &notes) {
            const auto soft = clip(preset, notes, 30), hard = clip(preset, notes, 127);
            float top = 0;
            for (float v : hard)
                top = std::max(top, std::abs(v));
            return std::make_pair(20 * std::log10(rms(hard) / rms(soft)), top);
        };
        const std::vector<int> fm7{53, 56, 60, 63};
        bool all = true;
        juce::String said;
        for (const char *id : {"trance", "house", "pulse"})
        {
            const auto [db, top] = apart(id, fm7);
            all = all && db > 5 && db < 7 && top <= 1.f;
            said << id << " " << juce::String(db, 2) << " dB, ";
        }
        const auto pad = apart("pad", fm7);
        check("a clip at velocity 30 and at 127, through the plugin with the song running: " + said + "Supersaw pad " + juce::String(pad.first, 2) + " dB", all && pad.first > 5);
    }
    {
        // The face played a few hundred times while the host does not run the sound: the queue fills and a note-off
        // is lost. Nothing may ring on once the sound runs again.
        RiemannProcessor p;
        p.setCurrentProgram(27); // a pad: a held note rings as long as it is held
        p.prepareToPlay(48000, 512);
        auto say = [&](RiemannProcessor::Ask::Kind kind, const char *id, int midi) {
            RiemannProcessor::Ask a;
            a.kind = kind;
            std::snprintf(a.id, sizeof(a.id), "%s", id);
            a.midi = midi;
            p.ask(a);
        };
        say(RiemannProcessor::Ask::noteOn, "k60", 60);
        for (int i = 0; i < 400; ++i)
        {
            say(RiemannProcessor::Ask::noteOn, "k64", 64);
            say(RiemannProcessor::Ask::noteOff, "k64", 64);
        }
        say(RiemannProcessor::Ask::noteOff, "k60", 60); // does not fit any more
        juce::AudioBuffer<float> buffer(2, 512);
        juce::MidiBuffer none;
        for (int i = 0; i < 4; ++i)
            p.processBlock(buffer, none);
        const int held = p.held.load();
        for (int i = 0; i < 48000 * 12 / 512; ++i)
            p.processBlock(buffer, none);
        check("a note-off lost in a full queue leaves nothing held or ringing (held " + juce::String(held) + ", notes after 12 s " + juce::String(p.notes.load()) + ", level " + juce::String(buffer.getMagnitude(0, 512), 5) + ")",
              held == 0 && p.notes.load() == 0 && buffer.getMagnitude(0, 512) < 1e-3f);
    }
    std::cout << (failures ? "\nFAILED: " + std::to_string(failures) : std::string("\nAll passed.")) << std::endl;
    return failures ? 1 : 0;
}
