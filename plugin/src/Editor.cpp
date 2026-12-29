#include "Editor.h"

#include "RiemannData.h"
#include "Settings.h"

#include <juce_gui_extra/juce_gui_extra.h>

#if JUCE_IOS
 #include "../ios/Ios.h"

 #include <os/log.h>
#endif

#if RIEMANN_WEB

namespace
{
/** The face asks and tells through one channel, "rs"; every message is an object with a kind `t`. */
class Face : public juce::AudioProcessorEditor, private juce::Timer
{
  public:
    explicit Face(RiemannProcessor &p, const juce::WebBrowserComponent::Options &options) : AudioProcessorEditor(p), synth(p), web(options.withEventListener("rs", [this](const juce::var &m) { heard(m); }))
    {
        addAndMakeVisible(web);
#if JUCE_IOS
        // An iOS host gives a plugin whatever room it has (an AUv3's view takes the host's size): take any size, the page
        // lays the face out in it. No corner to drag, nothing to remember.
        setResizable(true, false);
        setResizeLimits(240, 160, 4096, 4096);
        darken(web);
        trace("editor");
        setSize(WIDE, HIGH);
        if (Push::inApp != nullptr)
            Push::inApp->told = [this] { tellPush(); };
#else
        // The size is the player's: the corner in the page (a web view lies over JUCE's own) or a host that resizes the
        // window itself, always in one shape. The page scales the face to whatever comes out (riemann-synth.js, fit).
        setResizable(true, false);
        getConstrainer()->setFixedAspectRatio(double(WIDE) / HIGH);
        setResizeLimits(juce::roundToInt(WIDE * 0.6), juce::roundToInt(HIGH * 0.6), WIDE * 2, HIGH * 2);
        resizeTo(remembered.scale());
#endif
        web.goToURL(juce::WebBrowserComponent::getResourceProviderRoot());
        shown = synth.positions();
        riemann::Shown old;
        while (synth.hits.pop(old)) // notes from before this window opened
        {
        }
        startTimerHz(120); // a note is told within 8 ms of being made, before it is heard at a buffer of 512 (10.7 ms at 48 kHz)
    }
    ~Face() override
    {
        stopTimer();
#if JUCE_IOS
        if (Push::inApp != nullptr)
            Push::inApp->told = nullptr;
#endif
        for (auto &id : grabbed)
            if (auto *q = synth.params.getParameter(id))
                q->endChangeGesture();
        // a key or chord still under a finger when the window closes would sound on with nothing to release it
        if (!synth.holding())
        {
            for (auto &h : synth.faceHeld)
            {
                RiemannProcessor::Ask a;
                a.kind = RiemannProcessor::Ask::noteOff;
                juce::String(std::get<0>(h)).copyToUTF8(a.id, sizeof(a.id));
                synth.ask(a);
            }
            synth.faceHeld.clear();
        }
    }

    /** The largest the window may be on its screen, less the host's own frame: what hangs below can't be reached, the
        corner first of all. Before it is on a screen, the one the pointer is on, where a host is about to open it. */
    double largest() const
    {
        const auto &displays = juce::Desktop::getInstance().getDisplays();
        const auto *d = getPeer() != nullptr ? displays.getDisplayForRect(getScreenBounds()) : displays.getDisplayForPoint(juce::Desktop::getMousePosition());
        if (d == nullptr)
            d = displays.getPrimaryDisplay();
        return d == nullptr ? 1.0 : juce::jlimit(0.6, 2.0, juce::jmin(d->userArea.getWidth() / double(WIDE), (d->userArea.getHeight() - 44) / double(HIGH)));
    }
    /** the window at this size, or as near it as its screen allows */
    void resizeTo(double scale)
    {
        scale = juce::jlimit(0.6, largest(), scale);
        const juce::ScopedValueSetter<bool> mine(resizing, true);
        setSize(juce::roundToInt(WIDE * scale), juce::roundToInt(HIGH * scale));
    }

    void resized() override
    {
        web.setBounds(getLocalBounds());
        byHost = byHost || !resizing;
        still = 0;
    }
    /** a window that was hidden missed what changed meanwhile: say it all again */
    void visibilityChanged() override
    {
#if JUCE_IOS
        trace(isVisible() ? "shown" : "hidden");
#endif
        if (isVisible() && ready)
            hello();
    }
    void paint(juce::Graphics &g) override { g.fillAll(juce::Colour(0xff0b0e0c)); }

