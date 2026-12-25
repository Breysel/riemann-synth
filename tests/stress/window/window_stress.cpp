// The plugin's window under stress, the way hosts treat it: the real editor (plugin/src/Editor.cpp, the web face in a
// juce::WebBrowserComponent) with the processor behind it, its processBlock on its own thread at the speed of a sound
// card, under a virtual screen on Linux. Messages from the page go in through the web view itself
// (evaluateJavascript, then window.__JUCE__.backend.emitEvent("rs", ...)), so they take the face's own path; where it
// matters the page's own controls are worked (a key pressed, a knob turned by its arrow keys).
//
//   window-stress [--checks=1,2,3,4,5,6] [--cycles=200] [--idle=120] [--pairs=12] [--seed=1] [--budget=570]
//                 [--shots=DIR] [--allow=id,id] [--only=id,id] [--skip=id,id] [--raw]
//
// One line per check: PASS, FAIL or KNOWN (a failure named in --allow), with its numbers; the exit code is 1 if a
// check failed, 3 if something hung. tests/stress/window/run.sh runs it under xvfb and also fails on a JUCE assertion,
// a leak report or a sanitizer report on stderr. Nothing here changes the plugin.
#include "../../../plugin/src/Processor.h"
#include "../../../plugin/src/Settings.h"

#include <juce_gui_extra/juce_gui_extra.h>

#include <dirent.h>
#include <time.h>
#include <unistd.h>

#include <array>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <iostream>
#include <memory>
#include <mutex>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace
{
/** a preset by its id: the list's order is the owner's and may change, the ids don't */
int presetAt(const char *id)
{
    for (size_t i = 0; i < riemann::presets().size(); ++i)
        if (std::string(riemann::presets()[i].id) == id)
            return int(i);
    return 0;
}
const int REF = presetAt("pad");      // Supersaw pad: groove Held, decay "holds", release 0.251 s: a note sounds until it is let go
const int OTHER = presetAt("trance"); // Trance arp: another groove, for the second instance and a host's program change
const int BELL = presetAt("glass");   // Glass bell

const char *const NOTHING_NEW = R"({"latest":{"version":"0.0.1"}})"; // kept from the start, so that no window asks the real brumm.club

double ms() { return juce::Time::getMillisecondCounterHiRes(); }
void sleepMs(double t)
{
    if (t > 0)
        juce::Thread::sleep(int(t));
}

// ---------- the run's settings and results ----------
struct Args
{
    std::set<int> checks{1, 2, 3, 4, 5, 6};
    int cycles = 200, idle = 120, pairs = 12, budget = 570;
    unsigned seed = 1;
    juce::String shots;
    std::set<juce::String> allow, only, skip;
    bool raw = false;
} args;

std::mutex outLock;
int passed = 0, failed = 0, knownFails = 0;
const double started = ms();

void say(const juce::String &s)
{
    std::lock_guard<std::mutex> l(outLock);
    std::cout << s << std::endl;
}
/** where the run is, on stderr, so a crash or a sanitizer report in the log says what was being done */
void step(const juce::String &s)
{
    std::lock_guard<std::mutex> l(outLock);
    std::cerr << "[step " << juce::String((ms() - started) / 1000, 1) << " s] " << s << std::endl;
}
void result(const juce::String &id, bool ok, const juce::String &what)
{
    const bool allowed = !ok && args.allow.count(id) > 0;
    {
        std::lock_guard<std::mutex> l(outLock);
        (ok ? passed : allowed ? knownFails : failed)++;
    }
    say(juce::String(ok ? "PASS   " : allowed ? "KNOWN  " : "FAIL   ") + id.paddedRight(' ', 24) + " " + what);
}
juce::String num(double x, int places = 1) { return places <= 0 ? juce::String(juce::roundToInt(x)) : juce::String(x, places); }
bool wanted(const juce::String &id) { return (args.only.empty() || args.only.count(id)) && !args.skip.count(id); }

// ---------- what the process holds ----------
long rssKb()
{
    std::ifstream s("/proc/self/statm");
    long size = 0, rss = 0;
    s >> size >> rss;
    return rss * sysconf(_SC_PAGESIZE) / 1024;
}
int countDir(const char *path)
{
    int n = 0;
    if (DIR *d = opendir(path))
    {
        while (auto *e = readdir(d))
            if (e->d_name[0] != '.')
                ++n;
        closedir(d);
    }
    return n;
}
int fds() { return countDir("/proc/self/fd") - 1; } // less the one reading the directory
int pipes()
{
    int n = 0;
    if (DIR *d = opendir("/proc/self/fd"))
    {
        while (auto *e = readdir(d))
        {
            char link[256] = {};
            const auto path = std::string("/proc/self/fd/") + e->d_name;
            if (readlink(path.c_str(), link, sizeof(link) - 1) > 0 && std::strncmp(link, "pipe:", 5) == 0)
                ++n;
        }
        closedir(d);
    }
    return n;
}
int threads() { return countDir("/proc/self/task"); }
struct Procs
{
    int children = 0, zombies = 0, webkit = 0, orphans = 0; // orphans: WebKit processes of ours whose parent is gone
    juce::String names;
};
/** this process's children, and every WebKit process in its process group (the web views' helpers) */
Procs procs()
{
    Procs r;
    const pid_t me = getpid(), group = getpgrp();
    if (DIR *d = opendir("/proc"))
    {
        while (auto *e = readdir(d))
        {
            if (!std::isdigit((unsigned char)e->d_name[0]))
                continue;
            std::ifstream s(std::string("/proc/") + e->d_name + "/stat");
            std::string all;
            std::getline(s, all);
            const auto open = all.find('('), close = all.rfind(')');
            if (open == std::string::npos || close == std::string::npos)
                continue;
            const std::string name = all.substr(open + 1, close - open - 1);
            std::istringstream rest(all.substr(close + 2));
            char state = 0;
            int ppid = 0, pgrp = 0;
            rest >> state >> ppid >> pgrp;
            if (ppid == me)
            {
                ++r.children;
                if (state == 'Z')
                    ++r.zombies;
            }
            if (pgrp == group && name.find("WebKit") != std::string::npos)
            {
                ++r.webkit;
                if (ppid == 1)
                    ++r.orphans;
                r.names << (r.names.isEmpty() ? "" : ", ") << juce::String(name) << " " << e->d_name << " (parent " << ppid << ", " << juce::String::charToString(juce::juce_wchar(state)) << ")";
            }
        }
        closedir(d);
    }
    return r;
}
void shot(const juce::String &name)
{
    if (args.shots.isEmpty())
        return;
    const auto file = juce::File(args.shots).getChildFile(name + ".png");
    const auto cmd = "import -window root '" + file.getFullPathName() + "' 2>/dev/null";
    if (std::system(cmd.toRawUTF8()) == 0)
        say("       picture: " + file.getFullPathName());
}

// ---------- the message thread, from the driver's ----------
void onMsg(std::function<void()> fn, const juce::String &what = "the message thread", int timeoutMs = 30000)
{
    auto done = std::make_shared<juce::WaitableEvent>();
    auto job = std::make_shared<std::function<void()>>(std::move(fn));
    const double t0 = ms();
    juce::MessageManager::callAsync([done, job] {
        (*job)();
        done->signal();
    });
    if (!done->wait(timeoutMs))
    {
        say("FAIL   hang                     " + what + " did not answer in " + juce::String(timeoutMs / 1000) + " s");
        std::fflush(stdout);
        std::_Exit(3);
    }
    if (ms() - t0 > 5000)
        step("slow: " + what + " took " + num((ms() - t0) / 1000, 1) + " s");
}

// ---------- the sound card ----------
class Sound : public juce::Thread
{
  public:
    Sound(RiemannProcessor &p, unsigned seed) : juce::Thread("sound"), synth(p), rng(seed)
    {
        synth.setRateAndBufferSizeDetails(48000, 512);
        synth.prepareToPlay(48000, 512);
        startThread(juce::Thread::Priority::high);
    }
    ~Sound() override { stopThread(8000); }

    void send(const juce::MidiMessage &m)
    {
        const juce::ScopedLock l(lock);
        pending.push_back(m);
    }
    struct Window
    {
        float peak = 0;
        long long bad = 0, over = 0, blocks = 0;
    };
    /** the output since the last call: its peak, how many samples were not finite, how many over 1 */
    Window take()
    {
        Window w;
        w.peak = peak.exchange(0);
        w.bad = bad.exchange(0);
        w.over = over.exchange(0);
        w.blocks = blocks.exchange(0);
        return w;
    }
    std::atomic<long long> badEver{0}, automated{0}, blocksEver{0};
    std::atomic<int> background{0}; // a host's notes, one every so many blocks; 0: none
    std::atomic<bool> automate{false}, reprepare{false};
    std::atomic<bool> paused{false}; // a host that has stopped calling processBlock (its engine stopped, the track asleep)
    std::atomic<double> worst{0}, worstCpu{0}; // the slowest processBlock: by the clock, and in this thread's own CPU time

  private:
    void run() override
    {
        juce::AudioBuffer<float> buffer(2, 512);
        auto next = ms();
        long long k = 0;
        std::vector<std::pair<int, long long>> bg;
        std::uniform_int_distribution<int> pick(48, 72);
        std::uniform_real_distribution<float> unit(0, 1);
        while (!threadShouldExit())
        {
            if (reprepare.exchange(false))
                synth.prepareToPlay(48000, 512);
            if (paused)
            {
                next = ms();
                juce::Thread::sleep(5);
                continue;
            }
            juce::MidiBuffer midi;
            {
                const juce::ScopedLock l(lock);
                for (auto &m : pending)
                    midi.addEvent(m, 0);
                pending.clear();
            }
            const int every = background.load();
            for (auto it = bg.begin(); it != bg.end();)
                if (every == 0 || it->second <= k)
                {
                    midi.addEvent(juce::MidiMessage::noteOff(2, it->first), 0);
                    it = bg.erase(it);
                }
                else
                    ++it;
            if (every > 0 && k % every == 0)
            {
                const int n = pick(rng);
                midi.addEvent(juce::MidiMessage::noteOn(2, n, juce::uint8(90)), 0);
                bg.push_back({n, k + juce::jmax(1, every * 2 / 3)});
            }
            if (automate)
            {
                // as a VST3 host's automation arrives: on the sound's thread, before the block
                auto &ps = synth.getParameters();
                ps[int(rng() % unsigned(ps.size()))]->setValueNotifyingHost(unit(rng));
                ++automated;
            }
            const auto t0 = ms();
            timespec c0{}, c1{};
            clock_gettime(CLOCK_THREAD_CPUTIME_ID, &c0);
            synth.processBlock(buffer, midi);
            clock_gettime(CLOCK_THREAD_CPUTIME_ID, &c1);
            const double took = ms() - t0, cpu = double(c1.tv_sec - c0.tv_sec) * 1000 + double(c1.tv_nsec - c0.tv_nsec) / 1e6;
            if (took > worst)
                worst = took;
            if (cpu > worstCpu)
                worstCpu = cpu;
            float m = 0;
            long long b = 0, o = 0;
            for (int c = 0; c < 2; ++c)
            {
                const float *x = buffer.getReadPointer(c);
                for (int i = 0; i < 512; ++i)
                    if (!std::isfinite(x[i]))
                        ++b;
                    else
                    {
                        const float a = std::abs(x[i]);
                        m = std::max(m, a);
                        if (a > 1.f)
                            ++o;
                    }
            }
            for (float p = peak.load(); m > p && !peak.compare_exchange_weak(p, m);)
            {
            }
            bad += b;
            badEver += b;
            over += o;
            ++blocks;
            ++blocksEver;
            ++k;
            next += 512.0 / 48.0;
            if (next < ms() - 50) // fell behind (a sanitizer build): go on from now
                next = ms();
            juce::Time::waitForMillisecondCounter(juce::uint32(next));
        }
    }

    RiemannProcessor &synth;
    std::mt19937 rng;
    juce::CriticalSection lock;
    std::vector<juce::MidiMessage> pending;
    std::atomic<float> peak{0};
    std::atomic<long long> bad{0}, over{0}, blocks{0};
};

/** what a host hears from the plugin: gestures begun and ended, per parameter */
struct Gestures : juce::AudioProcessorListener
{
    std::atomic<int> begins{0}, ends{0}, nested{0}, unmatched{0}, display{0};
    std::array<std::atomic<int>, 64> open{};
    void audioProcessorParameterChanged(juce::AudioProcessor *, int, float) override {}
    void audioProcessorChanged(juce::AudioProcessor *, const ChangeDetails &) override { ++display; }
    void audioProcessorParameterChangeGestureBegin(juce::AudioProcessor *, int i) override
    {
        ++begins;
        if (open[size_t(i)]++ > 0)
            ++nested;
    }
    void audioProcessorParameterChangeGestureEnd(juce::AudioProcessor *, int i) override
    {
        ++ends;
        if (--open[size_t(i)] < 0)
        {
            ++unmatched;
            open[size_t(i)] = 0;
        }
    }
    int stillOpen() const
    {
        int n = 0;
        for (auto &o : open)
            n += o.load();
        return n;
    }
};

class HostWindow : public juce::DocumentWindow
{
  public:
    HostWindow(const juce::String &name, juce::Component *editor, int x) : DocumentWindow(name, juce::Colours::black, 0, true)
    {
        setUsingNativeTitleBar(true);
        setContentNonOwned(editor, true);
        setTopLeftPosition(x, 0);
        setVisible(true);
    }
    void closeButtonPressed() override {}
};

/** one instance of the plugin, as a host keeps it: the processor, its sound card, and its window when open */
struct Plugin
{
    Plugin(const juce::String &n, unsigned seed) : name(n)
    {
        proc = std::make_unique<RiemannProcessor>();
        proc->juce::AudioProcessor::addListener(&gestures);
        sound = std::make_unique<Sound>(*proc, seed);
    }
    ~Plugin()
    {
        jassert(editor == nullptr);
        sound.reset();
        proc->juce::AudioProcessor::removeListener(&gestures);
        proc.reset();
    }
    juce::WebBrowserComponent *web() const
    {
        if (editor != nullptr)
            for (auto *c : editor->getChildren())
                if (auto *w = dynamic_cast<juce::WebBrowserComponent *>(c))
                    return w;
        return nullptr;
    }
    juce::String name;
    std::unique_ptr<RiemannProcessor> proc;
    std::unique_ptr<Sound> sound;
    Gestures gestures;
    juce::AudioProcessorEditor *editor = nullptr; // the host's to delete
    std::unique_ptr<HostWindow> window;
};

// all on the message thread
void createEditor(Plugin &p)
{
    p.editor = p.proc->createEditorAndMakeActive(); // as a host's wrapper does
    if (p.editor == nullptr)
        say("FAIL   harness                  createEditorIfNeeded() gave no editor for " + p.name);
}
void showEditor(Plugin &p, int x) { p.window = std::make_unique<HostWindow>("Riemann Synth " + p.name, p.editor, x); }
void closeEditor(Plugin &p)
{
    if (p.window)
    {
        p.window->clearContentComponent();
        p.window.reset();
    }
    if (p.editor != nullptr)
        p.proc->editorBeingDeleted(p.editor); // as JUCE's plugin wrappers do before they delete an editor
    delete p.editor;
    p.editor = nullptr;
}
double openEditor(Plugin &p, int x = 0)
{
    double took = 0;
    onMsg(
        [&] {
            const double t0 = ms();
            createEditor(p);
            showEditor(p, x);
            took = ms() - t0;
        },
        "opening the editor");
    return took;
}
double shutEditor(Plugin &p)
{
    double took = 0;
    onMsg(
        [&] {
            const double t0 = ms();
            closeEditor(p);
            took = ms() - t0;
        },
        "closing the editor");
    return took;
}

// ---------- the page ----------
struct Js
{
    bool ok = false;
    juce::var value;
    juce::String error;
};
Js js(Plugin &p, const juce::String &script, int timeoutMs = 8000)
{
    struct State
    {
        juce::WaitableEvent done;
        Js r;
    };
    auto st = std::make_shared<State>();
    bool sent = false;
    onMsg(
        [&] {
            if (auto *w = p.web())
            {
                sent = true;
                w->evaluateJavascript(script, [st](juce::WebBrowserComponent::EvaluationResult r) {
                    if (auto *v = r.getResult())
                    {
                        st->r.ok = true;
                        st->r.value = *v;
                    }
                    else if (auto *e = r.getError())
                        st->r.error = e->message.isEmpty() ? juce::String("error") : e->message;
                    st->done.signal();
                });
            }
        },
        "evaluateJavascript");
    if (!sent)
        return {false, {}, "no web view"};
    if (!st->done.wait(timeoutMs))
        return {false, {}, "no answer from the page"};
    return st->r;
}
juce::var jsJson(Plugin &p, const juce::String &script)
{
    const auto r = js(p, script);
    return r.ok ? juce::JSON::parse(r.value.toString()) : juce::var();
}

// E(m): the face's own way to tell the plugin something (window.__JUCE__.backend.emitEvent, unwrapped by the tap)
const juce::String E = "const E = (m) => (window.__rsEmit || ((id, x) => window.__JUCE__.backend.emitEvent(id, x)))('rs', m);\n";
void emit(Plugin &p, const juce::String &body) { js(p, "(() => {" + E + body + "; return 'ok'; })()"); }

/** A tap on the page's end of the channel: counts what comes and goes, keeps the last 'state', catches what the face's
    own listener throws. Installed as soon as the page exists. */
const juce::String TAP = R"((() => {
  if (!String(location.href).startsWith('juce:')) return 'notyet';
  const b = window.__JUCE__ && window.__JUCE__.backend;
  if (!b || !document.querySelector('[data-synth]')) return 'nobackend';
  if (window.__rsTap) return 'already';
  const T = window.__rsTap = { at: performance.now(), in: {}, out: {}, errors: [], lastHello: -1, firstState: -1, lastState: -1,
    firstNowHits: -1, nowSinceState: 0, maxHits: 0, hits: 0, state: null };
  const orig = b.emitByBackend.bind(b);
  b.emitByBackend = (id, s) => {
    let m = null; try { m = JSON.parse(s); } catch (e) {}
    if (id === 'rs' && m && typeof m === 'object') {
      T.in[m.t] = (T.in[m.t] || 0) + 1;
      if (m.t === 'state') { T.lastState = performance.now(); if (T.firstState < 0) T.firstState = T.lastState; T.state = m; T.nowSinceState = 0; }
      if (m.t === 'now') { const h = (m.hits || []).length; if (T.nowSinceState++ === 0 && T.lastState >= 0 && T.firstNowHits < 0) T.firstNowHits = h; T.maxHits = Math.max(T.maxHits, h); T.hits += h; }
    }
    try { return orig(id, s); } catch (err) { T.errors.push(String((err && err.message) || err)); throw err; }
  };
  const emit = b.emitEvent.bind(b);
  window.__rsEmit = emit;
  b.emitEvent = (id, m) => { if (id === 'rs' && m && typeof m === 'object') { T.out[m.t] = (T.out[m.t] || 0) + 1; if (m.t === 'hello') T.lastHello = performance.now(); } return emit(id, m); };
  window.addEventListener('error', (e) => T.errors.push('window: ' + e.message));
  return 'installed';
})())";
const juce::String READ_TAP = R"(JSON.stringify((() => { const T = window.__rsTap; if (!T) return null;
  return { in: T.in, out: T.out, errors: T.errors, now: performance.now(), at: T.at, lastHello: T.lastHello, firstState: T.firstState,
    lastState: T.lastState, firstNowHits: T.firstNowHits, maxHits: T.maxHits, hits: T.hits,
    held: T.state ? T.state.held : null, hold: T.state ? T.state.hold : null }; })()))";
