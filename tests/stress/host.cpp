// The plugin's processor driven the way hosts drive it, without a host: for the audit before the public beta
// (Breysel/unsquare research/riemann-synth/audit-2026-11-28-plugin.md). Every mode prints one line per check,
// "ok" or "FAIL", with the numbers, and exits non-zero if a check failed. Nothing here changes the synth.
//
//   stress fuzz    [seconds] [seed]    random host behaviour for that many seconds of wall-clock time
//   stress threads [seconds] [seed] [rude]  instances on their own audio threads while a "message thread" (and with
//                                      "rude" a second host thread) moves knobs, programs and state: for TSan
//   stress state   [rounds] [seed]     random settings saved and reopened in a new instance: same samples?
//   stress playhead                    what the grooves do with a stuck playhead, loops, jumps and tempo ramps
//   stress notes                       ways a host can leave a note sounding: bypass, reset, panic with the pedal down
//   stress bounce                      an offline render (faster than real time) against one at the speed of sound
//   stress insert                      a new instance inserted while the song plays at 90 bpm: the worst block, the echo
//   stress clicks                      a chord held while Hall size, echo time, tempo, program or Zeros change: dips, jumps
//   stress tail                        how long each preset rings after the last note, against the tail it reports
//   stress cap                         how many notes sound at once when notes come fast with a long release
//   stress memory                      memory and prepareToPlay time by sample rate, tempo and echo time
//   stress nasty                       NaN/inf/out-of-range values from automation, a corrupted state
//   stress bench   [seconds] [rates] [blocks] [presets]   time per processBlock, worst and typical, against its budget
//   stress heavy   [seconds] [rates] [buffers] [presets] [grooves]  the pads with Pulse (and their own groove), Play
//                                      running three chords: share of a core, worst callback, notes and voices, a hash
//   stress room                        the hall's and echo's cost, idle and with a chord, by rate, tempo and echo time
//   stress sweep                       the host automating Height (LFOs, jumps) over a held chord: time per block, a hash
//   stress long    [minutes] [preset]  minutes of playing per preset: wrong numbers, level, drift, silence
#include "../../plugin/src/Processor.h"

#include <juce_events/juce_events.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <functional>
#include <fstream>
#include <iostream>
#include <map>
#include <new>
#include <random>
#include <set>
#include <sstream>
#include <thread>
#include <ctime>

#include <csignal>
#include <sys/wait.h>
#include <unistd.h>

using namespace riemann;

// Memory taken while a callback runs (heavy counts it): every operator new on a thread that has `counting` set. Not
// with a sanitizer, which brings its own operator new (heavy then prints -1).
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#define STRESS_SANITIZED 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer) || __has_feature(memory_sanitizer)
#define STRESS_SANITIZED 1
#endif
#endif
namespace
{
thread_local bool counting = false;
#ifdef STRESS_SANITIZED
std::atomic<long long> taken{-1};
#else
std::atomic<long long> taken{0};
#endif
} // namespace
#ifndef STRESS_SANITIZED
void *operator new(std::size_t n)
{
    if (counting)
        taken.fetch_add(1, std::memory_order_relaxed);
    if (void *p = std::malloc(n ? n : 1))
        return p;
    throw std::bad_alloc();
}
void *operator new[](std::size_t n) { return operator new(n); }
void operator delete(void *p) noexcept { std::free(p); }
void operator delete[](void *p) noexcept { std::free(p); }
void operator delete(void *p, std::size_t) noexcept { std::free(p); }
void operator delete[](void *p, std::size_t) noexcept { std::free(p); }
#endif