    static juce::WebBrowserComponent::Options options()
    {
        auto o = juce::WebBrowserComponent::Options{}.withNativeIntegrationEnabled().withResourceProvider([](const juce::String &url) { return resource(url); });
#if JUCE_WINDOWS
        // WebView2 keeps its files in a folder it can write to: never next to the host
        o = o.withBackend(juce::WebBrowserComponent::Options::Backend::webview2)
                .withWinWebView2Options(juce::WebBrowserComponent::Options::WinWebView2{}
                                            .withUserDataFolder(juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("RiemannSynthWebView"))
                                            .withBackgroundColour(juce::Colour(0xff0b0e0c)));
#endif
#if JUCE_IOS
        // An iOS host loads the plugin before it asks for its view, and hides and shows the view as the user moves
        // around: the page stays loaded, so the face is there the moment the view is (else it loads again each time).
        o = o.withKeepPageLoadedWhenBrowserIsHidden();
#endif
        return o;
    }

  private:
    static std::optional<juce::WebBrowserComponent::Resource> resource(const juce::String &url)
    {
        const auto name = url == "/" ? juce::String("index.html") : url.fromLastOccurrenceOf("/", false, false).upToFirstOccurrenceOf("?", false, false);
        // the text is UTF-8 and says so: without it a web view reads a flat sign as three letters
        const char *mime = name.endsWith(".html") ? "text/html; charset=utf-8" : name.endsWith(".js") ? "text/javascript; charset=utf-8" : name.endsWith(".css") ? "text/css; charset=utf-8" : name.endsWith(".json") ? "application/json" : name.endsWith(".webp") ? "image/webp" : name.endsWith(".woff2") ? "font/woff2" : "application/octet-stream";
        for (int i = 0; i < RiemannData::namedResourceListSize; ++i)
            if (name == RiemannData::originalFilenames[i])
            {
                int size = 0;
                const char *data = RiemannData::getNamedResource(RiemannData::namedResourceList[i], size);
#if JUCE_IOS
                if (name == "index.html")
                    return page(data, size);
#endif
                juce::WebBrowserComponent::Resource r;
                r.data.resize(size_t(size));
                std::memcpy(r.data.data(), data, size_t(size));
                r.mimeType = mime;
                return r;
            }
        return std::nullopt;
    }

#if JUCE_IOS
    /** On iOS the page is told so before its scripts run (data-ios on <html>): it lays the face out in whatever room the
        host gives it (riemann-synth.js, fitIOS; the rules are at the end of plugin/ui/index.html), and may draw to the
        screen's edges, which it keeps clear of by itself. tests/face.mjs makes these same edits and fails if one finds
        nothing to replace. The page also says when its first frame is drawn, for the test host's clock (ios-try/). */
    static juce::WebBrowserComponent::Resource page(const char *data, int size)
    {
        auto html = juce::String::fromUTF8(data, size);
        html = html.replace("<html lang=\"en\">", "<html lang=\"en\" data-ios>");
        html = html.replace("width=device-width, initial-scale=1", "width=device-width, initial-scale=1, viewport-fit=cover, user-scalable=no");
        html = html.replace("</body>", "<script>requestAnimationFrame(() => requestAnimationFrame(() => window.__JUCE__?.backend?.emitEvent(\"rs\", "
                                       "{ t: \"drawn\", w: innerWidth, h: innerHeight })));</script>\n</body>");
        const auto utf8 = html.toStdString();
        juce::WebBrowserComponent::Resource r;
        r.data.resize(utf8.size());
        std::memcpy(r.data.data(), utf8.data(), utf8.size());
        r.mimeType = "text/html; charset=utf-8";
        return r;
    }

    /** moments the test host reads back from the system log */
    static void trace(const juce::String &what) { os_log(OS_LOG_DEFAULT, "RIEMANN-AUV3 %{public}s", what.toRawUTF8()); }