/** what the face shows: its settings, preset, notes held and so on */
const juce::String PAGE = R"(JSON.stringify((() => { const r = document.querySelector('[data-synth]'); if (!r || !r.synth) return null;
  const S = r.synth.state, P = r.synth.params;
  const k60 = r.querySelector('[data-key="0"]');
  return { P, preset: S.preset, last: S.last, playing: S.playing, hold: S.hold, held: [...S.held.entries()], groove: S.groove,
    arp: S.arp, up: S.up, notes: S.notes, prog: S.prog, octave: S.octave, title: (r.querySelector('#rs-pTitle') || {}).textContent,
    keyOn: k60 ? k60.classList.contains('on') : null }; })()))";

struct Link
{
    bool tapped = false, linked = false;
    double tapMs = -1, stateMs = -1; // from t0
    int errors = 0;
};
bool installTap(Plugin &p, double t0, int timeoutMs, Link &l)
{
    while (ms() - t0 < timeoutMs)
    {
        const auto r = js(p, TAP, 4000);
        const auto s = r.value.toString();
        if (s == "installed" || s == "already")
        {
            l.tapped = true;
            l.tapMs = ms() - t0;
            return true;
        }
        sleepMs(4);
    }
    return false;
}
/** the face has heard the plugin: it stops saying hello once it has its 'state' (it says hello every 400 ms till then) */
Link waitLinked(Plugin &p, double t0, int timeoutMs)
{
    Link l;
    if (!installTap(p, t0, timeoutMs, l))
        return l;
    while (ms() - t0 < timeoutMs)
    {
        const auto t = jsJson(p, READ_TAP);
        if (t.isObject())
        {
            const double now = t["now"], lastHello = t["lastHello"], firstState = t["firstState"], at = t["at"];
            l.errors = t["errors"].size();
            if (firstState >= 0 && l.stateMs < 0)
                l.stateMs = (ms() - t0) - (now - firstState);
            const bool heard = firstState >= 0 || lastHello < 0;
            if (heard && now - std::max(at, lastHello) > 450 && (lastHello < 0 || lastHello < double(t["lastState"])))
            {
                l.linked = true;
                if (l.stateMs < 0)
                    l.stateMs = l.tapMs;
                return l;
            }
        }
        sleepMs(50);
    }
    return l;
}
int tapErrors(Plugin &p)
{
    const auto t = jsJson(p, READ_TAP);
    return t.isObject() ? t["errors"].size() : -1;
}

// ---------- the plugin's side ----------
int notesOf(Plugin &p) { return p.proc->notes.load(); }
int heldOf(Plugin &p) { return p.proc->held.load(); }
size_t faceHeldOf(Plugin &p)
{
    size_t n = 0;
    onMsg([&] { n = p.proc->faceHeld.size(); });
    return n;
}
double releaseOf(Plugin &p)
{
    double r = 0;
    onMsg([&] { r = double(p.proc->settings()["release"]); });
    return r;
}
/** waits until the sound has made this many milliseconds of audio (a sanitizer build makes it slower than real time) */
void waitAudio(Plugin &p, double audioMs)
{
    const long long until = p.sound->blocksEver.load() + (long long)(audioMs / 1000 * 48000 / 512) + 1;
    const double t0 = ms();
    while ((p.sound->blocksEver.load() < until || ms() - t0 < audioMs) && ms() - t0 < 30000)
        sleepMs(10);
}
/** waits for the sound's notes and the player's held notes to come to nothing, for up to maxMs of audio; what is left */
std::pair<int, int> waitSilent(Plugin &p, double maxMs)
{
    const long long until = p.sound->blocksEver.load() + (long long)(maxMs / 1000 * 48000 / 512) + 1;
    const double t0 = ms();
    while ((notesOf(p) > 0 || heldOf(p) > 0) && (p.sound->blocksEver.load() < until || ms() - t0 < maxMs) && ms() - t0 < 30000)
        sleepMs(25);
    waitAudio(p, 30);
    return {notesOf(p), heldOf(p)};
}
double releaseWait(Plugin &p) { return std::min(8000.0, releaseOf(p) * 1400 + 500); }

/** what the face shows against what the plugin has: names of the settings that differ */
juce::StringArray mismatches(Plugin &p, juce::var *pageOut = nullptr)
{
    juce::StringArray bad;
    const auto page = jsJson(p, PAGE);
    if (pageOut)
        *pageOut = page;
    if (!page.isObject())
        return {"no page"};
    juce::var mine;
    juce::String preset;
    onMsg([&] {
        mine = p.proc->settings();
        preset = riemann::presets()[size_t(p.proc->program.load())].id;
    });
    auto near = [](double a, double b) { return std::abs(a - b) <= 1e-6 * std::max({1.0, std::abs(a), std::abs(b)}); };
    for (auto *k : {"height", "shape", "bright", "phase", "attack", "decay", "release", "width", "reverb", "size", "echo", "etime", "voices", "late", "follow"})
        if (!near(double(page["P"][k]), double(mine[k])))
            bad.add(juce::String(k) + " " + page["P"][k].toString() + "/" + mine[k].toString());
    if (page["groove"].toString() != mine["groove"].toString())
        bad.add("groove " + page["groove"].toString() + "/" + mine["groove"].toString());
    for (auto *k : {"order", "rhythm", "rate", "oct"})
        if (page["arp"][k].toString() != mine[k].toString())
            bad.add(juce::String(k) + " " + page["arp"][k].toString() + "/" + mine[k].toString());
    if (int(page["up"]) != int(mine["up"]))
        bad.add("up " + page["up"].toString() + "/" + mine["up"].toString());
    if (page["last"].toString() != preset)
        bad.add("preset " + page["last"].toString() + "/" + preset);
    return bad;
}