namespace
{
int failures = 0;
void check(const std::string &what, bool ok)
{
    if (!ok)
        ++failures;
    std::cout << (ok ? "ok    " : "FAIL  ") << what << std::endl;
}
/** a measurement worth printing that is not a pass/fail check (a design question, or a corner noted as later) */
void info(const std::string &what) { std::cout << "note  " << what << std::endl; }
std::string fmt(const char *f, ...)
{
    char b[1024];
    va_list a;
    va_start(a, f);
    std::vsnprintf(b, sizeof b, f, a);
    va_end(a);
    return b;
}
double ms()
{
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
/** this thread's own CPU time: the work, without what other processes on the machine take */
double cpuMs()
{
    timespec t{};
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}
double db(double x) { return x > 0 ? 20 * std::log10(x) : -999; }
long rssKb()
{
    std::ifstream f("/proc/self/status");
    std::string line;
    while (std::getline(f, line))
        if (line.rfind("VmRSS:", 0) == 0)
            return std::stol(line.substr(6));
    return -1;
}
int presetIndex(const char *id)
{
    for (size_t i = 0; i < presets().size(); ++i)
        if (std::string(presets()[i].id) == id)
            return int(i);
    return 0;
}

/** FNV-1a over the bits of the samples */
struct Hash
{
    std::uint64_t h = 1469598103934665603ull;
    void add(const float *x, int n)
    {
        const auto *b = reinterpret_cast<const unsigned char *>(x);
        for (size_t i = 0; i < size_t(n) * sizeof(float); ++i)
            h = (h ^ b[i]) * 1099511628211ull;
    }
};

/** every sample any instance made, in order (printed at the end): a mode that plays the same each time prints the same
    hash before and after a change to the sound's code only if every sample is the same. One for each thread: only
    `threads` plays on several, and what it prints is the main thread's, which plays nothing. */
thread_local Hash heard;

/** what a host tells the plugin about its song */
struct PlayHead : juce::AudioPlayHead
{
    bool present = true, playing = false;
    double bpm = 124, ppq = 0;
    long long samples = 0;
    juce::Optional<PositionInfo> getPosition() const override
    {
        if (!present)
            return {};
        PositionInfo i;
        i.setBpm(bpm);
        i.setPpqPosition(ppq);
        i.setIsPlaying(playing);
        i.setTimeInSamples(samples);
        i.setTimeSignature(TimeSignature{4, 4});
        i.setPpqPositionOfLastBarStart(std::floor(ppq / 4) * 4);
        return i;
    }
    void advance(int n, double sr)
    {
        samples += n;
        if (playing)
            ppq += n / sr * bpm / 60.0;
    }
};

struct Rand
{
    std::mt19937_64 g;
    explicit Rand(uint64_t s) : g(s) {}
    double uni() { return std::uniform_real_distribution<double>(0, 1)(g); }
    int in(int lo, int hi) { return std::uniform_int_distribution<int>(lo, hi)(g); }
    bool chance(double p) { return uni() < p; }
    template <typename T> T pick(std::initializer_list<T> l) { return *(l.begin() + in(0, int(l.size()) - 1)); }
};

/** one plugin instance and the host around it */
struct Rig
{
    std::unique_ptr<RiemannProcessor> p = std::make_unique<RiemannProcessor>();
    PlayHead head;
    double sr = 48000;
    int size = 512;
    juce::AudioBuffer<float> buf{2, 8192};
    long long bad = 0, over = 0;
    float peak = 0;
    std::map<std::pair<int, int>, int> on; // (channel, note): how many note-ons the host has sent without a note-off
    std::deque<std::string> trace;         // the last host actions, to print with a failure

    Rig() { p->setPlayHead(&head); }
    void note(const std::string &s)
    {
        trace.push_back(s);
        if (trace.size() > 40)
            trace.pop_front();
    }
    void prepare(double rate, int block)
    {
        sr = rate;
        size = block;
        p->releaseResources();
        p->setRateAndBufferSizeDetails(rate, block);
        p->prepareToPlay(rate, block);
        if (buf.getNumSamples() < 2 * block + 64)
            buf.setSize(2, 2 * block + 64);
        note(fmt("prepare %.0f Hz, %d", rate, block));
    }
    /** one call to processBlock; checks every sample */
    void run(int n, juce::MidiBuffer &midi)
    {
        juce::AudioBuffer<float> part(buf.getArrayOfWritePointers(), 2, n);
        for (const auto meta : midi)
        {
            const auto m = meta.getMessage();
            if (m.isNoteOn())
                on[{m.getChannel(), m.getNoteNumber()}]++;
            else if (m.isNoteOff())
                on.erase({m.getChannel(), m.getNoteNumber()});
        }
        p->processBlock(part, midi);
        heard.add(part.getReadPointer(0), n);
        heard.add(part.getReadPointer(1), n);
        for (int c = 0; c < 2; ++c)
        {
            const float *x = part.getReadPointer(c);
            for (int i = 0; i < n; ++i)
            {
                if (!std::isfinite(x[i]))
                    ++bad;
                else
                {
                    const float a = std::abs(x[i]);
                    if (a > 1.f)
                        ++over;
                    peak = std::max(peak, a);
                }
            }
        }
        head.advance(n, sr);
    }
    void run(int n)
    {
        juce::MidiBuffer m;
        run(n, m);
    }
    /** seconds of sound, in blocks of `size`; the loudest sample in it */
    float render(double seconds)
    {
        const long long total = (long long)(seconds * sr);
        float top = 0;
        for (long long at = 0; at < total; at += size)
        {
            const int n = int(std::min<long long>(size, total - at));
            run(n);
            top = std::max(top, buf.getMagnitude(0, 0, n));
            top = std::max(top, buf.getMagnitude(1, 0, n));
        }
        return top;
    }
    juce::RangedAudioParameter *param(const char *id) { return p->params.getParameter(id); }
    /** as a host's automation does: on the sound's thread, before the block */
    void automate(juce::AudioProcessorParameter *q, float x)
    {
        q->setValue(x);
        q->sendValueChangedMessageToListeners(x);
    }
    double releaseSeconds() { return knob::release.to(param("release")->getValue()); }
    std::string dump()
    {
        std::string s;
        for (auto &t : trace)
            s += "      " + t + "\n";
        return s;
    }
};

// ---------------------------------------------------------------------------------------------------------------
// fuzz: random host behaviour. Every episode ends the way a host stops: note-offs for every note it started, the pedal
// up, the face's notes and Play off. Then every note must die within its release, and the output must fall silent.

/** the parameters that are a hand's, not the sound's: a project always opens with them off */
const std::vector<const char *> HANDS{"hold", "chord1", "chord2", "chord3", "chord4"};

/** every note the host has on, released; the face's notes off; the chord buttons, Hold and Play off */
void letGo(Rig &r)
{
    juce::MidiBuffer m;
    for (auto &[k, count] : r.on)
        m.addEvent(juce::MidiMessage::noteOff(k.first, k.second), 0);
    m.addEvent(juce::MidiMessage::controllerEvent(1, 64, 0), 0);
    RiemannProcessor::Ask a;
    a.kind = RiemannProcessor::Ask::allOff;
    r.p->ask(a);
    for (auto *id : HANDS)
        r.automate(r.param(id), 0.f);
    r.automate(r.param("play"), 0.f);
    r.run(std::max(1, r.size), m);
    r.on.clear();
}

struct EndReport
{
    double dieSeconds = 0, limit = 0, bpm = 0;
    int groove = 0;
    int notesLeft = 0, heldLeft = 0;
    float tailPeak = 0;
};

EndReport finish(Rig &r)
{
    EndReport e;
    e.bpm = r.head.bpm;
    e.groove = int(std::lround(r.param("groove")->getValue() * 4));
    letGo(r);
    r.head.bpm = 124;
    r.run(r.size);
    std::this_thread::sleep_for(std::chrono::milliseconds(400)); // the room's thread makes the echo for 124 bpm
    // a key struck within 10 ms before the groove changed still sounds its groove's length, a second at 22 bpm
    e.limit = 1.4 * r.releaseSeconds() + 0.5 + 0.2 * 124 / std::max(5.0, std::min(124.0, e.bpm));
    double t = 0;
    while (r.p->notes.load() > 0 && t < 60)
    {
        r.run(r.size);
        t += r.size / r.sr;
    }
    e.dieSeconds = t;
    e.notesLeft = r.p->notes.load();
    e.heldLeft = r.p->held.load();
    // the hall (up to 6 s) and the echo (at 124 bpm and 1/4 under 8 s) ring on; then it must be silent
    r.render(16);
    e.tailPeak = r.render(2);
    return e;
}

/** random hosts for so long, or only the episodes with these seeds (a failed run prints them) */
int fuzz(double wallSeconds, uint64_t seed, const std::vector<uint64_t> &only = {})
{
    Rand rng(seed);
    Rig r;
    const double until = ms() + wallSeconds * 1000;
    int episodes = 0, late = 0, stuck = 0, loud = 0, badEpisodes = 0;
    double rendered = 0;
    long long blocks = 0;
    const int np = r.p->getParameters().size();
    while (only.empty() ? ms() < until : episodes < int(only.size()))
    {
        const uint64_t es = only.empty() ? rng.g() : only[size_t(episodes)];
        Rand e(es);
        ++episodes;
        r.trace.clear();
        const double rate = e.pick<double>({44100, 48000, 48000, 44100, 96000, 88200, 192000, 176400, 22050});
        const int block = e.pick<int>({16, 32, 64, 100, 128, 256, 441, 512, 512, 1000, 1024, 2048, 4096});
        r.prepare(rate, block);
        r.head.playing = e.chance(0.6);
        r.head.present = !e.chance(0.05);
        r.head.bpm = e.pick<double>({124, 124, 90, 174, 60, 20.5, 998, 133.33});
        r.head.ppq = e.chance(0.2) ? -4 + e.uni() * 4 : e.uni() * 1000;
        if (e.chance(0.7))
            r.p->setCurrentProgram(e.in(0, r.p->getNumPrograms() - 1));
        const double seconds = 1 + e.uni() * 12;
        const long long total = (long long)(seconds * rate);
        int frozen = 0;
        double loopStart = std::floor(r.head.ppq), loopLen = e.pick<double>({4, 8, 3, 1, 0.75});
        const bool looping = e.chance(0.3);
        for (long long at = 0; at < total;)
        {
            int n = block;
            const double kind = e.uni();
            if (kind < 0.15)
                n = e.in(1, block);
            else if (kind < 0.17)
                n = e.pick<int>({0, 1, 2, 3});
            else if (kind < 0.175)
                n = std::min(8192, block * 2); // more than the host announced
            juce::MidiBuffer midi;
            const int events = e.chance(0.3) ? e.in(1, 6) : 0;
            for (int k = 0; k < events; ++k)
            {
                const int when = n > 0 ? e.in(0, n - 1) : 0, ch = e.chance(0.85) ? 1 : e.in(1, 16);
                const double w = e.uni();
                if (w < 0.35)
                {
                    const int nn = e.chance(0.9) ? e.in(36, 96) : e.in(0, 127), v = e.chance(0.05) ? 0 : e.in(1, 127);
                    midi.addEvent(juce::MidiMessage::noteOn(ch, nn, juce::uint8(v)), when);
                    r.note(fmt("on %d/%d v%d", ch, nn, v));
                }
                else if (w < 0.65)
                {
                    if (!r.on.empty() && e.chance(0.9))
                    {
                        auto it = r.on.begin();
                        std::advance(it, e.in(0, int(r.on.size()) - 1));
                        midi.addEvent(juce::MidiMessage::noteOff(it->first.first, it->first.second), when);
                        r.note(fmt("off %d/%d", it->first.first, it->first.second));
                    }
                    else
                    {
                        const int nn = e.in(0, 127);
                        midi.addEvent(juce::MidiMessage::noteOff(ch, nn), when);
                        r.note(fmt("off (not on) %d/%d", ch, nn));
                    }
                }
                else if (w < 0.75)
                {
                    const int v = e.in(0, 127);
                    midi.addEvent(juce::MidiMessage::controllerEvent(ch, 1, v), when);
                    r.note(fmt("wheel %d", v));
                }
                else if (w < 0.85)
                {
                    const int v = e.chance(0.5) ? 127 : 0;
                    midi.addEvent(juce::MidiMessage::controllerEvent(ch, 64, v), when);
                    r.note(fmt("pedal %d", v));
                }
                else if (w < 0.88)
                {
                    const int c = e.pick<int>({123, 120, 121});
                    midi.addEvent(juce::MidiMessage::controllerEvent(ch, c, 0), when);
                    r.note(fmt("cc %d", c));
                }
                else if (w < 0.95)
                    midi.addEvent(juce::MidiMessage::pitchWheel(ch, e.in(0, 16383)), when);
                else if (w < 0.97)
                    midi.addEvent(juce::MidiMessage::programChange(ch, e.in(0, 127)), when);
                else
                    midi.addEvent(juce::MidiMessage::channelPressureChange(ch, e.in(0, 127)), when);
            }
            // the host's other habits, between two blocks
            if (e.chance(0.25))
            {
                auto *q = r.p->getParameters()[e.in(0, np - 1)];
                const float x = e.chance(0.1) ? float(e.in(0, 1)) : float(e.uni());
                r.automate(q, x);
                if (e.chance(0.02))
                    r.note(fmt("automate %s %.3f", q->getName(32).toRawUTF8(), x));
            }
            if (e.chance(0.003))
            {
                const int pr = e.in(0, r.p->getNumPrograms() - 1);
                r.p->setCurrentProgram(pr);
                r.note(fmt("program %d", pr));
            }
            if (e.chance(0.01))
            {
                RiemannProcessor::Ask a;
                a.kind = RiemannProcessor::Ask::Kind(e.in(0, 3));
                const int m = e.in(30, 100);
                std::snprintf(a.id, sizeof a.id, "k%d", m);
                a.midi = m;
                a.v = float(e.uni());
                if (a.kind == RiemannProcessor::Ask::chords)
                {
                    a.count = e.in(1, 8);
                    for (int i = 0; i < a.count; ++i)
                        a.steps[i] = e.in(1, 7);
                }
                r.p->ask(a);
                r.note(fmt("face ask %d %s", int(a.kind), a.id));
            }
            if (e.chance(0.01))
            {
                r.head.playing = !r.head.playing;
                r.note(r.head.playing ? "transport play" : "transport stop");
            }
            if (e.chance(0.004))
            {
                r.head.bpm = e.chance(0.1) ? e.pick<double>({5, 1500, 0}) : 20.5 + e.uni() * 977;
                r.note(fmt("tempo %.2f", r.head.bpm));
            }
            if (e.chance(0.004))
            {
                r.head.ppq = e.chance(0.3) ? -2 * e.uni() : e.uni() * 2000;
                r.note(fmt("jump to %.3f", r.head.ppq));
            }
            if (looping && r.head.ppq >= loopStart + loopLen)
                r.head.ppq -= loopLen;
            if (e.chance(0.002))
                frozen = e.in(2, 200); // a playhead that says "playing" and stays put
            if (frozen > 0)
            {
                --frozen;
                r.head.ppq -= n / r.sr * r.head.bpm / 60.0 * (r.head.playing ? 1 : 0);
            }
            if (e.chance(0.001))
                r.head.present = !r.head.present;
            if (e.chance(0.0015))
            {
                // save and reopen: into a new instance (a project reopened), or into this one (undo)
                juce::MemoryBlock saved;
                r.p->getStateInformation(saved);
                if (e.chance(0.5))
                {
                    letGo(r);
                    r.p = std::make_unique<RiemannProcessor>();
                    r.p->setPlayHead(&r.head);
                    r.p->setStateInformation(saved.getData(), int(saved.getSize()));
                    r.prepare(r.sr, r.size);
                    r.note("reopened in a new instance");
                }
                else
                {
                    r.p->setStateInformation(saved.getData(), int(saved.getSize()));
                    r.note("state set again (undo)");
                }
            }
            if (e.chance(0.0008))
            {
                letGo(r); // a host stops the sound before it changes rate
                r.prepare(e.pick<double>({44100, 48000, 96000, 192000}), e.pick<int>({32, 64, 256, 512, 2048}));
            }
            r.run(n, midi);
            ++blocks;
            at += std::max(n, 1);
            rendered += n / r.sr;
        }
        const long long badBefore = r.bad + r.over;
        const EndReport end = finish(r);
        const bool isStuck = end.notesLeft > 0 || end.heldLeft > 0, isLate = !isStuck && end.dieSeconds > end.limit, isLoud = end.tailPeak > 1e-4f;
        if (isStuck || isLate || isLoud || badBefore > 0)
        {
            ++badEpisodes;
            stuck += isStuck;
            late += isLate;
            loud += isLoud;
            if (badEpisodes <= 8)
                std::cout << fmt("  episode %d (seed %llu): notes left %d, held %d, died after %.2f s (limit %.2f; %.1f bpm, groove %d), tail peak %.1f dB, bad samples %lld\n", episodes, (unsigned long long)es, end.notesLeft, end.heldLeft, end.dieSeconds, end.limit, end.bpm, end.groove, db(end.tailPeak), badBefore)
                          << "    last host actions:\n"
                          << r.dump();
        }
        r.bad = r.over = 0;
    }
    std::cout << fmt("fuzz: %d episodes, %.0f s of sound in %lld blocks\n", episodes, rendered, blocks);
    check(fmt("no wrong numbers and nothing over full scale (peak %.3f)", r.peak), badEpisodes == 0 || (stuck + late + loud) == badEpisodes);
    check(fmt("no stuck notes: every note dies after the host lets go (%d episodes with notes left)", stuck), stuck == 0);
    check(fmt("every note dies within its groove's length + 1.4 x its release + 0.5 s (%d episodes late)", late), late == 0);
    check(fmt("silence after the tail: under -80 dB 16 s after the last note (%d episodes louder)", loud), loud == 0);
    return failures;
}

// ---------------------------------------------------------------------------------------------------------------
// threads: what a real host does at once. One audio thread per instance; a message thread that moves knobs like the
// face, switches programs, sends the face's notes and chords, reads what the editor reads, and saves and restores
// state; with "rude", the saving and restoring moves to a second host thread (some hosts save from a background
// thread; JUCE's VST3 getState/setState and AU SaveState/RestoreState run on whatever thread the host calls from).

int threads(double wallSeconds, uint64_t seed, bool rude)
{
    constexpr int N = 3;
    std::vector<std::unique_ptr<Rig>> rigs;
    for (int i = 0; i < N; ++i)
    {
        rigs.push_back(std::make_unique<Rig>());
        rigs.back()->prepare(i == 0 ? 48000 : i == 1 ? 44100 : 96000, i == 0 ? 64 : 512);
        rigs.back()->head.playing = true;
    }
    std::atomic<bool> stop{false};
    std::vector<std::thread> audio;
    for (int i = 0; i < N; ++i)
        audio.emplace_back([&, i] {
            Rand e(seed + uint64_t(i) * 7919);
            Rig &r = *rigs[size_t(i)];
            const int np = r.p->getParameters().size();
            while (!stop)
            {
                juce::MidiBuffer midi;
                if (e.chance(0.2))
                    midi.addEvent(juce::MidiMessage::noteOn(1, e.in(40, 90), juce::uint8(e.in(1, 127))), 0);
                if (e.chance(0.2) && !r.on.empty())
                    midi.addEvent(juce::MidiMessage::noteOff(r.on.begin()->first.first, r.on.begin()->first.second), 1);
                if (e.chance(0.05))
                    midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, e.in(0, 127)), 2);
                if (e.chance(0.1))
                    r.automate(r.p->getParameters()[e.in(0, np - 1)], float(e.uni()));
                if (e.chance(0.01))
                    r.head.bpm = 60 + e.uni() * 120;
                r.run(r.size, midi);
                if (e.chance(0.01))
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        });
    std::thread message([&] {
        Rand e(seed ^ 0x9e3779b97f4a7c15ull);
        int faceNote = 0;
        while (!stop)
        {
            Rig &r = *rigs[size_t(e.in(0, N - 1))];
            RiemannProcessor &p = *r.p;
            const double w = e.uni();
            if (w < 0.3)
                p.setByName(e.pick<const char *>({"height", "shape", "bright", "reverb", "size", "echo", "etime", "voices", "groove", "follow", "up"}), e.uni() * 3000);
            else if (w < 0.35)
                p.setCurrentProgram(e.in(0, p.getNumPrograms() - 1));
            else if (w < 0.55)
            {
                RiemannProcessor::Ask a;
                a.kind = e.chance(0.5) ? RiemannProcessor::Ask::noteOn : RiemannProcessor::Ask::noteOff;
                std::snprintf(a.id, sizeof a.id, "k%d", 50 + (faceNote++ % 12));
                a.midi = 50 + faceNote % 12;
                p.ask(a);
            }
            else if (w < 0.6)
                p.setChords({e.in(1, 7), e.in(1, 7), e.in(1, 7)});
            else if (w < 0.75)
            {
                Shown s;
                while (p.hits.pop(s))
                {
                }
                (void)p.positions();
                (void)p.settings();
            }
            else if (w < 0.8 && !rude) // with "rude" the state is the other host thread's job
            {
                juce::MemoryBlock saved;
                p.getStateInformation(saved);
                if (e.chance(0.3))
                    p.setStateInformation(saved.getData(), int(saved.getSize()));
            }
            std::this_thread::sleep_for(std::chrono::microseconds(e.in(50, 2000)));
        }
    });
    std::thread worker;
    if (rude)
        worker = std::thread([&] {
            Rand e(seed + 31337);
            while (!stop)
            {
                Rig &r = *rigs[size_t(e.in(0, N - 1))];
                // a host saving in the background (autosave, undo), and now and then restoring there too
                juce::MemoryBlock saved;
                r.p->getStateInformation(saved);
                if (e.chance(0.1))
                    r.p->setStateInformation(saved.getData(), int(saved.getSize()));
                std::this_thread::sleep_for(std::chrono::microseconds(e.in(100, 3000)));
            }
        });
    std::this_thread::sleep_for(std::chrono::milliseconds(int(wallSeconds * 1000)));
    stop = true;
    for (auto &t : audio)
        t.join();
    message.join();
    if (worker.joinable())
        worker.join();
    long long bad = 0;
    float peak = 0;
    for (auto &r : rigs)
    {
        bad += r->bad + r->over;
        peak = std::max(peak, r->peak);
    }
    check(fmt("%d instances on their own threads for %.0f s%s: no wrong numbers (peak %.3f)", N, wallSeconds, rude ? ", state saved and set from a second host thread" : "", peak), bad == 0);
    return failures;
}

// ---------------------------------------------------------------------------------------------------------------
// state: random settings, saved, reopened in a new instance, played: the same parameters and the same samples?

std::vector<float> playChord(Rig &r, double seconds, const std::vector<int> &chord)
{
    std::vector<float> out;
    const long long total = (long long)(seconds * r.sr);
    for (long long at = 0; at < total; at += r.size)
    {
        juce::MidiBuffer m;
        const int n = int(std::min<long long>(r.size, total - at));
        if (at == 0)
            for (int c : chord)
                m.addEvent(juce::MidiMessage::noteOn(1, c, juce::uint8(100)), 10);
        if (at <= (long long)(r.sr) && at + n > (long long)(r.sr))
            for (int c : chord)
                m.addEvent(juce::MidiMessage::noteOff(1, c), int(r.sr - at));
        r.run(n, m);
        out.insert(out.end(), r.buf.getReadPointer(0), r.buf.getReadPointer(0) + n);
        out.insert(out.end(), r.buf.getReadPointer(1), r.buf.getReadPointer(1) + n);
    }
    return out;
}

int state(int rounds, uint64_t seed)
{
    Rand e(seed);
    int sameParams = 0, sameSound = 0, sameExtras = 0;
    float worst = 0;
    std::string firstDiff;
    for (int k = 0; k < rounds; ++k)
    {
        Rig a;
        a.p->setCurrentProgram(e.in(0, a.p->getNumPrograms() - 1));
        // some knobs moved by hand, some left where the preset put them; the extras the face sets
        for (auto *q : a.p->getParameters())
            if (e.chance(0.4))
                q->setValueNotifyingHost(float(e.uni()));
        if (e.chance(0.5))
            a.p->setByName("follow", e.in(0, 1));
        if (e.chance(0.5))
            a.p->setByName("up", e.in(-2, 3));
        if (e.chance(0.5))
            a.p->setByName("shift", e.in(-3, 2));
        if (e.chance(0.5))
            a.p->setChords({e.in(1, 7), e.in(1, 7), e.in(1, 7), e.in(1, 7)});
        juce::MemoryBlock saved;
        a.p->getStateInformation(saved);
        for (auto *id : HANDS)
            a.automate(a.param(id), 0.f);
        Rig b;
        b.p->setCurrentProgram(e.in(0, b.p->getNumPrograms() - 1)); // the new instance was somewhere else before
        b.p->setStateInformation(saved.getData(), int(saved.getSize()));
        // a VST3 host then sets its program parameter to the saved program: the plugin must not reapply the preset
        b.p->setCurrentProgram(a.p->getCurrentProgram());
        bool params = true;
        for (int i = 0; i < a.p->getParameters().size(); ++i)
            if (a.p->getParameters()[i]->getValue() != b.p->getParameters()[i]->getValue())
            {
                params = false;
                if (firstDiff.empty())
                    firstDiff = a.p->getParameters()[i]->getName(32).toStdString();
            }
        sameParams += params;
        sameExtras += a.p->follow.load() == b.p->follow.load() && a.p->up.load() == b.p->up.load() && a.p->shift() == b.p->shift() && a.p->progression() == b.p->progression() && a.p->getCurrentProgram() == b.p->getCurrentProgram();
        a.prepare(48000, 512);
        b.prepare(48000, 512);
        a.head.playing = b.head.playing = true;
        const auto x = playChord(a, 3, {53, 56, 60, 63}), y = playChord(b, 3, {53, 56, 60, 63});
        float d = 0;
        for (size_t i = 0; i < x.size(); ++i)
            d = std::max(d, std::abs(x[i] - y[i]));
        worst = std::max(worst, d);
        sameSound += d == 0;
    }
    check(fmt("%d random settings saved and reopened: every parameter the same in %d%s", rounds, sameParams, firstDiff.empty() ? "" : (" (first difference: " + firstDiff + ")").c_str()), sameParams == rounds);
    check(fmt("program, follow, chord octave, octave switch and Play's chords the same in %d of %d", sameExtras, rounds), sameExtras == rounds);
    check(fmt("the same samples from the reopened instance in %d of %d (worst difference %.2g)", sameSound, rounds, worst), sameSound == rounds);

    // the program number after a hand-made change: a host's "reload preset" (setCurrentProgram to the same index)
    Rig c;
    c.p->setCurrentProgram(5);
    c.p->getParameters()[0]->setValueNotifyingHost(0.1f);
    c.p->setCurrentProgram(5);
    const float presetPos = float(knob::height.from(presets()[5].patch.sound.height)), nowPos = c.p->getParameters()[0]->getValue();
    info(fmt("a host selecting the current program again after a change by hand %s (height position %.3f, the preset's %.3f)", std::abs(nowPos - presetPos) < 1e-6f ? "brings the preset back" : "keeps the change", nowPos, presetPos));
    return failures;
}

// ---------------------------------------------------------------------------------------------------------------
// playhead: the grooves follow the host's bars. What they do when the host's position is odd.

/** hits (note starts the groove sends to the picture) during `seconds`, with the playhead moved by `move` each block */
template <typename Move> int countHits(Rig &r, double seconds, Move move, std::vector<double> *times = nullptr)
{
    int hits = 0;
    const long long total = (long long)(seconds * r.sr);
    for (long long at = 0; at < total; at += r.size)
    {
        const double start = r.head.samples / r.sr;
        r.run(r.size);
        Shown s;
        while (r.p->hits.pop(s))
        {
            ++hits;
            if (times)
                times->push_back(start + s.in);
        }
        move(r);
    }
    return hits;
}

void holdChord(Rig &r, const std::vector<int> &notes)
{
    juce::MidiBuffer m;
    for (int n : notes)
        m.addEvent(juce::MidiMessage::noteOn(1, n, juce::uint8(100)), 0);
    r.run(r.size, m);
    Shown s;
    while (r.p->hits.pop(s))
    {
    }
}

int playhead()
{
    const int trance = presetIndex("trance"); // an arp in sixteenths: 16 notes a bar
    auto fresh = [&](int block) {
        auto r = std::make_unique<Rig>();
        r->p->setCurrentProgram(trance);
        r->prepare(48000, block);
        r->head.playing = true;
        r->head.bpm = 120;
        r->head.ppq = 0;
        holdChord(*r, {53, 56, 60, 63});
        countHits(*r, 1, [](Rig &) {}); // settle
        return r;
    };
    {
        // steady playing: an arp in sixteenths plays exactly one note per sixteenth of the host's song
        std::string table;
        int worst = 0;
        for (double rate : {48000.0, 44100.0})
            for (double bpm : {120.0, 124.0, 125.0, 128.0, 150.0, 174.0})
                for (int block : {128, 512})
                {
                    auto r = std::make_unique<Rig>();
                    r->p->setCurrentProgram(trance);
                    r->prepare(rate, block);
                    r->head.playing = true;
                    r->head.bpm = bpm;
                    holdChord(*r, {53, 56, 60, 63});
                    countHits(*r, 1, [](Rig &) {});
                    const double from = r->head.ppq;
                    const int n = countHits(*r, 60, [](Rig &) {});
                    const int expected = int(std::floor((r->head.ppq - 1e-9) * 4) - std::floor((from - 1e-9) * 4));
                    worst = std::max(worst, std::abs(n - expected));
                    table += fmt("      %5.1f kHz %5.1f bpm, blocks of %4d: %4d notes in a minute, the host's song has %4d sixteenths: %+d\n", rate / 1000, bpm, block, n, expected, n - expected);
                }
        check(fmt("steady playing, an arp in sixteenths (Trance arp): one note per sixteenth of the host's song (worst: %+d notes in a minute)", worst), worst <= 1);
        std::cout << table;
    }
    for (int block : {128, 512})
    {
        // the playhead says "playing" but stays where it is (a host paused mid-play, or one that only updates now and then)
        auto r = fresh(block);
        const double stuckAt = std::ceil(r->head.ppq * 4) / 4 - 0.002; // just before a sixteenth
        const int frozen = countHits(*r, 2, [&](Rig &x) { x.head.ppq = stuckAt; });
        check(fmt("a playhead stuck just before a sixteenth while 'playing', blocks of %d: %d arp notes in 2 s (a steady arp plays 16; one note per block would be %d)", block, frozen, int(2 * 48000 / block)), frozen <= 17);
    }
    {
        // a one-bar loop, in big blocks: every pass the same 16 notes
        auto r = fresh(2048);
        std::vector<double> t;
        countHits(*r, 16, [&](Rig &x) {
            if (x.head.ppq >= 4)
                x.head.ppq -= 4;
        }, &t);
        std::map<int, int> passes; // passes are 2 s long at 120 bpm
        for (double x : t)
            passes[int(std::floor(x / 2.0))]++;
        int lo = 99, hi = 0, k = 0;
        for (auto &[pass, v] : passes)
            if (++k > 1 && k < int(passes.size()))
            {
                lo = std::min(lo, v);
                hi = std::max(hi, v);
            }
        check(fmt("a one-bar loop in blocks of 2,048: %d to %d arp notes per pass (expected 16)", lo, hi), lo >= 15 && hi <= 17);
    }
    {
        // the playhead's position jitters by a few samples backwards and forwards (some hosts round)
        auto r = fresh(256);
        Rand e(5);
        const int n = countHits(*r, 4, [&](Rig &x) { x.head.ppq += (e.uni() - 0.5) * 2 * 8 / 48000.0 * 2; });
        check(fmt("a playhead jittering by +-8 samples: %d arp notes in 4 s (expected 32)", n), std::abs(n - 32) <= 1);
    }
    {
        // a tempo ramp from 120 to 140 bpm over 8 s, the tempo changing every block
        auto r = fresh(512);
        double t = 0;
        const int n = countHits(*r, 8, [&](Rig &x) { t += 512 / 48000.0; x.head.bpm = 120 + 20 * t / 8; });
        // sixteenths over the ramp: integral of bpm/60*4
        const double expected = (120 + 140) / 2.0 / 60 * 4 * 8;
        check(fmt("a tempo ramp 120 to 140 bpm over 8 s: %d arp notes (expected about %.0f)", n, expected), std::abs(n - expected) <= 2);
    }
    {
        // a jump far ahead and back while playing: no burst of notes
        auto r = fresh(512);
        int k = 0;
        std::vector<double> t;
        countHits(*r, 4, [&](Rig &x) {
            if (++k % 40 == 0)
                x.head.ppq += (k % 80 == 0) ? -1000 : 1000;
        }, &t);
        int burst = 0;
        for (size_t i = 1; i < t.size(); ++i)
            if (t[i] - t[i - 1] < 0.02)
                ++burst;
        check(fmt("jumps of 1,000 beats ahead and back every 40 blocks: %zu notes in 4 s, %d less than 20 ms apart", t.size(), burst), burst == 0 && std::abs(int(t.size()) - 32) <= 3);
    }
    {
        // the transport stops and starts again, a chord held by hand: the arp follows the bar again, and in between it
        // runs on the plugin's own clock (what is played by hand sounds with the host stopped)
        auto r = fresh(512);
        std::vector<double> t;
        int k = 0;
        countHits(*r, 6, [&](Rig &x) {
            ++k;
            if (k == 100)
                x.head.playing = false;
            if (k == 200)
            {
                x.head.playing = true;
                x.head.ppq = 16;
            }
        }, &t);
        check(fmt("a chord held by hand, transport stopped and started again: %zu arp notes in 6 s, the arp keeps running in between", t.size()), t.size() >= 40);
    }
    {
        // Play on, nothing held (5 Dec): its chords sound only while the transport runs. Stopped after 100 blocks, the
        // arp is silent from the next block on; started again on bar 5, it plays that bar's sixteenths from there
        auto r = std::make_unique<Rig>();
        r->p->setCurrentProgram(trance);
        r->prepare(48000, 512);
        r->head.playing = true;
        r->head.bpm = 120;
        r->p->setByName("play", 1); // Play on the face
        const int first = countHits(*r, 1, [](Rig &) {});
        std::vector<double> t; // when each note sounds: the synth's own second, the song's samples here from prepareToPlay on
        double stopAt = 0, startAt = 0;
        for (int k = 1; k <= int(6 * r->sr / r->size); ++k)
        {
            r->run(r->size);
            Shown s;
            while (r->p->hits.pop(s))
                t.push_back(s.at);
            if (k == 100)
            {
                r->head.playing = false;
                stopAt = double(r->head.samples) / r->sr;
            }
            if (k == 200)
            {
                r->head.playing = true;
                r->head.ppq = 16;
                startAt = double(r->head.samples) / r->sr;
            }
        }
        int between = 0, after = 0, off = 0;
        for (double x : t)
            if (x >= stopAt - 1e-9 && x < startAt - 1e-9)
                ++between;
            else if (x >= startAt - 1e-9)
            {
                ++after;
                const double q = 16 + (x - startAt) * 120 / 60, late = (q - std::floor(q * 4 + 1e-4) / 4) * 60 / 120;
                off += late < -1 / r->sr || late > 128 / r->sr + 1e-9; // a step sounds at the synth's first block on or after it
            }
        const double end = 16 + (r->head.samples / r->sr - startAt) * 120 / 60;
        const int expected = int(std::floor(end * 4 - 1e-9) - 16 * 4 + 1);
        check(fmt("Play on, transport stopped and started again on bar 5: %d arp notes in the first second, %d while stopped, %d after (the song's sixteenths: %d), %d off its grid; Play stays on", first, between, after, expected, off),
              first >= 7 && between == 0 && std::abs(after - expected) <= 1 && off == 0 && r->p->playing());
    }
    return failures;
}

// ---------------------------------------------------------------------------------------------------------------
// notes: ways a host can leave a note sounding. A preset whose decay "holds" keeps a held note forever, so a lost
// note-off is a note that never stops.

int notes()
{
    const int pad = presetIndex("pad"); // Supersaw pad: decay holds, release 0.25 s
    auto ringing = [&](Rig &r, double seconds) {
        r.render(seconds);
        return r.p->notes.load();
    };
    auto start = [&]() {
        auto r = std::make_unique<Rig>();
        r->p->setCurrentProgram(pad);
        r->prepare(48000, 512);
        return r;
    };
    for (const char *id : {"pad", "trance", "pluck", "primecho"})
    {
        // the host's bypass while a note is held; the note-off comes during the bypass (JUCE calls processBlockBypassed)
        auto r = std::make_unique<Rig>();
        r->p->setCurrentProgram(presetIndex(id));
        r->prepare(48000, 512);
        juce::MidiBuffer on;
        on.addEvent(juce::MidiMessage::noteOn(1, 60, juce::uint8(100)), 0);
        r->run(512, on);
        r->render(0.5);
        juce::MidiBuffer off;
        off.addEvent(juce::MidiMessage::noteOff(1, 60), 0);
        juce::AudioBuffer<float> part(r->buf.getArrayOfWritePointers(), 2, 512);
        r->p->processBlockBypassed(part, off);
        for (int k = 0; k < 100; ++k)
        {
            juce::MidiBuffer none;
            r->p->processBlockBypassed(part, none);
        }
        r->render(10);
        const float level = r->render(1);
        const int left = r->p->notes.load();
        check(fmt("%s: a note held, the host bypasses the plugin, the note-off comes during the bypass, bypass off: 10 s later %d notes sounding, level %.0f dB", presets()[size_t(presetIndex(id))].name, left, db(level)), left == 0 && level < 1e-4f);
    }
    {
        // the host stops processing (VST3 setProcessing(false) calls reset()) and the note-off falls into that time
        auto r = start();
        juce::MidiBuffer on;
        on.addEvent(juce::MidiMessage::noteOn(1, 60, juce::uint8(100)), 0);
        r->run(512, on);
        r->render(0.5);
        r->p->reset();
        const int left = ringing(*r, 10);
        check(fmt("a note held, then the host calls reset() (processing off) and the note-off never arrives: %d notes still sounding 10 s later", left), left == 0);
    }
    for (int cc : {123, 121, 120})
    {
        // the pedal down, then the host's panic or stop sends CC 123 / 121 / 120 but no pedal up; then a new short note
        auto r = start();
        juce::MidiBuffer m;
        m.addEvent(juce::MidiMessage::controllerEvent(1, 64, 127), 0);
        m.addEvent(juce::MidiMessage::noteOn(1, 60, juce::uint8(100)), 1);
        r->run(512, m);
        r->render(0.5);
        juce::MidiBuffer panic;
        panic.addEvent(juce::MidiMessage::controllerEvent(1, cc, 0), 0);
        r->run(512, panic);
        r->render(2);
        juce::MidiBuffer later;
        later.addEvent(juce::MidiMessage::noteOn(1, 64, juce::uint8(100)), 0);
        later.addEvent(juce::MidiMessage::noteOff(1, 64), 200);
        r->run(512, later);
        const int left = ringing(*r, 10);
        check(fmt("pedal down, then CC %d without a pedal up, then a short new note: %d notes still sounding 10 s later", cc, left), left == 0);
    }
    {
        // a note on two channels (an MPE controller, or two clips on one track): one note-off
        auto r = start();
        juce::MidiBuffer m;
        m.addEvent(juce::MidiMessage::noteOn(1, 60, juce::uint8(100)), 0);
        m.addEvent(juce::MidiMessage::noteOn(2, 60, juce::uint8(100)), 1);
        r->run(512, m);
        r->render(0.5);
        juce::MidiBuffer off;
        off.addEvent(juce::MidiMessage::noteOff(1, 60), 0);
        off.addEvent(juce::MidiMessage::noteOff(2, 60), 1);
        r->run(512, off);
        const int left = ringing(*r, 3);
        check(fmt("the same note on two channels, both released: %d notes sounding 3 s later", left), left == 0);
    }
    {
        // an arp preset: a short tap (60 ms) while the host's transport is stopped, and while it plays
        for (bool playing : {false, true})
        {
            auto r = std::make_unique<Rig>();
            r->p->setCurrentProgram(presetIndex("trance"));
            r->prepare(48000, 256);
            r->head.playing = playing;
            juce::MidiBuffer on;
            on.addEvent(juce::MidiMessage::noteOn(1, 60, juce::uint8(100)), 0);
            r->run(256, on);
            r->render(0.06);
            juce::MidiBuffer off;
            off.addEvent(juce::MidiMessage::noteOff(1, 60), 0);
            r->run(256, off);
            r->render(1);
            Shown sh;
            int hits = 0;
            while (r->p->hits.pop(sh))
                ++hits;
            info(fmt("an arp preset, a 60 ms tap with the transport %s: %d notes played%s", playing ? "playing" : "stopped", hits, playing ? " (the arp waits for the host's next step; a tap released before it plays nothing)" : ""));
        }
    }
    return failures;
}

// ---------------------------------------------------------------------------------------------------------------
// bounce: an offline render runs faster than real time. The room's thread polls every 120 ms of the clock on the wall,
// so a new echo or hall lands at a different place in the song than when the song plays. Played equals exported once
// the echo is there: a new instance knows 124 bpm, and in real time the echo for the song's tempo is made off the
// sound's thread (silent until it arrives), so what is played in the plugin's first 50 ms doesn't count.

/** the host plays a note every 2 s for 12 s, from `lead` samples on (before that it plays, but no notes): the song,
    without the lead */
std::vector<float> playSong(Rig &s, bool realTime, long long lead, bool moveSize)
{
    std::vector<float> out;
    const double t0 = ms();
    const long long total = lead + 12 * 48000;
    for (long long at = 0; at < total; at += 512)
    {
        const long long t = at - lead; // the song's own time
        juce::MidiBuffer m;
        if (t >= 0 && t % (48000 * 2) < 512)
            m.addEvent(juce::MidiMessage::noteOn(1, 60, juce::uint8(110)), 0);
        if (t >= 0 && (t + 24000) % (48000 * 2) < 512)
            m.addEvent(juce::MidiMessage::noteOff(1, 60), 0);
        if (moveSize && t == 4 * 48000)
            s.automate(s.param("size"), 0.95f);
        s.run(512, m);
        if (t >= 0)
            out.insert(out.end(), s.buf.getReadPointer(0), s.buf.getReadPointer(0) + 512);
        if (realTime)
        {
            const double due = t0 + (at + 512) / 48.0;
            while (ms() < due)
                std::this_thread::sleep_for(std::chrono::microseconds(200));
        }
    }
    return out;
}

std::vector<float> song(bool realTime, int program, double bpm, bool moveSize)
{
    Rig r;
    r.p->setCurrentProgram(program);
    juce::MemoryBlock saved;
    r.p->getStateInformation(saved);
    // a project reopened: a new instance, its state, prepareToPlay, then the host plays at its tempo from bar 1
    Rig s;
    s.p->setStateInformation(saved.getData(), int(saved.getSize()));
    s.p->setNonRealtime(!realTime); // an export: a host says so, and the plugin then makes a new hall or echo on the spot
    s.prepare(48000, 512);
    s.head.playing = true;
    s.head.bpm = bpm;
    return playSong(s, realTime, 5 * 512, moveSize); // the plugin's first 50 ms (to the block) don't count
}

/** A project saved at 90 bpm, reopened: its state restored before or after prepareToPlay, and 200 ms later the host
    plays at 90 with a note on the very first sample. The state carries the tempo, so the echo is there. */
std::vector<float> reopened(bool realTime, bool prepareFirst, const juce::MemoryBlock &saved)
{
    Rig s;
    s.p->setNonRealtime(!realTime);
    if (prepareFirst)
        s.prepare(48000, 512);
    s.p->setStateInformation(saved.getData(), int(saved.getSize()));
    if (!prepareFirst)
        s.prepare(48000, 512);
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    s.head.playing = true;
    s.head.bpm = 90;
    return playSong(s, realTime, 0, false);
}

int bounce()
{
    const int primecho = presetIndex("primecho");
    auto compare = [](const std::vector<float> &a, const std::vector<float> &b, double &firstSecond) {
        float d = 0, top = 0;
        firstSecond = -1;
        for (size_t i = 0; i < a.size(); ++i)
        {
            const float x = std::abs(a[i] - b[i]);
            if (x > 1e-6f && firstSecond < 0)
                firstSecond = double(i) / 48000;
            d = std::max(d, x);
            top = std::max(top, std::abs(a[i]));
        }
        return db(d) - db(top);
    };
    double at = 0;
    const auto live = song(true, primecho, 90, false), fast = song(false, primecho, 90, false);
    const double apart = compare(live, fast, at);
    check(fmt("a project at 90 bpm, Primes as an echo: an offline render against the same song played in real time, after the plugin's first 50 ms: %.1f dB apart%s", apart, at >= 0 ? fmt(" from %.2f s on", at).c_str() : ""), apart < -90);
    const auto fast2 = song(false, primecho, 90, false);
    const double again = compare(fast, fast2, at);
    check(fmt("two offline renders of it: %.1f dB apart", again), again < -90);
    const int pad = presetIndex("wide");
    // A knob that changes the hall while the song runs: an export makes the new hall at that very sample, and two
    // exports are the same. Played in real time the new hall comes about a quarter second later (it is made off the
    // sound's thread, once the knob has rested), so real time and export differ there by design: shown, not required.
    const auto fastSize = song(false, pad, 124, true), fastSize2 = song(false, pad, 124, true);
    const double sizeAgain = compare(fastSize, fastSize2, at);
    check(fmt("Hall size automated at 4 s (Wide pad): two offline renders: %.1f dB apart", sizeAgain), sizeAgain < -90);
    const auto liveSize = song(true, pad, 124, true);
    const double sizeApart = compare(liveSize, fastSize, at);
    std::cout << fmt("note  the same played in real time against the export: %.1f dB apart%s (the hall arrives later in real time)", sizeApart, at >= 0 ? fmt(" from %.2f s on", at).c_str() : "") << std::endl;

    // a project saved at 90 bpm and reopened: the tempo is in its state, so the echo is ready before the first note
    Rig r;
    r.p->setCurrentProgram(primecho);
    r.prepare(48000, 512);
    r.head.bpm = 90;
    r.run(512); // the instance hears the song's tempo
    juce::MemoryBlock saved;
    r.p->getStateInformation(saved);
    for (bool prepareFirst : {false, true})
    {
        const auto played = reopened(true, prepareFirst, saved), exported = reopened(false, prepareFirst, saved);
        const double d = compare(played, exported, at);
        check(fmt("a project saved at 90 bpm, restored %s prepareToPlay, played 200 ms later at 90 bpm with a note on the very first sample, against the same exported: %.1f dB apart%s", prepareFirst ? "after" : "before", d, at >= 0 ? fmt(" from %.2f s on", at).c_str() : ""), d < -90);
    }
    // a project saved before the tempo was in the state loads as before: every setting, and no tempo taken from it (the
    // instance saves none until it has heard one, as a new one)
    {
        auto xml = juce::AudioProcessor::getXmlFromBinary(saved.getData(), int(saved.getSize()));
        const bool had = xml && std::abs(xml->getDoubleAttribute("tempo") - 90) < 1e-3;
        juce::MemoryBlock old, again;
        if (xml)
        {
            xml->removeAttribute("tempo");
            juce::AudioProcessor::copyXmlToBinary(*xml, old);
        }
        Rig s;
        s.p->setStateInformation(old.getData(), int(old.getSize()));
        bool same = s.p->getCurrentProgram() == r.p->getCurrentProgram();
        for (int i = 0; i < r.p->getParameters().size(); ++i)
            same = same && s.p->getParameters()[i]->getValue() == r.p->getParameters()[i]->getValue();
        s.p->getStateInformation(again);
        auto back = juce::AudioProcessor::getXmlFromBinary(again.getData(), int(again.getSize()));
        const double knew = back ? back->getDoubleAttribute("tempo", -1) : -1;
        s.prepare(48000, 512);
        s.head.bpm = 90;
        s.head.playing = true;
        juce::MidiBuffer m;
        m.addEvent(juce::MidiMessage::noteOn(1, 60, juce::uint8(110)), 0);
        s.run(512, m);
        const float peak = s.render(1);
        check(fmt("a project saved without the tempo: every setting back, no tempo taken from it (%s), and it plays (peak %.2f)", knew < 0 ? "none saved again" : "one saved again", peak), had && same && knew < 0 && peak > 0.01f && s.bad == 0);
    }
    return failures;
}

// ---------------------------------------------------------------------------------------------------------------
// insert: the plugin put on a track while the song plays (audit 2026-11-30). A new instance knows 124 bpm; the song
// runs at 90 with the echo at 1/4. After prepareToPlay at 48 kHz in blocks of 512, at the speed of sound: no block may
// take longer than its own time, on the clock in the first half second (the insert, the echo coming in and after it)
// and in the plugin's own CPU time over 1.5 s (later on the clock a block carries only the preset's own load and this
// VM's pauses, finding 5), and the echo must be there within 200 ms.

struct Inserted
{
    std::vector<float> out;
    double worst = 0, worstCpu = 0; // on the clock in the first half second; CPU time over all of it
    int worstBlock = 0, worstCpuBlock = 0;
};

Inserted insertWhilePlaying(bool realTime, bool hall)
{
    Inserted r;
    Rig s;
    s.p->setNonRealtime(!realTime);
    s.automate(s.param("etime"), 1.f); // 1/4
    if (!hall)
        s.automate(s.param("reverb"), 0.f);
    s.prepare(48000, 512);
    s.head.playing = true;
    s.head.bpm = 90;
    s.head.ppq = 32; // in the middle of the song, on a bar line
    const double t0 = ms();
    int k = 0;
    for (long long at = 0; at < 3 * 48000 / 2; at += 512, ++k)
    {
        juce::MidiBuffer m;
        if (at == 0) // the chord a clip holds
            for (int n : {53, 56, 60, 63})
                m.addEvent(juce::MidiMessage::noteOn(1, n, juce::uint8(100)), 0);
        const double b0 = ms(), c0 = cpuMs();
        s.run(512, m);
        const double took = ms() - b0, cpu = cpuMs() - c0;
        if (at < 48000 / 2 && took > r.worst)
        {
            r.worst = took;
            r.worstBlock = k;
        }
        if (cpu > r.worstCpu)
        {
            r.worstCpu = cpu;
            r.worstCpuBlock = k;
        }
        r.out.insert(r.out.end(), s.buf.getReadPointer(0), s.buf.getReadPointer(0) + 512);
        if (realTime)
        {
            const double due = t0 + (at + 512) / 48.0;
            while (ms() < due)
                std::this_thread::sleep_for(std::chrono::microseconds(200));
        }
    }
    return r;
}

int insert()
{
    const double budget = 512 / 48.0;
    const auto live = insertWhilePlaying(true, true);
    check(fmt("inserted while the song plays at 90 bpm, echo at 1/4, 48 kHz in blocks of 512 (%.2f ms each): the worst block of the first half second takes %.2f ms (block %d), the most CPU in 1.5 s %.2f ms (block %d)", budget, live.worst, live.worstBlock, live.worstCpu, live.worstCpuBlock), live.worst < budget && live.worstCpu < budget);
    // The echo, with the hall off: played against exported (which makes the echo on the spot). Its first repeat (of 2)
    // lands a quarter after what it repeats, the next (of 3) a quarter times log2(3) after it: in between, the echo is
    // the repeat of 2 alone. The last moment there that the two differ, less a quarter, is when the echo began.
    const auto played = insertWhilePlaying(true, false), exported = insertWhilePlaying(false, false);
    const double quarter = 60.0 / 90, third = quarter * std::log2(3.0);
    float top = 0;
    for (float x : exported.out)
        top = std::max(top, std::abs(x));
    double from = 0;
    for (size_t i = size_t(quarter * 48000); i < size_t(third * 48000); ++i)
        if (std::abs(played.out[i] - exported.out[i]) > 1e-4f * top)
            from = double(i + 1) / 48000 - quarter;
    check(fmt("the echo is there within 200 ms: played and exported agree on the echo of everything from %.0f ms on", from * 1000), from <= 0.2);
    return failures;
}

// ---------------------------------------------------------------------------------------------------------------
// clicks: a chord held while something changes: Hall size, echo time, tempo, the program, Zeros. Played at the speed of
// sound (the room's thread rebuilds on the clock). Measured: the deepest dip of the level (in 2.7 ms windows) against
// the second before, and the biggest jump from one sample to the next against the second before.

int clicks()
{
    struct Change
    {
        const char *what;
        std::function<void(Rig &)> make;
    };
    const std::vector<Change> changes{
        {"Hall size 0.58 -> 0.9", [](Rig &r) { r.automate(r.param("size"), 0.9f); }},
        {"Echo time 1/8 -> 3/16", [](Rig &r) { r.automate(r.param("etime"), 2.f / 3); }},
        {"tempo 124 -> 100 bpm", [](Rig &r) { r.head.bpm = 100; }},
        {"Zeros a note 16 -> 64", [](Rig &r) { r.automate(r.param("voices"), 1.f); }},
        {"Height 1009 -> 2999 (a jump)", [](Rig &r) { r.automate(r.param("height"), float(knob::height.from(2999))); }},
        {"program: Supersaw pad -> Track pad", [](Rig &r) { r.p->setCurrentProgram(presetIndex("trackpad")); }},
    };
    for (auto &c : changes)
    {
        Rig r;
        r.p->setCurrentProgram(presetIndex("pad"));
        r.p->setByName("reverb", 0.4);
        r.p->setByName("echo", 0.3);
        r.prepare(48000, 128);
        r.head.playing = true;
        juce::MidiBuffer m;
        for (int n : {53, 56, 60, 63})
            m.addEvent(juce::MidiMessage::noteOn(1, n, juce::uint8(100)), 0);
        r.run(128, m);
        std::vector<float> x;
        const double t0 = ms();
        const long long total = 6 * 48000;
        for (long long at = 0; at < total; at += 128)
        {
            if (at == 3 * 48000)
                c.make(r);
            r.run(128);
            for (int i = 0; i < 128; ++i)
                x.push_back(r.buf.getSample(0, i));
            const double due = t0 + (at + 128) / 48.0;
            while (ms() < due)
                std::this_thread::sleep_for(std::chrono::microseconds(200));
        }
        auto rms = [&](size_t from) {
            double s = 0;
            for (size_t i = from; i < from + 128; ++i)
                s += double(x[i]) * x[i];
            return std::sqrt(s / 128);
        };
        auto jump = [&](size_t from, size_t to) {
            double j = 0;
            for (size_t i = from + 1; i < to; ++i)
                j = std::max(j, double(std::abs(x[i] - x[i - 1])));
            return j;
        };
        const size_t change = 3 * 48000;
        double before = 1e9, after = 1e9;
        for (size_t w = change - 48000; w + 128 <= change; w += 128)
            before = std::min(before, rms(w));
        for (size_t w = change; w + 128 <= change + 2 * 48000; w += 128)
            after = std::min(after, rms(w));
        const double jumpBefore = jump(change - 48000, change), jumpAfter = jump(change, change + 2 * 48000);
        info(fmt("%-36s the level dips to %+.1f dB of the second before's quietest moment; the biggest step between samples is %.2fx the second before's", c.what, db(after) - db(before), jumpAfter / jumpBefore));
    }
    return failures;
}

// ---------------------------------------------------------------------------------------------------------------
// tail: after the last note, how long until silence? A host stops calling a plugin (or cuts a bounce) after the tail
// the plugin reports (8 s).

int tail()
{
    std::cout << "preset                     -60 dB   -80 dB   -96 dB   (seconds after the last note-off; reported tail " << RiemannProcessor().getTailLengthSeconds() << " s)\n";
    double worst80 = 0;
    std::string worstName;
    auto measure = [&](Rig &r, const std::string &name) {
        const std::vector<int> chord{53, 56, 60, 63};
        r.prepare(48000, 512);
        r.head.playing = true;
        juce::MidiBuffer m;
        for (int c : chord)
            m.addEvent(juce::MidiMessage::noteOn(1, c, juce::uint8(110)), 0);
        r.run(512, m);
        std::this_thread::sleep_for(std::chrono::milliseconds(400));
        r.render(2);
        juce::MidiBuffer off;
        for (int c : chord)
            off.addEvent(juce::MidiMessage::noteOff(1, c), 0);
        r.run(512, off);
        double t60 = -1, t80 = -1, t96 = -1, t = 0;
        // the level of each 50 ms after the note-off; the last time it was above each line
        while (t < 60)
        {
            const float top = r.render(0.05);
            t += 0.05;
            if (top > 1e-3f)
                t60 = t;
            if (top > 1e-4f)
                t80 = t;
            if (top > 1.585e-5f)
                t96 = t;
        }
        std::cout << fmt("%-26s %6.1f   %6.1f   %6.1f\n", name.c_str(), t60, t80, t96);
        if (t80 > worst80)
        {
            worst80 = t80;
            worstName = name;
        }
    };
    for (size_t i = 0; i < presets().size(); ++i)
    {
        Rig r;
        r.p->setCurrentProgram(int(i));
        measure(r, presets()[i].name);
    }
    check(fmt("every preset at 124 bpm falls under -80 dB within the reported 8 s tail (longest: %s, %.1f s)", worstName.c_str(), worst80), worst80 <= 8);
    worst80 = 0;
    for (double bpm : {124.0, 90.0, 70.0})
    {
        Rig r;
        r.p->setCurrentProgram(presetIndex("primecho"));
        r.head.bpm = bpm;
        r.automate(r.param("etime"), 1.f); // 1/4
        r.automate(r.param("size"), 1.f);  // 6 s hall
        r.automate(r.param("reverb"), 0.5f);
        measure(r, fmt("echo 1/4, 6 s hall, %.0f bpm", bpm));
    }
    info(fmt("with the echo at 1/4 and a 6 s hall (set by hand, no preset does) the tail reaches %.1f s at -80 dB; the plugin reports 8 s", worst80));

    // idle: no notes, the room still runs
    for (double rate : {48000.0, 96000.0, 192000.0})
    {
        Rig r;
        r.prepare(rate, 512);
        r.render(1);
        const double t0 = ms();
        r.render(10);
        const double load = (ms() - t0) / 10000;
        std::cout << fmt("idle (no notes, Primes as an echo), %.0f kHz: %.1f%% of one core\n", rate / 1000, load * 100);
    }
    return failures;
}

// ---------------------------------------------------------------------------------------------------------------
// cap: the plugin promises 8, 4 or 2 notes at once (16, 32 or 64 zeros a note). With notes coming faster than they
// fade, how many sound?

int cap()
{
    for (const char *id : {"dark", "glass", "wide", "pad", "bloom"})
    {
        Rig r;
        const int pr = presetIndex(id);
        r.p->setCurrentProgram(pr);
        r.prepare(48000, 256);
        const Patch &p = presets()[size_t(pr)].patch;
        const int promised = p.sound.voices <= 16 ? 8 : p.sound.voices <= 32 ? 4 : 2;
        for (bool tap : {false, true})
        {
        int most = 0;
        double loadMax = 0;
        for (double gap : {0.5, 0.25, 0.12, 0.06})
        {
            long long offAt = -1;
            int offNote = 0;
            r.prepare(48000, 256);
            const long long step = (long long)(gap * 48000);
            int note = 48;
            double worstBlock = 0;
            for (long long at = 0; at < 20 * 48000; at += 256)
            {
                juce::MidiBuffer m;
                // notes at half the gap's length (a sequencer at 50% gate), or 4 ms long (a tap, a 1/64 at low gate)
                if (at % step < 256)
                {
                    m.addEvent(juce::MidiMessage::noteOn(1, note, juce::uint8(100)), 0);
                    if (tap)
                        m.addEvent(juce::MidiMessage::noteOff(1, note), 200);
                    else
                        offAt = at + step / 2, offNote = note;
                    note = 48 + (note - 47) % 24;
                }
                if (offAt >= at && offAt < at + 256)
                    m.addEvent(juce::MidiMessage::noteOff(1, offNote), int(offAt - at));
                const double t0 = cpuMs();
                r.run(256, m);
                worstBlock = std::max(worstBlock, cpuMs() - t0);
                most = std::max(most, r.p->notes.load());
            }
            loadMax = std::max(loadMax, worstBlock / (256 / 48.0));
        }
        check(fmt("%s (%d zeros, %d notes promised, attack %.2f s, release %.1f s): %s every 60 to 500 ms keep %d notes sounding at most; worst block %.0f%% of its time", presets()[size_t(pr)].name, p.sound.voices, promised, p.sound.attack, p.sound.release, tap ? "4 ms taps" : "notes at 50% gate", most, loadMax * 100), most <= 3 * promised + 1); // three times the promise in all, and the one being faded out as the next comes in
        }
    }
    return failures;
}

// ---------------------------------------------------------------------------------------------------------------
// memory: what an instance holds at each rate, and what the echo becomes at slow tempi and long echo times

int memory()
{
    std::cout << "rate      tempo  echo   prepareToPlay   memory of one instance (MB, resident)\n";
    for (double rate : {44100.0, 48000.0, 96000.0, 192000.0})
        for (auto [bpm, et] : {std::pair<double, float>{124, 1.f / 3}, {60, 1.f}, {20.5, 1.f}})
        {
            const long before = rssKb();
            {
                Rig r;
                r.head.bpm = bpm;
                r.automate(r.param("etime"), et);
                r.automate(r.param("size"), 1.f);
                r.prepare(rate, 512);
                r.run(512);
                std::this_thread::sleep_for(std::chrono::milliseconds(400));
                r.run(512);
                std::this_thread::sleep_for(std::chrono::milliseconds(1500)); // the room's thread makes the echo for this tempo
                r.run(512);
                r.run(512);
                const double t0 = ms();
                r.prepare(rate, 512); // a host calling prepareToPlay again (tempo already known now)
                const double prep = ms() - t0;
                r.render(0.5);
                const long held = rssKb();
                std::cout << fmt("%6.0f   %5.1f   %s   %8.0f ms      %7.1f\n", rate, bpm, et >= 1 ? "1/4 " : "1/8 ", prep, (held - before) / 1024.0);
            }
        }
    return failures;
}

// ---------------------------------------------------------------------------------------------------------------
// nasty: values no sane host sends, but a corrupted project or a buggy host might. Each case runs in a child
// process, so a crash is counted, not fatal.

/** runs `f` in a child process: 0 if it returned true, 1 if false, the signal number + 100 if it crashed */
template <typename F> int inChild(F f)
{
    std::cout << std::flush;
    const pid_t pid = fork();
    if (pid == 0)
    {
        alarm(300); // a child that hangs is killed and counted
        _exit(f() ? 0 : 1);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    if (WIFSIGNALED(status))
        return 100 + WTERMSIG(status);
    return WEXITSTATUS(status);
}
std::string verdict(int r) { return r == 0 ? "fine" : r == 1 ? "wrong numbers" : r == 100 + SIGALRM ? "HUNG (killed after 300 s)" : r >= 100 ? fmt("CRASH (signal %d)", r - 100) : fmt("exit %d", r); }

int nasty()
{
    const std::vector<std::pair<const char *, float>> values{{"NaN", std::numeric_limits<float>::quiet_NaN()}, {"inf", std::numeric_limits<float>::infinity()}, {"-inf", -std::numeric_limits<float>::infinity()}, {"-1", -1.f}, {"2", 2.f}, {"1e30", 1e30f}};
    const int np = RiemannProcessor().getParameters().size();
    for (auto &[name, v] : values)
    {
        std::string bad;
        int count = 0;
        for (int i = 0; i < np; ++i)
        {
            const float value = v;
            const int r = inChild([&] {
                Rig &rig = *new Rig; // never torn down: the child leaves with _exit (JUCE's timer thread can't be joined after fork)
                rig.prepare(48000, 512);
                juce::MidiBuffer m;
                m.addEvent(juce::MidiMessage::noteOn(1, 60, juce::uint8(100)), 0);
                rig.run(512, m);
                rig.automate(rig.p->getParameters()[i], value);
                rig.render(1);
                return rig.bad == 0 && rig.over == 0;
            });
            if (r != 0)
            {
                ++count;
                bad += " " + RiemannProcessor().getParameters()[i]->getName(20).toStdString() + ": " + verdict(r) + ";";
            }
        }
        check(fmt("automation sends %s to each parameter: %d of %d parameters go wrong%s", name, count, np, bad.c_str()), count == 0);
    }
    // the modulation wheel at its ends, and every value
    {
        const int r = inChild([&] {
            Rig &rig = *new Rig;
            rig.prepare(48000, 512);
            juce::MidiBuffer m;
            m.addEvent(juce::MidiMessage::noteOn(1, 60, juce::uint8(100)), 0);
            rig.run(512, m);
            for (int v = 0; v < 128; ++v)
            {
                juce::MidiBuffer w;
                w.addEvent(juce::MidiMessage::controllerEvent(1, 1, v), 0);
                rig.run(512, w);
            }
            rig.render(1);
            return rig.bad == 0 && rig.over == 0;
        });
        check("the modulation wheel through all 128 values: " + verdict(r), r == 0);
    }
    // a saved state with a number spoilt in it
    for (const char *spoilt : {"nan", "inf", "-5", "1e40", "abc"})
    {
        const std::string sp = spoilt;
        float peak = 0;
        const int r = inChild([&] {
            Rig &rig = *new Rig;
            juce::MemoryBlock saved;
            rig.p->getStateInformation(saved);
            auto xml = juce::AudioProcessor::getXmlFromBinary(saved.getData(), int(saved.getSize()));
            for (auto *c : xml->getChildIterator())
                if (c->getStringAttribute("id") == "height" || c->getStringAttribute("id") == "bright")
                    c->setAttribute("value", sp);
            xml->setAttribute("program", sp);
            xml->setAttribute("up", sp);
            xml->setAttribute("shift", sp);
            xml->setAttribute("chords", juce::String(sp) + ",99,-3");
            juce::MemoryBlock spoiltState;
            juce::AudioProcessor::copyXmlToBinary(*xml, spoiltState);
            Rig &s2 = *new Rig;
            s2.p->setStateInformation(spoiltState.getData(), int(spoiltState.getSize()));
            s2.prepare(48000, 512);
            juce::MidiBuffer m;
            m.addEvent(juce::MidiMessage::noteOn(1, 60, juce::uint8(100)), 0);
            s2.run(512, m);
            s2.render(2);
            return s2.bad == 0 && s2.over == 0 && s2.peak > 0.01f;
        });
        (void)peak;
        check(fmt("a saved state with \"%s\" for Height, Brightness, program, chords, chord octave and octave switch: %s", spoilt, verdict(r).c_str()), r == 0);
    }
    // garbage bytes, an empty state, a state from another plugin
    {
        const int r = inChild([&] {
            Rig &rig = *new Rig;
            Rand e(3);
            for (int k = 0; k < 2000; ++k)
            {
                std::vector<char> junk(size_t(e.in(0, 4000)));
                for (auto &c : junk)
                    c = char(e.in(0, 255));
                if (junk.size() > 8 && e.chance(0.5))
                    std::memcpy(junk.data(), "VC2!", 4); // JUCE's binary-XML magic, then junk
                rig.p->setStateInformation(junk.data(), int(junk.size()));
            }
            rig.prepare(48000, 512);
            juce::MidiBuffer m;
            m.addEvent(juce::MidiMessage::noteOn(1, 60, juce::uint8(100)), 0);
            rig.run(512, m);
            rig.render(1);
            return rig.bad == 0 && rig.peak > 0.01f;
        });
        check("2,000 states of random bytes, then playing: " + verdict(r), r == 0);
    }
    return failures;
}

// ---------------------------------------------------------------------------------------------------------------
// bench: time per processBlock. Playing as a person does in a host: a chord a bar, and a melody in eighths over it;
// the grooves play their arps and stabs from the held notes. The worst block against the time the block has.

struct Times
{
    double mean = 0, p999 = 0, worst = 0;          // wall clock: what a deadline sees, other processes included
    double cpuMean = 0, cpuP999 = 0, cpuWorst = 0; // the thread's own CPU time: the work itself, not the machine's noise
    std::uint64_t hash = 0;                        // every sample made: the same before and after a change, the same sound
};


Times timeIt(int program, double rate, int block, double seconds)
{
    Rig r;
    r.p->setCurrentProgram(program);
    r.prepare(rate, block);
    r.head.playing = true;
    r.head.bpm = 124;
    const double bar = 4 * 60.0 / 124;
    const int chords[4][4] = {{53, 56, 60, 63}, {49, 53, 56, 60}, {56, 60, 63, 67}, {51, 55, 58, 62}};
    const int melody[8] = {72, 75, 77, 79, 80, 79, 77, 75};
    std::vector<double> t, cpu;
    const long long warm = (long long)(1.5 * rate), total = warm + (long long)(seconds * rate);
    int chord = -1, mel = -1;
    Hash hash;
    for (long long at = 0; at < total; at += block)
    {
        juce::MidiBuffer m;
        const double s0 = at / rate, s1 = (at + block) / rate;
        const int c = int(s1 / bar), q = int(s1 / (bar / 8));
        if (c != chord)
        {
            const int when = std::clamp(int((c * bar - s0) * rate), 0, block - 1);
            if (chord >= 0)
                for (int n : chords[chord % 4])
                    m.addEvent(juce::MidiMessage::noteOff(1, n), when);
            for (int n : chords[c % 4])
                m.addEvent(juce::MidiMessage::noteOn(1, n, juce::uint8(96)), when);
            chord = c;
        }
        if (q != mel)
        {
            const int when = std::clamp(int((q * bar / 8 - s0) * rate), 0, block - 1);
            if (mel >= 0)
                m.addEvent(juce::MidiMessage::noteOff(1, melody[mel % 8]), when);
            m.addEvent(juce::MidiMessage::noteOn(1, melody[q % 8], juce::uint8(100)), when);
            mel = q;
        }
        const double t0 = ms(), c0 = cpuMs();
        r.run(block, m);
        if (at >= warm)
        {
            cpu.push_back(cpuMs() - c0);
            t.push_back(ms() - t0);
        }
        hash.add(r.buf.getReadPointer(0), block);
        hash.add(r.buf.getReadPointer(1), block);
    }
    Times out;
    out.hash = hash.h;
    auto stats = [](std::vector<double> &v, double &mean, double &p999, double &worst) {
        std::sort(v.begin(), v.end());
        mean = 0;
        for (double x : v)
            mean += x;
        mean /= double(v.size());
        p999 = v[std::min(v.size() - 1, size_t(double(v.size()) * 0.999))];
        worst = v.back();
    };
    stats(t, out.mean, out.p999, out.worst);
    stats(cpu, out.cpuMean, out.cpuP999, out.cpuWorst);
    return out;
}

int bench(double seconds, std::vector<double> rates, std::vector<int> blocks, std::vector<int> which)
{
    std::cout << "preset,rate,block,budget_ms,mean_ms,p999_ms,worst_ms,mean_load,worst_load,cpu_mean_ms,cpu_p999_ms,cpu_worst_ms,cpu_worst_load,hash\n";
    for (int pr : which)
        for (double rate : rates)
            for (int block : blocks)
            {
                const Times t = timeIt(pr, rate, block, seconds);
                const double budget = block / rate * 1000;
                std::cout << fmt("%s,%.0f,%d,%.3f,%.4f,%.4f,%.4f,%.3f,%.3f,%.4f,%.4f,%.4f,%.3f,%016llx\n", presets()[size_t(pr)].id, rate, block, budget, t.mean, t.p999, t.worst, t.mean / budget, t.worst / budget, t.cpuMean, t.cpuP999, t.cpuWorst, t.cpuWorst / budget, (unsigned long long)t.hash) << std::flush;
            }
    return 0;
}

// ---------------------------------------------------------------------------------------------------------------
// heavy: the case a tester measured at almost 50% on Live's meter (a 2014 laptop, i7-4980HQ, Windows): a pad switched
// to Pulse, Play running three chords, the song running. Every pad, with Pulse and with its own groove, by rate and
// host buffer: the processing thread's share of one core on average, in its busiest 0.1% and in its busiest callback
// (CPU time, and wall clock for the worst), the most notes and voices sounding at once and their mean, how often it
// took memory while playing (operator new inside a callback, after the first two seconds), and a hash of every sample
// it made: the same hash before and after a change means the same sound, bit for bit.

int heavy(double seconds, std::vector<double> rates, std::vector<int> blocks, std::vector<int> which, std::vector<std::string> grooves)
{
    std::cout << "preset,groove,rate,buffer,budget_ms,cpu_mean_load,cpu_p999_load,cpu_worst_load,wall_worst_load,notes_max,notes_mean,voices_max,voices_mean,allocations,hash\n";
    for (int pr : which)
        for (const auto &g : grooves)
            for (double rate : rates)
                for (int block : blocks)
                {
                    Rig r;
                    r.p->setCurrentProgram(pr);
                    if (g == "pulse")
                        r.p->setByName("groove", int(GrooveKind::pulse));
                    r.p->setChords({1, 6, 3});
                    r.prepare(rate, block);
                    r.head.playing = true;
                    r.head.bpm = 124;
                    r.p->setByName("play", 1);
                    juce::AudioBuffer<float> part(r.buf.getArrayOfWritePointers(), 2, block);
                    std::vector<double> cpu;
                    double wallWorst = 0, notes = 0, voices = 0;
                    int notesMax = 0, voicesMax = 0;
                    Hash hash;
                    const long long warm = (long long)(2 * rate), total = warm + (long long)(seconds * rate);
#ifndef STRESS_SANITIZED
                    taken = 0;
#endif
                    for (long long at = 0; at < total; at += block)
                    {
                        juce::MidiBuffer none;
                        counting = at >= warm;
                        const double t0 = ms(), c0 = cpuMs();
                        r.p->processBlock(part, none);
                        const double took = cpuMs() - c0, wall = ms() - t0;
                        counting = false;
                        r.head.advance(block, rate);
                        hash.add(part.getReadPointer(0), block);
                        hash.add(part.getReadPointer(1), block);
                        if (at < warm)
                            continue;
                        cpu.push_back(took);
                        wallWorst = std::max(wallWorst, wall);
                        const int n = r.p->notes.load(), v = r.p->voices.load();
                        notesMax = std::max(notesMax, n);
                        voicesMax = std::max(voicesMax, v);
                        notes += n;
                        voices += v;
                    }
                    double sum = 0;
                    for (double x : cpu)
                        sum += x;
                    const double mean = sum / double(cpu.size()), budget = block / rate * 1000;
                    std::sort(cpu.begin(), cpu.end());
                    const double p999 = cpu[std::min(cpu.size() - 1, size_t(double(cpu.size()) * 0.999))];
                    std::cout << fmt("%s,%s,%.0f,%d,%.3f,%.3f,%.3f,%.3f,%.3f,%d,%.1f,%d,%.0f,%lld,%016llx\n", presets()[size_t(pr)].id, g.c_str(), rate, block, budget, mean / budget, p999 / budget, cpu.back() / budget,
                                     wallWorst / budget, notesMax, notes / double(cpu.size()), voicesMax, voices / double(cpu.size()), taken.load(), (unsigned long long)hash.h)
                              << std::flush;
                }
    return 0;
}

// ---------------------------------------------------------------------------------------------------------------
// room: the cost of the hall and the echo alone (no notes) and with a chord, by rate, tempo and echo time

int room()
{
    std::cout << "rate,bpm,echo,hall_s,idle_load,chord_load,chord_worst_load\n";
    for (double rate : {48000.0, 96000.0, 192000.0})
        for (auto [bpm, et] : {std::pair<double, float>{124, 1.f / 3}, {124, 1.f}, {90, 1.f}, {60, 1.f}})
        {
            Rig r;
            r.p->setCurrentProgram(presetIndex("primecho"));
            r.head.bpm = bpm;
            r.automate(r.param("etime"), et);
            r.automate(r.param("size"), 1.f);
            r.automate(r.param("reverb"), 0.3f);
            r.prepare(rate, 512);
            r.run(512);
            std::this_thread::sleep_for(std::chrono::milliseconds(600)); // the room's thread makes the echo for this tempo
            r.run(512);
            std::this_thread::sleep_for(std::chrono::milliseconds(1500));
            r.render(0.5);
            double t0 = cpuMs();
            r.render(4);
            const double idle = (cpuMs() - t0) / 4000;
            juce::MidiBuffer m;
            for (int n : {53, 56, 60, 63})
                m.addEvent(juce::MidiMessage::noteOn(1, n, juce::uint8(100)), 0);
            r.run(512, m);
            double worst = 0, sum = 0;
            int blocks = 0;
            for (long long at = 0; at < (long long)(4 * rate); at += 512)
            {
                const double b0 = cpuMs();
                r.run(512);
                const double took = cpuMs() - b0;
                worst = std::max(worst, took);
                sum += took;
                ++blocks;
            }
            const double budget = 512 / rate * 1000;
            std::cout << fmt("%.0f,%.0f,%s,6.0,%.3f,%.3f,%.3f\n", rate, bpm, et >= 1 ? "1/4" : "1/8", idle, sum / blocks / budget, worst / budget) << std::flush;
        }
    return 0;
}

// ---------------------------------------------------------------------------------------------------------------
// sweep: the host automates Height (an LFO over the whole range, and jumps), with a chord held: the worst block

int sweep()
{
    std::cout << "preset,motion,rate,block,mean_load,worst_load,hash\n";
    for (const char *id : {"pad", "bloom", "dark", "primes"})
        for (int motion = 0; motion < 3; ++motion)
            for (int block : {64, 512})
            {
                Rig r;
                r.p->setCurrentProgram(presetIndex(id));
                r.prepare(48000, block);
                juce::MidiBuffer m;
                for (int n : {53, 56, 60, 63})
                    m.addEvent(juce::MidiMessage::noteOn(1, n, juce::uint8(100)), 0);
                r.run(block, m);
                auto *h = r.param("height");
                Rand e(9);
                double worst = 0, sum = 0;
                long long count = 0;
                const long long total = 8 * 48000;
                for (long long at = 0; at < total; at += block)
                {
                    const double t = at / 48000.0;
                    const float x = motion == 0 ? float(0.5 + 0.5 * std::sin(t * 2 * 3.14159 * 0.5))       // slow LFO, 0.5 Hz
                                  : motion == 1 ? float(0.5 + 0.5 * std::sin(t * 2 * 3.14159 * 8))         // fast LFO, 8 Hz
                                                : float(int(t * 4) % 2 ? 0.2 : 0.9);                       // jumps 4 times a second
                    r.automate(h, x);
                    const double t0 = cpuMs();
                    r.run(block);
                    const double took = cpuMs() - t0;
                    if (at > 48000)
                    {
                        worst = std::max(worst, took);
                        sum += took;
                        ++count;
                    }
                }
                const double budget = block / 48.0;
                std::cout << fmt("%s,%s,48000,%d,%.3f,%.3f,%016llx\n", id, motion == 0 ? "lfo 0.5 Hz" : motion == 1 ? "lfo 8 Hz" : "jumps", block, sum / double(count) / budget, worst / budget, (unsigned long long)heard.h) << std::flush;
            }
    return 0;
}

// ---------------------------------------------------------------------------------------------------------------
// long: minutes of playing per preset at 48 kHz and 128 bpm in blocks of 128 (so a groove's notes can be put on the host's
// grid exactly): a chord a bar from the host, a bar's rest every 8 bars. Per minute: peak, level, DC, wrong numbers,
// how far the groove's notes are from the host's sixteenths. At the end everything lets go: how quiet is silence?

int longRun(double minutes, std::vector<int> which)
{
    const double rate = 48000, bpm = 128, bar = 4 * 60.0 / bpm; // 32 bars a minute: every minute holds four 8-bar cycles
    const int chords[4][4] = {{53, 56, 60, 63}, {49, 53, 56, 60}, {56, 60, 63, 67}, {51, 55, 58, 62}};
    for (int pr : which)
    {
        Rig r;
        r.p->setCurrentProgram(pr);
        r.prepare(rate, 128);
        r.head.playing = true;
        r.head.bpm = bpm;
        const long long perMinute = (long long)(60 * rate), total = (long long)(minutes * 60 * rate);
        int chord = -1;
        double lastOn = -1, worstDc = 0;
        double sum2 = 0, sum = 0, worstOff = 0, firstRms = -1, lastRms = -1;
        float minutePeak = 0, peak = 0;
        long long hits = 0, firstHits = -1, lastHits = 0;
        bool fine = true;
        std::string perMin;
        for (long long at = 0; at < total; at += 128)
        {
            juce::MidiBuffer m;
            const double s0 = at / rate, s1 = (at + 128) / rate;
            const int c = int(s1 / bar);
            if (c != chord)
            {
                const int when = std::clamp(int((c * bar - s0) * rate), 0, 127);
                if (chord >= 0 && chord % 8 != 7)
                    for (int n : chords[chord % 4])
                        m.addEvent(juce::MidiMessage::noteOff(1, n), when);
                if (c % 8 != 7) // every eighth bar a rest
                {
                    for (int n : chords[c % 4])
                        m.addEvent(juce::MidiMessage::noteOn(1, n, juce::uint8(96)), when);
                    lastOn = (at + when) / rate;
                }
                chord = c;
            }
            const double start = r.head.samples / rate;
            r.run(128, m);
            Shown s;
            while (r.p->hits.pop(s))
            {
                ++hits;
                // a groove's note (one with a length) lands on the host's sixteenth-of-a-triplet grid: 12 ticks a beat.
                // Not the notes a key plays at once while a groove runs (10 ms after the key, by design)
                if (s.seconds > 0 && !(start + s.in - lastOn > 0 && start + s.in - lastOn < 0.015))
                {
                    const double t = start + s.in, ticks = t * bpm / 60 * 12, off = std::abs(ticks - std::round(ticks)) * 60 / bpm / 12;
                    worstOff = std::max(worstOff, off);
                }
            }
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < 128; ++i)
                {
                    const double x = r.buf.getSample(ch, i);
                    sum2 += x * x;
                    sum += x;
                    minutePeak = std::max(minutePeak, float(std::abs(x)));
                }
            if ((at + 128) % perMinute < 128)
            {
                const double rms = std::sqrt(sum2 / (2.0 * perMinute)), dc = sum / (2.0 * perMinute);
                if (firstRms < 0)
                {
                    firstRms = rms;
                    firstHits = hits;
                }
                lastRms = rms;
                lastHits = hits;
                perMin += fmt(" %.1f", db(rms));
                peak = std::max(peak, minutePeak);
                fine = fine && std::abs(dc) < 1e-2; // -40 dB; as shipped the plucks and stabs leave -48 to -57 dB (the audit's later list)
                worstDc = std::max(worstDc, std::abs(dc));
                sum2 = sum = 0;
                minutePeak = 0;
                hits = 0;
            }
        }
        // everything lets go: 20 s for the tail, then the next 10 s must be quiet
        letGo(r);
        r.render(20);
        const float rest = r.render(10);
        // A groove's step sounds with the block of 128 samples that begins at or after it (dsp/instrument.h), so it may be
        // up to one block late by design; a fifth of a millisecond more for the rounding of a note's time to a float.
        const double offLimit = Synth::block / rate + 0.0002;
        const bool steady = std::abs(db(lastRms) - db(firstRms)) < 1.0 && std::abs(double(lastHits - firstHits)) <= std::max(4.0, 0.02 * double(firstHits));
        check(fmt("%-22s %.0f min: peak %.3f, level per minute (dB)%s, notes in the first/last minute %lld/%lld, groove off the grid by %.3f ms at most, DC %.0f dB at most, after the end %.0f dB", presets()[size_t(pr)].name, minutes, peak, perMin.c_str(), firstHits, lastHits, worstOff * 1000, db(worstDc), db(rest)),
              r.bad == 0 && r.over == 0 && fine && steady && worstOff < offLimit && rest < 1e-5f);
    }
    return failures;
}
} // namespace

