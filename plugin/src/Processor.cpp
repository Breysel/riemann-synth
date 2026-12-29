#include "Processor.h"
#include "Editor.h"

#include "RiemannData.h"

using namespace riemann;

namespace
{
// ---------- the knobs: a position from 0 to 1 each, mapped as the web version's knob ----------
struct Knob
{
    const char *id, *name;
    double (*to)(double);
    double (*from)(double);
    double &(*ref)(Patch &);
};
const Knob KNOBS[] = {
    {"height", "Height", [](double x) { return knob::height.to(x); }, [](double v) { return knob::height.from(v); }, [](Patch &p) -> double & { return p.sound.height; }},
    {"shape", "Shape", [](double x) { return x; }, [](double v) { return v; }, [](Patch &p) -> double & { return p.sound.shape; }},
    {"bright", "Brightness", [](double x) { return knob::bright.to(x); }, [](double v) { return knob::bright.from(v); }, [](Patch &p) -> double & { return p.sound.bright; }},
    {"phase", "Phase", [](double x) { return x; }, [](double v) { return v; }, [](Patch &p) -> double & { return p.sound.phase; }},
    {"attack", "Attack", [](double x) { return knob::attack.to(x); }, [](double v) { return knob::attack.from(v); }, [](Patch &p) -> double & { return p.sound.attack; }},
    {"decay", "Decay", [](double x) { return knob::decay.to(x); }, [](double v) { return knob::decay.from(v); }, [](Patch &p) -> double & { return p.sound.decay; }},
    {"release", "Release", [](double x) { return knob::release.to(x); }, [](double v) { return knob::release.from(v); }, [](Patch &p) -> double & { return p.sound.release; }},
    {"width", "Width", [](double x) { return knob::width.to(x); }, [](double v) { return knob::width.from(v); }, [](Patch &p) -> double & { return p.sound.width; }},
    {"reverb", "Reverb", [](double x) { return x; }, [](double v) { return v; }, [](Patch &p) -> double & { return p.reverb; }},
    {"size", "Hall size", [](double x) { return x; }, [](double v) { return v; }, [](Patch &p) -> double & { return p.size; }},
    {"echo", "Echo", [](double x) { return x; }, [](double v) { return v; }, [](Patch &p) -> double & { return p.echo; }},
};
constexpr int NK = int(std::size(KNOBS));
enum Choice { cTime = NK, cVoices, cLate, cGroove, cOrder, cRhythm, cRate, cOct };
const int RATE_TICKS[] = {12, 9, 6, 4, 3, 2};
const int VOICES[] = {16, 32, 64};
const juce::StringArray GROOVES{"held", "stabs", "pulse", "arp", "one"}, ORDERS{"up", "down", "updown", "converge", "diverge", "pedal", "random"},
    RHYTHMS{"straight", "primes", "332", "gallop"}, RATES{"1/4", "1/8.", "1/8", "1/8T", "1/16", "1/16T"};

/** a value as a knob's position. Not a number (a host's automation, a typed "nan", a broken project): the middle */
float position(const Knob &k, double value)
{
    const double x = std::isfinite(value) ? k.from(value) : 0.5;
    return std::isfinite(x) ? float(juce::jlimit(0.0, 1.0, x)) : 0.5f;
}
const Knob *knobNamed(const juce::String &id)
{
    for (auto &k : KNOBS)
        if (id == k.id)
            return &k;
    return nullptr;
}
int indexOf(const int *list, int count, int value)
{
    for (int i = 0; i < count; ++i)
        if (list[i] == value)
            return i;
    return 0;
}
/** the octave switch's reach, as the face's − and + (web/riemann-synth.js, octave) */
constexpr int SHIFT_LO = -3, SHIFT_HI = 2;
/** how far the pitch wheel bends, up and down, in semitones */
constexpr double BEND = 2;
/** a host's note in the player, by its own key: its note-off ends what its note-on started, wherever the octave switch is */
std::string keyId(int n) { return "m" + std::to_string(n); }
/** A note of Chord 1 to 4, the host's parameters. It starts with "c", as the face's chord buttons do ("c1:60", by step):
    such a note has no velocity of its own (dsp/player.h, byHand). And with "cp", so the two never end each other's. */
std::string chordId(size_t button, int n) { return "cp" + std::to_string(button + 1) + ":" + std::to_string(n); }
/** how loud a chord button is (web/riemann-synth.js, chordOn) */
constexpr double CHORD_LOUD = 0.75;
/** a parameter in a saved project: put there, or changed there */
void put(juce::ValueTree &state, const char *id, float value)
{
    auto child = state.getChildWithProperty("id", id);
    if (!child.isValid())
    {
        child = juce::ValueTree("PARAM");
        child.setProperty("id", id, nullptr);
        state.appendChild(child, nullptr);
    }
    child.setProperty("value", value, nullptr);
}
juce::String seconds(double s) { return s < 1 ? juce::String(juce::roundToInt(s * 1000)) + " ms" : juce::String(s, 1) + " s"; }
juce::String percent(double v) { return juce::String(juce::roundToInt(v * 100)) + "%"; }
} // namespace