void setParam(Plugin &p, const char *id, float x)
{
    onMsg([&] {
        if (auto *q = p.proc->params.getParameter(id))
            q->setValueNotifyingHost(x);
    });
}
float paramOf(Plugin &p, const char *id)
{
    float x = -1;
    onMsg([&] {
        if (auto *q = p.proc->params.getParameter(id))
            x = q->getValue();
    });
    return x;
}

/** After something was done to it: did the sound stay finite and under 1, can every note the face started be stopped,
    and does it still play a note from the host and one from the face? */
struct Health
{
    Sound::Window during;
    std::pair<int, int> stuck{0, 0}, after{0, 0};
    float host = 0, face = -1; // face: under zero when there was no face to play a note from
    long long badAfter = 0;
    bool reprepared = false;
    bool ok(bool faceOpen) const
    {
        return during.bad == 0 && during.over == 0 && during.peak <= 1.f && stuck.first == 0 && stuck.second == 0 && host > 1e-3f && badAfter == 0 && (!faceOpen || face > 1e-3f) && after.first == 0 && after.second == 0;
    }
    juce::String text() const
    {
        return "out max " + num(during.peak, 3) + ", non-finite " + juce::String(during.bad) + ", over 1 " + juce::String(during.over) + "; after alloff: " + juce::String(stuck.first) + " notes, " + juce::String(stuck.second) + " held; host note peak " + num(host, 3) + (face >= 0 ? ", face note peak " + num(face, 3) : juce::String()) + (badAfter ? ", non-finite after " + juce::String(badAfter) : juce::String()) + (after.first || after.second ? ", left after the test notes " + juce::String(after.first) : juce::String()) + (reprepared ? " (prepareToPlay to recover)" : "");
    }
};
Health health(Plugin &p, const Sound::Window &during, bool faceOpen)
{
    Health h;
    h.during = during;
    if (faceOpen)
        emit(p, "E({ t: 'stop' }); E({ t: 'alloff' })");
    else
        p.sound->send(juce::MidiMessage::allNotesOff(1));
    h.stuck = waitSilent(p, releaseWait(p));
    onMsg([&] { p.proc->applyPreset(REF); });
    sleepMs(60);
    p.sound->take();
    p.sound->send(juce::MidiMessage::noteOn(1, 60, juce::uint8(100)));
    sleepMs(350);
    auto w = p.sound->take();
    p.sound->send(juce::MidiMessage::noteOff(1, 60));
    h.host = w.peak;
    h.badAfter += w.bad;
    if (faceOpen)
    {
        sleepMs(400);
        p.sound->take();
        emit(p, "E({ t: 'on', id: 'probe', midi: 67, v: 0.8 })");
        sleepMs(350);
        w = p.sound->take();
        emit(p, "E({ t: 'off', id: 'probe' })");
        h.face = w.peak;
        h.badAfter += w.bad;
    }
    h.after = waitSilent(p, releaseWait(p));
    h.badAfter += p.sound->take().bad;
    if (h.badAfter > 0 || during.bad > 0)
    {
        // the sound went to NaN and stays there (its filters hold it): what a host's next prepareToPlay does
        p.sound->reprepare = true;
        sleepMs(100);
        p.sound->take();
        h.reprepared = true;
    }
    return h;
}

// ======================================================================================================================
// 1. open and close the editor many times
void checkOpenClose(Plugin &a)
{
    step("1. open and close " + juce::String(args.cycles) + " times");
    std::mt19937 rng(args.seed * 7 + 1);
    std::uniform_real_distribution<double> openFor(0, 2000);
    a.sound->background = 24;
    onMsg([&] { a.proc->applyPreset(REF); });
    long rss10 = 0, rssEnd = 0;
    int fd10 = 0, fdEnd = 0, th10 = 0, thEnd = 0, wk10 = 0, wkEnd = 0;
    std::vector<double> opens, closes, linkTimes;
    int early = 0, drags = 0, dragUnbalanced = 0, linkFails = 0, faceNotes = 0, zombies = 0, maxChildren = 0;
    juce::String trend;
    const auto base = procs();
    const double t0all = ms();
    for (int i = 0; i < args.cycles; ++i)
    {
        double stay = openFor(rng);
        if (i % 10 == 0)
            stay = 0; // gone at once
        else if (i % 10 == 1)
            stay = std::fmod(stay, 150); // before the page has loaded and said hello
        const bool drag = i % 5 == 3, play = i % 5 == 4;
        const double t0 = ms();
        opens.push_back(openEditor(a));
        if (drag || play)
        {
            const auto l = waitLinked(a, t0, 8000);
            if (!l.linked)
                ++linkFails;
            else
                linkTimes.push_back(l.stateMs);
            if (drag)
            {
                // mid-drag on a knob: grabbed and turned, and the window goes before the drop
                ++drags;
                emit(a, "E({ t: 'grab', k: 'height' }); for (let i = 0; i < 5; i++) E({ t: 'set', k: 'height', v: 900 + 40 * i }); E({ t: 'grab', k: 'width' }); E({ t: 'set', k: 'width', v: 1.2 })");
                sleepMs(30);
            }
            else
            {
                ++faceNotes;
                emit(a, "E({ t: 'on', id: 'k64', midi: 64, v: 0.8 })");
                sleepMs(80);
                emit(a, "E({ t: 'off', id: 'k64' })");
            }
        }
        sleepMs(stay - (ms() - t0));
        if (stay < 150)
            ++early;
        closes.push_back(shutEditor(a));
        sleepMs(20);
        if (a.gestures.stillOpen() != 0)
            ++dragUnbalanced;
        const auto pr = procs();
        zombies = std::max(zombies, pr.zombies);
        maxChildren = std::max(maxChildren, pr.children);
        if (i == 9 || i == args.cycles - 1 || (i + 1) % 50 == 0)
        {
            const long r = rssKb();
            trend << (trend.isEmpty() ? "" : ", ") << (i + 1) << ": " << juce::String(r / 1024.0, 1) << " MB/" << fds() << " fd";
            if (i == 9)
            {
                rss10 = r;
                fd10 = fds();
                th10 = threads();
                wk10 = pr.webkit;
            }
            if (i == args.cycles - 1)
            {
                rssEnd = r;
                fdEnd = fds();
                thEnd = threads();
                wkEnd = pr.webkit;
            }
        }
    }
    const double took = (ms() - t0all) / 1000;
    a.sound->background = 0;
    sleepMs(5000);
    const auto later = procs();
    auto mean = [](const std::vector<double> &v) { double s = 0; for (double x : v) s += x; return v.empty() ? 0.0 : s / double(v.size()); };
    auto most = [](const std::vector<double> &v) { double m = 0; for (double x : v) m = std::max(m, x); return m; };
    auto least = [](const std::vector<double> &v) { double m = 1e18; for (double x : v) m = std::min(m, x); return v.empty() ? -1.0 : m; };
    const int n = args.cycles;
    say("       " + juce::String(n) + " cycles in " + num(took, 0) + " s; open " + num(mean(opens), 0) + " ms mean, " + num(most(opens), 0) + " ms worst; close " + num(mean(closes), 0) + " ms mean, " + num(most(closes), 0) + " ms worst (message thread blocked that long)");
    say("       page linked after " + num(least(linkTimes), 0) + " ms at the soonest, " + num(mean(linkTimes), 0) + " ms mean; " + juce::String(early) + " cycles closed within 150 ms (before the page could say hello)");
    say("       RSS/fds by cycle: " + trend);
    result("1.survives", true, juce::String(n) + " cycles, " + juce::String(drags) + " closed mid-drag, " + juce::String(faceNotes) + " with face notes, sound thread and host notes running");
    result("1.links", linkFails == 0, juce::String(linkFails) + " of " + juce::String(drags + faceNotes) + " opens where the face never linked (8 s)");
    result("1.gestures", dragUnbalanced == 0 && a.gestures.unmatched == 0 && a.gestures.nested == 0,
           "gestures begun " + juce::String(a.gestures.begins.load()) + ", ended " + juce::String(a.gestures.ends.load()) + ", left open after a close " + juce::String(dragUnbalanced) + " times, nested " + juce::String(a.gestures.nested.load()) + ", unmatched ends " + juce::String(a.gestures.unmatched.load()));
    const double perCycle = double(rssEnd - rss10) / std::max(1, n - 10);
#if defined(__SANITIZE_ADDRESS__)
    const bool sanitized = true; // its quarantine holds freed memory back: RSS grows with it, up to its cap
#else
    const bool sanitized = false;
#endif
    result("1.memory", perCycle < 64 || sanitized, juce::String(sanitized ? "(AddressSanitizer build: not judged) " : "") + "RSS " + num(rss10 / 1024.0, 1) + " MB after 10 cycles, " + num(rssEnd / 1024.0, 1) + " MB after " + juce::String(n) + " (" + num(perCycle, 1) + " KB a cycle; limit 64)");
    result("1.fds", fdEnd - fd10 <= 4, "open files " + juce::String(fd10) + " after 10 cycles, " + juce::String(fdEnd) + " after " + juce::String(n) + " (" + num(double(fdEnd - fd10) / std::max(1, n - 10), 2) + " a cycle), " + juce::String(pipes()) + " of them pipes; no editor is open");
    result("1.threads+processes", thEnd - th10 <= 2 && later.webkit <= base.webkit && zombies == 0,
           "threads " + juce::String(th10) + " -> " + juce::String(thEnd) + "; WebKit processes of ours with no editor open: " + juce::String(base.webkit) + " before, " + juce::String(wk10) + " after 10 cycles, " + juce::String(wkEnd) + " after " + juce::String(n) + ", " + juce::String(later.webkit) + " 5 s later" + (later.webkit ? " (" + later.names + ")" : juce::String()) + "; zombies " + juce::String(zombies) + "; most children at once " + juce::String(maxChildren));
    const auto h = health(a, a.sound->take(), false);
    result("1.plays-after", h.ok(false), h.text());
}

// ======================================================================================================================
// 2. messages from the page: malformed, unexpected, floods, and with a busy host
struct Case
{
    juce::String id, what, js;
    std::function<bool(Plugin &, juce::String &)> extra; // a case's own expectation, after its messages
    int settle = 400;
    bool last = false; // it may take the whole process down: run after everything else
};

