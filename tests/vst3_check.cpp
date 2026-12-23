// The built VST3 as a VST3 host sees it: how many parameters it shows, that the ones from the first beta kept their
// names and ids (saved projects and automation find them by id), and that the MIDI controllers it uses still arrive on
// every channel although the plugin has one parameter for each, not JUCE's 2,080 (CMakeLists.txt says why).
//
//   vst3-check "<path to>/Riemann Synth.vst3"          (ctest runs it)
//   vst3-check "<path to>/Riemann Synth.vst3" list     only what the host sees: index, id, name, automatable
#include <juce_audio_processors_headless/juce_audio_processors_headless.h>

#include <cmath>
#include <iostream>

static int failures = 0;
static void check(const juce::String &what, bool ok)
{
    if (!ok)
        ++failures;
    std::cout << (ok ? "ok    " : "FAIL  ") << what << std::endl;
}

using Midi = std::vector<std::pair<double, juce::MidiMessage>>; // seconds, message

/** the plugin, loaded through JUCE's VST3 host */
struct Loaded
{
    juce::VST3PluginFormatHeadless format;
    juce::OwnedArray<juce::PluginDescription> types;
    std::unique_ptr<juce::AudioPluginInstance> p;
    juce::String error;
    static constexpr double sr = 48000;
    static constexpr int size = 512;

    explicit Loaded(const juce::String &path)
    {
        format.findAllTypesForFile(types, path);
        if (!types.isEmpty())
            p = format.createInstanceFromDescription(*types[0], sr, size, error);
    }
    juce::AudioProcessorParameter *param(const juce::String &name) const
    {
        for (auto *q : p->getParameters())
            if (q->getName(64) == name)
                return q;
        return nullptr;
    }
    /** one block, with what falls in it from `midi`; what the left channel made */
    void block(const Midi &midi, long long at, std::vector<float> &out)
    {
        juce::AudioBuffer<float> buffer(2, size);
        buffer.clear();
        juce::MidiBuffer m;
        for (auto &[when, what] : midi)
            if (const auto s = (long long)std::llround(when * sr); s >= at && s < at + size)
                m.addEvent(what, int(s - at));
        p->processBlock(buffer, m);
        out.insert(out.end(), buffer.getReadPointer(0), buffer.getReadPointer(0) + size);
    }
};

static juce::String pathOfPlugin;

/** two seconds of the Supersaw pad without hall and echo, a new instance each time; `height`: Height's position, if set */
static std::vector<float> play(const Midi &midi, float height = -1)
{
    Loaded l(pathOfPlugin);
    l.p->setCurrentProgram(27);
    for (auto &[name, x] : std::vector<std::pair<const char *, float>>{{"Reverb", 0.f}, {"Echo", 0.f}, {"Release", 0.2f}})
        l.param(name)->setValue(x);
    if (height >= 0)
        l.param("Height")->setValue(height);
    l.p->prepareToPlay(Loaded::sr, Loaded::size);
    std::vector<float> out;
    for (long long at = 0; at < 2 * (long long)Loaded::sr; at += Loaded::size)
        l.block(midi, at, out);
    l.p->releaseResources();
    return out;
}
static double level(const std::vector<float> &x, double from, double to)
{
    double sum = 0;
    const size_t a = size_t(from * Loaded::sr), b = std::min(x.size(), size_t(to * Loaded::sr));
    for (size_t i = a; i < b; ++i)
        sum += double(x[i]) * x[i];
    return 10 * std::log10(sum / double(b - a) + 1e-20);
}
/** how far `x` is from `y`, against y's own level, in dB */
static double apart(const std::vector<float> &x, const std::vector<float> &y)
{
    std::vector<float> d(x.size());
    for (size_t i = 0; i < x.size(); ++i)
        d[i] = x[i] - y[i];
    return level(d, 0, 2) - level(y, 0, 2);
}
static juce::String dB(double x) { return juce::String(juce::roundToInt(x)) + " dB"; }