juce::String RiemannProcessor::text(const juce::String &id, float x)
{
    const Knob *k = knobNamed(id);
    if (!k)
        return {};
    const double v = k->to(x);
    if (id == "height")
        return juce::String(juce::roundToInt(v));
    if (id == "shape")
        return v < 0.02 ? "sine" : v > 0.98 ? "saw" : percent(v) + " saw";
    if (id == "bright")
        return v < 1000 ? juce::String(juce::roundToInt(v / 10) * 10) + " Hz" : juce::String(v / 1000, 1) + " kHz";
    if (id == "phase")
        return v < 0.02 ? "scattered" : v > 0.98 ? "in phase" : percent(v) + " in step";
    if (id == "decay")
        return v <= 0 ? "holds" : seconds(v);
    if (id == "attack" || id == "release")
        return seconds(v);
    if (id == "width")
        return v < 0.02 ? "mono" : percent(v);
    if (id == "size")
        return juce::String(hallSeconds(v), 1) + " s";
    return v < 0.01 ? "off" : percent(v);
}

/** what someone typed into the host's field, back to a position */
static float fromText(const juce::String &id, const juce::String &typed)
{
    const Knob *k = knobNamed(id);
    const auto s = typed.trim().toLowerCase();
    if (!k)
        return 0;
    if (s == "sine" || s == "scattered" || s == "mono" || s == "off")
        return 0;
    if (s == "saw" || s == "in phase" || s == "holds")
        return 1;
    double v = s.getDoubleValue();
    if (!std::isfinite(v))
        return 0.5f;
    if (id == "bright" && s.contains("k"))
        v *= 1000;
    else if ((id == "attack" || id == "decay" || id == "release") && s.contains("ms"))
        v /= 1000;
    else if (id == "size")
        v = std::log10(juce::jmax(0.6, v) / 0.6);
    else if (id == "shape" || id == "phase" || id == "width" || id == "reverb" || id == "echo")
        v /= 100;
    if ((id == "height" || id == "bright" || id == "attack" || id == "decay" || id == "release") && v <= 0)
        return id == "decay" ? 1.f : 0.f;
    return position(*k, v);
}

juce::AudioProcessorValueTreeState::ParameterLayout RiemannProcessor::layout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout out;
    Patch first = presets()[0].patch;
    for (auto &k : KNOBS)
    {
        const juce::String id = k.id;
        out.add(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{id, 1}, k.name, juce::NormalisableRange<float>(0.f, 1.f), position(k, k.ref(first)),
            juce::AudioParameterFloatAttributes().withStringFromValueFunction([id](float x, int) { return text(id, x); }).withValueFromStringFunction([id](const juce::String &s) { return fromText(id, s); })));
    }
    const auto &g = first.groove;
    out.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"etime", 1}, "Echo time", juce::StringArray{"1/16", "1/8", "3/16", "1/4"}, first.etime - 1));
    out.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"voices", 1}, "Zeros a note", juce::StringArray{"16", "32", "64"}, indexOf(VOICES, 3, first.sound.voices)));
    // two choices, not a switch: a host's switch keeps whatever fraction it was sent, and a saved state then fails to put it back
    out.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"late", 1}, "Sides start", juce::StringArray{"Scattered", "In step, late"}, first.sound.late ? 1 : 0));
    out.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"groove", 1}, "Groove", juce::StringArray{"Held", "Stabs", "Pulse", "Arp", "One A"}, int(g.groove)));
    out.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"order", 1}, "Arp order", juce::StringArray{"Up", "Down", "Up-down", "Converge", "Diverge", "Pedal", "Random"}, int(g.order)));
    out.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"rhythm", 1}, "Arp rhythm", juce::StringArray{"Straight", "Primes", "3-3-2", "Gallop"}, int(g.rhythm)));
    out.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"rate", 1}, "Arp rate", RATES, indexOf(RATE_TICKS, 6, g.rateTicks)));
    out.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"oct", 1}, "Arp octaves", juce::StringArray{"1", "2", "3"}, g.octaves - 1));
    // What the player's hands do, so a host can map a controller to it and automate it (testers, Dec): after the
    // sound's, new in 1.0.0 (the 2: Logic keeps the order of the older ones by it). Choices, not switches, as "late".
    const juce::StringArray onOff{"Off", "On"};
    out.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"play", 2}, "Play", onOff, 0));
    out.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"hold", 2}, "Hold", onOff, 0));
    out.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"octave", 2}, "Octave", juce::StringArray{"-3", "-2", "-1", "0", "+1", "+2"}, -SHIFT_LO));
    for (int i = 1; i <= 4; ++i)
        out.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"chord" + juce::String(i), 2}, "Chord " + juce::String(i), onOff, 0));
    return out;
}

RiemannProcessor::RiemannProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)), juce::Thread("Riemann synth room"), params(*this, nullptr, "riemann", layout())
{
    zeros = zeta::Zeros::fromBytes(RiemannData::zeros_f32, size_t(RiemannData::zeros_f32Size));
    int i = 0;
    for (auto &k : KNOBS)
        raw[size_t(i++)] = params.getRawParameterValue(k.id);
    for (auto *id : ids::choices)
        raw[size_t(i++)] = params.getRawParameterValue(id);
    for (auto *id : ids::hands)
        raw[size_t(i++)] = params.getRawParameterValue(id);
    follow = presets()[0].patch.sound.follow ? 1 : 0;
    up = presets()[0].patch.groove.up;
    startThread();
}