int main(int argc, char **argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    const std::string mode = argc > 1 ? argv[1] : "help";
    auto arg = [&](int i, double d) { return argc > i ? std::atof(argv[i]) : d; };
    std::vector<int> all;
    for (size_t i = 0; i < presets().size(); ++i)
        all.push_back(int(i));
    auto list = [](const char *s, auto conv) {
        std::vector<decltype(conv(std::string()))> out;
        std::stringstream ss(s);
        std::string item;
        while (std::getline(ss, item, ','))
            out.push_back(conv(item));
        return out;
    };
    int r = 0;
    if (mode == "fuzz")
        r = fuzz(arg(2, 60), uint64_t(arg(3, 1)));
    else if (mode == "episode")
    {
        std::vector<uint64_t> seeds;
        for (int i = 2; i < argc; ++i)
            seeds.push_back(std::strtoull(argv[i], nullptr, 10));
        r = seeds.empty() ? 1 : fuzz(0, 1, seeds);
    }
    else if (mode == "threads")
        r = threads(arg(2, 30), uint64_t(arg(3, 1)), argc > 4 && std::string(argv[4]) == "rude");
    else if (mode == "state")
        r = state(int(arg(2, 200)), uint64_t(arg(3, 1)));
    else if (mode == "playhead")
        r = playhead();
    else if (mode == "notes")
        r = notes();
    else if (mode == "bounce")
        r = bounce();
    else if (mode == "insert")
        r = insert();
    else if (mode == "clicks")
        r = clicks();
    else if (mode == "tail")
        r = tail();
    else if (mode == "cap")
        r = cap();
    else if (mode == "memory")
        r = memory();
    else if (mode == "nasty")
        r = nasty();
    else if (mode == "room")
        r = room();
    else if (mode == "sweep")
        r = sweep();
    else if (mode == "bench")
    {
        auto rates = argc > 3 ? list(argv[3], [](const std::string &x) { return std::atof(x.c_str()); }) : std::vector<double>{44100, 48000, 96000, 192000};
        auto blocks = argc > 4 ? list(argv[4], [](const std::string &x) { return std::atoi(x.c_str()); }) : std::vector<int>{32, 64, 128, 256, 512, 1024, 2048};
        auto which = argc > 5 ? list(argv[5], [](const std::string &x) { return presetIndex(x.c_str()); }) : all;
        r = bench(arg(2, 8), rates, blocks, which);
    }
    else if (mode == "heavy")
    {
        auto rates = argc > 3 ? list(argv[3], [](const std::string &x) { return std::atof(x.c_str()); }) : std::vector<double>{44100, 48000};
        auto blocks = argc > 4 ? list(argv[4], [](const std::string &x) { return std::atoi(x.c_str()); }) : std::vector<int>{128, 256, 512};
        std::vector<int> pads;
        for (const char *id : {"pad", "trackpad", "wide", "sinepad", "dark", "ppad"})
            pads.push_back(presetIndex(id));
        auto which = argc > 5 ? list(argv[5], [](const std::string &x) { return presetIndex(x.c_str()); }) : pads;
        auto grooves = argc > 6 ? list(argv[6], [](const std::string &x) { return x; }) : std::vector<std::string>{"pulse", "own"};
        r = heavy(arg(2, 60), rates, blocks, which, grooves);
    }
    else if (mode == "long")
    {
        std::vector<int> which = all;
        if (argc > 3)
            which = {presetIndex(argv[3])};
        r = longRun(arg(2, 10), which);
    }
    else
    {
        std::cout << "modes: fuzz threads state notes playhead bounce insert clicks tail cap memory nasty room sweep bench heavy long (see the top of tests/stress/host.cpp)\n";
        return 2;
    }
    if (mode != "bench" && mode != "heavy" && mode != "sweep" && mode != "room")
    {
        std::cout << fmt("sound %016llx (every sample played, hashed)\n", (unsigned long long)heard.h);
        std::cout << (failures ? "\nFAILED: " + std::to_string(failures) : std::string("\nAll passed.")) << std::endl;
    }
    return r ? 1 : 0;
}
