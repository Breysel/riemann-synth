// The sound's own checks, without a host or a sound card: the zeros, the partials, the convolution against the
// slow sum it stands for, the grooves, and the instrument's clock. Plain C++, no test framework.
#include "../dsp/instrument.h"
#include "../dsp/presets.h"

#include <cstdio>
#include <fstream>
#include <iostream>
#include <random>
#include <tuple>

using namespace riemann;

static int failures = 0;
#define CHECK(what, ok)                                                                                                \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(ok))                                                                                                     \
        {                                                                                                              \
            ++failures;                                                                                                \
            std::cout << "FAIL  " << what << "\n";                                                                     \
        }                                                                                                              \
        else                                                                                                           \
            std::cout << "ok    " << what << "\n";                                                                     \
    } while (0)

static zeta::Zeros loadZeros()
{
    std::ifstream f(ZEROS_FILE, std::ios::binary);
    std::vector<char> b{std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
    return zeta::Zeros::fromBytes(b.data(), b.size());
}

int main()
{
    const zeta::Zeros zeros = loadZeros();

    // ---------- the zeros ----------
    CHECK("5,708 zeros of zeta and 7,052 of the L-function", zeros.zeta.size() == 5708 && zeros.l4.size() == 7052);
    CHECK("zeta's first zero is 14.1347", std::abs(zeros.zeta[0] - 14.134725) < 1e-4);
    CHECK("the L-function's first zero is 6.0209", std::abs(zeros.l4[0] - 6.020949) < 1e-4);
    bool rising = true;
    for (size_t i = 1; i < zeros.zeta.size(); ++i)
        rising = rising && zeros.zeta[i] > zeros.zeta[i - 1];
    for (size_t i = 1; i < zeros.l4.size(); ++i)
        rising = rising && zeros.l4[i] > zeros.l4[i - 1];
    CHECK("both lists rise", rising);
    // how many zeros lie below T: the Riemann-von Mangoldt count
    {
        const double T = 5000, pi = 3.141592653589793;
        const double want = T / (2 * pi) * std::log(T / (2 * pi)) - T / (2 * pi) + 7.0 / 8;
        const double have = zeta::place(zeros.zeta, T) + 1;
        CHECK("the count of zeros below 5,000 is Riemann's formula's (within 2)", std::abs(want - have) < 2);
    }

    // ---------- partials ----------
    {
        const auto note = zeta::partials(zeros, 1009, 16);
        double power = 0, lowest = 9, highest = 0;
        for (auto &p : note.middle)
        {
            power += p.weight * p.weight;
            lowest = std::min(lowest, p.ratio);
            highest = std::max(highest, p.ratio);
        }
        CHECK("a note at height 1,009 has about 25 partials around the note itself", note.middle.size() >= 20 && note.middle.size() <= 30 && lowest < 1 && highest > 1);
        CHECK("its partials have unit power", std::abs(power - 1) < 1e-9);
        CHECK("sixteen zeros at height 1,009 span about 32 cents", note.spreadCents > 25 && note.spreadCents < 40);
        CHECK("the sides have partials of their own", note.sides.size() >= 20);
        const auto low = zeta::partials(zeros, 30, 16), high = zeta::partials(zeros, 3000, 16);
        CHECK("low on the line the same zeros spread far wider than high on it", low.spreadCents > 20 * high.spreadCents);
        // the bottom of the line: the note, and a few uneven partials, not two dozen
        const auto bottom = zeta::partials(zeros, 14.134725, 16);
        int strong = 0;
        for (auto &p : bottom.middle)
            if (p.weight > 0.1)
                ++strong;
        CHECK("at the bottom of the line a note is its first zero and a few quieter partials (1.49, 1.77 ...)", bottom.middle.size() > 8 && bottom.middle[0].weight > 0.8 && std::abs(bottom.middle[1].ratio - 1.4877) < 1e-3 && bottom.middle[1].weight > 0.2 && bottom.middle[1].weight < 0.5 && strong >= 3 && strong <= 6);
        const auto cluster = zeta::partials(zeros, 100, 16);
        double near = 0, all = 0;
        for (auto &p : cluster.middle)
        {
            all += p.weight * p.weight;
            if (std::abs(1200 * std::log2(p.ratio)) < 60)
                near += p.weight * p.weight;
        }
        CHECK("at height 100 nearly all of a note sits within 60 cents of it", near / all > 0.85);
        const auto bass = zeta::partials(zeros, 1009, 16, 55);
        double side = 0;
        for (auto &p : bass.sides)
            side += p.weight * p.weight;
        CHECK("under 160 Hz the sides are nearly gone", side < 0.05);
    }

    // ---------- the convolution, against the sum it stands for ----------
    {
        std::mt19937 rng(1);
        std::uniform_real_distribution<float> u(-1, 1);
        // a response that starts with 4,200 silent samples, longer than the largest partition
        const size_t silent = 4200;
        std::vector<float> h(silent + 3000, 0.f), x(20000), want(20000, 0.f);
        for (size_t i = silent; i < h.size(); ++i)
            h[i] = u(rng) * std::exp(-float(i - silent) / 800);
        for (auto &v : x)
            v = u(rng);
        for (size_t n = 0; n < x.size(); ++n)
        {
            double sum = 0;
            for (size_t m = silent; m < h.size() && m <= n; ++m)
                sum += double(x[n - m]) * h[m];
            want[n] = float(sum);
        }
        auto run = [&](Convolver &c) {
            // in pieces of odd sizes, as a host may ask
            std::vector<float> got(x.size());
            size_t at = 0;
            const int sizes[] = {1, 127, 128, 500, 64, 333, 1000};
            for (int i = 0; at < x.size(); ++i)
            {
                const size_t n = std::min(x.size() - at, size_t(sizes[i % 7]));
                c.process(&x[at], &got[at], int(n));
                at += n;
            }
            float worst = 0;
            for (size_t n = 0; n < x.size(); ++n)
                worst = std::max(worst, std::abs(want[n] - got[n]));
            return worst;
        };
        for (int b : {512, 1024, 2048, 4096})
        {
            Convolver c(h, b);
            const float worst = run(c);
            CHECK("in partitions of " + std::to_string(b) + " the fast convolution is the slow sum, with nothing arriving late", c.partition() == b && c.late() == 0 && worst < 2e-4f);
        }
        // a new response taking over what an old one has heard, in the middle of a partition: from the next partition on
        // it answers as if it had listened from the start (the echo's repeats carry on through a tempo change)
        {
            std::vector<float> h2(silent + 2500, 0.f);
            for (size_t i = silent; i < h2.size(); ++i)
                h2[i] = u(rng) * std::exp(-float(i - silent) / 600);
            for (int b : {512, 2048})
            {
                Convolver old(h, b), fresh(h2, b), always(h2, b);
                std::vector<float> got(x.size()), want2(x.size());
                const size_t at = 9333; // mid-partition, where both answer already
                old.process(x.data(), got.data(), int(at));
                always.process(x.data(), want2.data(), int(at));
                fresh.takeOver(old);
                for (size_t k = at; k < x.size(); k += 100)
                {
                    const int n = int(std::min<size_t>(100, x.size() - k));
                    fresh.process(&x[k], &got[k], n);
                    always.process(&x[k], &want2[k], n);
                }
                float before = 0, after = 0, top = 0;
                const size_t edge = (at / size_t(b) + 1) * size_t(b);
                for (size_t i = at; i < x.size(); ++i)
                {
                    (i < edge ? before : after) = std::max(i < edge ? before : after, std::abs(got[i] - want2[i]));
                    top = std::max(top, std::abs(want2[i]));
                }
                CHECK("partitions of " + std::to_string(b) + ": a new response takes over what the old one heard, mid-partition, and from the next partition on answers as if it had listened from the start", after == 0.f && before > 1e-3f * top);
            }
        }
        // a silent start shorter than the partition asked for: a smaller one, still on time
        std::vector<float> shorter(h.begin() + 3000, h.end());
        CHECK("a response with 1,200 silent samples asked for 2,048 gets 1,024 and is not late", Convolver(shorter, 2048).partition() == 1024 && Convolver(shorter, 2048).late() == 0);
        std::vector<float> least(h.begin() + 3900, h.end());
        CHECK("with 300 silent samples it gets 512 and comes that much late (only below 44.1 kHz)", Convolver(least, 4096).partition() == 512 && Convolver(least, 4096).late() == 512);
    }

    // ---------- the prime echo ----------
    {
        const double sr = 48000, S16 = 60.0 / 124 / 4;
        const Impulse e = echoSound(2, S16, sr);
        auto level = [&](const std::vector<float> &d, double n) { const double at = 2 * S16 / std::log(2.0) * std::log(n) * sr; const size_t i = size_t(at); return d[i] + d[i + 1]; };
        CHECK("the repeat of 2 lands an eighth after the note, in the middle", std::abs(level(e.left, 2) - std::log(2.0) / 4) < 1e-6 && std::abs(level(e.right, 2) - std::log(2.0) / 4) < 1e-6);
        CHECK("5 answers left, 3 and 7 answer right", level(e.left, 5) > 0.3 && level(e.right, 5) == 0 && level(e.right, 3) > 0.3 && level(e.left, 3) == 0 && level(e.right, 7) > 0.2 && level(e.left, 7) == 0);
        CHECK("6 is no prime power: no repeat", level(e.left, 6) == 0 && level(e.right, 6) == 0);
        CHECK("both responses start with the silence the convolution cuts", Convolver::lead(e.left) >= 512 && Convolver::lead(hallSound(2.3, 44100).left) >= 512);
    }

    // ---------- the room at every rate: a partition of fixed length in time, and nothing late ----------
    {
        const double rates[] = {44100, 48000, 88200, 96000, 176400, 192000, 352800, 384000};
        const int parts[] = {512, 512, 1024, 1024, 2048, 2048, 4096, 4096};
        bool right = true, fits = true;
        std::string tight;
        int tightest = 1 << 30;
        for (int i = 0; i < 8; ++i)
        {
            const double sr = rates[i];
            const int b = partitionFor(sr);
            right = right && b == parts[i];
            auto take = [&](const Impulse &r, const std::string &what) {
                const int lead = std::min(Convolver::lead(r.left), Convolver::lead(r.right));
                fits = fits && Convolver::fit(r.left, b) == b && Convolver::fit(r.right, b) == b && lead >= b;
                if (lead - b < tightest)
                {
                    tightest = lead - b;
                    tight = what + " at " + std::to_string(int(sr)) + " Hz: " + std::to_string(lead) + " silent samples, partition " + std::to_string(b);
                }
            };
            take(hallSound(hallSeconds(0), sr), "the smallest hall");
            for (int et = 1; et <= 4; ++et)
                for (double bpm : {20.0, 60.0, 124.0, 300.0, 600.0, 998.99, 999.0})
                    take(echoSound(et, 60.0 / bpm / 4, sr), "the echo at " + std::to_string(et) + "/16 and " + std::to_string(bpm).substr(0, 6) + " bpm");
        }
        CHECK("the partition is 512 samples up to 50 kHz, 1,024 up to 100, 2,048 up to 200, 4,096 above", right);
        CHECK("from 44.1 to 384 kHz, every echo time from 20 to 999 bpm and the smallest hall start with more silence than their partition (tightest: " + tight + ")", fits);

        // an impulse through the room: its answer starts exactly where its response does, and the echo's repeats land
        // at the same moments at every rate
        auto answer = [&](double sr, bool hall, double et, double bpm, double seconds) {
            Room room(sr);
            room.reverb = hall ? 1 : 0;
            room.echo = hall ? 0 : 1;
            if (hall)
                room.setHall(hallSeconds(0));
            else
                room.setEcho(et, 60.0 / bpm / 4);
            std::vector<float> l(size_t(seconds * sr) + 128, 0.f), r(l.size(), 0.f);
            l[0] = r[0] = 0.5f;
            for (size_t at = 0; at + 128 <= l.size(); at += 128)
                room.process(&l[at], &r[at], 128, false);
            l[0] = r[0] = 0;
            return std::make_pair(l, r);
        };
        bool onTime = true;
        for (double sr : {44100.0, 48000.0, 96000.0, 192000.0, 384000.0})
        {
            const Impulse e = echoSound(1, 60.0 / 999 / 4, sr), h = hallSound(hallSeconds(0), sr);
            const auto [el, er] = answer(sr, false, 1, 999, 0.05);
            const auto [hl, hr] = answer(sr, true, 0, 0, 0.05);
            float top = 0, off = 0, hallTop = 0, hallOff = 0;
            for (size_t i = 1; i < size_t(0.045 * sr); ++i)
            {
                top = std::max(top, std::abs(e.left[i]));
                off = std::max({off, std::abs(el[i] - 0.5f * 1.3f * e.left[i]), std::abs(er[i] - 0.5f * 1.3f * e.right[i])});
                hallTop = std::max(hallTop, std::abs(h.left[i]));
                hallOff = std::max({hallOff, std::abs(hl[i] - 0.5f * 2.5f * h.left[i]), std::abs(hr[i] - 0.5f * 2.5f * h.right[i])});
            }
            onTime = onTime && off < 1e-4f * top && hallOff < 1e-3f * 2.5f * 0.5f * hallTop;
        }
        CHECK("an impulse through the room: the echo at 1/16 and 999 bpm and the smallest hall answer exactly on time at 44.1 to 384 kHz", onTime);

        // the first 25 prime powers' repeats, at 124 bpm and an eighth: found at each rate, against 48 kHz
        auto repeats = [&](double sr) {
            const auto [l, r] = answer(sr, false, 2, 124, 2.0);
            const double tau = 2 * 60.0 / 124 / 4 / std::log(2.0);
            std::vector<double> at;
            for (int q : {2, 3, 4, 5, 7, 8, 9, 11, 13, 16, 17, 19, 23, 25, 27, 29, 31, 32, 37, 41, 43, 47, 49, 53, 59})
            {
                const double t = tau * std::log(double(q));
                size_t best = 0;
                float most = 0;
                for (size_t i = size_t((t - 0.003) * sr); i < size_t((t + 0.003) * sr); ++i)
                    if (std::abs(l[i]) + std::abs(r[i]) > most)
                    {
                        most = std::abs(l[i]) + std::abs(r[i]);
                        best = i;
                    }
                at.push_back(double(best) / sr);
            }
            return at;
        };
        const auto at48 = repeats(48000);
        double apart = 0;
        for (double sr : {44100.0, 88200.0, 96000.0, 176400.0, 192000.0})
        {
            const auto at = repeats(sr);
            for (size_t i = 0; i < at.size(); ++i)
                apart = std::max(apart, std::abs(at[i] - at48[i]));
        }
        CHECK("the echo's first 25 repeats land within a millisecond of their moments at 48 kHz, at 44.1 to 192 kHz (" + std::to_string(apart * 1000).substr(0, 5) + " ms at most)", apart < 0.001);
    }

    // ---------- the grooves ----------
    {
        Player p;
        p.set.groove = GrooveKind::arp;
        const std::vector<int> chord{53, 60, 56, 63};
        auto seq = [&](ArpOrder o, int oct) { p.set.order = o; p.set.octaves = oct; return p.arpSeq(chord); };
        CHECK("arp up", seq(ArpOrder::up, 1) == std::vector<int>({53, 56, 60, 63}));
        CHECK("arp down", seq(ArpOrder::down, 1) == std::vector<int>({63, 60, 56, 53}));
        CHECK("arp up-down", seq(ArpOrder::updown, 1) == std::vector<int>({53, 56, 60, 63, 60, 56}));
        CHECK("arp converge", seq(ArpOrder::converge, 1) == std::vector<int>({53, 63, 56, 60}));
        CHECK("arp diverge", seq(ArpOrder::diverge, 1) == std::vector<int>({56, 60, 53, 63}));
        CHECK("arp pedal", seq(ArpOrder::pedal, 1) == std::vector<int>({63, 53, 63, 56, 63, 60}));
        CHECK("arp over two octaves", seq(ArpOrder::up, 2) == std::vector<int>({53, 56, 60, 63, 65, 68, 72, 75}));
        p.set.rhythm = ArpRhythm::primes;
        std::vector<int> on;
        for (int n = 0; n < 48; ++n)
            if (p.fires(n))
                on.push_back(n / 3 + 1);
        CHECK("the primes rhythm steps on sixteenths 2, 3, 5, 7, 11 and 13", on == std::vector<int>({2, 3, 5, 7, 11, 13}));
        p.set.rhythm = ArpRhythm::straight;
        p.set.rateTicks = 4;
        CHECK("a count-in below zero keeps the grid", p.fires(-4) && !p.fires(-3) && p.fires(-48));
    }
    {
        // Played by hand, a groove follows how hard each key was hit: its own loudness (0.75, the arp 0.8) times the
        // key's velocity against a key on the face's (0.8), at most 1. Two bars of the host's song, every note started.
        struct Note
        {
            int midi;
            double loudness;
        };
        auto played = [](GrooveKind g, const std::vector<std::tuple<std::string, int, double>> &keys) {
            Player p;
            p.set.groove = g;
            p.set.octaves = 2;
            std::vector<Note> out;
            p.shown = [&](const Hit &h) { out.push_back({h.midi, h.loudness}); };
            for (auto &[id, midi, v] : keys)
                p.on(id, midi, v, 0);
            if (keys.empty())
                p.start(0);
            p.host(0, 8, 0, 0);
            return out;
        };
        const std::vector<int> chord{53, 56, 60, 63};
        auto at = [&](double v) {
            std::vector<std::tuple<std::string, int, double>> keys;
            for (int m : chord)
                keys.push_back({"m" + std::to_string(m), m, v});
            return keys;
        };
        const GrooveKind kinds[] = {GrooveKind::arp, GrooveKind::stabs, GrooveKind::pulse};
        auto own = [](GrooveKind g) { return g == GrooveKind::arp ? 0.8 : 0.75; };
        bool face = true, faceFloat = true, half = true, top = true, play = true, buttons = true;
        for (GrooveKind g : kinds)
        {
            const auto full = played(g, at(0.8)), asFloat = played(g, at(double(0.8f))), halved = played(g, at(0.4)), hard = played(g, at(1.0));
            face = face && full.size() > 4;
            for (auto &n : full)
                face = face && n.loudness == own(g); // the same value as before the change, to the bit
            for (auto &n : asFloat)
                faceFloat = faceFloat && n.loudness == own(g);
            half = half && halved.size() == full.size();
            for (size_t i = 0; half && i < full.size(); ++i)
                half = halved[i].midi == full[i].midi && halved[i].loudness == full[i].loudness / 2;
            for (auto &n : hard)
                top = top && n.loudness <= 1.0 && n.loudness >= own(g);
            for (auto &n : played(g, {}))
                play = play && n.loudness == own(g);
            std::vector<std::tuple<std::string, int, double>> button;
            for (int m : chord)
                button.push_back({"c1:" + std::to_string(m), m, 0.75}); // what a chord button on the face sends
            for (auto &n : played(g, button))
                buttons = buttons && n.loudness == own(g);
        }
        CHECK("by hand at a face key's velocity, arp, stabs and pulse are as loud as before (0.8, 0.75, 0.75)", face);
        CHECK("and so at the same velocity as a float, as the face and MIDI hand it over", faceFloat);
        CHECK("at half that velocity, every note is half as loud", half);
        CHECK("at velocity 127 nothing is louder than 1", top);
        CHECK("Play's own chords keep their loudness", play);
        CHECK("a chord button on the face plays as before", buttons);

        // each note follows its own key: F at the face's velocity, Ab at half, C at a quarter, Eb at full
        const std::vector<std::tuple<std::string, int, double>> mixed{{"m53", 53, 0.8}, {"m56", 56, 0.4}, {"m60", 60, 0.2}, {"m63", 63, 1.0}};
        auto want = [](int midi, double own) { // the key a note comes from: its own, or its name an octave down
            const int key = midi > 63 ? midi - 12 : midi;
            return std::min(1.0, own * (key == 53 ? 1.0 : key == 56 ? 0.5 : key == 60 ? 0.25 : 1.25));
        };
        bool each = true;
        for (GrooveKind g : kinds)
            for (auto &n : played(g, mixed))
                each = each && n.loudness == want(n.midi, own(g));
        CHECK("each note follows its own key, in arp, stabs and pulse, the arp's upper octave its key below", each);

        // the arp's note held twice, an octave apart: a note takes its own key first, else the nearest of its name below
        bool nearest = true;
        int count72 = 0, count84 = 0;
        for (auto &n : played(GrooveKind::arp, {{"m60", 60, 1.0}, {"m72", 72, 0.2}}))
        {
            nearest = nearest && n.loudness == (n.midi == 60 ? 1.0 : 0.2);
            count72 += n.midi == 72;
            count84 += n.midi == 84;
        }
        CHECK("the arp's C5 is the C5 key's, not C4's an octave up, and C6 is C5's", nearest && count72 > 0 && count84 > 0);
    }

    // ---------- the instrument ----------
    Patch pluck;
    for (auto &pr : presets())
        if (std::string(pr.id) == "pluck")
            pluck = pr.patch;
    auto make = [&](double sr) {
        auto inst = std::make_unique<Instrument>(zeros, sr);
        inst->patch = pluck;
        inst->synth.settings = pluck.sound;
        inst->synth.reset();
        inst->room.setHall(hallSeconds(pluck.size));
        inst->room.setEcho(pluck.etime, 60.0 / 124 / 4);
        return inst;
    };
    {
        // Play, two bars, Stop: sound, no overs, then silence
        auto inst = make(48000);
        std::vector<float> l(48000 * 12), r(l.size());
        inst->play();
        inst->process(l.data(), r.data(), 48000 * 4);
        inst->stop();
        inst->process(l.data() + 48000 * 4, r.data() + 48000 * 4, 48000 * 8);
        float peak = 0, tail = 0;
        bool finite = true;
        for (size_t i = 0; i < l.size(); ++i)
        {
            finite = finite && std::isfinite(l[i]) && std::isfinite(r[i]);
            peak = std::max({peak, std::abs(l[i]), std::abs(r[i])});
            if (i > 48000 * 11.5)
                tail = std::max({tail, std::abs(l[i]), std::abs(r[i])});
        }
        CHECK("Play makes sound, never over full scale", finite && peak > 0.2f && peak <= 1.0f);
        CHECK("after Stop it rings out to silence", tail < 1e-3f);

        // the same again in pieces of every size: the same samples
        auto again = make(48000);
        std::vector<float> l2(l.size()), r2(l.size());
        again->play();
        size_t at = 0;
        int k = 0;
        bool stopped = false;
        while (at < l.size())
        {
            if (!stopped && at == 48000 * 4)
            {
                again->stop();
                stopped = true;
            }
            const int sizes[] = {1, 31, 128, 129, 512, 2048, 7};
            size_t n = std::min(l.size() - at, size_t(sizes[k++ % 7]));
            if (!stopped)
                n = std::min(n, size_t(48000 * 4) - at);
            again->process(&l2[at], &r2[at], int(n));
            at += n;
        }
        float worst = 0;
        for (size_t i = 0; i < l.size(); ++i)
            worst = std::max({worst, std::abs(l[i] - l2[i]), std::abs(r[i] - r2[i])});
        CHECK("asked for in pieces of any size, the same samples come out", worst == 0.f);
    }
    {
        // in step with a host: the Pulse groove's hits land on the host's eighths, whatever the tempo
        auto inst = make(44100);
        inst->patch.groove.groove = GrooveKind::pulse;
        std::vector<double> starts;
        inst->player.shown = [&](const Hit &h) { starts.push_back(h.at); };
        const double tempo = 97;
        std::vector<float> l(512), r(512);
        double quarters = 3.9; // the host starts just before a bar
        inst->at({true, quarters, tempo});
        inst->noteOn("m60", 60, 0.8);
        for (int b = 0; b < 400; ++b)
        {
            inst->at({true, quarters, tempo});
            inst->process(l.data(), r.data(), 512);
            quarters += 512 * tempo / 60 / 44100;
        }
        bool onGrid = !starts.empty();
        for (double at : starts)
        {
            const double q = 3.9 + at * tempo / 60, eighths = q * 2;
            onGrid = onGrid && std::abs(eighths - std::round(eighths)) < 0.01;
        }
        CHECK("with the host running, a held note's pulses land on the host's eighths", onGrid && starts.size() > 10);
    }
    {
        // every preset plays without a wrong number
        bool fine = true;
        for (auto &pr : presets())
        {
            auto inst = make(48000);
            inst->patch = pr.patch;
            inst->play();
            std::vector<float> l(48000), r(48000);
            inst->process(l.data(), r.data(), 48000);
            float peak = 0;
            for (size_t i = 0; i < l.size(); ++i)
            {
                fine = fine && std::isfinite(l[i]) && std::isfinite(r[i]);
                peak = std::max({peak, std::abs(l[i]), std::abs(r[i])});
            }
            fine = fine && peak > 0.01f && peak <= 1.0f;
        }
        CHECK("all 33 presets play, none over full scale", fine && presets().size() == 33);
    }

    // ---------- the pitch wheel ----------
    {
        // a semitone of `bend` from the note's start is the note a semitone up, also through a jump of Height, where the
        // old voices cross-fade with the new. In the middle alone: the sides lose their bottom by the note, not by the wheel
        auto note = [&](double midi, double bend, bool jump) {
            Synth s(zeros, 48000);
            s.settings.width = 0;
            s.reset();
            s.bend = bend;
            Event e;
            e.f = 440 * std::pow(2.0, (midi - 69) / 12);
            s.post(e);
            std::vector<float> out(Synth::block * 300), r(Synth::block);
            for (int b = 0; b < 300; ++b)
            {
                if (jump && b == 100)
                    s.settings.height = 4000;
                s.render(out.data() + b * Synth::block, r.data());
            }
            return out;
        };
        auto apart = [](const std::vector<float> &a, const std::vector<float> &b) {
            float most = 0;
            for (size_t i = 0; i < a.size(); ++i)
                most = std::max(most, std::abs(a[i] - b[i]));
            return most;
        };
        CHECK("bent two semitones up a note is the note two semitones up, two down the one below", apart(note(69, 2, false), note(71, 0, false)) < 1e-4f && apart(note(69, -2, false), note(67, 0, false)) < 1e-4f && apart(note(69, 0, false), note(71, 0, false)) > 0.05f);
        CHECK("so are the voices that fade while Height jumps", apart(note(69, 2, true), note(71, 0, true)) < 1e-4f);
    }
    {
        // Moved under a held note it glides there and back: a sine near 440 Hz, counted by its crossings of zero, with no
        // jump from sample to sample larger than the higher note's own
        Synth s(zeros, 48000);
        s.settings.width = 0;
        s.settings.shape = 0;
        s.settings.height = 6000;
        s.settings.bright = 16000;
        s.reset();
        Event e;
        e.v = 0.5;
        s.post(e);
        float last = 0;
        double jump = 0, level = 0;
        auto pitch = [&](double seconds) {
            int up = 0, samples = 0;
            float l[Synth::block], r[Synth::block];
            for (; samples < seconds * 48000; samples += Synth::block)
            {
                s.render(l, r);
                for (float x : l)
                {
                    up += last < 0 && x >= 0;
                    jump = std::max(jump, double(std::abs(x - last)));
                    level = std::max(level, double(std::abs(x)));
                    last = x;
                }
            }
            return up * 48000.0 / samples;
        };
        const double rest = pitch(1);
        s.bend = 2;
        pitch(0.3);
        const double up = pitch(1);
        s.bend = -2;
        pitch(0.3);
        const double down = pitch(1);
        s.bend = 0;
        pitch(0.3);
        const double back = pitch(1);
        CHECK("the wheel under a held A4: " << rest << " Hz, up " << up << ", down " << down << ", back " << back, std::abs(rest - 440) < 3 && std::abs(up - 493.88) < 3 && std::abs(down - 392) < 3 && std::abs(back - rest) < 2);
        CHECK("and it glides: from sample to sample at most " << jump << " (a sine at 494 Hz this loud: " << level * 2 * 3.141592653589793 * 493.88 / 48000 << ")", jump < 1.05 * level * 2 * 3.141592653589793 * 493.88 / 48000);
    }
    // ---------- notes that end too early (audit, 23 Dec) ----------
    const auto plain = [&](const char *id) { // a preset without the room
        auto in = std::make_unique<Instrument>(zeros, 48000);
        for (auto &p : presets())
            if (std::string(p.id) == id)
                in->patch = p.patch;
        in->dry = true;
        in->synth.settings = in->patch.sound;
        in->synth.reset();
        return in;
    };
    const auto level = [](Instrument &in, double seconds) {
        float l[Synth::block], r[Synth::block];
        double sum = 0;
        int n = 0;
        for (; n < seconds * 48000; n += Synth::block)
        {
            in.process(l, r, Synth::block);
            for (float x : l)
                sum += double(x) * x;
        }
        return 10 * std::log10(sum / n + 1e-20);
    };
    {
        // a bass note held while the chord above it changes, as many notes at once as the preset has: it is still there
        // when the chords have gone. And with only held notes, one too many still takes the oldest.
        std::string gone;
        int asked = 0;
        for (auto &p : presets())
        {
            if (p.patch.groove.groove != GrooveKind::held || p.patch.sound.decay > 0)
                continue;
            ++asked;
            auto in = plain(p.id);
            const int cap = p.patch.sound.voices <= 16 ? 8 : p.patch.sound.voices <= 32 ? 4 : 2, over = std::min(4, cap - 1);
            const int chords[3][4] = {{60, 63, 67, 70}, {58, 62, 65, 69}, {56, 60, 63, 67}};
            in->noteOn("bass", 36, 0.8);
            level(*in, 1);
            for (int k = 0; k < 6; ++k)
            {
                for (int i = 0; k && i < over; ++i)
                    in->noteOff("m" + std::to_string(chords[(k - 1) % 3][i]));
                for (int i = 0; i < over; ++i)
                    in->noteOn("m" + std::to_string(chords[k % 3][i]), chords[k % 3][i], 0.8);
                level(*in, 1);
            }
            for (int i = 0; i < over; ++i)
                in->noteOff("m" + std::to_string(chords[2][i]));
            level(*in, 6 * p.patch.sound.release);
            if (level(*in, 0.5) < -40)
                gone += std::string(" ") + p.id;
        }
        CHECK("a held bass note stays under changing chords, on all " << asked << " pads" << (gone.empty() ? "" : ": not on") << gone, asked >= 5 && gone.empty());
    }
    {
        // Play on a pad, the tempo up from 120 to 132 a quarter of a second into bar 1: bar 2's chord sounds to its end
        const auto bar2 = [&](double first) {
            auto in = plain("pad");
            Transport t;
            t.playing = t.known = true;
            t.tempo = first;
            in->at(t);
            in->play();
            level(*in, 0.25);
            t.quarters = 0.25 * first / 60;
            t.tempo = 132;
            in->at(t);
            level(*in, (4 - t.quarters) * 60 / 132 + 1.2);
            return level(*in, 0.5);
        };
        const double turned = bar2(120), steady = bar2(132);
        CHECK("the tempo rises in bar 1: bar 2's chord is as loud near its end as at one tempo (" << turned << " and " << steady << " dB)", steady > -40 && std::abs(turned - steady) < 1.5);
    }
    // ---------- Play in a host's loop ----------
    {
        // Every pass begins with bar 1's chord, also where the loop is not a multiple of the four bars the chords take: the
        // tick on the loop's end is its start's. The host cuts its buffer at the loop's end and goes back to its exact start,
        // or carries over the part of a sample it was past it, or lets the buffer run over it. The first two also without
        // saying that they loop.
        const auto wrong = [&](int how, double beats, double bpm, int size, bool says, int &passes) {
            auto in = plain("pad");
            in->patch.sound.voices = 2;
            std::vector<std::pair<double, int>> got;
            in->player.shown = [&](const Hit &h) { got.push_back({h.at, h.midi}); };
            in->play();
            const double per = bpm / 60 / 48000;
            std::vector<double> starts{0};
            std::vector<float> l(size_t(size), 0.f), r(size_t(size), 0.f);
            double q = 0;
            long long at = 0;
            while (starts.size() < 6)
            {
                int n = size;
                if (how < 2)
                    n = std::max(1, std::min(n, int(std::ceil((beats - q) / per - 1e-6))));
                Transport t;
                t.tempo = bpm;
                t.playing = t.known = true;
                t.quarters = q;
                if (says)
                    t.loopTo = beats;
                in->at(t);
                in->process(l.data(), r.data(), n);
                at += n;
                q += n * per;
                if (q >= beats - 1e-9)
                {
                    q = how == 0 ? 0 : q - beats;
                    starts.push_back(double(at) / 48000 - q / per / 48000);
                }
            }
            const auto &want = chordNotes(in->player.progression[0]);
            int bad = 0;
            for (size_t p = 0; p + 1 < starts.size(); ++p)
            {
                int right = 0, any = 0;
                for (auto &[when, m] : got)
                    if (std::abs(when - starts[p]) < 0.02)
                    {
                        ++any;
                        right += int(std::count(want.begin(), want.end(), m));
                    }
                ++passes;
                bad += any != int(want.size()) || right != any;
            }
            return bad;
        };
        int said = 0, saidOf = 0, guessed = 0, guessedOf = 0;
        for (int how : {0, 1, 2})
            for (double beats : {3.0, 4.0, 6.0, 8.0, 12.0, 16.0})
                for (double bpm : {126.0, 133.7})
                    for (int size : {64, 512})
                    {
                        said += wrong(how, beats, bpm, size, true, saidOf);
                        if (how < 2)
                            guessed += wrong(how, beats, bpm, size, false, guessedOf);
                    }
        CHECK("a host that says it loops, 3 beats to 4 bars: each of " << saidOf << " passes begins with bar 1's chord (" << said << " don't)", said == 0);
        CHECK("one that only jumps back: each of " << guessedOf << " passes too (" << guessed << " don't)", guessed == 0);
    }
    // ---------- the chord buttons (what Chord 1 to 4 press: tests/plugin_tests.cpp) ----------
    {
        Player p;
        p.progression = {1, 1, 4, 4, 6, 6, 7, 7};
        CHECK("the buttons of 1 1 4 4 6 6 7 7 are 1, 4, 6 and 7, and there is no fifth", p.button(1) == 1 && p.button(2) == 4 && p.button(3) == 6 && p.button(4) == 7 && p.button(5) == 0);
    }

    std::cout << (failures ? "\nFAILED: " + std::to_string(failures) : std::string("\nAll passed.")) << "\n";
    return failures ? 1 : 0;
}