RiemannProcessor::~RiemannProcessor()
{
    stopThread(4000);
}

bool RiemannProcessor::isBusesLayoutSupported(const BusesLayout &layouts) const { return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo(); }

/** The knobs, as a sound. A knob that still sits where its preset put it gives the preset's exact value, not the
    32-bit position's: so a preset sounds here exactly as in the web version. */
Patch RiemannProcessor::patch() const
{
    Patch p;
    const int pr = program.load();
    const Patch *exact = pr >= 0 && pr < int(presets().size()) ? &presets()[size_t(pr)].patch : nullptr;
    for (int i = 0; i < NK; ++i)
    {
        float x = raw[size_t(i)]->load();
        if (!std::isfinite(x)) // a host may send anything: not a number would read outside the zeros
            x = 0.5f;
        x = juce::jlimit(0.f, 1.f, x);
        Patch e = exact ? *exact : Patch{};
        KNOBS[i].ref(p) = exact && position(KNOBS[i], KNOBS[i].ref(e)) == x ? KNOBS[i].ref(e) : KNOBS[i].to(x);
    }
    auto choice = [&](int c) { const float v = raw[size_t(c)]->load(); return std::isfinite(v) ? juce::roundToInt(v) : 0; };
    p.etime = choice(cTime) + 1;
    p.sound.voices = VOICES[juce::jlimit(0, 2, choice(cVoices))];
    p.sound.late = raw[cLate]->load() > 0.5f;
    p.groove.groove = GrooveKind(juce::jlimit(0, 4, choice(cGroove)));
    p.groove.order = ArpOrder(juce::jlimit(0, 6, choice(cOrder)));
    p.groove.rhythm = ArpRhythm(juce::jlimit(0, 3, choice(cRhythm)));
    p.groove.rateTicks = RATE_TICKS[juce::jlimit(0, 5, choice(cRate))];
    p.groove.octaves = juce::jlimit(1, 3, choice(cOct) + 1);
    p.sound.follow = follow.load() != 0;
    p.groove.up = up.load();
    return p;
}

juce::var RiemannProcessor::settings() const
{
    Patch p = patch();
    auto *o = new juce::DynamicObject();
    for (auto &k : KNOBS)
        o->setProperty(k.id, k.ref(p));
    o->setProperty("etime", p.etime);
    o->setProperty("voices", p.sound.voices);
    o->setProperty("late", p.sound.late ? 1 : 0);
    o->setProperty("groove", GROOVES[int(p.groove.groove)]);
    o->setProperty("order", ORDERS[int(p.groove.order)]);
    o->setProperty("rhythm", RHYTHMS[int(p.groove.rhythm)]);
    o->setProperty("rate", RATES[indexOf(RATE_TICKS, 6, p.groove.rateTicks)]);
    o->setProperty("oct", p.groove.octaves);
    o->setProperty("follow", p.sound.follow ? 1 : 0);
    o->setProperty("up", p.groove.up);
    o->setProperty("shift", shift());
    o->setProperty("hold", holding() ? 1 : 0);
    return juce::var(o);
}

void RiemannProcessor::setByName(const juce::String &name, double value)
{
    value = juce::jlimit(-1.0e6, 1.0e6, value); // nothing a page could send makes the whole numbers below overflow
    auto set = [&](const char *id, float x) {
        if (auto *p = params.getParameter(id))
            if (p->getValue() != x)
                p->setValueNotifyingHost(x);
    };
    auto pick = [&](const char *id, int index) {
        if (auto *p = params.getParameter(id))
            set(id, p->convertTo0to1(float(index)));
    };
    if (const Knob *k = knobNamed(name))
        set(k->id, position(*k, value));
    else if (name == "etime")
        pick("etime", juce::roundToInt(value) - 1);
    else if (name == "voices")
        pick("voices", indexOf(VOICES, 3, juce::roundToInt(value)));
    else if (name == "late")
        pick("late", value > 0.5 ? 1 : 0);
    else if (name == "oct")
        pick("oct", juce::roundToInt(value) - 1);
    else if (name == "follow")
        follow = value > 0.5 ? 1 : 0;
    else if (name == "up")
        up = juce::jlimit(-2, 3, juce::roundToInt(value));
    else if (name == "shift") // the sound takes it at its next block
        pick("octave", juce::jlimit(SHIFT_LO, SHIFT_HI, juce::roundToInt(value)) - SHIFT_LO);
    else if (name == "hold")
        pick("hold", value > 0.5 ? 1 : 0);
    else if (name == "play")
        pick("play", value > 0.5 ? 1 : 0);
    else if (name == "groove" || name == "order" || name == "rhythm" || name == "rate")
        pick(name.toRawUTF8(), juce::roundToInt(value));
}

