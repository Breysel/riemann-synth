// The sound's own checks, without a host or a sound card: the zeros, the partials, the convolution against the
// slow sum it stands for, the grooves, and the instrument's clock. Plain C++, no test framework.
#include "../dsp/instrument.h"
#include "../dsp/presets.h"

#include <cstdio>
#include <fstream>
#include <iostream>
#include <random>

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
        std::vector<float> h(3000, 0.f), x(6000), want(6000, 0.f), got(6000);
        for (size_t i = 600; i < h.size(); ++i)
            h[i] = u(rng) * std::exp(-float(i) / 800);
        for (auto &v : x)
            v = u(rng);
        for (size_t n = 0; n < x.size(); ++n)
        {
            double sum = 0;
            for (size_t m = 600; m < h.size() && m <= n; ++m)
                sum += double(x[n - m]) * h[m];
            want[n] = float(sum);
        }
        Convolver c(h);
        // in pieces of odd sizes, as a host may ask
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
        CHECK("the fast convolution is the slow sum, with nothing arriving late", worst < 2e-4f);
    }

    // ---------- the prime echo ----------
    {
        const double sr = 48000, S16 = 60.0 / 124 / 4;
        const Impulse e = echoSound(2, S16, sr);
        auto level = [&](const std::vector<float> &d, double n) { const double at = 2 * S16 / std::log(2.0) * std::log(n) * sr; const size_t i = size_t(at); return d[i] + d[i + 1]; };
        CHECK("the repeat of 2 lands an eighth after the note, in the middle", std::abs(level(e.left, 2) - std::log(2.0) / 4) < 1e-6 && std::abs(level(e.right, 2) - std::log(2.0) / 4) < 1e-6);
        CHECK("5 answers left, 3 and 7 answer right", level(e.left, 5) > 0.3 && level(e.right, 5) == 0 && level(e.right, 3) > 0.3 && level(e.left, 3) == 0 && level(e.right, 7) > 0.2 && level(e.left, 7) == 0);
        CHECK("6 is no prime power: no repeat", level(e.left, 6) == 0 && level(e.right, 6) == 0);
        CHECK("both responses start with the silence the convolution cuts", Convolver::lead(e.left) >= Convolver::B && Convolver::lead(hallSound(2.3, 44100).left) >= Convolver::B);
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

    std::cout << (failures ? "\nFAILED: " + std::to_string(failures) : std::string("\nAll passed.")) << "\n";
    return failures ? 1 : 0;
}
