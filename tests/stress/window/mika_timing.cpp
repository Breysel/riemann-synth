// Mika in the plugin's real window against the plugin's real sound, with a host's song running, looping and changing
// tempo. The sound card is simulated: processBlock is called at its pace, and a buffer is heard one buffer after it is
// asked for (what every host's timing at least has; the hardware's own few ms are not counted).
//
// The truth: a twin of the plugin, fed the same song, MIDI and requests in buffers of 128 (one block of the synth each),
// whose notes are read straight from its queue: each note's own sample in the output. The window: a probe in the page
// records the first animation frame each of Mika's moves is in effect. Both in wall-clock milliseconds since 1970.
//
//   cmake -S tests/stress/window -B build-window-stress -G Ninja -DCMAKE_BUILD_TYPE=Release
//   cmake --build build-window-stress --target mika-timing
//   WEBKIT_DISABLE_COMPOSITING_MODE=1 WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1 xvfb-run -a -s "-screen 0 1280x800x24" \
//     build-window-stress/mika-timing_artefacts/Release/mika-timing --out=.tmp/mika.jsonl [--buffer=512] [--secs=20] [--only=word]
//   node tests/stress/window/mika-timing.mjs .tmp/mika.jsonl
//
// About 16 minutes for every case. Measured 2 Dec 2026 (buffer 512): his nods and hops within 3 ms of the sound on
// average and 99 to 100% within 15 ms, where they were 6 to 19 ms late on average with 35 to 40 ms of spread.
#include "../../../plugin/src/Processor.h"
#include "../../../plugin/src/Settings.h"

#include <juce_gui_extra/juce_gui_extra.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <functional>
#include <iostream>
#include <mutex>
#include <vector>

namespace
{
double epochMs() { return std::chrono::duration<double, std::milli>(std::chrono::system_clock::now().time_since_epoch()).count(); }
double steadyMs() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
int presetAt(const char *id)
{
    for (size_t i = 0; i < riemann::presets().size(); ++i)
        if (std::string(riemann::presets()[i].id) == id)
            return int(i);
    return 0;
}

struct Head : juce::AudioPlayHead
{
    double bpm = 124, ppq = 0;
    bool playing = false;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p;
        p.setBpm(bpm);
        p.setPpqPosition(ppq);
        p.setIsPlaying(playing);
        p.setTimeSignature(juce::AudioPlayHead::TimeSignature{4, 4});
        return p;
    }
};

/** the song as the host runs it: tempo (a function of seconds since start), loop, notes from a clip */
struct Song
{
    std::function<double(double)> bpm = [](double) { return 124.0; };
    double loopStart = 0, loopEnd = 0; // quarters; loopEnd 0: no loop
    bool playing = true;
    std::vector<std::pair<double, int>> clip; // quarters within a 4-bar clip (16 quarters): +midi on, -midi off
    double clipLen = 16;
};

class Sound : public juce::Thread
{
  public:
    Sound(RiemannProcessor &a, RiemannProcessor &b, int n) : juce::Thread("sound"), main(a), twin(b), N(n)
    {
        main.setPlayHead(&headA);
        twin.setPlayHead(&headB);
        main.setRateAndBufferSizeDetails(48000, N);
        main.prepareToPlay(48000, N);
        twin.setRateAndBufferSizeDetails(48000, 128);
        twin.prepareToPlay(48000, 128);
        startThread(juce::Thread::Priority::highest);
    }
    ~Sound() override { stopThread(4000); }

    // set from the message thread between scenarios, under the lock
    std::mutex lock;
    Song song;
    bool fresh = false;      // start the song from 0
    std::vector<RiemannProcessor::Ask> asks;
    int program = -1, play = -1; // under zero: leave them

    std::mutex outLock;
    std::vector<std::pair<double, int>> notes; // heard (epoch ms), midi: the truth
    long long blocks = 0;
    double worstLate = 0;