const char *RiemannProcessor::parameterId(int index) { return index < NK ? KNOBS[index].id : index < NK + 8 ? ids::choices[index - NK] : index == NK + 8 ? "follow" : index == NK + 9 ? "up" : index == NK + 10 ? "shift" : "hold"; }

int RiemannProcessor::shift() const
{
    const float v = raw[OCTAVE]->load();
    return std::isfinite(v) ? juce::jlimit(SHIFT_LO, SHIFT_HI, juce::roundToInt(v) + SHIFT_LO) : 0;
}

int RiemannProcessor::choiceIndex(const juce::String &name, const juce::String &id)
{
    const auto &list = name == "groove" ? GROOVES : name == "order" ? ORDERS : name == "rhythm" ? RHYTHMS : RATES;
    return juce::jmax(0, list.indexOf(id));
}

void RiemannProcessor::applyPreset(int index)
{
    if (index < 0 || index >= int(presets().size()))
        return;
    Patch p = presets()[size_t(index)].patch;
    program = index;
    for (auto &k : KNOBS)
        setByName(k.id, k.ref(p));
    setByName("etime", p.etime);
    setByName("voices", p.sound.voices);
    setByName("late", p.sound.late ? 1 : 0);
    setByName("groove", int(p.groove.groove));
    setByName("order", int(p.groove.order));
    setByName("rhythm", int(p.groove.rhythm));
    setByName("rate", indexOf(RATE_TICKS, 6, p.groove.rateTicks));
    setByName("oct", p.groove.octaves);
    setByName("follow", p.sound.follow ? 1 : 0);
    setByName("up", p.groove.up);
    setByName("shift", 0); // a preset loads as it was made (the owner, 25 Dec); a project keeps the switch as it was saved
}

void RiemannProcessor::setCurrentProgram(int index)
{
    if (index == program.load())
        return;
    applyPreset(index);
}

const juce::String RiemannProcessor::getProgramName(int index)
{
    return index >= 0 && index < int(presets().size()) ? juce::String::fromUTF8(presets()[size_t(index)].name) : juce::String();
}

