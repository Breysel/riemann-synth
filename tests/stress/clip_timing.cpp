// A MIDI clip's chords against the grooves (audit 2026-11-30, first tester): the plugin's sound code (dsp/, unchanged)
// driven the way a DAW drives it. A clip's note-ons sit exactly on the bar line and arrive at their own sample inside
// the host's block; the block is cut at each MIDI event the way plugin/src/Processor.cpp processBlock cuts it.
//
// What a player expects: on the bar line where a new chord starts, the arp starts that chord (its first step) and the
// pulse plays that chord. Every bar line is checked: right, the previous chord's note, or nothing.
//
//   cmake -S tests/stress -B build-stress -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build-stress --target clip-timing
//   build-stress/clip-timing            (exit 1 while a bar line plays the wrong chord or nothing)
//
// In tests/stress/CMakeLists.txt:
//   add_executable(clip-timing clip_timing.cpp)
//   target_link_libraries(clip-timing PRIVATE riemann-dsp)
//   target_compile_definitions(clip-timing PRIVATE ZEROS_FILE="${CMAKE_CURRENT_SOURCE_DIR}/../../zeta/zeros.f32")
//
// Why it goes wrong today: dsp/instrument.h makes its sound in blocks of 128 and works out a block's groove ticks when
// the block starts (Instrument::block, Player::host). A note-on that arrives inside an already-made block is too late
// for a tick in the rest of that block, so the tick plays what was held before (legato clip) or nothing (a clip whose
// notes end before the bar line). Only when the bar line falls exactly on a block of 128 is it right: at 120 bpm and
// 48 kHz with host blocks of 512 every bar line does, so a test at those numbers passes.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

#ifdef CLIP_TIMING_CE // one translation unit, the zeros inline: for an online compiler without files
#include "zeros_b64.h"
#define PI PI_SYNTH
#include "dsp/synth.cpp"
#undef PI
#define PI PI_ROOM
#include "dsp/room.cpp"
#undef PI
#endif
#include "dsp/instrument.h"
#include "dsp/presets.h"

using namespace riemann;

