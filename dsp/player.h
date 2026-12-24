// What plays the sound: the grooves, the arp and the notes held by hand, in plain C++. A port of the web version's
// scheduler (web/riemann-synth.js: tick, arpSeq, on, off), so a groove plays the same notes here and there
// (tests/parity compares them). 48 ticks a bar, so triplets fit; a tick is a third of a sixteenth.
#pragma once

#include "synth.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <string>
#include <vector>

namespace riemann
{

enum class GrooveKind { held, stabs, pulse, arp, one };
enum class ArpOrder { up, down, updown, converge, diverge, pedal, random };
enum class ArpRhythm { straight, primes, r332, gallop };

struct GrooveSettings
{
    GrooveKind groove = GrooveKind::held;
    ArpOrder order = ArpOrder::up;
    ArpRhythm rhythm = ArpRhythm::straight;
    int rateTicks = 3; // 1/4: 12, 1/8.: 9, 1/8: 6, 1/8T: 4, 1/16: 3, 1/16T: 2
    int octaves = 2;
    int up = 0; // the octave Play's chords sit in, above where they are written: a preset's, without a control
};

/** The chords, by step of the scale in F minor (1 = Fm7): root, fifth, third, seventh, bass. */
inline const std::array<int, 5> &chordNotes(int step)
{
    static const std::array<std::array<int, 5>, 8> chords{{{0, 0, 0, 0, 0}, {53, 60, 56, 63, 41}, {55, 62, 58, 65, 43}, {56, 63, 60, 67, 44}, {58, 65, 61, 68, 46}, {48, 55, 51, 58, 36}, {49, 56, 53, 60, 37}, {51, 58, 55, 62, 39}}};
    return chords[size_t(std::clamp(step, 1, 7))];
}
inline double hz(int midi) { return 440.0 * std::pow(2.0, (midi - 69) / 12.0); }
/** a remainder that is never negative: a host's count-in runs through ticks below zero */
inline long long mod(long long a, long long b) { return ((a % b) + b) % b; }

/** One note the groove starts: for the sound, and for whoever shows what plays. */
struct Hit
{
    std::string id;
    int midi = 69;
    double at = 0, seconds = 0.2, loudness = 0.75;
};

class Player
{
  public:
    /** The lists a step works in are made here, with room for every key held: playing takes no memory on the sound's thread. */
    Player()
    {
        progression.reserve(8);
        held.reserve(256);
        for (auto *v : {&src, &notes, &seq, &sorted, &base})
            v->reserve(1024);
    }

    GrooveSettings set;
    std::vector<int> progression{1, 6, 3, 7};     // one step of the scale a bar
    double tempo = 124;                            // quarter notes a minute
    int cap = 8;                                   // notes at once: 8, 4 or 2 by zeros a note
    bool hold = false;
    /** A host says where its song is (the plugin, with a host's transport): Play's chords then sound only while that
        song runs. The host stopping lets them go, and Play waits for it to start again. Notes held by hand keep the own
        clock. Off (the web page's twin, tests/render.cpp, a host with no transport): Play runs by itself, as on the web
        page. */
    bool followHost = false;
    /** Play pressed by hand while the host stands still: its chords sound at once, on the own clock (the owner, 24 Dec:
        "if you press play it should play"), until the host's song runs and takes them over. */
    bool alone = false;
    /** The octave switch (the face's − and +): whole octaves, −3 to +2, on top of everything Play plays (its chords and
        One A's note) and above a preset's own octave (set.up). The player's own, not a preset's. The face sends its keys
        and chord buttons already shifted; the plugin shifts the host's notes by it (Processor.cpp, midi). Set by moveTo. */
    int shift = 0;
    std::function<void(const Event &)> post;       // to the sound
    std::function<void(const Hit &)> shown;        // every note that starts, for the picture