void RiemannProcessor::getStateInformation(juce::MemoryBlock &to)
{
    auto state = params.copyState();
    state.setProperty("program", program.load(), nullptr);
    state.setProperty("follow", follow.load(), nullptr);
    state.setProperty("up", up.load(), nullptr);
    // Play and the octave switch by these names too: that is how the first beta kept them, and reads them
    state.setProperty("play", playing() ? 1 : 0, nullptr);
    state.setProperty("shift", shift(), nullptr);
    put(state, "play", playing() ? 1.f : 0.f);
    for (auto *id : {"hold", "chord1", "chord2", "chord3", "chord4"}) // a hand's, not the project's
        put(state, id, 0.f);
    if (heard.load()) // the song's, as last heard: a reopened project has its echo at once
        state.setProperty("tempo", double(tempo.load()), nullptr);
    else
        state.removeProperty("tempo", nullptr);
    juce::StringArray steps;
    for (int s : progression())
        steps.add(juce::String(s));
    state.setProperty("chords", steps.joinIntoString(","), nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary(*xml, to);
}

/** A project or a preset can come from anyone, and JUCE's XML reader follows tags inside tags and entities naming
    themselves until the stack ends, and the host with it (55 bytes are enough). Ours is about 1 KB, some thirty tags and
    nothing that starts with "<!". Looked at letter by letter as the reader will see it, so no odd encoding slips by. */
static bool isPlainState(const void *data, int size)
{
    if (size <= 8 || size > 65536)
        return false;
    const auto text = juce::String::fromUTF8(static_cast<const char *>(data) + 8, size - 8);
    int tags = 0;
    for (auto p = text.getCharPointer(); !p.isEmpty();)
        if (p.getAndAdvance() == '<' && (*p == '!' || ++tags > 200))
            return false;
    return true;
}

void RiemannProcessor::setStateInformation(const void *data, int size)
{
    if (!isPlainState(data, size))
        return;
    auto xml = getXmlFromBinary(data, size);
    if (!xml || !xml->hasTagName(params.state.getType()))
        return;
    auto state = juce::ValueTree::fromXml(*xml);
    program = juce::jlimit(0, int(presets().size()) - 1, int(state.getProperty("program", 0)));
    follow = int(state.getProperty("follow", 0)) != 0 ? 1 : 0;
    up = juce::jlimit(-2, 3, int(state.getProperty("up", 0)));
    // a project from before 1.0.0 has these two by these names only; one from before 5 Dec has neither: Play off, no shift
    put(state, "play", int(state.getProperty("play", 0)) != 0 ? 1.f : 0.f);
    put(state, "octave", float(juce::jlimit(SHIFT_LO, SHIFT_HI, int(state.getProperty("shift", 0))) - SHIFT_LO));
    // whatever a project says, it opens with no hand on Hold or a chord
    for (auto *id : {"hold", "chord1", "chord2", "chord3", "chord4"})
        put(state, id, 0.f);
    juce::StringArray steps;
    steps.addTokens(state.getProperty("chords", "1,6,3,7").toString(), ",", "");
    std::vector<int> next;
    for (auto &s : steps)
        if (s.getIntValue() >= 1 && s.getIntValue() <= 7 && next.size() < 8)
            next.push_back(s.getIntValue());
    if (!next.empty())
        setChords(next);
    params.replaceState(state);
    // a project with something that is no number in it: that parameter goes back to where it starts
    for (auto *q : getParameters())
        if (!std::isfinite(q->getValue()))
            q->setValueNotifyingHost(q->getDefaultValue());
    // The song's tempo, if the project has it (one saved before 30 Nov has not: it loads as before). The room's thread
    // makes the hall and echo for it at once, so a reopened project has its echo before the first note.
    const double bpm = state.getProperty("tempo", 0.0);
    if (std::isfinite(bpm) && bpm > 20 && bpm < 999)
    {
        const double b = double(float(bpm));
        tempo = float(b);
        heard = true;
        askTime = patch().etime;
        askTempo = b;
        restored = b;
        hallNow = true;
        echoNow = true;
        notify();
    }
}

void RiemannProcessor::setChords(const std::vector<int> &steps)
{
    Ask a;
    a.kind = Ask::chords;
    a.count = int(juce::jmin(size_t(8), steps.size()));
    int all = 0;
    for (int i = 0; i < a.count; ++i)
    {
        a.steps[i] = steps[size_t(i)];
        all |= a.steps[i] << 3 * i;
    }
    chordSteps = all;
    ask(a);
}

// ---------- the sound ----------

void RiemannProcessor::prepareToPlay(double sampleRate, int)
{
    std::lock_guard<std::mutex> lock(roomLock);
    if (inst && inst->player.heldCount() > 0) // the notes held end with the old instrument
        ++letGoes;
    const Patch p = patch();
    auto next = std::make_unique<Instrument>(zeros, sampleRate);
    next->patch = p;
    next->synth.settings = p.sound;
    next->synth.reset();
    next->player.progression = progression();
    next->player.shift = shift();
    roomHall = hallSeconds(p.size);
    roomTime = p.etime;
    roomTempo = tempo.load();
    next->room.setHall(roomHall);
    next->room.setEcho(roomTime, 60.0 / roomTempo / 4);
    madeHall = askedHall = restHall = roomHall;
    restSince = -1e9;
    echoTime = roomTime;
    echoTempo = roomTempo;
    echoAskedAt = -1e9;
    lastBpm = -1;
    bpmSince = 0;
    madeEchoId = next->room.echoMade();
    guessed = !heard.load();
    restored = 0;
    hallNow = echoNow = false;
    inst = std::move(next);
    lastHeight = raw[0]->load();
    wheelHeight = -1; // the new instrument knows of no wheel
    fresh = true; // the first block knows the song's tempo (a new instance knows 124 bpm)
    down.reset();
    sustained.reset();
    pedal = false;
    buttonsAsTheyAre();
}

/** An export: the hall the settings ask for, made on the spot if it is not the one playing. While Hall size moves, the old
    one sounds on until it has rested 120 ms of the song, as played: a new hall every block had no tail at all. */
void RiemannProcessor::roomNow(bool first)
{
    std::lock_guard<std::mutex> lock(roomLock);
    const double hall = hallSeconds(inst->patch.size), now = inst->seconds();
    if (hall != restHall)
    {
        restHall = hall;
        restSince = now;
    }
    if (std::abs(hall - roomHall) > 1e-6 && (first || now - restSince > 0.12 - 1e-9))
    {
        inst->room.setHall(hall);
        roomHall = hall;
    }
}

/** Real time: the sound's thread never makes a hall; it wakes the room's thread when the size changes, and right after
    prepareToPlay asks for one at once if the song's size is not the one made (the old hall sounds until then). */
void RiemannProcessor::roomAsk(bool first)
{
    const double hall = hallSeconds(inst->patch.size);
    if (first && std::abs(hall - madeHall) > 1e-6)
        hallNow = true;
    if (first || hall != askedHall)
    {
        askedHall = hall;
        notify();
    }
}

/** When the echo is made anew, by the song's own clock and the same in an export as in real time: at once for a new
    echo time, or right after prepareToPlay for a tempo it was not made for; while the tempo moves, at most every 100 ms
    and only when it is 0.5% away from the echo's; once the tempo has stood still for 100 ms, for its exact value. An
    export makes it on the spot; in real time the room's thread makes it, and the echo playing sounds on until the new
    one takes over what it has heard (dsp/room.cpp). Only an echo that was a guess (a new instance knows 124 bpm) is
    silent until the right one is there. */
void RiemannProcessor::echoRule(bool first)
{
    const double now = inst->seconds(), bpm = tempo.load();
    const int time = inst->patch.etime;
    const bool live = !isNonRealtime();
    if (const double r = restored.exchange(0); live && r > 0) // a restored project: its echo is on the way
    {
        echoTempo = r;
        echoTime = askTime.load();
        echoAskedAt = now;
    }
    if (bpm != lastBpm)
    {
        lastBpm = bpm;
        bpmSince = now;
    }
    const bool wrong = time != echoTime || std::abs(bpm - echoTempo) > 0.005, due = now - echoAskedAt > 0.1 - 1e-9;
    if (first && live && guessed && wrong)
        inst->room.hold(madeEchoId);
    if (!(time != echoTime || (first && wrong) || (due && std::abs(bpm / echoTempo - 1) > 0.005) || (due && wrong && now - bpmSince > 0.1 - 1e-9)))
        return;
    echoTime = time;
    echoTempo = bpm;
    echoAskedAt = now;
    if (live)
    {
        askTime = time;
        askTempo = bpm;
        echoNow = true;
        notify();
        return;
    }
    std::lock_guard<std::mutex> lock(roomLock);
    inst->room.setEcho(time, 60.0 / bpm / 4);
    roomTime = time;
    roomTempo = bpm;
}

/** The room's responses are long: they are made here, off the sound's thread. A new hall once its size has rested
    120 ms (a knob being turned), or at once when asked; an echo when the sound's thread asks for one (`echoRule`). */
void RiemannProcessor::run()
{
    double seenHall = -1;
    while (!threadShouldExit())
    {
        wait(120);
        std::lock_guard<std::mutex> lock(roomLock);
        if (!inst)
            continue;
        const double hall = hallSeconds(patch().size);
        const bool nowHall = hallNow.exchange(false), still = hall == seenHall;
        seenHall = hall;
        if ((nowHall || still) && std::abs(hall - roomHall) > 1e-6)
        {
            inst->room.setHall(hall);
            roomHall = hall;
        }
        if (echoNow.exchange(false))
        {
            const int time = askTime.load();
            const double bpm = askTempo.load();
            inst->room.setEcho(time, 60.0 / bpm / 4);
            roomTime = time;
            roomTempo = bpm;
        }
    }
}

void RiemannProcessor::midi(const juce::MidiMessage &m)
{
    if (m.isNoteOn())
    {
        // The octave switch moves the host's notes. One it takes past MIDI's range (0 to 127) is not played: no note
        // folded or pinned into the range, nothing far below hearing or above the sound card's rate; its note-off then
        // finds nothing to end.
        const int n = m.getNoteNumber(), at = n + 12 * inst->player.shift;
        down.set(size_t(n));
        sustained.reset(size_t(n));
        if (at >= 0 && at <= 127)
            inst->noteOn(keyId(n), at, m.getFloatVelocity());
    }
    else if (m.isNoteOff())
    {
        const int n = m.getNoteNumber();
        down.reset(size_t(n));
        if (pedal)
            sustained.set(size_t(n));
        else
            inst->noteOff(keyId(n));
    }
    else if (m.isPitchWheel()) // 0 to 16,383, 8,192 in the middle: bends everything the synth plays
    {
        const int at = m.getPitchWheelValue() - 8192;
        inst->synth.bend = BEND * at / (at > 0 ? 8191 : 8192);
    }
    else if (m.isController() && m.getControllerNumber() == 1) // the modulation wheel moves Height
    {
        inst->wheel = knob::height.to(m.getControllerValue() / 127.0);
        wheelHeight = float(inst->wheel);
    }
    else if (m.isSustainPedalOn())
        pedal = true;
    else if (m.isSustainPedalOff())
    {
        pedal = false;
        for (int n = 0; n < 128; ++n)
            if (sustained.test(size_t(n)))
                inst->noteOff(keyId(n));
        sustained.reset();
    }
    else if (m.isAllNotesOff() || m.isAllSoundOff() || m.isResetAllControllers())
    {
        // A host's panic or stop: every note ends, and the pedal comes up (left down, every later note would hold
        // for good). "Reset all controllers" counts too: hosts send it when they stop, often without the note-offs.
        if (inst->player.heldCount() > 0)
            ++letGoes;
        inst->allOff();
        pedal = false;
        down.reset();
        sustained.reset();
        if (m.isResetAllControllers())
        {
            inst->synth.bend = 0;
            inst->wheel = -1;
            wheelHeight = -1;
        }
    }
}

/** The octave switch, as the face, the host or a reopened project left it: from here on the host's notes, the chord
    parameters and Play's chords sound that many octaves away (the face sends its own notes already moved). What sounds
    is let go: the host's notes, by their keys, so their note-offs find nothing; what the hand holds, unless Hold keeps
    it (as on the face); and what Play's chords, or a groove played by hand, hold and had lined up (dsp/player.h, moveTo). */
void RiemannProcessor::octaveNow()
{
    const int s = shift();
    if (s == inst->player.shift)
        return;
    if (!holding())
        offHand();
    for (int n = 0; n < 128; ++n)
        if (down.test(size_t(n)) || sustained.test(size_t(n)))
            inst->noteOff(keyId(n), true);
    down.reset();
    sustained.reset();
    inst->player.moveTo(s);
}

// ---------- the chord buttons and Hold, as the host moves them ----------

/** Everything held on the face or by the chord parameters ends, latched or not; the host's own notes play on. The face is
    told (letGoOfFace). */
void RiemannProcessor::offHand()
{
    if (inst->player.offHand())
        ++letGoes;
}

bool RiemannProcessor::sounds(size_t button) const
{
    const Button &b = buttons[button];
    for (int i = 0; i < b.count; ++i)
        if (inst->player.isHeld(chordId(button, b.notes[size_t(i)])))
            return true;
    return false;
}

/** the notes the button started, by their own keys, end */
void RiemannProcessor::lift(size_t button)
{
    Button &b = buttons[button];
    for (int i = 0; i < b.count; ++i)
        inst->noteOff(chordId(button, b.notes[size_t(i)]), true);
    b.count = 0;
}

/** Chord 1 to 4 pressed: what the face's button for that chord does (web/riemann-synth.js, pointerdown). With Hold on, a
    press of the chord that is held, by the face or by the host, lets it go, and a press of another takes its place. */
void RiemannProcessor::press(size_t button, bool hold)
{
    Button &b = buttons[button];
    const int step = inst->player.button(int(button) + 1); // 0: a progression of two chords has no Chord 3
    std::array<int, 5> chord{};
    const int count = step > 0 ? inst->handChord(step, chord) : 0;
    bool was = false;
    if (hold && step > 0)
    {
        was = true;
        for (int i = 0; i < count; ++i)
        {
            const int m = chord[size_t(i)];
            was = was && (inst->player.isHeld("c" + std::to_string(step) + ":" + std::to_string(m)) || inst->player.isHeld(chordId(button, m)));
        }
        offHand();
        for (auto &other : buttons)
            other.spent = true;
    }
    lift(button);
    if (step == 0 || was)
        return;
    b.step = step;
    b.latched = hold;
    b.spent = false;
    b.notes = chord;
    b.count = count;
    for (int i = 0; i < count; ++i)
        inst->noteOn(chordId(button, chord[size_t(i)]), chord[size_t(i)], CHORD_LOUD);
}

/** The chord parameters and Hold, once a block. On is the button pressed, Off is let go. The host stopping lets a pressed
    button go, or an automation that stands on On would sound on with the song standing still; the host starting presses it
    again, so a song sounds the same wherever its parameters stood before (an export). */
void RiemannProcessor::buttonsNow(const Transport &t)
{
    const bool hold = holding(), starts = t.playing && !hostRan, stops = !t.playing && hostRan;
    hostRan = t.playing;
    if (heldOn && !hold)
        offHand();
    heldOn = hold;
    std::array<bool, 4> pressed{};
    for (size_t i = 0; i < buttons.size(); ++i) // what ends goes first: it makes room among the notes at once
    {
        Button &b = buttons[i];
        const bool on = raw[CHORDS + i]->load() > 0.5f;
        pressed[i] = on && (!b.on || (starts && !b.spent && !sounds(i)));
        if ((stops || (b.on && !on)) && !b.latched)
            lift(i);
        b.on = on;
    }
    for (size_t i = 0; i < buttons.size(); ++i)
        if (pressed[i])
            press(i, hold);
}

/** Nothing is held any more: a chord parameter that stands on On (a project, an automation) sounds only once it is
    pressed anew, or the host starts. */
void RiemannProcessor::buttonsAsTheyAre()
{
    for (size_t i = 0; i < buttons.size(); ++i)
    {
        buttons[i] = {};
        buttons[i].on = raw[CHORDS + i]->load() > 0.5f;
    }
    heldOn = holding();
    hostRan = false;
}

/** As a new one, with the settings as they are now (a preset picked since the last block would glide in from the one
    before). The sound's clock begins at 0 again, so what was timed by it does too: or the echo waits to follow a new
    tempo until the clock has caught up with where it was. */
void RiemannProcessor::clean()
{
    inst->patch = patch();
    inst->synth.settings = inst->patch.sound;
    inst->reset();
    echoAskedAt = -1e9;
    lastBpm = -1;
    bpmSince = 0;
    restHall = hallSeconds(inst->patch.size);
    restSince = -1e9;
}

void RiemannProcessor::release()
{
    if (inst)
    {
        if (inst->player.heldCount() > 0)
            ++letGoes;
        inst->allOff();
        inst->synth.bend = 0;
    }
    pedal = false;
    down.reset();
    sustained.reset();
}

/** Bypassed, a host hands the notes over but wants no sound. A note-off that falls in the bypass must not be lost, or
    its note plays on for good afterwards: so everything is let go when the bypass starts, and nothing is taken in.
    Play stays on and goes on after it, at the song's place: a bypass that turned it off left a song with an automated
    bypass silent from the second pass on, an export from start to end (audit, 23 Dec). */
void RiemannProcessor::processBlockBypassed(juce::AudioBuffer<float> &buffer, juce::MidiBuffer &midiMessages)
{
    buffer.clear();
    midiMessages.clear();
    if (!bypassed)
    {
        bypassed = true;
        release();
        if (inst)
            inst->stop();
    }
    buttonsAsTheyAre();
}

/** A host that stops the plugin (VST3's setProcessing off) may never send the note-offs: every note ends. */
void RiemannProcessor::reset() { letGo = true; }

void RiemannProcessor::processBlock(juce::AudioBuffer<float> &buffer, juce::MidiBuffer &midiMessages)
{
    juce::ScopedNoDenormals quiet;
    const int n = buffer.getNumSamples();
    // for the picture: when this call began, and the synth's second its first sample is (some may be made already)
    const double called = juce::Time::getMillisecondCounterHiRes();
    buffer.clear();
    if (!inst || buffer.getNumChannels() < 2)
        return;
    if (bypassed) // back from a bypass: no tail of what rang when it began
    {
        bypassed = false;
        clean();
    }
    if (letGo.exchange(false))
    {
        release();
        if (isNonRealtime()) // a new export: nothing of the last one in it, no tail, no arp half way
            clean();
        for (auto &b : buttons)
            b.latched = b.spent = false;
        hostRan = false;
    }

    inst->patch = patch();
    const float h = raw[0]->load();
    if (h != lastHeight) // the knob moved: it counts again, not the wheel
    {
        lastHeight = h;
        inst->wheel = -1;
        wheelHeight = -1;
    }
    Transport t;
    if (auto *head = getPlayHead())
        if (auto pos = head->getPosition())
        {
            if (auto bpm = pos->getBpm(); bpm && *bpm > 20 && *bpm < 999)
            {
                t.tempo = *bpm;
                if (!heard.load(std::memory_order_relaxed))
                    heard = true;
            }
            if (auto q = pos->getPpqPosition())
            {
                t.known = true;
                t.quarters = *q;
                t.playing = pos->getIsPlaying();
                // an export runs through a loop's end, whatever the loop switch says
                if (auto loop = pos->getLoopPoints(); loop && pos->getIsLooping() && !isNonRealtime())
                {
                    t.loopFrom = loop->ppqStart;
                    t.loopTo = loop->ppqEnd;
                }
            }
        }
    tempo = float(t.tempo);
    // an export runs faster than the clock: a new hall, echo time or tempo is worked out here and now, so the song
    // sounds the same exported as played, and the same on every export
    if (isNonRealtime())
        roomNow(fresh);
    else
        roomAsk(fresh);
    echoRule(fresh);
    fresh = false;
    inst->at(t);

    Ask a;
    while (asks.pop(a))
        switch (a.kind)
        {
        case Ask::noteOn: inst->noteOn(a.id, a.midi, a.v); break;
        case Ask::noteOff: inst->noteOff(a.id, true); break;
        case Ask::allOff: inst->player.offHand(); break; // Hold off, another chord under Hold: never the host's own notes
        case Ask::chords: // the buttons are other chords now: what they hold is let go, as on the face
            if (a.count > 0)
            {
                for (size_t i = 0; i < buttons.size(); ++i)
                    lift(i);
                inst->player.progression.assign(a.steps, a.steps + a.count);
            }
            break;
        }
    if (missed.exchange(false)) // something the face asked for was lost: nothing may be left ringing
        release();
    octaveNow();
    buttonsNow(t);
    // Play as the face, the host or a reopened project left it, again after a bypass. With the host's transport known, its chords
    // sound only while the host plays (dsp/player.h, followHost), or from a press on the face on; a new instrument
    // (prepareToPlay) takes Play over.
    double press = pressed.load();
    const bool on = playing(), now = called - press < 1000;
    if (on && (!inst->player.playing() || (now && t.known && !t.playing && !inst->player.alone)))
        inst->play(now);
    else if (!on && inst->player.playing())
        inst->stop();
    waits = t.known && !t.playing && !inst->player.alone ? 1 : 0;
    if (now) // taken; one that came meanwhile is the next block's
        pressed.compare_exchange_strong(press, -1e12);

    const double first = inst->seconds() - inst->waiting() / getSampleRate();
    float *left = buffer.getWritePointer(0), *right = buffer.getWritePointer(1);
    int at = 0;
    for (const auto meta : midiMessages)
    {
        const int when = juce::jlimit(0, n, meta.samplePosition);
        if (when > at)
        {
            inst->process(left + at, right + at, when - at);
            at = when;
        }
        midi(meta.getMessage());
    }
    if (at < n)
        inst->process(left + at, right + at, n - at);
    midiMessages.clear();

    // A host asks for a buffer about one buffer before it plays it: a note is heard that long after this call began,
    // plus its place in the buffer (the sound card's own few ms after that no plugin can know). The window shows it
    // then, however late it hears of it.
    const double ahead = juce::jmax(n, getBlockSize()) / getSampleRate();
    Shown s;
    while (inst->hits.pop(s))
    {
        s.ms = called + 1000 * (ahead + s.at - first);
        hits.push(s);
    }
    notes = inst->synth.notes();
    voices = inst->synth.voices();
    held = inst->player.heldCount();
    int lit = 0;
    for (size_t i = 0; i < buttons.size(); ++i)
        if (sounds(i))
            lit |= 1 << buttons[i].step;
        else
            buttons[i].count = 0; // something else ended it: a new groove, a panic
    chordsDown = lit;
    tick = inst->player.tickNow();
}

juce::AudioProcessorEditor *RiemannProcessor::createEditor() { return makeEditor(*this); }

juce::AudioProcessor *JUCE_CALLTYPE createPluginFilter() { return new RiemannProcessor(); }