  private:
    void run() override
    {
        juce::AudioBuffer<float> buffer(2, N), small(2, 128);
        const double sr = 48000, B = N / sr * 1000;
        const double s0 = steadyMs(), e0 = epochMs() - s0; // epoch = steady + e0
        double next = s0, songStart = 0, q = 0;
        long long k = 0;
        std::vector<int> down;
        while (!threadShouldExit())
        {
            const double call = next; // when this buffer is asked for; heard at call + B
            Song s;
            std::vector<RiemannProcessor::Ask> a;
            int prog = -1, on = -1;
            bool restart = false;
            {
                std::lock_guard<std::mutex> l(lock);
                s = song;
                a.swap(asks);
                prog = program;
                program = -1;
                on = play;
                play = -1;
                restart = fresh;
                fresh = false;
            }
            if (prog >= 0)
            {
                main.setCurrentProgram(prog);
                twin.setCurrentProgram(prog);
            }
            if (on >= 0)
            {
                main.setByName("play", on);
                twin.setByName("play", on);
            }
            for (auto &x : a)
            {
                main.ask(x);
                twin.ask(x);
            }
            if (restart)
            {
                songStart = call;
                q = 0;
            }
            const double t = (call - songStart) / 1000, bpm = s.bpm(t);
            if (s.loopEnd > 0 && q >= s.loopEnd)
                q = s.loopStart + (q - s.loopEnd);
            // the clip's notes in this buffer, at their samples
            juce::MidiBuffer midi;
            const double perSample = bpm / 60 / sr;
            if (s.playing)
                for (auto &[at, m] : s.clip)
                {
                    const double c0 = std::fmod(q, s.clipLen);
                    double d = at - c0;
                    if (d < 0)
                        d += s.clipLen;
                    const int pos = int(std::floor(d / perSample));
                    if (pos < N)
                        midi.addEvent(m > 0 ? juce::MidiMessage::noteOn(1, m, juce::uint8(100)) : juce::MidiMessage::noteOff(1, -m), pos);
                }
            headA.bpm = bpm;
            headA.ppq = q;
            headA.playing = s.playing;
            const juce::MidiBuffer sent = midi; // processBlock clears what it was given
            const double before = steadyMs();
            main.processBlock(buffer, midi);
            const double late = steadyMs() - before;
            if (late > worstLate)
                worstLate = late;
            // the twin: the same, in blocks of 128. A note the host sends inside a block sounds from the next block on
            // (the block around it is already made), so the twin gets it at the start of that next block: the same
            // sound, and every note it reports is then counted from the start of its own call.
            std::vector<std::pair<int, juce::MidiMessage>> carried;
            carried.swap(carry);
            for (const auto meta : sent)
            {
                const int at = (meta.samplePosition + 127) / 128;
                if (at >= N / 128)
                    carry.push_back({0, meta.getMessage()});
                else
                    carried.push_back({at, meta.getMessage()});
            }
            for (int i = 0; i < N / 128; ++i)
            {
                juce::MidiBuffer part;
                for (auto &[at, m] : carried)
                    if (at == i)
                        part.addEvent(m, 0);
                headB.bpm = bpm;
                headB.ppq = q + i * 128 * perSample;
                headB.playing = s.playing;
                twin.processBlock(small, part);
                riemann::Shown h;
                const double sample = double(k) * N + i * 128;
                while (twin.hits.pop(h))
                {
                    std::lock_guard<std::mutex> l(outLock);
                    notes.push_back({e0 + s0 + (sample + h.in * sr) / sr * 1000 + B, h.midi});
                }
            }
            if (s.playing)
                q += N * perSample;
            ++k;
            {
                std::lock_guard<std::mutex> l(outLock);
                blocks = k;
            }
            next += B;
            const double wait = next - steadyMs();
            if (wait > 2)
                juce::Thread::sleep(int(wait - 1.5));
            while (steadyMs() < next)
            {
            }
        }
    }
    RiemannProcessor &main, &twin;
    Head headA, headB;
    int N;
    std::vector<std::pair<int, juce::MidiMessage>> carry;
};