    double tick() const { return 60.0 / tempo / 12.0; }
    /** a chord of the scale, in the octave the preset says, moved by the octave switch */
    std::vector<int> chord(int step) const
    {
        std::vector<int> out;
        chordInto(step, out);
        return out;
    }
    void chordInto(int step, std::vector<int> &out) const
    {
        const auto &c = chordNotes(step);
        out.assign(c.begin(), c.end());
        for (int &m : out)
            m += 12 * (set.up + shift);
    }
    bool direct() const { return set.groove == GrooveKind::held || set.groove == GrooveKind::one; }
    /** the step of the scale behind the n-th chord button on the face (from 1): the progression's steps in order, each
        once; 0 if there is no such button */
    int button(int n) const
    {
        for (auto at = progression.begin(); at != progression.end(); ++at)
            if (std::find(progression.begin(), at, *at) == at && --n == 0)
                return *at;
        return 0;
    }
    /** what the chord button for `step` sounds (web/riemann-synth.js, handChord): what Play sounds for that chord in
        this groove, Play's stabs an octave higher. Into `out`; how many notes. */
    int handChord(int step, std::array<int, 5> &out) const
    {
        const auto &c = chordNotes(step);
        const int count = direct() ? std::min(cap, int(c.size())) : 4;
        for (int i = 0; i < count; ++i)
            out[size_t(i)] = c[size_t(i)] + 12 * (set.up + shift + (set.groove == GrooveKind::stabs ? 1 : 0));
        return count;
    }
    bool playing() const { return play; }
    /** Play's chords run on the own clock */
    bool byItself() const { return play && (!followHost || alone); }
    bool running() const { return clock; }
    int heldCount() const { return int(held.size()); }
    long long tickNow() const { return n; }

    /** the random arp order draws from this; the web version's render uses the same numbers */
    void seedRandom(std::uint32_t s) { rnd = s; }
    void resetArp() { arpI = 0; }
    /** the clock, the arp and chance as in a new one: the sound's own clock begins at 0 again (Instrument::reset) */
    void startOver()
    {
        clock = starting = alone = false;
        next = 0;
        arpI = 0;
        arpLast = -1;
        rnd = 7;
    }

    // ---------- notes by hand: held straight away, or handed to the groove ----------
    void on(const std::string &id, int midi, double v, double now)
    {
        if (hold && isHeld(id))
        {
            off(id, true);
            return;
        }
        held.push_back({id, midi, v, hold});
        if (direct())
        {
            send(Event::on, id, hz(midi), v, -1);
            if (shown)
                shown({id, midi, now, 0, v});
        }
        else if (!clock)
        {
            if (held.size() == 1)
                arpI = 0;    // a first note starts the arp over
            starting = true; // the groove starts on its first hit, once a chord's notes are all in (see advance)
        }
        else if (set.groove != GrooveKind::arp && !starting)
        {
            // the groove is already running: this note sounds now, then joins the groove
            const double at = now + 0.01, len = (set.groove == GrooveKind::stabs ? 0.2 : 0.18) * 124.0 / tempo;
            send(Event::on, "h" + id, hz(midi), v, at);
            send(Event::off, "h" + id, 0, 0, at + len);
            if (shown)
                shown({"h" + id, midi, at, len, v});
        }
    }
    void off(const std::string &id, bool force = false)
    {
        if (!isHeld(id) || (isLatched(id) && !force))
            return;
        held.erase(std::remove_if(held.begin(), held.end(), [&](const Held &h) { return h.id == id; }), held.end());
        if (direct())
            send(Event::off, id, 0, 0, -1);
    }
    bool isHeld(const std::string &id) const
    {
        return std::any_of(held.begin(), held.end(), [&](const Held &h) { return h.id == id; });
    }
    /** lets go of what is held on the face and by the host's chord parameters, latched or not: everything but the
        host's own notes, whose ids start with "m". False if there was nothing. */
    bool offHand()
    {
        bool any = false;
        for (size_t i = held.size(); i-- > 0;)
            if (i < held.size() && held[i].id[0] != 'm')
            {
                const std::string id = held[i].id;
                off(id, true);
                any = true;
            }
        return any;
    }
    void allOff()
    {
        held.clear();
        send(Event::allOff, "", 0, 0, -1);
    }

