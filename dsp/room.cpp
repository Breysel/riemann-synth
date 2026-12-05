#include "room.h"

#include <algorithm>
#include <cstring>

namespace riemann
{

namespace
{
constexpr double PI = 3.141592653589793;
constexpr double ECHO = 1.3, HALL = 2.5; // at 100% the hall is about as loud as the note
} // namespace

// ---------- a small FFT of 1,024 to 8,192 points, on separate real and imaginary arrays ----------
struct Convolver::Fft
{
    const int N;
    std::vector<int> rev;
    std::vector<float> cosT, sinT;
    explicit Fft(int size) : N(size), rev(size_t(size)), cosT(size_t(size / 2)), sinT(size_t(size / 2))
    {
        int bits = 0;
        while ((1 << bits) < N)
            ++bits;
        for (int i = 0; i < N; ++i)
        {
            int r = 0;
            for (int b = 0; b < bits; ++b)
                if (i & (1 << b))
                    r |= 1 << (bits - 1 - b);
            rev[i] = r;
        }
        for (int i = 0; i < N / 2; ++i)
        {
            cosT[i] = float(std::cos(2 * PI * i / N));
            sinT[i] = float(-std::sin(2 * PI * i / N));
        }
    }
    void forward(float *re, float *im) const
    {
        for (int i = 0; i < N; ++i)
            if (rev[i] > i)
            {
                std::swap(re[i], re[rev[i]]);
                std::swap(im[i], im[rev[i]]);
            }
        for (int half = 1; half < N; half <<= 1)
        {
            const int step = N / (2 * half);
            for (int i = 0; i < N; i += 2 * half)
                for (int j = 0; j < half; ++j)
                {
                    const float wr = cosT[j * step], wi = sinT[j * step];
                    const int a = i + j, b = a + half;
                    const float tr = re[b] * wr - im[b] * wi, ti = re[b] * wi + im[b] * wr;
                    re[b] = re[a] - tr;
                    im[b] = im[a] - ti;
                    re[a] += tr;
                    im[a] += ti;
                }
        }
    }
    /** not scaled: the caller divides by N */
    void inverse(float *re, float *im) const { forward(im, re); }