int main(int argc, char **argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    pathOfPlugin = argc > 1 ? juce::String::fromUTF8(argv[1]) : juce::String();
    Loaded l(pathOfPlugin);
    if (!l.p)
    {
        std::cout << "FAIL  the plugin at \"" << pathOfPlugin << "\" does not load: " << l.error << std::endl;
        return 1;
    }
    const auto &all = l.p->getParameters();
    auto idOf = [](juce::AudioProcessorParameter *q) { return dynamic_cast<juce::HostedAudioProcessorParameter *>(q)->getParameterID(); };
    if (argc > 2)
    {
        for (auto *q : all)
            std::cout << q->getParameterIndex() << "\t" << idOf(q) << "\t" << q->getName(64) << "\t" << (q->isAutomatable() ? "automatable" : "") << "\n";
        return 0;
    }

    // what a host finds the plugin by in a saved song: another number, and every song with a beta in it has lost it
    check("the host knows it by the number the betas had (" + juce::String(l.p->getPluginDescription().uniqueId) + ")", l.p->getPluginDescription().uniqueId == -1397258996);

    // Ableton Live shows a plugin's knobs by itself only up to 64 parameters
    check("the host sees " + juce::String(all.size()) + " parameters in all", all.size() == 35);
    {
        // as the first beta (0.1.0) has them; Bypass and Program are JUCE's
        const std::vector<std::pair<const char *, const char *>> beta{
            {"926454055", "Height"},
            {"109399969", "Shape"},
            {"766684922", "Brightness"},
            {"106629499", "Phase"},
            {"740224584", "Attack"},
            {"95459258", "Decay"},
            {"1090594823", "Release"},
            {"113126854", "Width"},
            {"1213131218", "Reverb"},
            {"3530753", "Hall size"},
            {"3107365", "Echo"},
            {"96835762", "Echo time"},
            {"1336493441", "Zeros a note"},
            {"3314342", "Sides start"},
            {"910017530", "Groove"},
            {"106006350", "Arp order"},
            {"1216005270", "Arp rhythm"},
            {"3493088", "Arp rate"},
            {"109856", "Arp octaves"},
        };
        juce::String wrong;
        for (size_t i = 0; i < beta.size(); ++i)
            if (idOf(all[int(i)]) != beta[i].first || all[int(i)]->getName(64) != beta[i].second)
                wrong << " " << beta[i].second << " (now " << idOf(all[int(i)]) << ", " << all[int(i)]->getName(64) << ")";
        check("the first beta's " + juce::String(int(beta.size())) + " parameters: the same ids, names and order" + wrong, wrong.isEmpty());
        juce::StringArray names;
        for (int i = int(beta.size()); i < all.size(); ++i)
            names.add(all[i]->getName(64));
        check("after them: " + names.joinIntoString(", "), names.joinIntoString(",").startsWith("Play,Hold,Octave,Chord 1,Chord 2,Chord 3,Chord 4,Bypass,Program,MIDI ") && idOf(l.param("Bypass")) == "1652125811" && idOf(l.param("Program")) == "1886548852");
    }

    using M = juce::MidiMessage;
    const juce::uint8 loud = 100;
    const auto plain = play({{0, M::noteOn(1, 69, loud)}}), whole = play({{0, M::noteOn(1, 71, loud)}}), low = play({{0, M::noteOn(1, 67, loud)}});
    for (int ch : {1, 10})
    {
        const juce::String on = "channel " + juce::String(ch) + ": ";
        const auto up = play({{0, M::pitchWheel(ch, 16383)}, {0, M::noteOn(ch, 69, loud)}}), down = play({{0, M::pitchWheel(ch, 0)}, {0, M::noteOn(ch, 69, loud)}});
        const double a = apart(up, whole), b = apart(down, low), c = apart(whole, plain);
        check(on + "the pitch wheel up, A4 sounds as B4 (apart " + dB(a) + "), down, as G4 (" + dB(b) + "; A4 and B4 themselves: " + dB(c) + ")", a < -25 && b < -25 && c > -6);
        const auto middle = play({{0, M::pitchWheel(ch, 8192)}, {0, M::noteOn(ch, 69, loud)}});
        check(on + "the pitch wheel in the middle: the same samples as without it", middle == plain);
        const auto wheel = play({{0, M::controllerEvent(ch, 1, 64)}, {0.3, M::noteOn(ch, 69, loud)}}), knob = play({{0.3, M::noteOn(ch, 69, loud)}}, float(64 / 127.0)), still = play({{0.3, M::noteOn(ch, 69, loud)}}); // moved before the note: Height glides
        check(on + "the modulation wheel at 64 is Height at 64 of 127 (apart " + dB(apart(wheel, knob)) + "; from Height unmoved " + dB(apart(wheel, still)) + ")", apart(wheel, knob) < -60 && apart(wheel, still) > -6);
        const auto held = play({{0, M::noteOn(ch, 69, loud)}, {0.1, M::controllerEvent(ch, 64, 127)}, {0.3, M::noteOff(ch, 69)}}), let = play({{0, M::noteOn(ch, 69, loud)}, {0.3, M::noteOff(ch, 69)}}),
                   raised = play({{0, M::noteOn(ch, 69, loud)}, {0.1, M::controllerEvent(ch, 64, 127)}, {0.3, M::noteOff(ch, 69)}, {1, M::controllerEvent(ch, 64, 0)}});
        check(on + "a note on the sustain pedal rings on (" + dB(level(held, 1.5, 2)) + "; without it " + dB(level(let, 1.5, 2)) + "), and ends with the pedal (" + dB(level(raised, 1.5, 2)) + ")", level(held, 1.5, 2) > -40 && level(let, 1.5, 2) < -90 && level(raised, 1.5, 2) < -90);
        juce::String ends;
        bool quiet = true;
        for (int cc : {123, 120, 121})
        {
            const double left = level(play({{0, M::noteOn(ch, 69, loud)}, {0.5, M::controllerEvent(ch, cc, 0)}}), 1.5, 2);
            quiet = quiet && left < -90;
            ends << (ends.isEmpty() ? "" : ", ") << cc << " " << dB(left);
        }
        check(on + "all notes off, all sound off and reset controllers end a held note (" + ends + ")", quiet);
        const auto others = play({{0, M::controllerEvent(ch, 0, 90)}, {0, M::controllerEvent(ch, 7, 20)}, {0, M::controllerEvent(ch, 74, 127)}, {0, M::noteOn(ch, 69, loud)}, {0.2, M::channelPressureChange(ch, 100)}, {0.4, M::controllerEvent(ch, 11, 0)}});
        check(on + "bank, volume, cutoff, expression and pressure change nothing", others == plain);
    }
    {
        // Play on from the host, then a bypass: the host's parameter stays where the player put it
        l.p->prepareToPlay(Loaded::sr, Loaded::size);
        auto *q = l.param("Play");
        std::vector<float> out;
        q->setValue(1.f);
        l.block({}, 0, out);
        juce::AudioBuffer<float> buffer(2, Loaded::size);
        juce::MidiBuffer none;
        for (int i = 0; i < 10; ++i)
        {
            l.p->processBlockBypassed(buffer, none);
            juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
        }
        const float during = q->getValue();
        l.block({}, 0, out);
        juce::MessageManager::getInstance()->runDispatchLoopUntil(200);
        check("a bypass leaves Play on, for the host too", during == 1.f && q->getValue() == 1.f);
    }
    std::cout << (failures ? "\nFAILED: " + std::to_string(failures) : std::string("\nAll passed.")) << std::endl;
    return failures ? 1 : 0;
}