    // ---------- Play, and what changes while it runs ----------
    void start(double now, bool atOnce = false)
    {
        play = true;
        alone = followHost && atOnce;
        if (!byItself())
        {
            // the host's song plays the chords (host), or Play waits for it; a groove by hand on the own clock runs on
            if (!clock)
                arpI = 0;
            return;
        }
        clock = false;
        startClock(0, now);
    }
    void stop()
    {
        play = alone = false;
        send(Event::flush, "", 0, 0, -1);
    }
    void restart(double now)
    {
        send(Event::flush, "", 0, 0, -1);
        clock = false;
        startClock(0, now);
    }
    /** The octave switch moved: Play's chords sound `octaves` away from the next step on. What they, and a groove played
        by hand, hold and had lined up is let go, as on the web page (web/riemann-synth.js, octave and relineUp: its
        scheduler looks 0.2 s ahead, so it lines up again the steps not yet heard; this one lines up no step past the block it makes). */
    void moveTo(int octaves)
    {
        if (octaves == shift)
            return;
        shift = octaves;
        send(Event::flush, "", 0, 0, -1);
    }
    /** a new groove: what is held is let go, the arp starts over */
    void changeGroove(GrooveKind g, double now)
    {
        if (g == set.groove)
            return;
        allOff();
        set.groove = g;
        arpI = 0;
        if (play)
            restart(now);
    }

    /**
     * With a host running, the ticks are the host's: every tick whose place in the song (12 a quarter note) lies in
     * [from, to) is played, once. `ref` is the place of the block's first sample and `t0` its time, to say when in the
     * block a tick falls. The caller carries `to` over as the next `from`, so no tick is played twice or left out
     * whatever the tempo does. (An earlier version guessed the next tick and re-aligned: a tick on a block's edge
     * played twice, and a changing tempo dropped notes.)
     */
    void host(double from, double to, double ref, double t0)
    {
        if (alone) // the song starts: the chord of the own clock ends here, the song's plays
        {
            alone = false;
            send(Event::flush, "", 0, 0, -1);
        }
        const bool hand = !held.empty() && !direct();
        const long long first = (long long)std::ceil(from * 12 - 1e-9), last = (long long)std::ceil(to * 12 - 1e-9);
        if (play || hand)
            for (long long k = first; k < last; ++k)
            {
                source(k, hand);
                step(k, src, hand, play, std::max(t0, t0 + (double(k) / 12 - ref) * 60 / tempo));
            }
        n = last;
        clock = false;
        starting = false;
    }
    /** The song jumped while it ran, not by whole bars: a chord of the old place is let go, or it sounds on over the new
        one, and its end, lined up already, cuts that short (every export after the first began that way). */
    void leavePlace() { send(Event::flush, "", 0, 0, -1); }

    /** the host stopped: the own clock takes over at the tick that was next, for a groove by hand (and for Play when
        no host's transport is followed). Play's chords stop with the host: what they hold and had lined up is let go,
        and their tails ring out. */
    void leaveHost(long long nextTick, double now)
    {
        const bool hand = !held.empty() && !direct();
        if (followHost && play && !hand)
            send(Event::flush, "", 0, 0, -1);
        if ((play && !followHost) || hand)
        {
            clock = true;
            n = nextTick;
            next = now;
        }
    }

    /** every tick that falls before `until` on the sound's clock */
    void advance(double now, double until)
    {
        if (starting)
        {
            starting = false;
            if (!held.empty() && !clock)
            {
                int k = 0;
                while (k < 48 && !fires(k))
                    ++k;
                startClock(k % 48, now);
            }
        }
        // Play waited for a host's transport, and the host no longer tells one: it plays by itself
        if (play && !followHost && !clock)
            startClock(0, now);
        if (!clock)
            return;
        // the own clock plays Play's chords only where no host's song is followed, or while that stands still and Play
        // was pressed
        const bool hand = !held.empty() && !direct(), chords = byItself();
        if (!chords && !hand)
        {
            clock = false;
            return;
        }
        while (next < until)
        {
            source(n, hand);
            step(n, src, hand, chords, next);
            ++n;
            next += tick();
        }
    }

    /** what a key on the face sends (web/riemann-synth.js, on): a groove played from keys this hard sounds as before */
    static constexpr float faceKey = 0.8f;

