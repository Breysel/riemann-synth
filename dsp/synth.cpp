#include "synth.h"

#include <algorithm>
#include <cmath>

namespace riemann
{

namespace
{
constexpr int TAB = 2048, MIPS = 10;
constexpr double PI = 3.141592653589793, TWO_PI = 2 * PI;
constexpr double GLIDE = 4;    // the fastest the window slides along the line, in windows a second; a faster move is a crossfade
constexpr double FADE = 0.08;  // that crossfade, in seconds
// The low range of Height (web/riemann-synth-worklet.js says why): a voice further from the note than the stack
// reaches at height 1,000 fades, turns to sine and dies sooner; a zero that stands alone rings as a quiet partial.
constexpr double REACH = 2.5;                 // cents per zero of the window's half-width
constexpr double PARTIAL = 0.5, BELOW = 0.25; // a lone zero's level as a partial above the note, and below it
inline double ramp(double x, double lo, double hi) { return x <= lo ? 0 : x >= hi ? 1 : (x - lo) / (hi - lo); }
std::vector<float> gaps(const std::vector<float> &g)
{
    std::vector<float> out(g.size());
    for (size_t k = 0; k < g.size(); ++k)
    {
        const double up = k + 1 < g.size() ? 1200 * std::log2(double(g[k + 1]) / g[k]) : 1e9, down = k > 0 ? 1200 * std::log2(double(g[k]) / g[k - 1]) : 1e9;
        out[k] = float(std::min({up, down, 1e4}));
    }
    return out;
}
inline double sign(double x) { return x > 0 ? 1.0 : x < 0 ? -1.0 : 0.0; }
} // namespace

const Synth::Tables &Synth::tables()
{
    static const Tables made = [] {
        // saw[m] holds 2^(9-m) overtones: the table a voice reads is the richest one that fits under half the sample
        // rate. Summed in 32-bit floats, as the web version's typed arrays do.
        std::vector<std::vector<float>> saw;
        for (int m = 0; m < MIPS; ++m)
        {
            std::vector<float> t(TAB + 1, 0.f);
            const int H = 1 << (MIPS - 1 - m);
            for (int h = 1; h <= H; ++h)
            {
                const double a = 2 / PI / h;
                for (int i = 0; i <= TAB; ++i)
                    t[size_t(i)] = float(double(t[size_t(i)]) + a * std::sin((TWO_PI * h * i) / TAB));
            }
            saw.push_back(std::move(t));
        }
        std::vector<float> sine(TAB + 1);
        for (int i = 0; i <= TAB; ++i)
            sine[size_t(i)] = float(double(saw[MIPS - 1][size_t(i)]) * (PI / 2));
        // as the voices read them: the value at j, and the step from it to the value at j + 1
        auto steps = [](const std::vector<float> &t) {
            std::vector<double> out(2 * TAB);
            for (int j = 0; j < TAB; ++j)
            {
                out[size_t(2 * j)] = double(t[size_t(j)]);
                out[size_t(2 * j + 1)] = double(t[size_t(j) + 1]) - t[size_t(j)];
            }
            return out;
        };
        Tables out;
        for (auto &t : saw)
            out.saw.push_back(steps(t));
        out.sine = steps(sine);
        return out;
    }();
    return made;
}

Synth::Synth(const zeta::Zeros &z, double sampleRate) : zeros(z), sr(sampleRate)
{
    gapZ = gaps(zeros.zeta);
    gapL = gaps(zeros.l4);
    // everything playing needs, made now: 32 notes with room for their voices, and room for what is lined up
    for (int i = 0; i < 32; ++i)
        newNote();
    live.reserve(256);
    spare.reserve(256);
    for (auto &n : made)
        spare.push_back(n.get());
    queue.reserve(256);
    due.reserve(256);
    reset();
}

Synth::Note *Synth::newNote()
{
    if (!spare.empty())
    {
        Note *n = spare.back();
        spare.pop_back();
        return n;
    }
    made.push_back(std::make_unique<Note>());
    Note &n = *made.back();
    for (Stack *s : {&n.mid, &n.side, &n.wasMid, &n.wasSide})
        s->reserve(ROOM);
    return &n;
}

void Synth::reset()
{
    for (Note *n : live)
        spare.push_back(n);
    live.clear();
    queue.clear();
    seed = 20261127u;
    logH = std::log(settings.height);
    width = settings.width;
    shape = settings.shape;
    bright = settings.bright;
    bent = bend;
    fadeOn = false;
    blocks = 0;
    voiceCount = 0;
    lp[0] = lp[1] = lp[2] = lp[3] = 0;
}

double Synth::heightNow() const { return std::exp(logH); }

double Synth::rand()
{
    seed = seed * 1664525u + 1013904223u;
    return seed / 4294967296.0;
}

void Synth::post(const Event &e)
{
    // a note that starts again before its end was due (the tempo rose): the end still lined up is the old one's
    if (e.kind == Event::on && e.at >= 0)
        queue.erase(std::remove_if(queue.begin(), queue.end(), [&](const Event &q) { return q.kind == Event::off && q.id == e.id && q.at > e.at; }), queue.end());
    if (e.at < 0 || e.at <= seconds())
        apply(e);
    else
        queue.push_back(e);
}

void Synth::apply(const Event &m)
{
    if (m.kind == Event::on)
    {
        const int cap = settings.voices <= 16 ? 8 : settings.voices <= 32 ? 4 : 2; // the wider the stack, the fewer notes at once
        // the notes not on their way out: one with this id is let go; how many of them sound; the oldest, and the oldest
        // that sounds but is let go
        Note *first = nullptr, *let = nullptr;
        int sounding = 0;
        for (Note *n : live)
            if (!n->gone)
            {
                if (!first)
                    first = n;
                if (n->hasId && n->id == m.id)
                {
                    n->hasId = false;
                    n->held = false;
                }
                if (n->held || n->env > 0.05)
                    ++sounding;
                if (!let && !n->held && n->env > 0.05)
                    let = n;
            }
        // one too many: the oldest that is let go makes room, and only if all are held the oldest of those (a bass note
        // held under changing chords was cut by the second chord, for the tail of the first)
        if (sounding >= cap && first)
        {
            Note *old = let ? let : first;
            old->gone = true;
            old->held = false;
        }
        // And never more than three times that many in all, quiet tails counted: fast notes on a slow attack never grow
        // loud enough to count above, and would pile up without end.
        {
            int all = 0;
            Note *oldest = nullptr, *free = nullptr;
            for (Note *n : live)
                if (!n->gone)
                {
                    ++all;
                    if (!oldest)
                        oldest = n;
                    if (!free && !n->held)
                        free = n;
                }
            if (all >= 3 * cap)
            {
                Note *old = free ? free : oldest;
                old->gone = true;
                old->held = false;
            }
        }
        Note &note = *newNote();
        note.id = m.id;
        note.hasId = true;
        note.f = m.f;
        note.v = 0.35 + 0.65 * m.v;
        note.held = true;
        note.gone = note.dead = note.fading = false;
        note.timed = m.at >= 0;
        note.fresh = true;
        note.env = 0;
        note.t = 0;
        for (Stack *s : {&note.mid, &note.side, &note.wasMid, &note.wasSide})
            s->clear();
        note.memoMid.valid = note.memoSide.valid = false;
        live.push_back(&note);
    }
    else if (m.kind == Event::off)
    {
        for (Note *n : live)
            if (n->hasId && n->id == m.id)
            {
                n->held = false;
                n->hasId = false;
            }
    }
    else if (m.kind == Event::allOff)
    {
        for (Note *n : live)
        {
            n->held = false;
            n->hasId = false;
        }
    }
    else // flush: what a groove had lined up, and what it holds
    {
        queue.clear();
        for (Note *n : live)
            if (n->timed)
            {
                n->held = false;
                n->hasId = false;
            }
    }
}

/** One window of zeros around the height T: for every zero in it, where its voice should be (weight, pitch ratio, decay). */
double Synth::stack(const std::vector<float> &g, Stack &map, Memo &memo, Note &note, double T, double W, double kc, double from, double to, bool side, double reach, double main)
{
    const Settings &p = settings;
    const bool fresh = note.fresh, inStep = !side || p.late;
    const int lo = std::max(0, int(std::ceil(std::max(from, kc - W) + 1e-9))), hi = std::min(int(g.size()) - 1, int(std::floor(std::min(to, kc + W) - 1e-9)));
    // The same window as last time, no decay, and every voice of it still there (none came or went): every number below
    // would come out as it did then, and it is still in the voices. (A voice that went would come back with a new phase.)
    if (memo.valid && !fresh && p.decay == 0 && memo.decay == p.decay && memo.T == T && memo.W == W && memo.kc == kc && memo.from == from && memo.to == to && memo.reach == reach &&
        memo.main == main && map.size() == size_t(std::max(0, hi - lo + 1)))
        return memo.loud;
    double power = 0, most = 0;
    const std::vector<float> &gap = side ? gapL : gapZ;
    for (auto &v : map)
    {
        v.to = 0;
        v.raw = -1;
    }
    // the voices are in the zeros' order: `at` is the first at or past zero k
    size_t at = size_t(std::lower_bound(map.begin(), map.end(), lo, [](const Voice &v, int k) { return v.k < k; }) - map.begin());
    for (int k = lo; k <= hi; ++k)
    {
        const double ratio = g[size_t(k)] / T, tilt = ratio > 1 ? 1 / ratio : 1; // far above the note a voice is quieter and dies sooner: a bell at the bottom, no difference up the line
        double w = std::cos((PI / 2) * (k - kc) / W) * tilt;
        double sawShare = 1, quick = 1;
        const double off = std::abs(1200 * std::log2(ratio)), c = off - main; // main: how far the nearest of zeta's zeros is from the note
        if (w * w > most)
            most = w * w;
        if (c > reach)
        {
            const double near = std::pow(reach / c, 4), alone = ramp(gap[size_t(k)], 60, 300) * ramp(off, 150, 450) * (ratio > 1 ? PARTIAL : BELOW);
            w *= near + alone;
            sawShare = std::pow(reach / c, 2);
            quick = std::sqrt(reach / c);
        }
        power += w * w;
        // the sides lose their bottom, so bass stays in the middle. By level per voice, not by a filter: a filter would turn
        // the sides' phase against the middle's and the primes would no longer split left and right
        if (side)
        {
            const double q = std::pow(note.f * ratio / 160, 2);
            w *= q / std::sqrt(1 + q * q);
        }
        const double fade = p.decay > 0 ? std::exp(-double(note.t) / sr / (p.decay * std::pow(tilt, 0.8) * quick)) : 1;
        if (at == map.size() || map[at].k != k)
        {
            // a note's first voices start in step as far as Phase says; the sides only if asked (in step on both, the pluck sits left)
            const double scatter = fresh && inStep ? 1 - p.phase : 1;
            Voice v;
            v.k = k;
            v.ph = rand() * scatter * TAB;
            map.insert(map.begin() + std::ptrdiff_t(at), v);
        }
        Voice &v = map[at++];
        v.raw = w < 0 ? 0 : w;
        v.fade = fade;
        v.ratio = ratio;
        v.saw = sawShare;
    }
    // a set with no voice near the note (the sides at the bottom of the line) keeps its partials quiet: it is not made as loud as a full stack
    if (most > power)
        power = most;
    const double norm = power > 0 ? 1 / std::sqrt(power) : 0;
    double loud = 0;
    for (auto &v : map)
    {
        if (v.raw >= 0)
        {
            v.to = v.raw * norm * v.fade;
            if (fresh)
                v.w = v.to;
            if (v.to > loud)
                loud = v.to;
        }
    }
    memo.valid = true;
    memo.T = T;
    memo.W = W;
    memo.kc = kc;
    memo.from = from;
    memo.to = to;
    memo.reach = reach;
    memo.main = main;
    memo.decay = p.decay;
    memo.loud = loud;
    return loud;
}

/** One block of a note's voices, the note at `f0`, or gliding from it to `f1` (the pitch wheel moving). */
void Synth::voicesInto(Stack &map, double f0, double f1, float *buf)
{
    const int n = block;
    const double top = 0.45 * sr, all = shape, highest = std::max(f0, f1);
    const bool glides = f1 != f0;
    size_t keep = 0; // a voice whose level reached nothing goes: the ones before it close up, in order
    for (size_t at = 0; at < map.size(); ++at)
    {
        Voice &v = map[at];
        const double shape = all * v.saw; // a voice far from the note is a sine
        const bool mix = shape > 0.001 && shape < 0.999;
        const double f = highest * v.ratio, dw = (v.to - v.w) / n;
        if (f >= top || (v.w < 1e-5 && v.to < 1e-5))
        {
            v.w = v.to;
            v.ph = std::fmod(v.ph + (f * TAB / sr) * n, double(TAB));
            if (v.to != 0)
            {
                if (keep != at)
                    map[keep] = v;
                ++keep;
            }
            continue;
        }
        if (f != v.mipF) // the table, worked out again only when the voice's pitch moved
        {
            v.mipF = f;
            v.mip = std::min(MIPS - 1, std::max(0, MIPS - 1 - int(std::floor(std::log2(top / f)))));
        }
        const double *sw = tab.saw[size_t(v.mip)].data(), *sn = tab.sine.data(), *one = shape > 0.999 ? sw : sn;
        const double a = 1 - shape;
        double ph = v.ph, w = v.w;
        auto play = [&](double inc, auto next) { // inc: how far a sample moves along the table; next: what it is a sample later
            for (int i = 0; i < n; ++i)
            {
                const int j = int(ph);
                const double fr = ph - j;
                const double *s = sn + 2 * j, *q = sw + 2 * j, *o = one + 2 * j; // value, and step to the next
                const double x = mix ? a * (s[0] + s[1] * fr) + shape * (q[0] + q[1] * fr) : o[0] + o[1] * fr;
                buf[i] = float(double(buf[i]) + w * x);
                w += dw;
                ph += inc;
                inc = next(inc);
                if (ph >= TAB)
                    ph -= TAB;
            }
        };
        if (glides)
            play((f0 * v.ratio * TAB) / sr, [more = ((f1 - f0) * v.ratio * TAB) / sr / n](double inc) { return inc + more; });
        else
            play((f * TAB) / sr, [](double inc) { return inc; });
        v.ph = ph;
        v.w = v.to;
        if (v.to != 0)
        {
            if (keep != at)
                map[keep] = v;
            ++keep;
        }
    }
    map.resize(keep);
}

void Synth::render(float *L, float *R)
{
    const int n = block;
    const Settings &p = settings;
    const auto &Z = zeros.zeta, &Lz = zeros.l4;
    const double now = seconds();
    if (!queue.empty())
    {
        // what is due now, in the order it came; the rest stays lined up, in order
        due.clear();
        size_t keep = 0;
        for (size_t i = 0; i < queue.size(); ++i)
            if (queue[i].at <= now)
                due.push_back(std::move(queue[i]));
            else
            {
                if (keep != i)
                    queue[keep] = std::move(queue[i]);
                ++keep;
            }
        if (!due.empty())
        {
            queue.erase(queue.begin() + std::ptrdiff_t(keep), queue.end());
            for (auto &m : due)
                apply(m);
        }
    }
    // Height. A slow move slides the window along the line, zero by zero. A fast one would stream hundreds of zeros
    // through it in a moment, which is noise: so a far jump is a short crossfade from the old voices to the new window.
    const double W = 0.79 * p.voices, toLog = std::log(p.height); // a cosine window this wide spreads like p.voices equal voices
    double x0 = 1, x1 = 1;
    if (fadeOn)
    {
        x0 = double(fadeT) / fadeN;
        fadeT += n;
        x1 = std::min(1.0, double(fadeT) / fadeN);
        if (fadeT >= fadeN)
            fadeOn = false;
    }
    else if (toLog != logH)
    {
        const double kNow = zeta::place(Z, std::exp(logH)), kTo = zeta::place(Z, std::exp(toLog)), far = std::abs(kTo - kNow), dir = sign(kTo - kNow);
        const double most = (GLIDE * 2 * W * n) / sr, want = far * (1 - std::exp(-n / (0.06 * sr)));
        if (live.empty() || far < 1e-4)
            logH = toLog;
        else if (want <= most)
            logH = std::log(zeta::heightAt(Z, kNow + dir * want));
        else if (far <= 4 * W)
            logH = std::log(zeta::heightAt(Z, kNow + dir * std::min(far, most)));
        else
        {
            for (Note *note : live)
            {
                // the voices sounding become the old ones (and the old ones' room the new ones'; they are empty: a
                // cross-fade ends for every note before the next can begin)
                note->wasMid.clear();
                note->wasSide.clear();
                std::swap(note->wasMid, note->mid);
                std::swap(note->wasSide, note->side);
                note->memoMid.valid = note->memoSide.valid = false;
                note->fading = true;
            }
            logH = toLog;
            fadeOn = true;
            fadeT = n;
            fadeN = (long long)std::llround(FADE * sr);
            x0 = 0;
            x1 = double(n) / fadeN;
        }
    }
    const double k1 = 1 - std::exp(-n / (0.03 * sr));
    width += (p.width - width) * k1;
    shape += (p.shape - shape) * k1;
    bright += (p.bright - bright) * k1;
    // The pitch wheel glides the same way, and within a block too: a block at a time would be a small step in pitch 375
    // times a second. At rest in the middle the pitch is multiplied by exactly 1. With nothing sounding yet it is there at once.
    if (bent != bend && (std::abs(bend - bent) < 1e-4 || std::all_of(live.begin(), live.end(), [](const Note *note) { return note->fresh; })))
        bent = bend;
    auto pitch = [](double semitones) { return semitones == 0 ? 1.0 : std::exp2(semitones / 12); };
    const double p0 = pitch(bent);
    bent += (bend - bent) * k1;
    const double p1 = pitch(bent);
    const double T = std::exp(logH);
    /** the window of zeros around a height: where it sits among zeta's zeros and the sister's, and how far "near" reaches */
    struct Frame
    {
        double T, kc, tLo, tHi, jc, jLo, jHi, Ws, reach, main;
    };
    auto frame = [&](double T) {
        Frame f;
        f.T = T;
        f.kc = zeta::place(Z, T);
        f.tLo = zeta::heightAt(Z, std::max(0.0, f.kc - W));
        f.tHi = zeta::heightAt(Z, f.kc + W);
        f.jc = zeta::place(Lz, T);
        f.jLo = zeta::place(Lz, f.tLo);
        f.jHi = zeta::place(Lz, f.tHi);
        f.Ws = std::max({1.0, f.jHi - f.jc, f.jc - f.jLo}); // the sides: the sister's zeros in the same stretch of the line
        const int k0 = std::min(int(Z.size()) - 1, std::max(0, int(std::floor(f.kc)))), k9 = std::min(int(Z.size()) - 1, k0 + 1);
        f.reach = REACH * W;
        f.main = std::min(std::abs(1200 * std::log2(Z[size_t(k0)] / T)), std::abs(1200 * std::log2(Z[size_t(k9)] / T)));
        return f;
    };
    const Frame one = frame(T);
    const double top = double(Z.back()) - 100;
    std::fill(M, M + n, 0.f);
    std::fill(S, S + n, 0.f);
    const double n0 = std::sin((PI / 2) * x0), n1 = std::sin((PI / 2) * x1), o0 = std::cos((PI / 2) * x0), o1 = std::cos((PI / 2) * x1);
    voiceCount = 0;
    for (Note *each : live)
    {
        Note &note = *each;
        std::fill(nm, nm + n, 0.f);
        std::fill(ns, ns + n, 0.f);
        // Follow: the note's own height rises with its pitch, so the primes come back at the same moments on every key
        const Frame w = p.follow ? frame(std::min(top, std::max(double(Z[0]), T * note.f / 440))) : one;
        const double loudM = stack(Z, note.mid, note.memoMid, note, w.T, W, w.kc, -1e9, 1e9, false, w.reach, w.main);
        const double loudS = stack(Lz, note.side, note.memoSide, note, w.T, w.Ws, w.jc, w.jLo, w.jHi, true, w.reach, w.main);
        note.fresh = false;
        voicesInto(note.mid, note.f * p0, note.f * p1, nm);
        voicesInto(note.side, note.f * p0, note.f * p1, ns);
        voiceCount += int(note.mid.size() + note.side.size());
        const bool was = note.fading;
        if (was)
        {
            std::fill(om, om + n, 0.f);
            std::fill(os, os + n, 0.f);
            for (auto &v : note.wasMid)
                v.to = v.w;
            for (auto &v : note.wasSide)
                v.to = v.w;
            voicesInto(note.wasMid, note.f * p0, note.f * p1, om);
            voicesInto(note.wasSide, note.f * p0, note.f * p1, os);
            if (!fadeOn)
            {
                note.fading = false;
                note.wasMid.clear();
                note.wasSide.clear();
            }
        }
        // with the sides in step they come in once the pluck is over, so the pluck stays in the middle
        const double span = note.f * (w.tHi - w.tLo) / w.T / 2, late = p.late ? p.phase : 0;
        const double up = 1 / (std::max(0.002, p.attack) * sr), down = std::exp(-6.9 / (std::max(0.02, note.gone ? 0.02 : p.release) * sr));
        double env = note.env;
        long long t = note.t;
        for (int i = 0; i < n; ++i)
        {
            if (note.held)
                env = std::min(1.0, env + up);
            else
                env *= down;
            double x = (double(t) / sr) * span / 2.5;
            if (x > 1)
                x = 1;
            const double g = env * note.v, sister = 1 - late * (1 - x * x);
            if (was)
            {
                const double gn = n0 + ((n1 - n0) * i) / n, go = o0 + ((o1 - o0) * i) / n;
                M[i] = float(double(M[i]) + (double(nm[i]) * gn + double(om[i]) * go) * g);
                S[i] = float(double(S[i]) + (double(ns[i]) * gn + double(os[i]) * go) * g * sister);
            }
            else
            {
                M[i] = float(double(M[i]) + double(nm[i]) * g);
                S[i] = float(double(S[i]) + double(ns[i]) * g * sister);
            }
            ++t;
        }
        note.env = env;
        note.t = t;
        if ((!note.held && env < 1e-4) || (note.held && p.decay > 0 && std::max(loudM, loudS) < 1e-4 && double(note.t) > sr / 10))
            note.dead = true;
    }
    {
        size_t keep = 0; // the notes that ended go back to the spare ones; the rest close up, in order
        for (size_t i = 0; i < live.size(); ++i)
            if (live[i]->dead)
                spare.push_back(live[i]);
            else
                live[keep++] = live[i];
        live.resize(keep);
    }
    // brightness: one 12 dB low-pass on middle and sides alike
    const double g = std::tan(PI * std::min(bright, 0.45 * sr) / sr), kq = 1.4142, a1 = 1 / (1 + g * (g + kq)), a2 = g * a1, a3 = g * a2;
    for (int i = 0; i < n; ++i)
    {
        double v3 = double(M[i]) - lp[1], v1 = a1 * lp[0] + a2 * v3, v2 = lp[1] + a2 * lp[0] + a3 * v3;
        lp[0] = 2 * v1 - lp[0];
        lp[1] = 2 * v2 - lp[1];
        const double m = v2;
        v3 = double(S[i]) * width - lp[3];
        v1 = a1 * lp[2] + a2 * v3;
        v2 = lp[3] + a2 * lp[2] + a3 * v3;
        lp[2] = 2 * v1 - lp[2];
        lp[3] = 2 * v2 - lp[3];
        const double s = v2;
        double l = (m + s) * 0.12, r = (m - s) * 0.12;
        // a soft ceiling for the in-phase pluck, which is many times louder than the note it settles into
        const double al = std::abs(l), ar = std::abs(r);
        if (al > 0.6)
            l = sign(l) * (0.6 + 0.37 * std::tanh((al - 0.6) / 0.37));
        if (ar > 0.6)
            r = sign(r) * (0.6 + 0.37 * std::tanh((ar - 0.6) / 0.37));
        L[i] = float(l);
        R[i] = float(r);
    }
    ++blocks;
}

} // namespace riemann