    /** where the player stands with news by notification (plugin/ios/Ios.h); in a host there is none */
    static juce::String push() { return Push::inApp != nullptr ? Push::inApp->now() : "off"; }
    void tellPush()
    {
        if (!ready)
            return;
        auto *m = new juce::DynamicObject();
        m->setProperty("t", "push");
        m->setProperty("push", push());
        tell(m);
    }
#endif

    void tell(juce::DynamicObject *m) { web.emitEventIfBrowserIsVisible("rs", juce::var(m)); }

    /** everything the face needs to look like the plugin: sent when it opens */
    void hello()
    {
        synth.letGoOfFace(); // what is held is told below
        auto *m = new juce::DynamicObject();
        m->setProperty("t", "state");
        m->setProperty("p", synth.settings());
        m->setProperty("preset", juce::String(riemann::presets()[size_t(synth.program.load())].id));
        juce::Array<juce::var> held;
        for (auto &[id, midi, v] : synth.faceHeld)
            held.add(juce::Array<juce::var>{juce::String(id), midi, v});
        m->setProperty("prog", chords());
        m->setProperty("held", held);
        m->setProperty("hold", synth.holding());
        m->setProperty("playing", synth.playing());
        m->setProperty("waits", synth.waiting());
        m->setProperty("build", RIEMANN_BUILD);
        m->setProperty("version", JucePlugin_VersionString);
        m->setProperty("news", news());
#if JUCE_IOS
        m->setProperty("app", Push::inApp != nullptr); // the app of its own, or a plugin in a host
        m->setProperty("push", push());
        trace("state app " + juce::String(Push::inApp != nullptr ? "true" : "false") + " push " + push());
#endif
        tell(m);
        shown = synth.positions();
        saidAway = putAways;
        ready = true;
    }

    /** the chords as the plugin has them, from now on the ones the face shows */
    juce::var chords()
    {
        shownChords = synth.chordSteps;
        juce::Array<juce::var> steps;
        for (int s : synth.progression())
            steps.add(s);
        return steps;
    }

    /** what the page needs to say what is new: whether to ask brumm.club, the last answer, and what the player did with each message */
    juce::var news()
    {
        const auto &last = LastAnswer::inThisHost();
        juce::Array<juce::var> gone;
        for (auto &id : remembered.gone())
            gone.add(id);
        auto *m = new juce::DynamicObject();
#if JUCE_IOS
        m->setProperty("ask", false); // Apple allows a plugin no news in its window, and the app has its own way (Push)
#else
        m->setProperty("ask", last.old());
#endif
        m->setProperty("text", last.text());
        m->setProperty("gone", gone);
        return juce::var(m);
    }

    /** what the face says about its window, not about the sound */
    bool heardWindow(const juce::String &t, const juce::var &m)
    {
        if (t == "size") // the corner: grabbed, dragged to so many times the width it had, dropped; or back to normal
        {
            const juce::String k = m["k"].toString();
            const double v = double(m["v"]);
            if (k == "grab")
                grip = getWidth() / double(WIDE);
            else if (k == "to" && grip > 0 && std::isfinite(v))
                resizeTo(grip * v);
            else if (k == "normal")
            {
                resizeTo(1);
                remembered.setScale(1); // also where this screen only has room for less
                grip = 0;
            }
            else if (k == "drop")
            {
                if (grip > 0 && std::abs(getWidth() - grip * WIDE) > 0.5)
                    remember();
                grip = 0;
            }
        }
        else if (t == "asked")
            LastAnswer::inThisHost().keep(m["text"].toString());
        else if (t == "gone")
        {
            remembered.putAway(m["id"].toString(), bool(m["seen"]));
            ++putAways; // the other windows of this host hear of it (timerCallback)
        }
        else if (t == "open")
        {
            if (const juce::String url = m["url"].toString(); Settings::mayOpen(url))
#if JUCE_IOS
                openInBrowser(*this, url);
#else
                juce::URL(url).launchInDefaultBrowser();
#endif
        }
#if JUCE_IOS
        else if (t == "push")
        {
            if (Push::inApp != nullptr)
                Push::inApp->want(bool(m["on"]));
        }
        else if (t == "licences")
            showLicences(*this);
#endif
        else
            return false;
        return true;
    }
    void remember() { remembered.setScale(getWidth() / double(WIDE)); }