    /** one table per size, made once, before any sound needs it (a Convolver is made off the sound's thread) */
    static const Fft &of(int size)
    {
        static const Fft f1(1024), f2(2048), f3(4096), f4(8192);
        return size <= 1024 ? f1 : size <= 2048 ? f2 : size <= 4096 ? f3 : f4;
    }
};

int partitionFor(double sampleRate) { return sampleRate <= 50000 ? 512 : sampleRate <= 100000 ? 1024 : sampleRate <= 200000 ? 2048 : 4096; }

// ---------- the two responses, as the web version makes them ----------

Impulse hallSound(double seconds, double sr)
{
    const int n = int(std::lround(seconds * sr)), pre = int(std::lround(0.012 * sr));
    const double top = 1 - std::exp((-2 * PI * 5000) / sr), bottom = 1 - std::exp((-2 * PI * 250) / sr);
    Impulse out;
    std::uint32_t s = 20261127u; // the same noise every time, so a sound rendered twice is the same sound
    for (auto *d : {&out.left, &out.right})
    {
        d->assign(size_t(n + pre), 0.f);
        double lo = 0, sub = 0;
        for (int i = 0; i < n; ++i)
        {
            s = s * 1664525u + 1013904223u;
            const double x = (s / 4294967296.0 * 2 - 1) * std::exp((-6.9 * i) / n);
            lo += top * (x - lo);
            sub += bottom * (lo - sub);
            (*d)[size_t(pre + i)] = float(lo - sub);
        }
    }
    // a browser's ConvolverNode evens out its response's loudness (the Web Audio "normalize"); the same sum here
    double power = 0;
    for (auto *d : {&out.left, &out.right})
        for (float v : *d)
            power += double(v) * v;
    power = std::sqrt(power / (2.0 * (n + pre)));
    if (!(power >= 0.000125))
        power = 0.000125;
    const float scale = float(1 / power * std::pow(10.0, -58 * 0.05) * 44100 / sr);
    for (auto *d : {&out.left, &out.right})
        for (float &v : *d)
            v *= scale;
    return out;
}

Impulse echoSound(double sixteenths, double secondsPerSixteenth, double sr)
{
    constexpr int TOP = 60000;
    const double tau = sixteenths * secondsPerSixteenth / std::log(2.0);
    const int n = int(std::ceil(tau * std::log(double(TOP)) * sr)) + 2;
    Impulse out;
    out.left.assign(size_t(n), 0.f);
    out.right.assign(size_t(n), 0.f);
    std::vector<char> sieve(TOP + 1, 1);
    for (int i = 2; i * i <= TOP; ++i)
        if (sieve[size_t(i)])
            for (int j = i * i; j <= TOP; j += i)
                sieve[size_t(j)] = 0;
    for (int p = 2; p <= TOP; ++p)
        if (sieve[size_t(p)])
            for (long long q = p; q <= TOP; q *= p)
            {
                const double w = std::log(double(p)) / double(q), chi = q % 2 == 0 ? 0 : q % 4 == 1 ? 1 : -1;
                const double at = tau * std::log(double(q)) * sr;
                const int i = int(std::floor(at));
                const double f = at - i;
                auto add = [](float &into, double v) { into = float(double(into) + v); };
                add(out.left[size_t(i)], (w * (1 + chi) / 2) * (1 - f));
                add(out.left[size_t(i) + 1], (w * (1 + chi) / 2) * f);
                add(out.right[size_t(i)], (w * (1 - chi) / 2) * (1 - f));
                add(out.right[size_t(i) + 1], (w * (1 - chi) / 2) * f);
            }
    return out;
}

// ---------- the convolution ----------

int Convolver::lead(const std::vector<float> &r)
{
    int i = 0;
    while (i < int(r.size()) && r[size_t(i)] == 0.f)
        ++i;
    return i;
}

int Convolver::fit(const std::vector<float> &r, int wanted)
{
    int b = std::max(SMALLEST, wanted);
    const int silent = lead(r);
    while (b > SMALLEST && silent < b)
        b /= 2;
    return b;
}

Convolver::Convolver(const std::vector<float> &response, int wanted) : B(fit(response, wanted)), N(2 * B), fft(&Fft::of(N))
{
    // the first B samples are silent in every response the room makes at 44.1 kHz and up: cut, they pay for the
    // partition this answers late. (Below that rate the hall's 12 ms are shorter than 512 samples, and it arrives that much late.)
    cut = lead(response) >= B ? B : 0;
    const int len = std::max(1, int(response.size()) - cut);
    K = (len + B - 1) / B;
    Hr.assign(size_t(K) * (B + 1), 0.f);
    Hi.assign(size_t(K) * (B + 1), 0.f);
    Xr.assign(size_t(K) * (B + 1), 0.f);
    Xi.assign(size_t(K) * (B + 1), 0.f);
    hZero.assign(size_t(K), 0);
    xZero.assign(size_t(K), 1);
    accR.assign(B + 1, 0.f);
    accI.assign(B + 1, 0.f);
    last.assign(B, 0.f);
    next.assign(B, 0.f);
    outBuf.assign(B, 0.f);
    re.assign(N, 0.f);
    im.assign(N, 0.f);
    for (int k = 0; k < K; ++k)
    {
        std::fill(re.begin(), re.end(), 0.f);
        std::fill(im.begin(), im.end(), 0.f);
        for (int i = 0; i < B; ++i)
        {
            const size_t at = size_t(cut + k * B + i);
            if (at < response.size())
                re[size_t(i)] = response[at];
        }
        fft->forward(re.data(), im.data());
        std::memcpy(&Hr[size_t(k) * (B + 1)], re.data(), sizeof(float) * (B + 1));
        std::memcpy(&Hi[size_t(k) * (B + 1)], im.data(), sizeof(float) * (B + 1));
        hZero[size_t(k)] = zero(&Hr[size_t(k) * (B + 1)], &Hi[size_t(k) * (B + 1)], B + 1);
    }
    done = K;
}

bool Convolver::zero(const float *r, const float *i, int count)
{
    for (int b = 0; b < count; ++b)
        if (r[b] != 0.f || i[b] != 0.f)
            return false;
    return true;
}

void Convolver::takeOver(const Convolver &from)
{
    const int bins = B + 1, n = std::min(K, from.K);
    p = from.p;
    std::copy(from.last.begin(), from.last.end(), last.begin());
    std::copy(from.next.begin(), from.next.end(), next.begin());
    std::copy(from.outBuf.begin(), from.outBuf.end(), outBuf.begin());
    // its input spectra, newest first (a longer response than `from`'s misses only what `from` no longer kept)
    head = 0;
    for (int j = 0; j < n; ++j)
    {
        const size_t to = size_t((K - j) % K) * size_t(bins), at = size_t(((from.head - j) % from.K + from.K) % from.K) * size_t(bins);
        std::memcpy(&Xr[to], &from.Xr[at], sizeof(float) * size_t(bins));
        std::memcpy(&Xi[to], &from.Xi[at], sizeof(float) * size_t(bins));
        xZero[to / size_t(bins)] = from.xZero[at / size_t(bins)];
    }
    // the next answer is gathered again with this response, from the first partition on
    std::fill(accR.begin(), accR.end(), 0.f);
    std::fill(accI.begin(), accI.end(), 0.f);
    done = 1;
}

void Convolver::clear()
{
    std::fill(Xr.begin(), Xr.end(), 0.f);
    std::fill(Xi.begin(), Xi.end(), 0.f);
    std::fill(xZero.begin(), xZero.end(), 1);
    std::fill(accR.begin(), accR.end(), 0.f);
    std::fill(accI.begin(), accI.end(), 0.f);
    std::fill(last.begin(), last.end(), 0.f);
    std::fill(next.begin(), next.end(), 0.f);
    std::fill(outBuf.begin(), outBuf.end(), 0.f);
    p = 0;
    done = K;
}

/** the part of the next answer that the past already settles: partitions 1 and up, some at a time */
void Convolver::accumulate(int upTo)
{
    const int bins = B + 1;
    for (; done < upTo; ++done)
    {
        const int at = (head - (done - 1) + K) % K;
        if (hZero[size_t(done)] || xZero[size_t(at)])
            continue;
        const float *xr = &Xr[size_t(at) * bins], *xi = &Xi[size_t(at) * bins], *hr = &Hr[size_t(done) * bins], *hi = &Hi[size_t(done) * bins];
        float *ar = accR.data(), *ai = accI.data();
        for (int b = 0; b < bins; ++b)
        {
            ar[b] += xr[b] * hr[b] - xi[b] * hi[b];
            ai[b] += xr[b] * hi[b] + xi[b] * hr[b];
        }
    }
}

void Convolver::boundary()
{
    const int bins = B + 1;
    accumulate(K);
    std::memcpy(re.data(), last.data(), sizeof(float) * B);
    std::memcpy(re.data() + B, next.data(), sizeof(float) * B);
    std::fill(im.begin(), im.end(), 0.f);
    fft->forward(re.data(), im.data());
    head = (head + 1) % K;
    float *xr = &Xr[size_t(head) * bins], *xi = &Xi[size_t(head) * bins];
    std::memcpy(xr, re.data(), sizeof(float) * bins);
    std::memcpy(xi, im.data(), sizeof(float) * bins);
    xZero[size_t(head)] = zero(xr, xi, bins);
    // the newest partition against the response's first, on top of what was gathered
    const float *hr = Hr.data(), *hi = Hi.data();
    for (int b = 0; b < bins; ++b)
    {
        re[size_t(b)] = accR[size_t(b)] + xr[b] * hr[b] - xi[b] * hi[b];
        im[size_t(b)] = accI[size_t(b)] + xr[b] * hi[b] + xi[b] * hr[b];
    }
    for (int b = 1; b < B; ++b)
    {
        re[size_t(N - b)] = re[size_t(b)];
        im[size_t(N - b)] = -im[size_t(b)];
    }
    fft->inverse(re.data(), im.data());
    for (int i = 0; i < B; ++i)
        outBuf[size_t(i)] = re[size_t(B + i)] * (1.f / N);
    std::swap(last, next);
    std::fill(accR.begin(), accR.end(), 0.f);
    std::fill(accI.begin(), accI.end(), 0.f);
    done = 1;
    p = 0;
}

void Convolver::process(const float *in, float *out, int count)
{
    while (count > 0)
    {
        const int n = std::min({count, B - p, 64});
        for (int i = 0; i < n; ++i)
        {
            const float x = in[i];
            out[i] = outBuf[size_t(p + i)];
            next[size_t(p + i)] = x;
        }
        p += n;
        in += n;
        out += n;
        count -= n;
        if (p == B)
            boundary();
        else
            accumulate(1 + ((K - 1) * p) / B);
    }
}

// ---------- the room ----------

Room::Room(double sampleRate) : sr(sampleRate), part(partitionFor(sampleRate))
{
    for (auto *v : {&el, &er, &hl, &hr, &fl, &fr})
        v->resize(CHUNK);
}

Room::~Room()
{
    for (auto *slot : {&hallNext, &echoNext, &hallOld, &echoOld})
        delete slot->exchange(nullptr);
}

void Room::hand(std::atomic<Stereo *> &slot, Stereo *s) { delete slot.exchange(s); }

void Room::setHall(double seconds)
{
    delete hallOld.exchange(nullptr);
    hand(hallNext, new Stereo(hallSound(seconds, sr), part, ++made));
}

void Room::setEcho(double sixteenths, double secondsPerSixteenth)
{
    delete echoOld.exchange(nullptr);
    const int id = ++made;
    hand(echoNext, new Stereo(echoSound(sixteenths, secondsPerSixteenth, sr), part, id));
    lastEcho = id;
}

void Room::clear()
{
    if (echoFading) // a cross-fade in progress ends: the new echo alone
        delete echoOld.exchange(echoFading.release());
    if (hall)
    {
        hall->l.clear();
        hall->r.clear();
    }
    if (echoes)
    {
        echoes->l.clear();
        echoes->r.clear();
    }
}

/** a new response, once the old one has been turned down (`duck` at 0), or straight away if there was none */
bool Room::take(std::atomic<Stereo *> &next, std::unique_ptr<Stereo> &now, std::atomic<Stereo *> &old, float &duck, bool smooth)
{
    if (!next.load(std::memory_order_acquire))
        return false;
    if (now && smooth && duck > 0)
        return true; // still turning the old one down
    if (auto *s = next.exchange(nullptr))
    {
        delete old.exchange(now.release()); // nearly always nothing to delete: the old one is collected by the next set
        now.reset(s);
    }
    return false;
}

void Room::process(float *left, float *right, int count, bool smooth)
{
    const double a = smooth ? 1 - std::exp(-1 / (0.03 * sr)) : 1;
    const float fade = 1.f / 256;
    if (hallLevel < 0 || !smooth)
    {
        hallLevel = HALL * reverb;
        echoLevel = ECHO * echo;
    }
    while (count > 0)
    {
        const int n = std::min(count, CHUNK);
        const double echoTo = ECHO * echo, hallTo = HALL * reverb;
        // A held echo (`hold`) neither sounds nor listens until the next is taken, which then fades in from nothing. A
        // new echo while one plays and listens takes over what it has heard, and the two cross-fade; while a cross-fade
        // runs, a newer one waits. Otherwise the old is turned down, swapped, and the new turned up.
        int eh = echoHeld.load();
        bool echoDown = false;
        if (Stereo *s = echoNext.load(std::memory_order_acquire))
        {
            const bool held = eh && echoes && echoes->id == eh;
            if (smooth && echoes && !held && !echoIdle && s->l.partition() == echoes->l.partition() && s->r.partition() == echoes->r.partition())
            {
                if (!echoFading && (s = echoNext.exchange(nullptr)) != nullptr)
                {
                    s->l.takeOver(echoes->l);
                    s->r.takeOver(echoes->r);
                    echoFading = std::move(echoes);
                    echoes.reset(s);
                    fadeAt = 0;
                    fadeLength = s->l.partition() + 256;
                }
            }
            else if (!echoFading)
                echoDown = take(echoNext, echoes, echoOld, echoDuck, smooth);
        }
        const bool hallDown = take(hallNext, hall, hallOld, hallDuck, smooth);
        if (eh && echoes && echoes->id != eh && echoHeld.compare_exchange_strong(eh, 0))
            eh = 0;
        const bool echoWait = eh != 0;

        // the echo: skipped while its level is at nothing, and then it starts from silence
        const bool echoOn = echoes && !echoWait && (echoTo > 0 || echoLevel > 1e-5);
        if (echoOn)
        {
            if (echoIdle)
            {
                echoes->l.clear();
                echoes->r.clear();
            }
            echoes->l.process(left, el.data(), n);
            echoes->r.process(right, er.data(), n);
            if (echoFading)
            {
                echoFading->l.process(left, fl.data(), n);
                echoFading->r.process(right, fr.data(), n);
                for (int i = 0; i < n; ++i)
                {
                    const float w = std::min(1.f, float(fadeAt + i + 1) / float(fadeLength));
                    el[size_t(i)] = fl[size_t(i)] + w * (el[size_t(i)] - fl[size_t(i)]);
                    er[size_t(i)] = fr[size_t(i)] + w * (er[size_t(i)] - fr[size_t(i)]);
                }
            }
        }
        if (echoFading && (!echoOn || (fadeAt += n) >= fadeLength))
            delete echoOld.exchange(echoFading.release()); // nearly always nothing to delete: collected by the next set
        echoIdle = !echoOn;
        for (int i = 0; i < n; ++i)
        {
            echoLevel += a * (echoTo - echoLevel);
            echoDuck = echoWait ? 0.f : std::clamp(echoDuck + (echoDown ? -fade : fade), 0.f, 1.f);
            const float g = echoOn ? float(echoLevel) * echoDuck : 0.f;
            el[size_t(i)] = echoOn ? el[size_t(i)] * g : 0.f;
            er[size_t(i)] = echoOn ? er[size_t(i)] * g : 0.f;
            hl[size_t(i)] = left[i] + el[size_t(i)]; // the echoes ring in the hall too
            hr[size_t(i)] = right[i] + er[size_t(i)];
        }
        const bool hallOn = hall && (hallTo > 0 || hallLevel > 1e-5);
        if (hallOn)
        {
            if (hallIdle)
            {
                hall->l.clear();
                hall->r.clear();
            }
            hall->l.process(hl.data(), hl.data(), n);
            hall->r.process(hr.data(), hr.data(), n);
        }
        hallIdle = !hallOn;
        for (int i = 0; i < n; ++i)
        {
            hallLevel += a * (hallTo - hallLevel);
            hallDuck = std::clamp(hallDuck + (hallDown ? -fade : fade), 0.f, 1.f);
            const float g = hallOn ? float(hallLevel) * hallDuck : 0.f;
            double l = left[i] + el[size_t(i)] + (hallOn ? hl[size_t(i)] * g : 0.f), r = right[i] + er[size_t(i)] + (hallOn ? hr[size_t(i)] * g : 0.f);
            // the soft ceiling at the very end
            const double al = std::abs(l), ar = std::abs(r);
            if (al > 0.7)
                l = (l < 0 ? -1 : 1) * (0.7 + 0.28 * std::tanh((al - 0.7) / 0.28));
            if (ar > 0.7)
                r = (r < 0 ? -1 : 1) * (0.7 + 0.28 * std::tanh((ar - 0.7) / 0.28));
            left[i] = float(l);
            right[i] = float(r);
        }
        left += n;
        right += n;
        count -= n;
    }
}

} // namespace riemann
