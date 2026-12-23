// The plugin's own code, driven as a host would but without one: its programs and saved state, its knobs' texts,
// MIDI in, a preset played through processBlock against the same notes through the plain instrument, and Play
// against the host's transport.
#include "../plugin/src/Processor.h"

#include <juce_events/juce_events.h>

#include <algorithm>
#include <fstream>
#include <iostream>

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
    double bpm = 124, ppq = 0;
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
    the chords": they sound while the host's transport runs, and Play pressed with the host stopped waits for it. Notes
    held by hand keep the own clock; a host with no transport leaves Play to it. */
static void playFollowsTheHost()
{
    const double sr = 48000;
    {
        // pressed while the host stands still: on, waiting, and silent
        Track a("pad", 512, true);
        a.p->playing = 1; // Play on the face (Editor.cpp)
        const float level = a.run(2);
        check("Play pressed with the host stopped: on and waiting (" + juce::String(a.p->playing.load()) + ", " + juce::String(a.p->waits.load()) + "), no note in 2 s (" + juce::String(int(a.hits.size())) + "), silent (peak " + juce::String(level, 7) + ")",
              a.p->playing == 1 && a.p->waits == 1 && a.hits.empty() && level < 1e-6f);
    }
    {
        // the host starts in the middle of bar 2: the chords from there on, on the song's sixteenths (an arp in sixteenths)
        Track b("trance", 128);
        b.p->playing = 1;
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
        c.p->playing = 1;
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
              sounding > 0 && left == 0 && c.hits.size() == before && tail < 1e-6f && c.p->playing == 1 && c.p->waits == 1);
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
        d.p->playing = on ? 1 : 0;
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
        e.p->playing = 1;
        e.run(2);
        check(juce::String(kind == 0 ? "no playhead" : kind == 1 ? "a playhead with no position" : "a position with no song in it (JUCE's standalone)") + ", Play on: it runs by itself, " + juce::String(int(e.hits.size())) + " arp notes in 2 s, not waiting",
              e.hits.size() >= 15 && e.p->waits == 0);
    }
    {
        // saved with the project: Play on comes back on (waiting while the host stands still, playing once it runs, and
        // through a new prepareToPlay); a project from before 5 Dec has no Play in it and loads with Play off
        Track f("pad", 512);
        f.p->playing = 1;
        juce::MemoryBlock saved;
        f.p->getStateInformation(saved);
        Track g("trance", 512); // the instance was something else before
        g.p->setStateInformation(saved.getData(), int(saved.getSize()));
        g.prepare();
        const bool back = g.p->playing == 1 && g.p->getCurrentProgram() == presetAt("pad");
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
        h.p->playing = 1; // on in the instance before
        h.p->setStateInformation(old.getData(), int(old.getSize()));
        h.host.playing = true;
        h.run(3);
        check("a project saved without Play loads with Play off, and the host starting does not start the chords (" + juce::String(int(h.hits.size())) + " notes in 3 s)",
              had && h.p->playing == 0 && h.hits.empty());
    }
    {
        // an export (faster than real time) plays what playing plays: Play on, the host standing still, then from bar 1
        auto bounce = [](bool offline) {
            Track x("trance", 512);
            x.p->setNonRealtime(offline);
            x.p->playing = 1;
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
                    t.p->playing = 1;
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
        e.p->playing = 1;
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
        const bool back = g.p->shift == -2 && int(g.p->settings()["shift"]) == -2 && g.p->positions()[21] == -2.f && g.p->getCurrentProgram() == presetAt("pad");
        check("a project saved with the switch at -2 reopens with it (" + juce::String(g.p->shift.load()) + ", the window told " + g.p->settings()["shift"].toString() + "): the host's C4 sounds " + names(g.hits),
              back && g.hits.size() == 1 && g.hits[0].second == 36);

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
        check("a project saved without the switch loads with none (" + juce::String(h.p->shift.load()) + "), also over an instance at +1 that is running: C4 sounds " + names(h.hits),
              had && h.p->shift == 0 && h.hits.size() == 1 && h.hits[0].second == 60);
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
            x.p->playing = 1;
            x.host.playing = true;
            x.run(4);
            const float peak = loudest(x.sound);
            fine = fine && finite(x.sound) && peak <= 1.f && !x.hits.empty();
            said << id << " " << juce::String(peak, 2) << ", ";
        }
        check("Play at +2 and -3, the highest and lowest presets: sound, no wrong numbers, under the ceiling (peaks " + said.dropLastCharacters(2) + ")", fine);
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