    /** what the groove plays at tick `at` (the web version's tick). By hand, `src` is what is held, in order. */
    void step(long long at, const std::vector<int> &src, bool hand, bool isPlaying, double when)
    {
        const int pos = int(mod(at, 48));
        const double tk = tick(), scale = 124.0 / tempo; // lengths in seconds are the web version's at 124
        // the first `count` of `from`, into the step's own list
        auto slice = [this](const std::vector<int> &from, size_t count) -> const std::vector<int> & {
            notes.assign(from.begin(), from.begin() + std::ptrdiff_t(std::min(count, from.size())));
            return notes;
        };
        auto hit = [&](const std::string &id, int m, double len, double v = 0.75) {
            send(Event::on, id, hz(m), v, when);
            send(Event::off, id, 0, 0, when + len);
            if (shown)
                shown({id, m, when, len, v});
        };
        // By hand, a note is as loud as the groove's own loudness times its key's velocity against a key on the face's,
        // at most 1. A chord button on the face has no velocity of its own: it plays as Play's chords do. The velocity
        // comes as a float from the face and from MIDI, so the ratio is taken in float: a face key's is exactly 1.
        auto byHand = [&](double fixed, size_t key) {
            if (!hand || key >= held.size() || held[key].id.rfind("c", 0) == 0)
                return fixed;
            return std::min(1.0, fixed * double(float(held[key].v) / faceKey));
        };
        switch (set.groove)
        {
        case GrooveKind::held:
            if (isPlaying && pos == 0)
                for (int m : slice(src, size_t(cap)))
                    hit("p" + std::to_string(m), m, 48 * tk - 0.08);
            break;
        case GrooveKind::stabs:
            if (pos % 3 == 0 && (pos / 3 == 3 || pos / 3 == 6 || pos / 3 == 9 || pos / 3 == 12 || pos / 3 == 14))
            {
                // by hand what is held; Play's chord without its bass, an octave up; as many as the notes at once
                slice(src, hand ? src.size() : 4);
                if (!hand)
                    for (auto &m : notes)
                        m += 12;
                if (notes.size() > size_t(cap))
                    notes.resize(size_t(cap));
                for (size_t i = 0; i < notes.size(); ++i)
                    hit("p" + std::to_string(notes[i]), notes[i], 0.2 * scale, byHand(0.75, i));
            }
            break;
        case GrooveKind::pulse:
            if (pos % 6 == 0)
            {
                slice(src, size_t(hand ? cap : std::min(4, cap)));
                for (size_t i = 0; i < notes.size(); ++i)
                    hit("p" + std::to_string(notes[i]), notes[i], 0.18 * scale, byHand(0.75, i));
            }
            break;
        case GrooveKind::arp:
            if (fires(at))
            {
                const int m = arpNext(hand ? src : slice(src, 4));
                hit("a" + std::to_string(at), m, arpStep() * 0.9, byHand(0.8, keyOf(m)));
            }
            break;
        case GrooveKind::one:
            if (isPlaying && mod(at, 48 * 4) == 0)
                hit("p-one", 69 + 12 * (set.up + shift), 6.6 * scale, 1);
            break;
        }
    }

    /** would the groove play at tick `at`? */
    bool fires(long long at) const
    {
        const int pos = int(mod(at, 48));
        auto in = [](int x, std::initializer_list<int> l) { return std::find(l.begin(), l.end(), x) != l.end(); };
        switch (set.groove)
        {
        case GrooveKind::stabs: return pos % 3 == 0 && in(pos / 3, {3, 6, 9, 12, 14});
        case GrooveKind::pulse: return pos % 6 == 0;
        case GrooveKind::arp:
            if (set.rhythm == ArpRhythm::straight)
                return mod(at, set.rateTicks) == 0;
            if (pos % 3 != 0)
                return false;
            // rhythms on the sixteenths of a bar, counted from 0: primes are sixteenths 2, 3, 5, 7, 11 and 13 counted from 1
            if (set.rhythm == ArpRhythm::primes)
                return in(pos / 3, {1, 2, 4, 6, 10, 12});
            if (set.rhythm == ArpRhythm::r332)
                return in(pos / 3, {0, 3, 6, 8, 11, 14});
            return in(pos / 3, {0, 2, 3, 4, 6, 7, 8, 10, 11, 12, 14, 15});
        default: return pos == 0;
        }
    }
    double arpStep() const { return (set.rhythm != ArpRhythm::straight ? 3 : set.rateTicks) * tick(); }