    /** the window has kept its size for a while */
    void settled()
    {
        // a host that did not follow: rather a smaller window than one cut off at the host's edge
        if (const auto *parent = getParentComponent())
        {
            const auto room = getLocalArea(parent, parent->getLocalBounds());
            if (room.getWidth() >= 200 && (room.getWidth() < getWidth() - 2 || room.getHeight() < getHeight() - 2))
            {
                resizeTo(juce::jmin(room.getWidth() / double(WIDE), room.getHeight() / double(HIGH)));
                byHost = false;
            }
        }
        // the player resized it by the host's frame; what a host does while it opens the window is not his word
        if (byHost && juce::Time::getMillisecondCounter() - opened > 2000 && std::abs(getWidth() - remembered.scale() * WIDE) > 3)
            remember();
        byHost = false;
    }
    /** a window that came to another screen, or whose screen changed, still fits it */
    void checkScreen()
    {
        if (getPeer() == nullptr)
            return;
        const double most = largest();
        if (std::abs(most - screen) > 0.001 && getWidth() > WIDE * most + 2)
            resizeTo(most);
        screen = most;
    }

    void heard(const juce::var &m)
    {
        if (ready)
            letGo();
        const juce::String t = m["t"].toString(), k = m["k"].toString();
#if JUCE_IOS
        if (t == "hello" && !ready)
            trace("hello");
        if (t == "drawn")
        {
            trace("drawn " + juce::String(int(m["w"])) + "x" + juce::String(int(m["h"])));
#if TARGET_OS_SIMULATOR // looking for what quick taps do; goes again
            web.evaluateJavascript(R"js((() => { if (window.looked) return; window.looked = true; const t0 = performance.now(), name = (e) => { const b = e.target.closest && e.target.closest("button"); return b ? b.id || b.dataset.key || b.dataset.chord || b.textContent.slice(0, 12) : e.target.tagName || "window"; }, say = (e) => window.__JUCE__.backend.emitEvent("rs", { t: "looked", e });
                for (const k of ["touchstart", "touchend", "touchcancel", "pointerdown", "pointerup", "pointercancel", "click", "dblclick", "blur"]) window.addEventListener(k, (e) => setTimeout(() => say([Math.round(performance.now() - t0), Math.round(e.timeStamp - t0), k, e.pointerId ?? "", e.isTrusted ? "" : "made", e.defaultPrevented ? "prevented" : "", name(e), e.touches ? e.touches.length + " down" : ""].join(" "))), true);
                let words = 0, last = null; window.__JUCE__.backend.addEventListener("rs", (m) => { if (m.t === "now") { words++; last = m; } });
                setInterval(() => { say("beat " + Math.round(performance.now() - t0) + " " + document.querySelector("#rs-playLbl").textContent + ", " + words + " words, the last: playing " + (last && last.playing) + " tick " + (last && last.tick)); words = 0; }, 500); })())js");
#endif
            return;
        }
#if TARGET_OS_SIMULATOR
        if (t == "looked")
        {
            trace("page " + m["e"].toString() + (synth.playing() ? " [plugin plays]" : " [plugin off]"));
            return;
        }
        if (t != "set") // the test reads what its fingers did
            trace("face " + t + " " + m["id"].toString());
#endif
#endif
        auto note = [&](RiemannProcessor::Ask::Kind kind) {
            RiemannProcessor::Ask a;
            a.kind = kind;
            m["id"].toString().copyToUTF8(a.id, sizeof(a.id));
            const double midi = double(m["midi"]), v = double(m["v"]);
            // The face's notes come already moved by the octave switch. With a preset's octave on top, a chord button can
            // go past MIDI's top, as Play's chords do there; none goes four octaves past either end.
            a.midi = std::isfinite(midi) ? juce::jlimit(-48, 127 + 48, juce::roundToInt(midi)) : 69;
            a.v = std::isfinite(v) ? float(juce::jlimit(0.0, 1.0, v)) : 0.8f;
            synth.ask(a);
        };
        auto change = [&](const juce::String &id, double value) {
            if (!std::isfinite(value)) // the page never sends this; nothing that is no number goes further
                return;
            auto *q = synth.params.getParameter(id == "shift" ? juce::String("octave") : id); // the octave switch, by the face's name for it
            if (!q) // what a preset says without a knob (Follow, the octave of Play's chords)
            {
                synth.setByName(id, value);
                return;
            }
            const bool loose = !grabbed.contains(id);
            if (loose)
                q->beginChangeGesture();
            synth.setByName(id, value);
            if (loose)
                q->endChangeGesture();
        };
        if (heardWindow(t, m))
            return;
        if (t == "hello")
            hello();
        else if (t == "set")
            change(k, double(m["v"]));
        else if (t == "grab")
        {
            if (auto *q = synth.params.getParameter(k); q && !grabbed.contains(k))
            {
                q->beginChangeGesture();
                grabbed.add(k);
            }
        }
        else if (t == "drop")
        {
            if (auto *q = synth.params.getParameter(k); q && grabbed.contains(k))
            {
                q->endChangeGesture();
                grabbed.removeString(k);
            }
        }
        else if (t == "groove")
        {
            for (auto *name : {"groove", "order", "rhythm", "rate"})
                change(name, RiemannProcessor::choiceIndex(name, m[name].toString()));
            change("oct", double(m["oct"]));
            change("up", double(m["up"]));
        }
        else if (t == "preset")
        {
            for (size_t i = 0; i < riemann::presets().size(); ++i)
                if (m["id"].toString() == riemann::presets()[i].id)
                    synth.program = int(i);
            synth.updateHostDisplay(juce::AudioProcessorListener::ChangeDetails{}.withProgramChanged(true));
        }
        else if (t == "on")
        {
            note(RiemannProcessor::Ask::noteOn);
            synth.faceHeld.emplace_back(m["id"].toString().toStdString(), int(m["midi"]), float(double(m["v"])));
        }
        else if (t == "off")
        {
            note(RiemannProcessor::Ask::noteOff);
            const auto id = m["id"].toString().toStdString();
            synth.faceHeld.erase(std::remove_if(synth.faceHeld.begin(), synth.faceHeld.end(), [&](auto &h) { return std::get<0>(h) == id; }), synth.faceHeld.end());
        }
        else if (t == "alloff")
        {
            note(RiemannProcessor::Ask::allOff);
            synth.faceHeld.clear();
        }
        else if (t == "play" || t == "stop") // the sound takes it at its next block; a saved project has it at once
        {
            change("play", t == "play" ? 1 : 0);
            if (t == "play")
                synth.playPressed();
        }
        else if (t == "hold")
            change("hold", bool(m["on"]) ? 1 : 0);
        else if (t == "prog")
        {
            std::vector<int> steps;
            if (auto *list = m["steps"].getArray())
                for (auto &s : *list) // a chord is a step of the scale, 1 to 7, and there are at most eight
                    if ((s.isInt() || s.isInt64() || s.isDouble()) && double(s) >= 1 && double(s) <= 7 && steps.size() < 8)
                        steps.push_back(int(s));
            if (!steps.empty() && steps != synth.progression())
            {
                synth.setChords(steps);
                shownChords = synth.chordSteps;
                // no parameter moved: the host learns here that there is something to save, and to undo
                synth.updateHostDisplay(juce::AudioProcessorListener::ChangeDetails{}.withNonParameterStateChanged(true));
            }
        }
        // The face already shows what it just set: only those count as shown. (Taking everything as shown here
        // swallowed what the host had moved meanwhile, and the face kept the old value.)
        auto seen = [&](const juce::String &id) {
            const auto now = synth.positions();
            for (size_t i = 0; i < now.size(); ++i)
                if (id == RiemannProcessor::parameterId(int(i)))
                    shown[i] = now[i];
        };
        if (t == "set")
            seen(k);
        else if (t == "hold")
            seen("hold");
        else if (t == "groove")
            for (auto *name : {"groove", "order", "rhythm", "rate", "oct", "up"})
                seen(name);
    }

    /** the host let go of what the face holds (Hold turned off, another chord pressed, a panic): the face lets go too */
    void letGo()
    {
        if (!synth.letGoOfFace())
            return;
        auto *m = new juce::DynamicObject();
        m->setProperty("t", "letgo");
        tell(m);
    }

    /** 120 times a second: the notes that started, and anything the host changed */
    void timerCallback() override
    {
#if !JUCE_IOS // there the host's size is the size
        if (++still == 70 && grip == 0) // 0.6 s
            settled();
        if (still % 60 == 0 && grip == 0)
            checkScreen();
#endif
        if (!ready)
            return;
        letGo();
        if (saidAway != putAways)
        {
            saidAway = putAways;
            auto *m = new juce::DynamicObject();
            m->setProperty("t", "news");
            m->setProperty("news", news());
            tell(m);
        }
        const auto now = synth.positions();
        if (now != shown || synth.chordSteps != shownChords) // the chords: a host's undo, or a project loaded under the open window
        {
            const juce::var all = synth.settings();
            auto *p = new juce::DynamicObject();
            for (size_t i = 0; i < now.size(); ++i)
                if (now[i] != shown[i])
                {
                    const juce::String id = RiemannProcessor::parameterId(int(i));
                    p->setProperty(id, all[juce::Identifier(id)]);
                }
            shown = now;
            auto *m = new juce::DynamicObject();
            m->setProperty("t", "params");
            m->setProperty("p", juce::var(p));
            if (synth.chordSteps != shownChords)
                m->setProperty("prog", chords());
            if (const int pr = synth.program.load(); pr != program)
            {
                program = pr;
                m->setProperty("preset", juce::String(riemann::presets()[size_t(pr)].id));
            }
            tell(m);
        }
        // each note with the seconds until it is heard, counted from `sent`, this moment on the computer's clock: the
        // face takes off whatever the message spent on its way (riemann-synth.js, fromPlugin)
        juce::Array<juce::var> hits;
        riemann::Shown s;
        const double sent = juce::Time::getMillisecondCounterHiRes();
        while (synth.hits.pop(s))
            hits.add(juce::Array<juce::var>{s.midi, (s.ms - sent) / 1000, s.seconds});
        const int notes = synth.notes.load(), playing = synth.playing() ? 1 : 0, waits = synth.waiting() ? 1 : 0, chords = synth.chordsDown.load();
        const float wheel = synth.wheelHeight.load();
        const long long tick = synth.tick.load();
        if (hits.isEmpty() && notes == lastNotes && playing == lastPlaying && waits == lastWaits && chords == lastChords && wheel == lastWheel && (!playing || tick / 12 == lastTick / 12))
            return;
        lastNotes = notes;
        lastPlaying = playing;
        lastWaits = waits;
        lastChords = chords;
        lastWheel = wheel;
        lastTick = tick;
        auto *m = new juce::DynamicObject();
        m->setProperty("t", "now");
        m->setProperty("hits", hits);
        m->setProperty("sent", sent);
        m->setProperty("notes", notes);
        // Play on, and whether it waits: the host tells where its song is and stands still (the button reads Waiting)
        m->setProperty("playing", playing != 0);
        m->setProperty("waits", waits != 0);
        m->setProperty("chords", chords); // the chord buttons the host presses, a bit for each step
        m->setProperty("tick", double(tick));
        m->setProperty("wheel", wheel);
        tell(m);
    }

    RiemannProcessor &synth;
    juce::WebBrowserComponent web;
    std::array<float, 23> shown{};
    int shownChords = 0;
    static inline int putAways = 0; // how often a message was closed or clicked, in all windows of this host
    int saidAway = 0;
    juce::StringArray grabbed;
    bool ready = false;
    // the window: its natural size, what the computer remembers of it, and where a resize stands
    static constexpr int WIDE = 988, HIGH = 681;
    Settings remembered;
    bool resizing = false, byHost = false;
    double grip = 0, screen = 0; // the scale when the corner was grabbed (0: it isn't); the largest this screen allows
    int still = 0;               // ticks of the timer since the size last changed
    const juce::uint32 opened = juce::Time::getMillisecondCounter();
    int lastNotes = -1, lastPlaying = -1, lastWaits = -1, lastChords = -1, program = -1;
    float lastWheel = -2;
    long long lastTick = -1;
};
} // namespace

juce::AudioProcessorEditor *makeEditor(RiemannProcessor &p)
{
    const auto options = Face::options();
    if (juce::WebBrowserComponent::areOptionsSupported(options))
        return new Face(p, options);
    return new juce::GenericAudioProcessorEditor(p);
}

#else

juce::AudioProcessorEditor *makeEditor(RiemannProcessor &p) { return new juce::GenericAudioProcessorEditor(p); }

#endif