std::vector<Case> cases()
{
    std::vector<Case> all;
    all.push_back({"2.unknown-t", "unknown or odd kinds, and payloads that are no objects",
                   "E({ t: 'zzz' }); E({ t: '' }); E({}); E({ t: 42 }); E({ t: null }); E({ t: ['on'] }); E({ t: {} }); E({ t: 'ON', id: 'x', midi: 60 }); E(5); E('on'); E(null); E([1, 2, 3]); E(true); E({ t: 'state', p: {} }); E({ t: 'now' })"});
    all.push_back({"2.missing-fields", "every kind with its fields left out",
                   "E({ t: 'on' }); E({ t: 'off' }); E({ t: 'set' }); E({ t: 'grab' }); E({ t: 'drop' }); E({ t: 'preset' }); E({ t: 'prog' }); E({ t: 'hold' }); E({ t: 'play' }); E({ t: 'stop' }); E({ t: 'alloff' })"});
    all.push_back({"2.groove-missing", "'groove' with no fields (oct and up missing: 0)", "E({ t: 'groove' })"});
    all.push_back({"2.wrong-types", "strings for numbers, arrays and objects for strings, null",
                   "E({ t: 'on', id: 5, midi: '60', v: 'loud' }); E({ t: 'off', id: 5 }); E({ t: 'on', id: { a: 1 }, midi: [60], v: [] }); E({ t: 'off', id: { a: 1 } });"
                   "E({ t: 'on', id: null, midi: null, v: null }); E({ t: 'off', id: null }); E({ t: 'on', id: [1, 2], midi: { m: 60 }, v: {} }); E({ t: 'off', id: [1, 2] });"
                   "E({ t: 'set', k: 5, v: 'abc' }); E({ t: 'set', k: ['height'], v: {} }); E({ t: 'set', k: 'height', v: [1009] }); E({ t: 'set', k: 'width', v: true }); E({ t: 'set', k: 'shape', v: null });"
                   "E({ t: 'grab', k: {} }); E({ t: 'drop', k: [] }); E({ t: 'hold', on: 'yes' }); E({ t: 'hold', on: false }); E({ t: 'preset', id: ['glass'] }); E({ t: 'preset', id: { id: 'glass' } });"
                   "E({ t: 'groove', groove: 5, order: [], rhythm: {}, rate: null, oct: '2', up: '1' })"});
    all.push_back({"2.wrong-types-prog", "'prog' with steps of the wrong type", "E({ t: 'prog', steps: '1,2,3' }); E({ t: 'prog', steps: { a: 1 } }); E({ t: 'prog', steps: [[1], [2]] }); E({ t: 'prog', steps: [null, true] })",
                   [](Plugin &p, juce::String &why) {
                       std::vector<int> prog;
                       onMsg([&] { prog = p.proc->progression(); });
                       juce::String s;
                       for (int x : prog)
                           s << x << " ";
                       const int before = tapErrors(p);
                       emit(p, "E({ t: 'hello' })"); // what a reopened window does: the plugin's 'state' carries the chords
                       sleepMs(500);
                       const int after = tapErrors(p);
                       why = "progression now [" + s.trim() + "]; the face's listener threw " + juce::String(after - before) + " times on the next 'state'";
                       return after == before;
                   }});
    all.push_back({"2.huge-set", "'set' with 1e308 and 2^31 for every key, -1e308 for the linear knobs and the choices",
                   "for (const k of ['height', 'release', 'attack', 'width', 'bright', 'decay', 'size', 'etime', 'voices', 'oct', 'up', 'follow', 'late', 'groove', 'rate']) { E({ t: 'set', k, v: 1e308 }); E({ t: 'set', k, v: 2147483648 }); }"
                   "for (const k of ['width', 'decay', 'size', 'reverb', 'etime', 'voices', 'oct', 'up', 'follow', 'late', 'groove', 'rate']) E({ t: 'set', k, v: -1e308 })"});
    all.push_back({"2.choice-zero", "'set' etime 0, oct 0 (one below their lists)", "E({ t: 'set', k: 'etime', v: 0 }); E({ t: 'set', k: 'oct', v: 0 })"});
    all.push_back({"2.huge-midi", "'on' with midi 1e308, 2^31, -2^31-1", "E({ t: 'on', id: 'h1', midi: 1e308, v: 0.8 }); E({ t: 'on', id: 'h2', midi: 2147483648, v: 0.8 }); E({ t: 'on', id: 'h3', midi: -2147483649, v: 0.8 }); setTimeout(() => { E({ t: 'off', id: 'h1' }); E({ t: 'off', id: 'h2' }); E({ t: 'off', id: 'h3' }); }, 300)", nullptr, 600});
    all.push_back({"2.huge-velocity", "'on' with v 1e308 (finite in JSON, infinite as a float)", "E({ t: 'on', id: 'hv', midi: 60, v: 1e308 }); setTimeout(() => E({ t: 'off', id: 'hv' }), 300)", nullptr, 600});
    all.push_back({"2.big-velocity", "'on' with v 1e30 and -1e30", "E({ t: 'on', id: 'bv', midi: 60, v: 1e30 }); E({ t: 'on', id: 'bw', midi: 64, v: -1e30 }); setTimeout(() => { E({ t: 'off', id: 'bv' }); E({ t: 'off', id: 'bw' }); }, 300)", nullptr, 600});
    all.push_back({"2.negative-midi", "'on' with midi -1, -128, -1e6, -1e9", "E({ t: 'on', id: 'n1', midi: -1 }); E({ t: 'on', id: 'n2', midi: -128 }); E({ t: 'on', id: 'n3', midi: -1e6 }); E({ t: 'on', id: 'n4', midi: -1e9 }); setTimeout(() => { for (const id of ['n1', 'n2', 'n3', 'n4']) E({ t: 'off', id }); }, 300)", nullptr, 600});
    all.push_back({"2.midi-high", "'on' with midi 128, 1000, 12000", "E({ t: 'on', id: 'm1', midi: 128 }); E({ t: 'on', id: 'm2', midi: 1000 }); E({ t: 'on', id: 'm3', midi: 12000 }); setTimeout(() => { for (const id of ['m1', 'm2', 'm3']) E({ t: 'off', id }); }, 300)", nullptr, 600});
    all.push_back({"2.midi-1e9", "'on' with midi 1e9 (and 20000)", "E({ t: 'on', id: 'g1', midi: 1e9, v: 0.8 }); E({ t: 'on', id: 'g2', midi: 20000, v: 0.8 }); setTimeout(() => { E({ t: 'off', id: 'g1' }); E({ t: 'off', id: 'g2' }); }, 300)", nullptr, 600});
    all.push_back({"2.nan-velocity", "'on' with v 'NaN' and 'Infinity' (strings: JSON has no NaN)", "E({ t: 'on', id: 'nv', midi: 60, v: 'NaN' }); E({ t: 'on', id: 'iv', midi: 62, v: 'Infinity' }); E({ t: 'on', id: 'nm', midi: 'NaN', v: 0.5 }); setTimeout(() => { for (const id of ['nv', 'iv', 'nm']) E({ t: 'off', id }); }, 300)", nullptr, 600});
    all.push_back({"2.nan-set", "'set' release 'NaN', width '-Infinity', bright 'inf'", "E({ t: 'set', k: 'release', v: 'NaN' }); E({ t: 'set', k: 'width', v: '-Infinity' }); E({ t: 'set', k: 'bright', v: 'inf' }); E({ t: 'on', id: 'ns', midi: 60 }); setTimeout(() => E({ t: 'off', id: 'ns' }), 300)", nullptr, 600});
    all.push_back({"2.negative-set", "'set' bright -1 (a log knob's value below zero)", "E({ t: 'set', k: 'bright', v: -1 }); E({ t: 'on', id: 'nb', midi: 60 }); setTimeout(() => E({ t: 'off', id: 'nb' }), 300)", nullptr, 600});
    all.push_back({"2.non-ascii-id", "an id of 20 non-ASCII letters, on then off (JUCE's Linux web view reads past its buffer on such text)",
                   "const u = '\\u00e4'.repeat(20); E({ t: 'on', id: u, midi: 62 }); E({ t: 'off', id: u })", nullptr, 400, true});
    all.push_back({"2.nan-height", "'set' height 'NaN'", "E({ t: 'set', k: 'height', v: 'NaN' })", nullptr, 500, true});
    all.push_back({"2.negative-height", "'set' height -1", "E({ t: 'set', k: 'height', v: -1 })", nullptr, 500, true});
    all.push_back({"2.long-ids", "ids of 15, 16, 17, 100 and 10,000 bytes, each on then off",
                   "for (const n of [15, 16, 17, 100, 10000]) { const id = 'x'.repeat(n); E({ t: 'on', id, midi: 60 }); E({ t: 'off', id }); }",
                   [](Plugin &p, juce::String &why) {
                       const auto left = waitSilent(p, releaseWait(p));
                       why = "without alloff: " + juce::String(left.first) + " notes, " + juce::String(left.second) + " held";
                       return left.first == 0 && left.second == 0;
                   }});
    all.push_back({"2.long-id-collision", "two ids that differ only after byte 15: on A, on B, off A; B should still sound",
                   "E({ t: 'on', id: 'aaaaaaaaaaaaaaa1', midi: 60 }); E({ t: 'on', id: 'aaaaaaaaaaaaaaa2', midi: 64 }); setTimeout(() => E({ t: 'off', id: 'aaaaaaaaaaaaaaa1' }), 200)",
                   [](Plugin &p, juce::String &why) {
                       waitAudio(p, releaseWait(p));
                       const int n = notesOf(p), h = heldOf(p);
                       const size_t f = faceHeldOf(p);
                       why = "after off A: " + juce::String(n) + " notes sounding, " + juce::String(h) + " held by the player, " + juce::String(int(f)) + " the face's (B should be 1, 1, 1)";
                       return n == 1 && h == 1 && f == 1;
                   },
                   300});
    all.push_back({"2.on-without-off", "20 'on' with no 'off' (alloff must stop them)", "for (let i = 0; i < 20; i++) E({ t: 'on', id: 'w' + i, midi: 48 + i })",
                   [](Plugin &p, juce::String &why) {
                       why = juce::String(notesOf(p)) + " notes sounding before alloff, " + juce::String(heldOf(p)) + " held";
                       return heldOf(p) == 20;
                   }});
    all.push_back({"2.off-without-on", "'off' for ids never started", "for (let i = 0; i < 20; i++) E({ t: 'off', id: 'never' + i }); E({ t: 'off', id: '' })"});
    all.push_back({"2.set-unknown", "'set' for unknown keys, and for follow and up out of range",
                   "E({ t: 'set', k: 'nope', v: 1 }); E({ t: 'set', k: '__proto__', v: 1 }); E({ t: 'set', k: '', v: 1 }); E({ t: 'set', k: 'HEIGHT', v: 50 }); E({ t: 'set', k: 'follow', v: 1 }); E({ t: 'set', k: 'up', v: 99 })",
                   [](Plugin &p, juce::String &why) {
                       const int up1 = p.proc->up.load(), follow = p.proc->follow.load();
                       emit(p, "E({ t: 'set', k: 'up', v: -99 })");
                       sleepMs(100);
                       const int up2 = p.proc->up.load();
                       emit(p, "E({ t: 'set', k: 'follow', v: 0 }); E({ t: 'set', k: 'up', v: 0 })");
                       why = "follow " + juce::String(follow) + ", up 99 -> " + juce::String(up1) + ", up -99 -> " + juce::String(up2);
                       return up1 == 3 && up2 == -2 && follow == 1;
                   }});
    all.push_back({"2.prog-steps", "'prog' with empty, 1,000-long and 9-long steps",
                   "E({ t: 'prog', steps: [] }); E({ t: 'prog', steps: Array.from({ length: 1000 }, (_, i) => 1 + (i % 7)) }); E({ t: 'prog', steps: [1, 2, 3, 4, 5, 6, 7, 1, 2] })",
                   [](Plugin &p, juce::String &why) {
                       size_t n = 0;
                       onMsg([&] { n = p.proc->progression().size(); });
                       const int before = tapErrors(p);
                       emit(p, "E({ t: 'hello' })");
                       sleepMs(500);
                       const int after = tapErrors(p);
                       why = "the plugin keeps " + juce::String(int(n)) + " steps (the sound takes 8, a saved state keeps 8); the face threw " + juce::String(after - before) + " times on the next 'state'";
                       return after == before;
                   }});
    all.push_back({"2.prog-range", "'prog' with steps out of 1 to 7: [0], [8], [-1], [99], ['x']",
                   "E({ t: 'prog', steps: [1, 6, 3, 99] }); E({ t: 'prog', steps: [0] }); E({ t: 'prog', steps: [8, -1] }); E({ t: 'prog', steps: ['x'] }); E({ t: 'play' })",
                   [](Plugin &p, juce::String &why) {
                       std::vector<int> prog;
                       onMsg([&] { prog = p.proc->progression(); });
                       juce::String s;
                       for (int x : prog)
                           s << x << " ";
                       const int before = tapErrors(p);
                       emit(p, "E({ t: 'hello' })");
                       sleepMs(1000);
                       const auto t = jsJson(p, READ_TAP);
                       const int after = t["errors"].size();
                       why = "progression now [" + s.trim() + "]; on the next 'state' the face's listener threw " + juce::String(after - before) + " times (" + (after > 0 ? t["errors"][after - 1].toString() : juce::String("-")) + ")";
                       emit(p, "E({ t: 'stop' }); E({ t: 'prog', steps: [1, 6, 3, 7] }); E({ t: 'hello' })");
                       sleepMs(300);
                       return after == before;
                   }});
    all.push_back({"2.preset-unknown", "'preset' with unknown ids", "E({ t: 'preset', id: 'nope' }); E({ t: 'preset', id: '' }); E({ t: 'preset', id: null }); E({ t: 'preset', id: 5 }); E({ t: 'preset', id: 'x'.repeat(5000) })",
                   [](Plugin &p, juce::String &why) {
                       why = "program " + juce::String(p.proc->program.load()) + " (was " + juce::String(REF) + ")";
                       return p.proc->program.load() == REF;
                   }});
    all.push_back({"2.groove-unknown", "'groove' with unknown names and oct 99, up 99",
                   "E({ t: 'groove', groove: 'nope', order: 'sideways', rhythm: 'swing', rate: '1/7', oct: 99, up: 99 })",
                   [](Plugin &p, juce::String &why) {
                       juce::var s;
                       onMsg([&] { s = p.proc->settings(); });
                       why = "now groove " + s["groove"].toString() + ", order " + s["order"].toString() + ", rhythm " + s["rhythm"].toString() + ", rate " + s["rate"].toString() + ", oct " + s["oct"].toString() + ", up " + s["up"].toString();
                       return true;
                   }});
    all.push_back({"2.window-size", "'size' out of order, with odd numbers, then dragged to 0.8 and dropped",
                   "E({ t: 'size' }); E({ t: 'size', k: 'to', v: 1.05 }); E({ t: 'size', k: 'drop' }); E({ t: 'size', k: 'grab' }); for (const v of [1e308, -1e308, 0, 'NaN', 'x', null, [1], 100, 0.001]) E({ t: 'size', k: 'to', v });"
                   "E({ t: 'size', k: 'normal' }); E({ t: 'size', k: 'grab' }); for (let v = 1; v > 0.8; v -= 0.01) E({ t: 'size', k: 'to', v }); E({ t: 'size', k: 'to', v: 0.8 }); E({ t: 'size', k: 'drop' })",
                   [](Plugin &p, juce::String &why) {
                       auto size = [&] {
                           juce::Point<int> s;
                           onMsg([&] { s = {p.editor->getWidth(), p.editor->getHeight()}; });
                           return s;
                       };
                       const auto small = size();
                       const auto page = jsJson(p, "JSON.stringify([innerWidth, innerHeight, Math.round(document.querySelector('.syn').getBoundingClientRect().width)])");
                       shutEditor(p);
                       openEditor(p);
                       waitLinked(p, ms(), 15000);
                       const auto again = size();
                       emit(p, "E({ t: 'size', k: 'normal' })");
                       sleepMs(300);
                       const auto normal = size();
                       why = "dropped at " + small.toString() + ", the page " + juce::JSON::toString(page, true) + "; opened again at " + again.toString() + "; normal " + normal.toString();
                       return small == juce::Point<int>(790, 545) && again == small && normal == juce::Point<int>(988, 681) && int(page[0]) == 790 && int(page[1]) == 545 && std::abs(int(page[2]) - 784) <= 1;
                   }, 900});
    all.push_back({"2.window-news", "'asked' and 'gone' with odd payloads; one message closed four times, one dealt with",
                   "E({ t: 'asked' }); E({ t: 'asked', text: 5 }); E({ t: 'asked', text: { a: 1 } }); E({ t: 'asked', text: 'x'.repeat(100000) }); E({ t: 'gone' }); E({ t: 'gone', id: 'two words' }); E({ t: 'gone', id: 'x'.repeat(5000) }); E({ t: 'gone', id: ['v1'] }); for (const seen of [undefined, false, 0, '']) E({ t: 'gone', id: 'v0.0.1', seen }); E({ t: 'gone', id: 'v0.0.2', seen: true }); E({ t: 'gone', id: 'v0.0.2', seen: false }); E({ t: 'gone', id: 'v0.0.3:1' });",
                   [](Plugin &p, juce::String &why) {
                       emit(p, "window.__news = null; window.__JUCE__.backend.addEventListener('rs', (m) => { if (m.t === 'state') window.__news = m; }); E({ t: 'hello' })");
                       sleepMs(400);
                       const auto m = jsJson(p, "JSON.stringify(window.__news && { version: window.__news.version, news: window.__news.news })");
                       int times = 0;
                       if (auto *gone = m["news"]["gone"].getArray())
                           for (auto &id : *gone)
                               times += id.toString() == "v0.0.1:3" ? 1 : id.toString() == "v0.0.2" ? 10 : id.toString().startsWith("v0.0.") ? 100 : 0;
                       why = "the plugin says " + juce::JSON::toString(m, true).substring(0, 160);
                       return times == 11 && m["news"]["text"].toString().length() < 100 && m["version"].toString().containsChar('.');
                   }});
    // run.sh puts a stand-in for the browser first in the path, which writes down what it is asked to open
    if (const char *opened = std::getenv("OPENED"))
        all.push_back({"2.window-open", "'open' with addresses that are not brumm.club or the synth's GitHub, then one that is",
                       "for (const url of [undefined, '', 5, {}, 'https://evil.example/', 'http://brumm.club/', 'https://brumm.club.evil.example/', 'https://brumm.club@evil.example/', 'file:///etc/passwd', 'https://brumm.club/$(touch x)', 'https://github.com/Breysel/riemann-synth/../../evil']) E({ t: 'open', url });"
                       "E({ t: 'open', url: 'https://brumm.club/learn/riemann-synth#write' })",
                       [file = juce::File(juce::String(opened))](Plugin &, juce::String &why) {
                           sleepMs(500);
                           why = "opened: " + file.loadFileAsString().trim().replace("\n", ", ");
                           return file.loadFileAsString().trim() == "https://brumm.club/learn/riemann-synth#write";
                       }});
    all.push_back({"2.grab-drop", "grab and drop out of order: drop before grab, grab twice, drop twice, grab unknown",
                   "E({ t: 'drop', k: 'height' }); E({ t: 'grab', k: 'height' }); E({ t: 'grab', k: 'height' }); E({ t: 'set', k: 'height', v: 1200 }); E({ t: 'drop', k: 'height' }); E({ t: 'drop', k: 'height' }); E({ t: 'grab', k: 'follow' }); E({ t: 'grab', k: 'nope' }); E({ t: 'drop', k: 'nope' })",
                   [](Plugin &p, juce::String &why) {
                       why = "gestures begun " + juce::String(p.gestures.begins.load()) + ", ended " + juce::String(p.gestures.ends.load()) + ", open " + juce::String(p.gestures.stillOpen()) + ", nested " + juce::String(p.gestures.nested.load());
                       return p.gestures.stillOpen() == 0 && p.gestures.nested == 0;
                   }});
    all.push_back({"2.flood-notes", "10,000 messages at once: 5,000 'on'/'off' pairs, each note let go (no alloff)",
                   "for (let i = 0; i < 5000; i++) { E({ t: 'on', id: 'f' + i, midi: 40 + (i % 40), v: 0.7 }); E({ t: 'off', id: 'f' + i }); }",
                   [](Plugin &p, juce::String &why) {
                       sleepMs(1500); // the page's messages are still arriving
                       const auto left = waitSilent(p, 6000);
                       const size_t f = faceHeldOf(p);
                       why = "every note was let go, yet the sound still has " + juce::String(left.first) + " notes and the player " + juce::String(left.second) + " held (the face's list: " + juce::String(int(f)) + ")";
                       return left.first == 0 && left.second == 0;
                   },
                   800});
    all.push_back({"2.flood-sets", "10,000 'set' at once on height, then one last value",
                   "for (let i = 0; i < 10000; i++) E({ t: 'set', k: 'height', v: 200 + (i % 3000) }); E({ t: 'set', k: 'height', v: 1234 })",
                   [](Plugin &p, juce::String &why) {
                       sleepMs(1500);
                       juce::var s;
                       onMsg([&] { s = p.proc->settings(); });
                       why = "height ends at " + s["height"].toString() + " (sent 1234 last)";
                       return std::abs(double(s["height"]) - 1234) < 1;
                   },
                   800});
    all.push_back({"2.flood-mixed", "10,000 messages of every kind at once",
                   "const K = ['height', 'shape', 'width', 'release', 'reverb', 'echo', 'etime', 'voices', 'up', 'follow']; const G = ['held', 'stabs', 'pulse', 'arp', 'one'];"
                   "for (let i = 0; i < 10000; i++) { const r = i % 10;"
                   " if (r === 0) E({ t: 'set', k: K[i % K.length], v: (i % 7) / 3 });"
                   " else if (r === 1) E({ t: 'on', id: 'q' + (i % 50), midi: 40 + (i % 40) }); else if (r === 2) E({ t: 'off', id: 'q' + ((i + 30) % 50) });"
                   " else if (r === 3) E({ t: 'groove', groove: G[i % 5], order: 'up', rhythm: 'straight', rate: '1/16', oct: 1 + (i % 3), up: 0 });"
                   " else if (r === 4) E({ t: 'preset', id: ['glass', 'pad', 'trance', 'nope'][i % 4] }); else if (r === 5) E({ t: (i % 20 < 10) ? 'play' : 'stop' });"
                   " else if (r === 6) E({ t: 'grab', k: K[i % 3] }); else if (r === 7) E({ t: 'drop', k: K[i % 3] }); else if (r === 8) E({ t: 'hold', on: i % 3 === 0 });"
                   " else E({ t: 'prog', steps: [1 + (i % 7), 6, 3, 7] }); }",
                   [](Plugin &p, juce::String &why) {
                       sleepMs(1500);
                       const int open = p.gestures.stillOpen();
                       emit(p, "for (const k of ['height', 'shape', 'width']) E({ t: 'drop', k })"); // the drags the flood left open
                       sleepMs(200);
                       why = "gestures open at the end of the flood " + juce::String(open) + ", after a drop for each " + juce::String(p.gestures.stillOpen()) + ", nested " + juce::String(p.gestures.nested.load()) + ", unmatched ends " + juce::String(p.gestures.unmatched.load());
                       return p.gestures.stillOpen() == 0 && p.gestures.nested == 0 && p.gestures.unmatched == 0;
                   },
                   800});
    return all;
}