namespace
{
#ifdef CLIP_TIMING_CE
std::vector<unsigned char> loadZeroBytes()
{
    auto val = [](char c) -> int { if (c >= 'A' && c <= 'Z') return c - 'A'; if (c >= 'a' && c <= 'z') return c - 'a' + 26; if (c >= '0' && c <= '9') return c - '0' + 52; if (c == '+') return 62; if (c == '/') return 63; return -1; };
    std::vector<unsigned char> out;
    int buf = 0, bits = 0;
    for (const char *s = ZEROS_B64; *s; ++s)
        if (const int v = val(*s); v >= 0)
        {
            buf = (buf << 6) | v;
            bits += 6;
            if (bits >= 8)
            {
                bits -= 8;
                out.push_back((unsigned char)((buf >> bits) & 0xff));
            }
        }
    return out;
}
#else
std::vector<unsigned char> loadZeroBytes()
{
    std::ifstream f(ZEROS_FILE, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}
#endif

int presetIndex(const char *id)
{
    for (size_t i = 0; i < presets().size(); ++i)
        if (std::string(presets()[i].id) == id)
            return int(i);
    return -1;
}

struct Ev
{
    long long at; // played sample, from the transport's start
    int on;       // 0 off, 1 on: at the same sample the offs come first, as hosts send them
    int midi;
};
struct Rec
{
    int midi;
    double at; // seconds on the sound's clock
};

struct Config
{
    const char *preset;
    double sr, bpm;
    int block;
    long long preroll; // samples the host ran, transport stopped, before play (whole blocks: play starts on a block)
    int bars;
    int gapTicks;      // the clip's notes end this many ticks (48 a bar) before the bar line; 0 = legato
    int loopBars;      // 0: no loop; else the song loops over its first loopBars bars
    bool split;        // the host cuts its block at the loop point (else one block runs over it)
};

struct Result
{
    int barLines = 0, right = 0, previous = 0, missing = 0, other = 0, notes = 0;
    std::string firstBars;
};

const char *NAMES[] = {"C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B"};
std::string name(int m) { return std::string(NAMES[m % 12]) + std::to_string(m / 12 - 1); }

Result run(const zeta::Zeros &zeros, const Config &c)
{
    const Patch patch = presets()[size_t(presetIndex(c.preset))].patch;
    Instrument inst(zeros, c.sr);
    inst.patch = patch;
    inst.synth.settings = patch.sound;
    inst.synth.reset();
    inst.dry = true; // the room changes no timing; without it the run is faster
    std::vector<Rec> recs;
    inst.player.shown = [&](const Hit &h) { recs.push_back({h.midi, h.at}); };

    // the clip: one four-note chord a bar, Fm7, Dbmaj7, Abmaj7, Ebmaj7 (the face's first progression)
    const int steps[] = {1, 6, 3, 7};
    auto chordOf = [&](int bar) { const auto &n = chordNotes(steps[((bar % 4) + 4) % 4]); return std::vector<int>{n[0], n[1], n[2], n[3]}; };
    const double spq = c.sr * 60.0 / c.bpm, barS = 4 * spq, tickS = spq / 12;
    const long long loopLen = c.loopBars ? (long long)std::llround(c.loopBars * barS) : 0;
    const int songBars = c.loopBars ? c.loopBars : c.bars;
    std::vector<Ev> song;
    for (int b = 0; b < songBars; ++b)
    {
        const long long s = (long long)std::llround(b * barS), e = (long long)std::llround((b + 1) * barS - c.gapTicks * tickS);
        for (int m : chordOf(b))
        {
            song.push_back({s, 1, m});
            song.push_back({e, 0, m});
        }
    }
    const long long total = (long long)std::llround(c.bars * barS);
    std::vector<Ev> ev;
    if (!loopLen)
        ev = song;
    else
        for (long long pass = 0; pass * loopLen < total; ++pass)
            for (auto e : song)
                ev.push_back({e.at + pass * loopLen, e.on, e.midi});
    std::sort(ev.begin(), ev.end(), [](const Ev &a, const Ev &b) { return a.at != b.at ? a.at < b.at : a.on < b.on; });

    std::vector<float> L(size_t(c.block) + 8), R(size_t(c.block) + 8);
    size_t next = 0;
    long long abs = 0; // samples since prepareToPlay
    auto songPos = [&](long long played) { return loopLen ? played % loopLen : played; };
    auto processBlock = [&](int n) {
        // as Processor::processBlock: the host's position at the block's start, then the block cut at each MIDI event
        Transport t;
        t.tempo = c.bpm;
        if (abs >= c.preroll)
        {
            t.playing = true;
            t.quarters = double(songPos(abs - c.preroll)) / spq;
        }
        inst.at(t);
        int at = 0;
        while (next < ev.size() && ev[next].at + c.preroll < abs + n)
        {
            const int when = int(ev[next].at + c.preroll - abs);
            if (when > at)
            {
                inst.process(L.data() + at, R.data() + at, when - at);
                at = when;
            }
            const std::string id = "m" + std::to_string(ev[next].midi); // Processor::midi's ids
            if (ev[next].on)
                inst.noteOn(id, ev[next].midi, 0.8);
            else
                inst.noteOff(id);
            ++next;
        }
        if (at < n)
            inst.process(L.data() + at, R.data() + at, n - at);
        abs += n;
    };
    while (abs < c.preroll + total)
    {
        int n = c.block;
        if (c.split && loopLen && abs >= c.preroll)
        {
            const long long toWrap = loopLen - (abs - c.preroll) % loopLen;
            if (toWrap < n)
                n = int(toWrap);
        }
        processBlock(n);
    }

    Result r;
    const auto &g = patch.groove;
    Player probe;
    probe.set = g;
    std::map<long long, std::vector<int>> byTick; // played tick -> notes that started there
    for (auto &x : recs)
    {
        byTick[(long long)std::llround((x.at * c.sr - c.preroll) / tickS)].push_back(x.midi);
        ++r.notes;
    }
    const long long ticks = (long long)std::llround(total / tickS);
    for (long long k = 0; k < ticks; k += 48)
    {
        if (!probe.fires(k))
            continue;
        const long long songTick = loopLen ? (long long)std::llround(double(songPos((long long)std::llround(k * tickS))) / tickS) : k;
        const int bar = int(songTick / 48);
        ++r.barLines;
        const auto now = chordOf(bar), before = chordOf(loopLen && bar == 0 ? songBars - 1 : bar - 1);
        auto it = byTick.find(k);
        if (it == byTick.end() || it->second.empty())
            ++r.missing;
        else
        {
            std::vector<int> got = it->second;
            std::sort(got.begin(), got.end());
            if (g.groove == GrooveKind::arp)
            {
                const auto old = probe.arpSeq(before);
                if (got[0] == probe.arpSeq(now)[0])
                    ++r.right;
                else if (k > 0 && std::find(old.begin(), old.end(), got[0]) != old.end())
                    ++r.previous;
                else
                    ++r.other;
            }
            else
            {
                auto want = now, old = before;
                std::sort(want.begin(), want.end());
                std::sort(old.begin(), old.end());
                if (got == want)
                    ++r.right;
                else if (k > 0 && got == old)
                    ++r.previous;
                else
                    ++r.other;
            }
        }
        if (k / 48 < 4)
        {
            r.firstBars += " | bar " + std::to_string(k / 48 + 1) + ":";
            for (long long j = k; j < k + 8; ++j)
                if (auto f = byTick.find(j); f != byTick.end())
                    r.firstBars += " " + name(f->second[0]);
                else if (probe.fires(j))
                    r.firstBars += " --";
        }
    }
    return r;
}
} // namespace

int main(int argc, char **argv)
{
    const size_t from = argc > 1 ? size_t(std::atoi(argv[1])) : 0, to = argc > 2 ? size_t(std::atoi(argv[2])) : 999;
    const auto bytes = loadZeroBytes();
    const zeta::Zeros zeros = zeta::Zeros::fromBytes(bytes.data(), bytes.size());
    if (zeros.zeta.empty())
    {
        std::printf("FAIL  the zero table did not load\n");
        return 1;
    }
    std::vector<Config> configs{
        // a legato clip and one whose notes end an eighth early; an arp in sixteenths (Trance arp) and the Pulse
        {"trance", 48000, 124, 512, 7 * 512, 8, 0, 0, false},
        {"trance", 48000, 124, 512, 7 * 512, 8, 6, 0, false},
        {"trance", 44100, 120, 512, 7 * 512, 8, 0, 0, false},
        {"trance", 48000, 124, 480, 7 * 480, 8, 0, 0, false},
        {"pulse", 48000, 124, 512, 7 * 512, 8, 0, 0, false},
        {"pulse", 48000, 124, 512, 7 * 512, 8, 6, 0, false},
        {"pcascade", 48000, 124, 512, 7 * 512, 8, 0, 0, false}, // the preset a new instance opens with
        // a two-bar loop, the host's block running over the loop point, and cut at it
        {"trance", 48000, 124, 512, 7 * 512, 8, 0, 2, false},
        {"trance", 48000, 124, 512, 7 * 512, 8, 0, 2, true},
        // 120 bpm at 48 kHz in blocks of 512: every bar line falls on a block of 128 (passes today)
        {"trance", 48000, 120, 512, 7 * 512, 8, 0, 0, false},
    };
    int failures = 0;
    for (size_t i = from; i < configs.size() && i < to; ++i)
    {
        const auto &c = configs[i];
        const Result r = run(zeros, c);
        const bool ok = r.right == r.barLines;
        failures += ok ? 0 : 1;
        std::printf("%s  %-8s %5.1f kHz %3.0f bpm, blocks of %3d, %s%s: %d bar lines, %d right, %d previous chord, %d nothing, %d other (%d notes)\n", ok ? "ok  " : "FAIL", c.preset, c.sr / 1000, c.bpm, c.block,
                    c.gapTicks ? "notes end an eighth early" : "legato", c.loopBars ? (c.split ? ", 2-bar loop, block cut at the loop" : ", 2-bar loop, block over the loop") : "", r.barLines, r.right, r.previous, r.missing, r.other, r.notes);
        std::printf("      first notes:%s\n", r.firstBars.c_str());
    }
    return failures ? 1 : 0;
}
