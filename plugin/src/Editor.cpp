#include "Editor.h"

#include "RiemannData.h"

#include <juce_gui_extra/juce_gui_extra.h>

#if JUCE_IOS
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
        // An iOS host gives a plugin whatever room it has (an AUv3's view takes the host's size): take any size, and
        // the page fills it (page(), below). The desktop window stays 988 wide.
        setResizable(true, false);
        setResizeLimits(240, 200, 4096, 4096);
        trace("editor");
#endif
        setSize(988, height());
        web.goToURL(juce::WebBrowserComponent::getResourceProviderRoot());
        shown = synth.positions();
        riemann::Shown old;
        while (synth.hits.pop(old)) // notes from before this window opened
        {
        }
        startTimerHz(30);
    }
    ~Face() override
    {
        stopTimer();
        for (auto &id : grabbed)
            if (auto *q = synth.params.getParameter(id))
                q->endChangeGesture();
        // a key or chord still under a finger when the window closes would sound on with nothing to release it
        if (!synth.hold)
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

    /** The face is 681 high. A laptop's screen can be shorter than that (1920 by 1080 at 150% leaves 672, less the
        host's own frame), and what hangs below the screen can't be reached: the window is then as high as the
        shortest screen allows, and the page gives the difference up (plugin/ui/index.html). */
    static int height()
    {
        int h = 681;
        for (auto &d : juce::Desktop::getInstance().getDisplays().displays)
            h = juce::jmin(h, d.userArea.getHeight() - 44);
        return juce::jmax(596, h);
    }

    void resized() override { web.setBounds(getLocalBounds()); }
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
    /** On iOS the page fills whatever the host gives: no fixed width, and it scrolls when the host is shorter than the
        face. It also says when its first frame is drawn, for the test host's clock (branch ios-auv3-try). */
    static juce::WebBrowserComponent::Resource page(const char *data, int size)
    {
        auto html = juce::String::fromUTF8(data, size);
        html = html.replace("[data-synth] { width: 980px; }",
                            "[data-synth] { width: 100%; max-width: 980px; margin: 0 auto; }\n"
                            "html, body { overflow-x: hidden; overflow-y: auto; -webkit-text-size-adjust: 100%; }");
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
#endif

    void tell(juce::DynamicObject *m) { web.emitEventIfBrowserIsVisible("rs", juce::var(m)); }

    /** everything the face needs to look like the plugin: sent when it opens */
    void hello()
    {
        auto *m = new juce::DynamicObject();
        m->setProperty("t", "state");
        m->setProperty("p", synth.settings());
        m->setProperty("preset", juce::String(riemann::presets()[size_t(synth.program.load())].id));
        juce::Array<juce::var> steps, held;
        for (int s : synth.progression)
            steps.add(s);
        for (auto &[id, midi, v] : synth.faceHeld)
            held.add(juce::Array<juce::var>{juce::String(id), midi, v});
        m->setProperty("prog", steps);
        m->setProperty("held", held);
        m->setProperty("hold", synth.hold);
        m->setProperty("playing", synth.playing.load() != 0);
        m->setProperty("build", RIEMANN_BUILD);
        tell(m);
        shown = synth.positions();
        ready = true;
    }

    void heard(const juce::var &m)
    {
        const juce::String t = m["t"].toString(), k = m["k"].toString();
#if JUCE_IOS
        if (t == "hello" && !ready)
            trace("hello");
        if (t == "drawn")
        {
            trace("drawn " + juce::String(int(m["w"])) + "x" + juce::String(int(m["h"])));
            return;
        }
#endif
        auto note = [&](RiemannProcessor::Ask::Kind kind) {
            RiemannProcessor::Ask a;
            a.kind = kind;
            m["id"].toString().copyToUTF8(a.id, sizeof(a.id));
            const double midi = double(m["midi"]), v = double(m["v"]);
            a.midi = std::isfinite(midi) ? juce::jlimit(0, 127, juce::roundToInt(midi)) : 69;
            a.v = std::isfinite(v) ? float(juce::jlimit(0.0, 1.0, v)) : 0.8f;
            synth.ask(a);
        };
        auto change = [&](const juce::String &id, double value) {
            if (!std::isfinite(value)) // the page never sends this; nothing that is no number goes further
                return;
            auto *q = synth.params.getParameter(id);
            if (!q) // what a preset says without a knob: Follow, and the octave of Play's chords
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
        else if (t == "play")
            note(RiemannProcessor::Ask::play);
        else if (t == "stop")
            note(RiemannProcessor::Ask::stop);
        else if (t == "hold")
            synth.hold = bool(m["on"]);
        else if (t == "prog")
        {
            std::vector<int> steps;
            if (auto *list = m["steps"].getArray())
                for (auto &s : *list) // a chord is a step of the scale, 1 to 7, and there are at most eight
                    if ((s.isInt() || s.isInt64() || s.isDouble()) && double(s) >= 1 && double(s) <= 7 && steps.size() < 8)
                        steps.push_back(int(s));
            if (!steps.empty())
                synth.setChords(steps);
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
        else if (t == "groove")
            for (auto *name : {"groove", "order", "rhythm", "rate", "oct", "up"})
                seen(name);
    }

    /** thirty times a second: the notes that started, and anything the host changed */
    void timerCallback() override
    {
        if (!ready)
            return;
        const auto now = synth.positions();
        if (now != shown)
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
            if (const int pr = synth.program.load(); pr != program)
            {
                program = pr;
                m->setProperty("preset", juce::String(riemann::presets()[size_t(pr)].id));
            }
            tell(m);
        }
        juce::Array<juce::var> hits;
        riemann::Shown s;
        while (synth.hits.pop(s))
            hits.add(juce::Array<juce::var>{s.midi, s.in, s.seconds});
        const int notes = synth.notes.load(), playing = synth.playing.load();
        const float wheel = synth.wheelHeight.load();
        const long long tick = synth.tick.load();
        if (hits.isEmpty() && notes == lastNotes && playing == lastPlaying && wheel == lastWheel && (!playing || tick / 12 == lastTick / 12))
            return;
        lastNotes = notes;
        lastPlaying = playing;
        lastWheel = wheel;
        lastTick = tick;
        auto *m = new juce::DynamicObject();
        m->setProperty("t", "now");
        m->setProperty("hits", hits);
        m->setProperty("notes", notes);
        m->setProperty("playing", playing != 0);
        m->setProperty("tick", double(tick));
        m->setProperty("wheel", wheel);
        tell(m);
    }

    RiemannProcessor &synth;
    juce::WebBrowserComponent web;
    std::array<float, 21> shown{};
    juce::StringArray grabbed;
    bool ready = false;
    int lastNotes = -1, lastPlaying = -1, program = -1;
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