/** the host switches programs on the message thread while the test runs */
class ProgramSwitcher : public juce::Timer
{
  public:
    explicit ProgramSwitcher(RiemannProcessor &p) : synth(p) {}
    void timerCallback() override
    {
        synth.setCurrentProgram(int(rng() % unsigned(synth.getNumPrograms())));
        ++count;
    }
    RiemannProcessor &synth;
    std::mt19937 rng{11};
    int count = 0;
};

void runCase(Plugin &a, const Case &c)
{
    step(c.id);
    onMsg([&] { a.proc->applyPreset(REF); });
    sleepMs(50);
    a.sound->take();
    a.sound->send(juce::MidiMessage::noteOn(1, 57, juce::uint8(100))); // a host note held through it
    const auto r = js(a, "(() => {" + E + c.js + "; return 'ok'; })()", 20000);
    sleepMs(c.settle);
    a.sound->send(juce::MidiMessage::noteOff(1, 57));
    sleepMs(100);
    auto w = a.sound->take();
    juce::String why;
    bool extra = true;
    if (c.extra)
        extra = c.extra(a, why);
    const auto w2 = a.sound->take();
    w.peak = std::max(w.peak, w2.peak);
    w.bad += w2.bad;
    w.over += w2.over;
    const auto h = health(a, w, true);
    result(c.id, r.ok && extra && h.ok(true), c.what + ": " + (r.ok ? juce::String() : "page said " + r.error + "; ") + (why.isNotEmpty() ? why + "; " : juce::String()) + h.text());
}