class Window : public juce::DocumentWindow
{
  public:
    explicit Window(juce::AudioProcessorEditor *e) : DocumentWindow("Riemann Synth", juce::Colours::black, closeButton)
    {
        setUsingNativeTitleBar(false);
        setTitleBarHeight(0);
        setContentOwned(e, true);
        setTopLeftPosition(0, 0);
        setVisible(true);
    }
    void closeButtonPressed() override {}
};

juce::WebBrowserComponent *findWeb(juce::Component *c)
{
    if (auto *w = dynamic_cast<juce::WebBrowserComponent *>(c))
        return w;
    for (auto *k : c->getChildren())
        if (auto *w = findWeb(k))
            return w;
    return nullptr;
}

const char *PROBE = R"JS((() => {
  if (window.__T) return 'again';
  const T = (window.__T = { moves: [], frames: [], info: null });
  const seen = new WeakSet(), raf = window.requestAnimationFrame.bind(window), o = performance.timeOrigin;
  const sample = (ts) => {
    const mika = document.querySelector('#rs-mika'); if (!mika) return;
    T.frames.push(o + ts);
    for (const a of mika.getAnimations({ subtree: true })) {
      if (seen.has(a)) continue;
      if (a.startTime === null || a.startTime <= ts + 0.01) {
        seen.add(a);
        const kf = a.effect.getKeyframes().map((k) => k.transform).join(' ');
        const kind = a.effect.target === mika ? (kf.includes('rotate') ? 'tip' : 'nod') : 'hop';
        const last = T.moves[T.moves.length - 1];
        if (!(last && last.kind === kind && last.ts === o + ts)) T.moves.push({ kind, ts: o + ts });
      }
    }
  };
  window.requestAnimationFrame = (cb) => raf((ts) => { cb(ts); sample(ts); });
  return 'ok ' + (Date.now() - (o + performance.now())).toFixed(2);
})())JS";
const char *RESET = "(() => { const T = window.__T; T.moves.length = 0; T.frames.length = 0; const y = document.querySelector('[data-synth]').synth; return JSON.stringify({ height: y.params.height, follow: y.params.follow, phase: y.params.phase, groove: y.state.groove, preset: y.state.preset, calm: matchMedia('(prefers-reduced-motion: reduce)').matches }); })()";
const char *READ = "JSON.stringify(window.__T)";

struct Case
{
    std::string name, preset;
    std::function<double(double)> bpm;
    double secs;
    bool play = true, hostRuns = true;
    double loopStart = 0, loopEnd = 0;
    std::vector<std::pair<double, int>> clip;
    double tempoForGrid = 124;
    std::vector<int> hand; // notes held on the face's keys for the whole case
};

class App : public juce::JUCEApplication, private juce::Timer
{
  public:
    const juce::String getApplicationName() override { return "mika-timing"; }
    const juce::String getApplicationVersion() override { return "0"; }
    void initialise(const juce::String &args) override
    {
        LastAnswer::inThisHost().keep(R"({"latest":{"version":"0.0.1"}})"); // so that no window asks the real brumm.club
        for (auto &a : juce::StringArray::fromTokens(args, " ", "\""))
        {
            if (a.startsWith("--out="))
                out = a.fromFirstOccurrenceOf("=", false, false).toStdString();
            if (a.startsWith("--buffer="))
                N = a.fromFirstOccurrenceOf("=", false, false).getIntValue();
            if (a.startsWith("--secs="))
                secs = a.fromFirstOccurrenceOf("=", false, false).getDoubleValue();
            if (a.startsWith("--only="))
                only = a.fromFirstOccurrenceOf("=", false, false).toStdString();
        }
        cases();
        a = std::make_unique<RiemannProcessor>();
        b = std::make_unique<RiemannProcessor>();
        sound = std::make_unique<Sound>(*a, *b, N);
        window = std::make_unique<Window>(a->createEditor());
        file.open(out);
        phase = 0;
        at = juce::Time::getMillisecondCounterHiRes() + 6000; // the page loads
        startTimer(20);
    }
    void shutdown() override
    {
        window.reset();
        sound.reset();
        a.reset();
        b.reset();
    }