    /** the arp's notes in the order asked for: from the chord's notes, sorted, over the octaves */
    std::vector<int> arpSeq(const std::vector<int> &from) const
    {
        std::vector<int> out, sortedOut, baseOut;
        arpSeqInto(from, out, sortedOut, baseOut);
        return out;
    }
    /** the same into `out`, with two lists to work in: no memory taken while they have room */
    void arpSeqInto(const std::vector<int> &from, std::vector<int> &out, std::vector<int> &sortedIn, std::vector<int> &baseIn) const
    {
        sortedIn.assign(from.begin(), from.end());
        std::sort(sortedIn.begin(), sortedIn.end());
        sortedIn.erase(std::unique(sortedIn.begin(), sortedIn.end()), sortedIn.end());
        baseIn.clear();
        for (int o = 0; o < set.octaves; ++o)
            for (int m : sortedIn)
                baseIn.push_back(m + 12 * o);
        const auto &b = baseIn;
        const int count = int(b.size());
        out.clear();
        if (count < 2)
        {
            out.assign(b.begin(), b.end());
            return;
        }
        switch (set.order)
        {
        case ArpOrder::down: out.assign(b.rbegin(), b.rend()); return;
        case ArpOrder::updown:
            out.assign(b.begin(), b.end());
            for (int i = count - 2; i >= 1; --i)
                out.push_back(b[size_t(i)]);
            return;
        case ArpOrder::converge:
            for (int i = 0, j = count - 1; i <= j; ++i, --j)
            {
                out.push_back(b[size_t(i)]);
                if (i != j)
                    out.push_back(b[size_t(j)]);
            }
            return;
        case ArpOrder::diverge:
        {
            const int m = (count - 1) / 2;
            out.push_back(b[size_t(m)]);
            for (int d = 1; int(out.size()) < count; ++d)
            {
                if (m + d < count)
                    out.push_back(b[size_t(m + d)]);
                if (m - d >= 0)
                    out.push_back(b[size_t(m - d)]);
            }
            return;
        }
        case ArpOrder::pedal:
            for (int i = 0; i < count - 1; ++i)
            {
                out.push_back(b[size_t(count - 1)]);
                out.push_back(b[size_t(i)]);
            }
            return;
        default: out.assign(b.begin(), b.end()); return;
        }
    }

  private:
    struct Held
    {
        std::string id;
        int midi;
        double v;
        bool latched; // pressed while Hold was on: only pressing it again (or everything off) lets it go
    };
    bool isLatched(const std::string &id) const
    {
        return std::any_of(held.begin(), held.end(), [&](const Held &h) { return h.id == id && h.latched; });
    }
    /** what tick `k` plays from, into `src`: the keys held, in order, or Play's chord for that bar */
    void source(long long k, bool hand)
    {
        if (hand)
        {
            src.clear();
            for (auto &h : held)
                src.push_back(h.midi);
        }
        else
            chordInto(progression[size_t(mod((k - mod(k, 48)) / 48, (long long)progression.size()))], src);
    }
    /** the held key an arp note comes from: that very note, else the nearest of its name below it (the arp adds
        octaves); the first pressed of two alike; none (held.size()) if there is none */
    size_t keyOf(int m) const
    {
        size_t best = held.size();
        for (size_t i = 0; i < held.size(); ++i)
        {
            const int k = held[i].midi;
            if (k == m)
                return i;
            if (k < m && (m - k) % 12 == 0 && (best == held.size() || k > held[best].midi))
                best = i;
        }
        return best;
    }
    void send(Event::Kind kind, const std::string &id, double f, double v, double at)
    {
        if (!post)
            return;
        Event e;
        e.kind = kind;
        e.id = id;
        e.f = f;
        e.v = v;
        e.at = at;
        post(e);
    }
    void startClock(long long from, double now)
    {
        if (clock)
            return;
        clock = true;
        n = from;
        arpI = 0;
        next = now + 0.03;
    }
    int arpNext(const std::vector<int> &from)
    {
        arpSeqInto(from, seq, sorted, base);
        if (seq.empty())
            return 69;
        if (set.order == ArpOrder::random)
        {
            rnd = rnd * 1664525u + 1013904223u;
            size_t j = size_t(std::floor(rnd / 4294967296.0 * double(seq.size())));
            if (seq.size() > 1 && seq[j] == arpLast)
                j = (j + 1) % seq.size();
            arpLast = seq[j];
            return seq[j];
        }
        return seq[size_t(arpI++ % (long long)seq.size())];
    }

    std::vector<Held> held; // in the order they were pressed, as the web version's Map
    std::vector<int> src, notes, seq, sorted, base; // a step's lists (see the constructor)
    bool play = false, clock = false, starting = false;
    long long n = 0, arpI = 0;
    int arpLast = -1;
    double next = 0;
    std::uint32_t rnd = 7;
};

} // namespace riemann