void checkMessages(Plugin &a)
{
    step("2. messages from the page");
    onMsg([&] { a.proc->applyPreset(REF); });
    const double t0 = ms();
    openEditor(a);
    const auto l = waitLinked(a, t0, 15000);
    result("2.opens", l.linked, "face linked after " + num(l.stateMs, 0) + " ms");
    if (!l.linked)
    {
        shutEditor(a);
        return;
    }
    for (auto &c : cases())
        if (!c.last && wanted(c.id))
            runCase(a, c);
    // ---------- what the face shows while the host changes things too ----------
    if (wanted("2.interleave"))
    {
        step("2.interleave");
        onMsg([&] { a.proc->applyPreset(REF); });
        ProgramSwitcher switcher(*a.proc);
        a.sound->take();
        a.sound->automate = true;
        a.sound->background = 12;
        onMsg([&] { switcher.startTimer(25); });
        // the face's own controls: knobs by their arrow keys, keys pressed and let go, grooves and presets clicked, raw notes
        js(a, R"((() => { const r = document.querySelector('[data-synth]'); let i = 0;
          const dials = [...r.querySelectorAll('.knob .dial')], keys = [...r.querySelectorAll('[data-key]')], grooves = [...r.querySelectorAll('[data-groove]')];
          window.__rsBusy = setInterval(() => {
            for (let j = 0; j < 4; j++, i++) {
              const d = dials[i % dials.length]; d.dispatchEvent(new KeyboardEvent('keydown', { key: i % 3 ? 'ArrowUp' : 'ArrowDown', bubbles: true }));
              const k = keys[i % keys.length]; k.dispatchEvent(new PointerEvent('pointerdown', { bubbles: true, pointerId: 100 + (i % 4) }));
              window.dispatchEvent(new PointerEvent('pointerup', { bubbles: true, pointerId: 100 + (i % 4) }));
              if (i % 25 === 0) grooves[i % grooves.length].click();
              if (i % 40 === 0) r.querySelector('#rs-next').click();
              window.__rsEmit('rs', { t: 'on', id: 'z' + (i % 9), midi: 50 + (i % 9) }); window.__rsEmit('rs', { t: 'off', id: 'z' + ((i + 4) % 9) });
            }
          }, 8); return 'ok'; })())");
        sleepMs(5000);
        js(a, "clearInterval(window.__rsBusy); window.__rsEmit('rs', { t: 'alloff' }); 'ok'");
        onMsg([&] { switcher.stopTimer(); });
        a.sound->automate = false;
        a.sound->background = 0;
        sleepMs(1200); // the face's 30 Hz word has long gone out by now
        juce::var page;
        const auto bad = mismatches(a, &page);
        result("2.interleave-sync", bad.isEmpty(), juce::String(switcher.count) + " program changes, " + juce::String(a.sound->automated.load()) + " automation steps, the face's own knobs, keys, grooves and presets at once for 5 s; then the face differs from the plugin in " + juce::String(bad.size()) + " settings" + (bad.isEmpty() ? juce::String() : ": " + bad.joinIntoString(", ")));
        const auto w = a.sound->take();
        const auto h = health(a, w, true);
        result("2.interleave", h.ok(true) && a.gestures.stillOpen() == 0, h.text() + "; gestures open " + juce::String(a.gestures.stillOpen()));
    }
    // ---------- a knob turned on the face while the host moves another ----------
    if (wanted("2.desync"))
    {
        step("2.desync");
        onMsg([&] { a.proc->applyPreset(REF); });
        setParam(a, "shape", 0.5f); // a knob the face can turn both ways
        sleepMs(300);
        auto trial = [&](int everyMs, float to) {
            // the face turns Shape by its arrow keys every everyMs; halfway through, the host sets Width once
            js(a, "(() => { const d = document.querySelector('.knob[data-k=\"shape\"] .dial'); let i = 0; window.__rsTurn = setInterval(() => d.dispatchEvent(new KeyboardEvent('keydown', { key: (i++ % 20) < 10 ? 'ArrowDown' : 'ArrowUp', bubbles: true })), " + juce::String(everyMs) + "); return 'ok'; })()");
            sleepMs(300);
            setParam(a, "width", to);
            sleepMs(300);
            js(a, "clearInterval(window.__rsTurn); 'ok'");
            sleepMs(400);
            const auto page = jsJson(a, PAGE);
            juce::var s;
            onMsg([&] { s = a.proc->settings(); });
            return std::abs(double(page["P"]["width"]) - double(s["width"])) > 1e-6;
        };
        int stale16 = 0, stale4 = 0, staleNone = 0;
        for (int i = 0; i < 10; ++i)
            stale16 += trial(16, i % 2 ? 0.25f : 0.75f) ? 1 : 0;
        for (int i = 0; i < 10; ++i)
            stale4 += trial(4, i % 2 ? 0.3f : 0.7f) ? 1 : 0;
        for (int i = 0; i < 5; ++i)
        {
            setParam(a, "width", i % 2 ? 0.2f : 0.8f);
            sleepMs(400);
            const auto page = jsJson(a, PAGE);
            juce::var s;
            onMsg([&] { s = a.proc->settings(); });
            staleNone += std::abs(double(page["P"]["width"]) - double(s["width"])) > 1e-6 ? 1 : 0;
        }
        result("2.desync", stale16 == 0 && stale4 == 0, "the host set Width while the face turned Shape: the face kept the old Width in " + juce::String(stale16) + " of 10 tries (a key every 16 ms), " + juce::String(stale4) + " of 10 (every 4 ms); with the face idle " + juce::String(staleNone) + " of 5");
    }
    // ---------- the host stops calling processBlock while the face is played ----------
    if (wanted("2.host-paused"))
    {
        step("2.host-paused");
        onMsg([&] { a.proc->applyPreset(REF); });
        sleepMs(300);
        a.sound->paused = true;
        sleepMs(50);
        // 300 taps on the face's keys, each let go 2 ms later, 5 ms apart: 600 messages for the sound while it is not running
        js(a, "(() => {" + E + "window.__tapped = 0; let i = 0; const tap = () => { const id = 'k' + (48 + (i % 24)), midi = 48 + (i % 24); E({ t: 'on', id, midi, v: 0.8 }); setTimeout(() => { E({ t: 'off', id }); ++window.__tapped; }, 2); if (++i < 300) setTimeout(tap, 5); }; tap(); return 'ok'; })()");
        for (int i = 0; i < 100 && (i < 15 || int(js(a, "window.__tapped").value) < 300); ++i) // a busy machine's page takes longer than 1.5 s
            sleepMs(100);
        sleepMs(200);
        a.sound->take();
        a.sound->paused = false;
        sleepMs(60);
        const int burst = notesOf(a);
        const auto left = waitSilent(a, releaseWait(a) + 500);
        const auto w = a.sound->take();
        const auto h = health(a, w, true);
        result("2.host-paused", left.first == 0 && left.second == 0 && h.ok(true),
               "300 taps on the face while the host was not processing; when it resumed " + juce::String(burst) + " notes started at once, and with every tap let go " + juce::String(left.first) + " notes still sound, " + juce::String(left.second) + " held; " + h.text());
    }
    if (args.raw && wanted("2.raw-post"))
    {
        step("2.raw-post");
        a.sound->take();
        js(a, "(() => { const p = window.__JUCE__.postMessage; p('not json'); p('{}'); p('{\"eventId\":\"rs\"}'); p('{\"eventId\":\"rs\",\"payload\":{\"t\":\"on\",\"id\":\"r\",\"midi\":NaN}}'); p('{\"eventId\":5,\"payload\":1}'); return 'ok'; })()");
        sleepMs(400);
        const auto h = health(a, a.sound->take(), true);
        result("2.raw-post", h.ok(true), "malformed text below emitEvent (window.__JUCE__.postMessage): " + h.text());
    }
    shot("2-after-messages");
    shutEditor(a);
}

// ======================================================================================================================
// 3. a window that was never shown, and one opened after minutes without a window
void checkNeverShown(Plugin &c, Plugin &d)
{
    step("3. never shown / opened late");
    const double since = (ms() - started) / 1000;
    if (since < args.idle)
    {
        step("waiting " + num(args.idle - since, 0) + " s more without a window");
        sleepMs((args.idle - since) * 1000);
    }
    const double idleFor = (ms() - started) / 1000;
    // 3a: D's editor was made at the start and never shown nor put in a window
    {
        Link hidden;
        const bool loaded = installTap(d, ms(), 6000, hidden);
        sleepMs(1500);
        const auto t = jsJson(d, READ_TAP);
        say("       hidden editor after " + num(idleFor, 0) + " s: page " + (loaded ? "loaded" : "not loaded (no answer to evaluateJavascript)") + (t.isObject() ? "; in 1.5 s it said hello " + juce::String(int(t["out"]["hello"])) + " times and heard " + juce::String(int(t["in"]["now"])) + " 'now' with " + t["hits"].toString() + " hits" : juce::String()));
        onMsg([&] { d.proc->applyPreset(OTHER); }); // the host picks a program while the window is still hidden
        sleepMs(200);
        const double t0 = ms();
        onMsg([&] { showEditor(d, 0); });
        const auto l = waitLinked(d, t0, 15000);
        sleepMs(300);
        const auto bad = mismatches(d);
        setParam(d, "width", 0.11f);
        sleepMs(500);
        const auto bad2 = mismatches(d);
        const auto tp = jsJson(d, READ_TAP);
        shot("3a-hidden-then-shown");
        d.sound->background = 0;
        sleepMs(500);
        const auto h = health(d, d.sound->take(), true);
        result("3a.hidden-then-shown", l.linked && bad.isEmpty() && bad2.isEmpty() && h.ok(true),
               "linked " + juce::String(l.linked ? "yes" : "no") + " " + num(l.stateMs, 0) + " ms after the window opened; differs from the plugin in " + juce::String(bad.size()) + (bad.isEmpty() ? juce::String() : " (" + bad.joinIntoString(", ") + ")") + ", after a host change " + juce::String(bad2.size()) + (bad2.isEmpty() ? juce::String() : " (" + bad2.joinIntoString(", ") + ")") + "; first 'now' after 'state' carried " + tp["firstNowHits"].toString() + " hits; " + h.text());
        // the host hides its window (not the editor) and changes things meanwhile
        onMsg([&] { d.window->setVisible(false); });
        onMsg([&] { d.proc->applyPreset(BELL); });
        setParam(d, "reverb", 0.9f);
        sleepMs(1000);
        onMsg([&] { d.window->setVisible(true); });
        sleepMs(800);
        const auto bad3 = mismatches(d);
        shot("3c-window-hidden-and-back");
        result("3c.window-hidden", bad3.isEmpty(), "the host hid its window, changed the program and a knob, showed it again: the face differs in " + juce::String(bad3.size()) + (bad3.isEmpty() ? juce::String() : " (" + bad3.joinIntoString(", ") + ")"));
        shutEditor(d);
    }
    // 3b: C has played for minutes without any editor (its ring of notes for the picture full long ago)
    {
        const long long played = c.sound->blocksEver.load();
        const double t0 = ms(); // the host's notes go on (about 15 a second) while the window opens
        openEditor(c, 0);
        const auto l = waitLinked(c, t0, 15000);
        sleepMs(300);
        const auto tp = jsJson(c, READ_TAP);
        const auto bad = mismatches(c);
        setParam(c, "width", 0.9f);
        sleepMs(500);
        const auto bad2 = mismatches(c);
        c.sound->background = 0;
        sleepMs(300);
        // a note from the host: does the picture hear of it?
        const int hitsBefore = int(jsJson(c, READ_TAP)["hits"]);
        c.sound->send(juce::MidiMessage::noteOn(1, 60, juce::uint8(100)));
        sleepMs(400);
        c.sound->send(juce::MidiMessage::noteOff(1, 60));
        const auto tp2 = jsJson(c, READ_TAP);
        const int newHits = int(tp2["hits"]) - hitsBefore;
        shot("3b-opened-after-minutes");
        const auto h = health(c, c.sound->take(), true);
        const int first = tp["firstNowHits"];
        result("3b.opened-late", l.linked && bad.isEmpty() && bad2.isEmpty() && first < 64 && newHits >= 1 && h.ok(true),
               "after " + num(played * 512 / 48000.0, 0) + " s of sound with no editor: linked " + juce::String(l.linked ? "yes" : "no") + " after " + num(l.stateMs, 0) + " ms; first 'now' carried " + juce::String(first) + " old hits (ring holds 255); differs in " + juce::String(bad.size()) + (bad.isEmpty() ? juce::String() : " (" + bad.joinIntoString(", ") + ")") + ", after a host change " + juce::String(bad2.size()) + "; a new host note reached the picture: " + juce::String(newHits) + " hit(s); " + h.text());
        shutEditor(c);
    }
}

// ======================================================================================================================
// 4. the window closed while the face holds a note
const juce::String PRESS = "(() => { const k = document.querySelector('[data-synth] [data-key=\"0\"]'); k.dispatchEvent(new PointerEvent('pointerdown', { bubbles: true, pointerId: 9 })); return 'ok'; })()";
const juce::String LIFT = "(() => { window.dispatchEvent(new PointerEvent('pointerup', { bubbles: true, pointerId: 9 })); return 'ok'; })()";