  private:
    void cases()
    {
        auto fixed = [](double v) { return std::function<double(double)>([v](double) { return v; }); };
        const std::vector<std::pair<std::string, std::string>> presets = {{"Prime cascade", "pcascade"}, {"Primes as an echo", "primecho"}, {"Pluck", "pluck"}, {"Trance arp", "trance"}, {"Pulse", "pulse"}, {"Supersaw pad", "pad"}};
        for (double bpm : {90.0, 124.0, 140.0, 174.0})
            for (auto &[name, id] : presets)
                list.push_back({"song " + std::to_string(int(bpm)) + " " + name, id, fixed(bpm), secs, true, true, 0, 0, {}, bpm});
        // a minute, for drift
        list.push_back({"minute 124 Trance arp", "trance", fixed(124), 60, true, true, 0, 0, {}, 124});
        list.push_back({"minute 174 Primes as an echo", "primecho", fixed(174), 60, true, true, 0, 0, {}, 174});
        // a loop of a bar and a half at 140 (its end off the bar), and one of 2 bars at 90
        list.push_back({"loop 140 1.5 bars Pluck", "pluck", fixed(140), secs, true, true, 0, 6, {}, 140});
        list.push_back({"loop 90 2 bars Trance arp", "trance", fixed(90), secs, true, true, 0, 8, {}, 90});
        // the tempo moves: a ramp from 90 to 174 and steps between the four
        list.push_back({"ramp 90 to 174 Trance arp", "trance", [s = secs](double t) { return 90 + 84 * std::min(1.0, t / s); }, secs, true, true, 0, 0, {}, 0});
        list.push_back({"steps 90/124/140/174 Pulse", "pulse", [](double t) { const double v[] = {90, 124, 140, 174}; return v[int(t / 4) % 4]; }, secs, true, true, 0, 0, {}, 0});
        // the host's own notes (a clip): C, E flat, G for a bar and a half, then G, B flat, D on the third beat of bar 3
        const std::vector<std::pair<double, int>> clip = {{0, 60}, {0, 63}, {0, 67}, {6, -60}, {6, -63}, {6, -67}, {10, 67}, {10, 70}, {10, 74}, {15.5, -67}, {15.5, -70}, {15.5, -74}};
        for (double bpm : {90.0, 140.0})
            for (auto &[name, id] : std::vector<std::pair<std::string, std::string>>{{"Trance arp", "trance"}, {"Pluck", "pluck"}, {"Supersaw pad", "pad"}, {"Primes as an echo", "primecho"}})
                list.push_back({"clip " + std::to_string(int(bpm)) + " " + name, id, fixed(bpm), secs, false, true, 0, 0, clip, bpm});
        // the plugin's own clock: the host stands still, Fm7 held on the face's keys (Play waits for the host since 5 Dec)
        list.push_back({"own clock Pluck", "pluck", fixed(124), secs, false, false, 0, 0, {}, 124, {53, 56, 60, 63}});
        list.push_back({"own clock Prime cascade", "pcascade", fixed(124), secs, false, false, 0, 0, {}, 124, {53, 56, 60, 63}});
        if (!only.empty())
        {
            std::vector<Case> keep;
            for (auto &c : list)
                if (c.name.find(only) != std::string::npos)
                    keep.push_back(c);
            list = keep;
        }
    }
    /** run a script in the page; `then` gets its answer on the message thread, and the timer waits for it */
    void js(const juce::String &script, std::function<void(const juce::var &)> then)
    {
        auto *w = findWeb(window.get());
        if (!w)
        {
            then({});
            return;
        }
        busy = true;
        w->evaluateJavascript(script, [this, then](juce::WebBrowserComponent::EvaluationResult r) {
            juce::var v;
            if (auto *x = r.getResult())
                v = *x;
            then(v);
            busy = false;
        });
    }
    void ask(RiemannProcessor::Ask::Kind k, int midi = 69)
    {
        RiemannProcessor::Ask x;
        x.kind = k;
        x.midi = midi;
        std::snprintf(x.id, sizeof x.id, "k%d", midi);
        std::lock_guard<std::mutex> l(sound->lock);
        sound->asks.push_back(x);
    }
    void timerCallback() override
    {
        if (busy || juce::Time::getMillisecondCounterHiRes() < at)
            return;
        if (phase == 0)
        {
            js(PROBE, [](const juce::var &v) { std::cout << "probe: " << v.toString() << std::endl; });
            phase = 1;
            return;
        }
        if (phase == 1) // set the next case up: everything stopped, the program, a moment for the window
        {
            if (index >= list.size())
            {
                stopTimer();
                file.close();
                quit();
                return;
            }
            const auto &c = list[index];
            ask(RiemannProcessor::Ask::allOff);
            {
                std::lock_guard<std::mutex> l(sound->lock);
                sound->song = Song{};
                sound->song.playing = false;
                sound->program = presetAt(c.preset.c_str());
                sound->play = 0;
            }
            phase = 2;
            at = juce::Time::getMillisecondCounterHiRes() + 1500;
        }
        else if (phase == 2) // start
        {
            js(RESET, [this](const juce::var &v) {
                info = v.toString();
                const auto &c = list[index];
                {
                    std::lock_guard<std::mutex> l(sound->outLock);
                    sound->notes.clear();
                }
                started = epochMs();
                {
                    std::lock_guard<std::mutex> l(sound->lock);
                    Song s;
                    s.bpm = c.bpm;
                    s.loopStart = c.loopStart;
                    s.loopEnd = c.loopEnd;
                    s.playing = c.hostRuns;
                    s.clip = c.clip;
                    sound->song = s;
                    sound->fresh = true;
                    if (c.play)
                        sound->play = 1;
                }
                for (int m : c.hand)
                    ask(RiemannProcessor::Ask::noteOn, m);
                phase = 3;
                at = juce::Time::getMillisecondCounterHiRes() + c.secs * 1000;
            });
        }
        else if (phase == 3) // read, write, next
        {
            js(READ, [this](const juce::var &v) {
                const auto &c = list[index];
                std::vector<std::pair<double, int>> n;
                {
                    std::lock_guard<std::mutex> l(sound->outLock);
                    n = sound->notes;
                }
                std::string ns;
                for (auto &[t, m] : n)
                    ns += (ns.empty() ? "" : ",") + ("[" + juce::String(t, 2) + "," + juce::String(m) + "]").toStdString();
                file << "{\"name\":\"" << c.name << "\",\"bpm\":" << c.tempoForGrid << ",\"buffer\":" << N << ",\"start\":" << juce::String(started, 2) << ",\"info\":" << info << ",\"notes\":[" << ns << "],\"T\":" << v.toString() << "}\n";
                file.flush();
                std::cout << c.name << ": " << n.size() << " notes; slowest processBlock " << sound->worstLate << " ms" << std::endl;
                ++index;
                phase = 1;
                at = juce::Time::getMillisecondCounterHiRes() + 10;
            });
        }
    }

    std::unique_ptr<RiemannProcessor> a, b;
    std::unique_ptr<Sound> sound;
    std::unique_ptr<Window> window;
    std::vector<Case> list;
    size_t index = 0;
    int phase = 0, N = 512;
    double at = 0, secs = 20, started = 0;
    std::string out = "mika.jsonl", only;
    std::atomic<bool> busy{false};
    juce::String info;
    std::ofstream file;
};
} // namespace

START_JUCE_APPLICATION(App)