void checkHeldOnClose(Plugin &e)
{
    step("4. closed while a note is held");
    auto reopen = [&](Link &l) {
        const double t0 = ms();
        openEditor(e);
        l = waitLinked(e, t0, 15000);
        sleepMs(200);
    };
    auto heldText = [](const juce::var &page) {
        juce::String s;
        if (auto *a = page["held"].getArray())
            for (auto &x : *a)
                s << (s.isEmpty() ? "" : ", ") << x[0].toString();
        return "[" + s + "]";
    };
    onMsg([&] { e.proc->applyPreset(REF); });
    // 4a: a key pressed on the face (its own pointer handler), the window closed before the finger lifts
    {
        Link l;
        reopen(l);
        js(e, PRESS);
        sleepMs(400);
        const int n0 = notesOf(e);
        shutEditor(e);
        sleepMs(300);
        e.sound->take();
        waitAudio(e, 2500);
        const auto w = e.sound->take();
        const int whileClosed = notesOf(e), heldClosed = heldOf(e);
        const size_t fh = faceHeldOf(e);
        result("4a.note-while-closed", whileClosed == 0, "a key held on the face, then the window closed: for 2.5 s after, " + juce::String(whileClosed) + " note(s) still sounding (peak " + num(w.peak, 3) + "), " + juce::String(heldClosed) + " held by the player, " + juce::String(int(fh)) + " kept for the face (" + juce::String(n0) + " sounding before the close)");
        reopen(l);
        juce::var page = jsJson(e, PAGE);
        // closing the window let the key go (4a.note-while-closed), so the reopened face shows nothing held
        const bool back = page["held"].size() == 0 && !bool(page["keyOn"]);
        shot("4a-reopened-key-held");
        // the user clicks the key that shows as held: press and lift
        js(e, PRESS);
        sleepMs(150);
        js(e, LIFT);
        const auto left = waitSilent(e, releaseWait(e));
        const size_t fh2 = faceHeldOf(e);
        result("4a.reopen-release", back && left.first == 0 && left.second == 0 && fh2 == 0, "reopened: the face shows held " + heldText(page) + ", key lit " + page["keyOn"].toString() + "; a click on it leaves " + juce::String(left.first) + " notes, " + juce::String(left.second) + " held, face list " + juce::String(int(fh2)));
        shutEditor(e);
    }
    // 4b: an 'on' from the page with no 'off' (not a key the face has: only alloff can end it)
    {
        Link l;
        reopen(l);
        emit(e, "E({ t: 'on', id: 'lost', midi: 55, v: 0.8 })");
        sleepMs(300);
        shutEditor(e);
        sleepMs(1500);
        const int closedNotes = notesOf(e);
        reopen(l);
        const auto page = jsJson(e, PAGE);
        js(e, PRESS);
        sleepMs(100);
        js(e, LIFT);
        waitAudio(e, releaseOf(e) * 1400 + 400);
        const int afterClick = notesOf(e);
        js(e, "document.querySelector('[data-synth] #rs-octUp').click(); document.querySelector('[data-synth] #rs-octDn').click(); 'ok'"); // an octave change lets go of everything
        const auto left = waitSilent(e, releaseWait(e));
        result("4b.lost-off", left.first == 0 && left.second == 0, "while closed " + juce::String(closedNotes) + " note(s) sounding; reopened, the face shows held " + heldText(page) + "; after a click on a key " + juce::String(afterClick) + " still sounding; after the octave buttons (alloff) " + juce::String(left.first) + " notes, " + juce::String(left.second) + " held");
        shutEditor(e);
    }
    // 4c: Hold on, a key latched, the window closed and reopened
    {
        Link l;
        reopen(l);
        js(e, "document.querySelector('[data-synth] #rs-hold').click(); 'ok'");
        sleepMs(100);
        js(e, PRESS);
        sleepMs(100);
        js(e, LIFT);
        sleepMs(300);
        const int latched = notesOf(e);
        shutEditor(e);
        sleepMs(800);
        const int closedNotes = notesOf(e);
        reopen(l);
        const auto page = jsJson(e, PAGE);
        js(e, PRESS); // a held key under Hold: a press lets it go
        sleepMs(100);
        js(e, LIFT);
        const auto left = waitSilent(e, releaseWait(e));
        result("4c.hold", page["hold"] && page["held"].size() == 1 && left.first == 0 && left.second == 0,
               "Hold on, key latched (" + juce::String(latched) + " sounding), window closed (" + juce::String(closedNotes) + " sounding), reopened: Hold " + page["hold"].toString() + ", held " + heldText(page) + "; one press lets go: " + juce::String(left.first) + " notes, " + juce::String(left.second) + " held");
        js(e, "document.querySelector('[data-synth] #rs-hold').click(); 'ok'");
        sleepMs(200);
        shutEditor(e);
    }
    // 4d: a computer key held on the face when the focus goes elsewhere (its keyup goes to another window)
    {
        Link l;
        reopen(l);
        js(e, "window.dispatchEvent(new KeyboardEvent('keydown', { key: 'a', bubbles: true })); window.dispatchEvent(new Event('blur')); document.dispatchEvent(new Event('visibilitychange')); 'ok'");
        waitAudio(e, releaseOf(e) * 1400 + 800);
        const int n = notesOf(e);
        emit(e, "E({ t: 'alloff' })");
        waitSilent(e, releaseWait(e));
        result("4d.focus-lost", n == 0, "keydown 'a' on the face, then the page lost focus (blur, visibilitychange) and no keyup came: " + juce::String(n) + " note(s) still sounding " + num(releaseOf(e) * 1.4 + 0.8, 1) + " s later");
        shutEditor(e);
    }
    // 4e: Hold, the octave switch and the chord buttons moved by the host (its parameters), and by the face
    {
        Link l;
        reopen(l);
        auto shows = [&] { return js(e, "(() => { const r = document.querySelector('[data-synth]'), S = r.synth.state; return [S.hold, S.shift, S.playing, [...r.querySelectorAll('[data-chord]')].map((b) => +(b.getAttribute('aria-pressed') === 'true')).join(''), S.held.size].join(' '); })()").value.toString(); };
        juce::StringArray seen{shows()};
        setParam(e, "hold", 1);
        setParam(e, "octave", 0.8f);
        setParam(e, "chord2", 1);
        setParam(e, "chord2", 0); // within a block: may be missed, but nothing hangs
        sleepMs(200);
        setParam(e, "chord2", 1);
        sleepMs(300);
        seen.add(shows()); // Hold on, an octave up, the second chord lit
        js(e, PRESS);
        js(e, LIFT);
        sleepMs(300);
        const size_t latched = faceHeldOf(e);
        setParam(e, "hold", 0);
        sleepMs(300);
        seen.add(shows()); // all let go
        const auto left = waitSilent(e, releaseWait(e));
        const size_t still = faceHeldOf(e);
        setParam(e, "chord2", 0);
        const int begun = e.gestures.begins.load(), ended = e.gestures.ends.load();
        js(e, "document.querySelector('[data-synth] #rs-hold').click(); document.querySelector('[data-synth] #rs-octDn').click(); 'ok'");
        sleepMs(300);
        const float hold = paramOf(e, "hold"), octave = paramOf(e, "octave");
        const int moves = e.gestures.begins.load() - begun, closed = e.gestures.ends.load() - ended;
        js(e, "document.querySelector('[data-synth] #rs-hold').click(); 'ok'");
        sleepMs(300);
        result("4e.hands", seen[0] == "false 0 false 0000 0" && seen[1].startsWith("true 1 false 0100") && latched == 1 && seen[2] == "false 1 false 0000 0" && left.first == 0 && left.second == 0 && still == 0 && hold == 1 && std::abs(octave - 0.6f) < 0.01f && moves == 2 && closed == 2 && paramOf(e, "hold") == 0,
               "the face (Hold, octave, Play, chords lit, notes held): " + seen.joinIntoString("; ") + "; a key latched " + juce::String(int(latched)) + ", after the host turned Hold off " + juce::String(left.first) + " notes, " + juce::String(left.second) + " held, the face's list " + juce::String(int(still)) + "; Hold and - clicked on the face: the host's Hold " + num(hold, 1) + ", Octave " + num(octave, 1) + ", gestures begun " + juce::String(moves) + ", ended " + juce::String(closed));
        shutEditor(e);
    }
}

// ======================================================================================================================
// 5. two instances with their windows open at once
void checkTwo(Plugin &p1, Plugin &p2)
{
    step("5. two instances");
    onMsg([&] {
        p1.proc->applyPreset(REF);
        p2.proc->applyPreset(OTHER);
    });
    int linkFails = 0, crossNotes = 0, crossKnobs = 0, wrongPreset = 0, mism = 0;
    const double t0 = ms();
    openEditor(p1, 0);
    openEditor(p2, 1000);
    if (!waitLinked(p1, t0, 15000).linked)
        ++linkFails;
    if (!waitLinked(p2, t0, 15000).linked)
        ++linkFails;
    shot("5-two-windows");
    for (int i = 0; i < args.pairs; ++i)
    {
        Plugin &x = i % 2 ? p2 : p1, &y = i % 2 ? p1 : p2;
        // a note on x's face sounds on x only; a knob on x's face moves x only
        const float yWidth = paramOf(y, "width");
        emit(x, "E({ t: 'on', id: 'two', midi: 62, v: 0.8 }); E({ t: 'set', k: 'width', v: " + juce::String(0.2 + 0.1 * i) + " })");
        sleepMs(200);
        if (notesOf(x) < 1 || notesOf(y) != 0)
            ++crossNotes;
        if (std::abs(paramOf(y, "width") - yWidth) > 1e-6f)
            ++crossKnobs;
        emit(x, "E({ t: 'off', id: 'two' })");
        // close one; the other stays and still follows its host
        shutEditor(x);
        setParam(y, "reverb", float(0.1 + 0.05 * i));
        sleepMs(400);
        mism += mismatches(y).size();
        const double t1 = ms();
        openEditor(x, i % 2 ? 1000 : 0);
        if (!waitLinked(x, t1, 15000).linked)
            ++linkFails;
        const auto page = jsJson(x, PAGE);
        juce::String id;
        onMsg([&] { id = riemann::presets()[size_t(x.proc->program.load())].id; });
        if (page["last"].toString() != id)
            ++wrongPreset;
        mism += mismatches(x).size();
    }
    // a message closed in one window is gone from the other, once for both, and nothing else is said there in its place
    if (wanted("5.put-away"))
    {
        LastAnswer::inThisHost().keep(R"({"latest":{"version":"99.0","url":"https://brumm.club/x"},"news":{"id":"later","say":"Something new.","link":"Listen","url":"https://brumm.club/y"}})");
        auto says = [](Plugin &p) { return js(p, "document.querySelector('.says p')?.childNodes[1].data ?? ''").value.toString().trim(); };
        emit(p1, "E({ t: 'hello' })");
        emit(p2, "E({ t: 'hello' })");
        sleepMs(500);
        const auto before = says(p1), before2 = says(p2);
        js(p1, "document.querySelector('.says .x')?.click()");
        sleepMs(500);
        const auto after = says(p1), after2 = says(p2);
        result("5.put-away", before == "Version 99.0 is out." && before2 == before && after.isEmpty() && after2.isEmpty(), "both windows say \"" + before + "\" and \"" + before2 + "\"; put away in the first: \"" + after + "\" and \"" + after2 + "\"");
        LastAnswer::inThisHost().keep(NOTHING_NEW);
    }
    const auto h1 = health(p1, p1.sound->take(), true), h2 = health(p2, p2.sound->take(), true);
    shutEditor(p1);
    shutEditor(p2);
    result("5.two-instances", linkFails == 0 && crossNotes == 0 && crossKnobs == 0 && wrongPreset == 0 && mism == 0 && h1.ok(true) && h2.ok(true),
           juce::String(args.pairs) + " alternations with both open between: link failures " + juce::String(linkFails) + ", notes on the wrong instance " + juce::String(crossNotes) + ", knobs on the wrong one " + juce::String(crossKnobs) + ", wrong preset shown " + juce::String(wrongPreset) + ", settings shown wrong " + juce::String(mism) + "; A: " + h1.text() + "; B: " + h2.text());
}

// ======================================================================================================================
// 6. the window's size, in hosts that each treat it their own way, and the chords a host changes under it
/** A host's frame as JUCE's VST3 wrapper meets one: the editor takes a size, the host answers with the frame it gives,
    and the editor gets that, in shape (setBoundsConstrained). */
class HostFrame : public juce::Component, private juce::Timer
{
  public:
    struct Manner
    {
        const char *id, *what;
        bool follows = true;
        int lag = 0, widest = 100000, off = 0; // ms until it answers; the widest it gives; pixels it adds by its own rounding
    };
    HostFrame(juce::AudioProcessorEditor &e, const Manner &m) : ed(e), manner(m)
    {
        addAndMakeVisible(ed);
        ed.setTopLeftPosition(0, 0);
        setSize(ed.getWidth(), ed.getHeight());
        addToDesktop(juce::ComponentPeer::windowHasTitleBar);
        setTopLeftPosition(0, 0);
        setVisible(true);
    }
    ~HostFrame() override { removeChildComponent(&ed); }
    /** the host's own word: the player drags its frame, or it answers the editor */
    void give(int w, int h)
    {
        const juce::ScopedValueSetter<bool> mine(giving, true);
        ed.setBoundsConstrained({0, 0, w, h});
        setSize(w, h);
    }
    int asks = 0; // how often the editor wanted another size

  private:
    void childBoundsChanged(juce::Component *) override
    {
        if (giving)
            return;
        ++asks;
        if (!manner.follows)
            return;
        if (manner.lag == 0)
            answer();
        else if (!isTimerRunning())
            startTimer(manner.lag);
    }
    void timerCallback() override
    {
        stopTimer();
        answer();
    }
    void answer()
    {
        const int w = juce::jmin(ed.getWidth(), manner.widest) + manner.off;
        give(w, w == ed.getWidth() ? ed.getHeight() : juce::roundToInt(w * 681.0 / 988));
    }
    juce::AudioProcessorEditor &ed;
    const Manner manner;
    bool giving = false;
};

void checkHosts(Plugin &p)
{
    step("6. the window in hosts");
    std::unique_ptr<HostFrame> frame;
    struct Seen
    {
        int w = 0, h = 0, fw = 0, fh = 0, asks = 0, page = 0;
        double kept = 0;
        juce::String text() const { return juce::String(w) + "x" + juce::String(h) + " in " + juce::String(fw) + "x" + juce::String(fh) + (page == w ? "" : ", the page " + juce::String(page)) + ", remembered " + num(kept, 3); }
        /** in its shape, all of it inside the host's frame, the page as large as it is */
        bool whole() const { return std::abs(h - w * 681.0 / 988) <= 1.5 && w <= fw + 2 && h <= fh + 2 && page == w; }
        bool like(int wide, int wish = 0) const { return std::abs(w - wide) <= 1 && std::abs(kept - (wish ? wish : w) / 988.0) < 0.004; }
    };
    auto look = [&] {
        Seen s;
        for (int i = 0; i < 20 && (i == 0 || s.page != s.w); ++i) // the page is told of a new size a little after the window has it
        {
            if (i > 0)
                sleepMs(100);
            const int page = int(js(p, "innerWidth").value);
            onMsg([&] { s = {p.editor->getWidth(), p.editor->getHeight(), frame->getWidth(), frame->getHeight(), frame->asks, page, Settings().scale()}; });
        }
        return s;
    };
    auto open = [&](const HostFrame::Manner &m, int w = 0, int h = 0) { // w, h: a size the host gives it straight away
        const double t0 = ms();
        onMsg([&] {
            createEditor(p);
            frame = std::make_unique<HostFrame>(*p.editor, m);
            if (w > 0)
                frame->give(w, h);
        });
        return waitLinked(p, t0, 15000).linked;
    };
    auto shut = [&] {
        onMsg([&] {
            frame.reset();
            closeEditor(p);
        });
    };
    /** the corner dragged to this scale of the natural size, as the page does it, a word a frame, then left alone */
    auto drag = [&](double to) {
        js(p, "(() => {" + E + "window.__dragged = 0; const from = innerWidth / 988; let i = 0; E({ t: 'size', k: 'grab' }); const t = setInterval(() => { E({ t: 'size', k: 'to', v: 1 + (" + juce::String(to) + " / from - 1) * ++i / 20 }); if (i === 20) { clearInterval(t); E({ t: 'size', k: 'drop' }); window.__dragged = 1; } }, 16); })()");
        for (int i = 0; i < 100 && int(js(p, "window.__dragged").value) != 1; ++i)
            sleepMs(50);
        sleepMs(1500); // the window counts as settled after 0.6 s without a change
    };
    // the largest this screen allows, by the plugin's own rule (Editor.cpp, largest)
    int most = 0;
    onMsg([&] {
        const auto area = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->userArea;
        most = juce::roundToInt(988 * juce::jlimit(0.6, 2.0, juce::jmin(area.getWidth() / 988.0, (area.getHeight() - 44) / 681.0)));
    });
    const HostFrame::Manner manners[] = {{"6.follows", "a host that follows at once"}, {"6.lags", "one that follows 300 ms late", true, 300}, {"6.rounds", "one that gives a pixel more", true, 0, 100000, 1}, {"6.caps", "one that gives 850 wide at most", true, 0, 850}, {"6.refuses", "one that keeps its frame", false}};
    for (const auto &m : manners)
    {
        if (!wanted(m.id))
            continue;
        onMsg([] { Settings().setScale(1); });
        const bool linked = open(m);
        sleepMs(400);
        const auto first = look();
        drag(0.8);
        const auto small = look();
        // refused or capped: as large as the frame it is in, never cut off at its edge. A host that keeps its frame may
        // still open the next window as large as the player wanted this one: that wish is what stays remembered.
        drag(1.05);
        const auto large = look();
        sleepMs(1000);
        const auto rest = look();
        shut();
        const int asked = std::min(juce::roundToInt(988 * 1.05), most), wide = std::min({asked, m.widest, m.follows ? 100000 : 988});
        const bool ok = linked && small.whole() && small.like(790 + m.off) && large.whole() && large.like(wide + m.off, m.follows ? 0 : asked) && rest.asks == large.asks && rest.w == large.w && (m.widest < 988 || first.w == std::min(988, most) + m.off || first.w == std::min(988, most));
        result(m.id, ok, juce::String(m.what) + ": opened " + first.text() + "; dragged to 80%: " + small.text() + "; to 105%: " + large.text() + "; a second later " + (rest.asks == large.asks && rest.w == large.w ? "at rest" : "still moving, " + rest.text()));
    }
    // the size is the computer's: the next window has it; a host's frame dragged by the player counts, what a host does
    // while it opens the window does not, and a screen too small for it leaves the remembered size alone
    if (wanted("6.remembers"))
    {
        const HostFrame::Manner m{"", ""};
        onMsg([] { Settings().setScale(0.7); });
        open(m, 870, 600);
        sleepMs(2700);
        const auto opening = look();
        onMsg([&] { frame->give(900, 620); });
        sleepMs(1200);
        const auto byFrame = look();
        shut();
        open(m);
        const auto next = look();
        shut();
        onMsg([] { Settings().setScale(2); });
        open(m);
        sleepMs(1500);
        const auto big = look();
        emit(p, "E({ t: 'size', k: 'normal' })");
        sleepMs(1000);
        const auto normal = look();
        shut();
        result("6.remembers", opening.whole() && std::abs(opening.kept - 0.7) < 1e-9 && byFrame.whole() && byFrame.like(byFrame.w) && byFrame.w >= 895 && next.w == byFrame.w && next.whole() && big.w == most && big.whole() && std::abs(big.kept - 2) < 1e-9 && normal.w == std::min(988, most) && std::abs(normal.kept - 1) < 1e-9,
               "resized by the host while it opened: " + opening.text() + "; later by its frame: " + byFrame.text() + "; the next window: " + next.text() + "; remembered at twice the size: " + big.text() + "; double-clicked: " + normal.text());
    }
    // the chords: changed on the face, the host hears that there is something to save; brought back by its undo, or by a
    // project loaded under the open window, they are on the face
    if (wanted("6.chords"))
    {
        auto chords = [&] { return js(p, "[...document.querySelectorAll('[data-chord]')].map((b) => b.dataset.chord).join()").value.toString(); };
        open({"", ""});
        juce::MemoryBlock saved;
        onMsg([&] {
            p.proc->setChords({1, 6, 3, 7});
            p.proc->getStateInformation(saved);
        });
        sleepMs(200);
        const int told = p.gestures.display.load();
        js(p, "document.querySelector('#rs-change').click()");
        sleepMs(200);
        const auto changed = chords();
        const int heard = p.gestures.display.load() - told;
        onMsg([&] { p.proc->setStateInformation(saved.getData(), int(saved.getSize())); });
        sleepMs(300);
        const auto back = chords();
        shut();
        result("6.chords", changed != "1,6,3,7" && heard >= 1 && back == "1,6,3,7", "Change chords: " + changed + ", the host told " + juce::String(heard) + " times; its undo: " + back);
    }
}

// ======================================================================================================================
class Driver : public juce::Thread
{
  public:
    Driver() : juce::Thread("driver") {}
    void run() override
    {
        say("window-stress: JUCE " + juce::SystemStats::getJUCEVersion() + ", checks " + list() + ", " + juce::String(args.cycles) + " cycles, seed " + juce::String(args.seed));
        std::unique_ptr<Plugin> a, c, d, e, p1, p2, h;
        onMsg([&] { a = std::make_unique<Plugin>("A", args.seed); });
        if (args.checks.count(3))
        {
            // started now, looked at in check 3: C plays with no editor at all, D's editor is made and never shown
            onMsg([&] {
                c = std::make_unique<Plugin>("C", args.seed + 2);
                d = std::make_unique<Plugin>("D", args.seed + 3);
                createEditor(*d);
            });
            c->sound->background = 6;
            d->sound->background = 12;
        }
        if (args.checks.count(1))
            checkOpenClose(*a);
        if (args.checks.count(2))
            checkMessages(*a);
        if (args.checks.count(3))
            checkNeverShown(*c, *d);
        if (args.checks.count(4))
        {
            onMsg([&] { e = std::make_unique<Plugin>("E", args.seed + 4); });
            checkHeldOnClose(*e);
        }
        if (args.checks.count(5))
        {
            onMsg([&] {
                p1 = std::make_unique<Plugin>("P1", args.seed + 5);
                p2 = std::make_unique<Plugin>("P2", args.seed + 6);
            });
            p1->sound->background = 0;
            p2->sound->background = 0;
            checkTwo(*p1, *p2);
        }
        if (args.checks.count(6))
        {
            onMsg([&] { h = std::make_unique<Plugin>("H", args.seed + 7); });
            checkHosts(*h);
        }
        if (args.checks.count(2))
        {
            // last: what may take the whole process down (a crash here fails the run, but after every other check)
            bool any = false;
            for (auto &cs : cases())
                any = any || (cs.last && wanted(cs.id));
            if (any)
            {
                const double t0 = ms();
                openEditor(*a);
                if (waitLinked(*a, t0, 15000).linked)
                    for (auto &cs : cases())
                        if (cs.last && wanted(cs.id))
                            runCase(*a, cs);
                shutEditor(*a);
            }
        }
        long long bad = 0;
        for (auto *p : {a.get(), c.get(), d.get(), e.get(), p1.get(), p2.get(), h.get()})
            if (p)
                bad += p->sound->badEver.load();
        double worst = 0, worstCpu = 0;
        for (auto *p : {a.get(), c.get(), d.get(), e.get(), p1.get(), p2.get(), h.get()})
            if (p)
            {
                worst = std::max(worst, p->sound->worst.load());
                worstCpu = std::max(worstCpu, p->sound->worstCpu.load());
            }
        say("       non-finite samples over the whole run (all instances, including the cases that make them): " + juce::String(bad) + "; slowest processBlock of 512 samples " + num(worst, 1) + " ms by the clock, " + num(worstCpu, 1) + " ms of its thread's CPU (10.7 ms is real time; the machine is shared with the web views)");
        onMsg([&] {
            for (auto *p : {a.get(), c.get(), d.get(), e.get(), p1.get(), p2.get(), h.get()})
                if (p && p->editor)
                    closeEditor(*p);
            a.reset();
            c.reset();
            d.reset();
            e.reset();
            p1.reset();
            p2.reset();
            h.reset();
        });
        say("RESULT " + juce::String(passed) + " passed, " + juce::String(failed) + " failed, " + juce::String(knownFails) + " known, in " + num((ms() - started) / 1000, 0) + " s");
        juce::MessageManager::callAsync([] {
            juce::JUCEApplicationBase::getInstance()->setApplicationReturnValue(failed > 0 ? 1 : 0);
            juce::JUCEApplicationBase::quit();
        });
    }
    static juce::String list()
    {
        juce::String s;
        for (int c : args.checks)
            s << (s.isEmpty() ? "" : ",") << c;
        return s;
    }
};

class Watchdog : public juce::Thread
{
  public:
    Watchdog() : juce::Thread("watchdog") { startThread(); }
    ~Watchdog() override { stopThread(1000); }
    void run() override
    {
        while (!threadShouldExit())
        {
            wait(500);
            if ((ms() - started) / 1000 > args.budget)
            {
                say("FAIL   watchdog                 still running after " + juce::String(args.budget) + " s (see the last [step] on stderr)");
                std::fflush(stdout);
                std::_Exit(3);
            }
        }
    }
};

std::set<juce::String> words(const juce::String &s)
{
    juce::StringArray a;
    a.addTokens(s, ",", "");
    a.trim();
    a.removeEmptyStrings();
    std::set<juce::String> out;
    for (auto &x : a)
        out.insert(x);
    return out;
}
} // namespace

class App : public juce::JUCEApplication
{
  public:
    const juce::String getApplicationName() override { return "window-stress"; }
    const juce::String getApplicationVersion() override { return "1"; }
    bool moreThanOneInstanceAllowed() override { return true; }
    void initialise(const juce::String &) override
    {
        LastAnswer::inThisHost().keep(NOTHING_NEW);
        for (auto &a : getCommandLineParameterArray())
        {
            const auto key = a.upToFirstOccurrenceOf("=", false, false), value = a.fromFirstOccurrenceOf("=", false, false);
            if (key == "--checks")
            {
                args.checks.clear();
                for (auto &w : words(value))
                    args.checks.insert(w.getIntValue());
            }
            else if (key == "--cycles")
                args.cycles = juce::jmax(10, value.getIntValue());
            else if (key == "--idle")
                args.idle = value.getIntValue();
            else if (key == "--pairs")
                args.pairs = value.getIntValue();
            else if (key == "--seed")
                args.seed = unsigned(value.getIntValue());
            else if (key == "--budget")
                args.budget = value.getIntValue();
            else if (key == "--shots")
            {
                args.shots = value;
                juce::File(value).createDirectory();
            }
            else if (key == "--allow")
                args.allow = words(value);
            else if (key == "--only")
                args.only = words(value);
            else if (key == "--skip")
                args.skip = words(value);
            else if (key == "--raw")
                args.raw = true;
        }
        watchdog = std::make_unique<Watchdog>();
        driver = std::make_unique<Driver>();
        driver->startThread();
    }
    void shutdown() override
    {
        if (driver)
            driver->stopThread(10000);
        driver.reset();
        watchdog.reset();
    }
    void systemRequestedQuit() override {}

  private:
    std::unique_ptr<Driver> driver;
    std::unique_ptr<Watchdog> watchdog;
};

START_JUCE_APPLICATION(App)
