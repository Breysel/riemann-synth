// The plugin: a thin shell around dsp/instrument.h. It turns the host's parameters, MIDI and tempo into what the
// instrument understands, keeps the presets as the host's programs, and makes the room's responses off the sound's thread.
#pragma once

#include "../../dsp/instrument.h"
#include "../../dsp/presets.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <bitset>
#include <mutex>

class RiemannProcessor : public juce::AudioProcessor, private juce::Thread
{
  public:
    RiemannProcessor();
    ~RiemannProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout &layouts) const override;
    void processBlock(juce::AudioBuffer<float> &, juce::MidiBuffer &) override;
    void processBlockBypassed(juce::AudioBuffer<float> &, juce::MidiBuffer &) override;
    void reset() override;
    using juce::AudioProcessor::processBlock;

    juce::AudioProcessorEditor *createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 8.0; }

    int getNumPrograms() override { return int(riemann::presets().size()); }
    int getCurrentProgram() override { return program.load(); }
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int, const juce::String &) override {}
    void getStateInformation(juce::MemoryBlock &) override;
    void setStateInformation(const void *, int) override;

    juce::AudioProcessorValueTreeState params;

    // ---------- for the face ----------
    /** Something the face asks the sound to do; taken at the next block. */
    struct Ask
    {
        enum Kind { noteOn, noteOff, allOff, chords } kind = allOff;
        char id[16] = {};
        int midi = 69;
        float v = 0.8f;
        int steps[8] = {};
        int count = 0;
    };
    /** A request that finds the queue full (the host is not running the sound, and the face was played a few hundred
        times) is lost; a lost note-off would ring for good, so then everything is let go once the sound runs again. */
    void ask(const Ask &a)
    {
        if (!asks.push(a))
            missed = true;
    }
    /** the preset whose settings these are; under zero once something was changed by hand */
    void applyPreset(int index);
    /** a knob, by the web version's name and value ("height", 1009): sets the host's parameter. Also "play" and "hold"
        (0 or 1), and "shift", the octave switch. */
    void setByName(const juce::String &name, double value);
    /** every setting, by the web version's names and values */
    juce::var settings() const;
    /** where a groove, arp order, rhythm or rate sits in its list, by the web version's name for it */
    static int choiceIndex(const juce::String &name, const juce::String &id);
    /** the chords Play runs through, by step of the scale */
    void setChords(const std::vector<int> &steps);
    /** where everything the face shows as a setting stands, to see which one moved: the sound's parameters, the two
        settings that are none, the octave switch and Hold. `parameterId` is each one's name on the face. */
    std::array<float, 23> positions() const
    {
        std::array<float, 23> out{};
        for (size_t i = 0; i < SOUND; ++i)
            out[i] = raw[i]->load();
        out[19] = float(follow.load());
        out[20] = float(up.load());
        out[21] = float(shift());
        out[22] = holding() ? 1.f : 0.f;
        return out;
    }
    static const char *parameterId(int index);

    // ---------- what the player's hands do: the last seven parameters, for the face, a controller or an automation ----------
    // Not a preset's: choosing one leaves them. Play and the octave switch are saved with the project; Hold and the
    // chord buttons are what a hand does at the moment: a project always opens with them off.
    /** Play on or off */
    bool playing() const { return raw[PLAY]->load() > 0.5f; }
    /** Hold: a chord button or a key of the face pressed now sounds until it is pressed again */
    bool holding() const { return raw[HOLD]->load() > 0.5f; }
    /** The octave switch (the face's − and +), −3 to +2: a program puts it back to 0, a project keeps it. The face shifts its
        keys and chord buttons itself; the sound shifts the host's notes, the chord parameters and Play's chords, and
        lets go of what sounds when it moves (processBlock). */
    int shift() const;
    /** The host let go of what the face holds (Hold turned off, a chord pressed over it, a panic): true once each time.
        The window's thread only; faceHeld is then empty, and the face is to be told. */
    bool letGoOfFace()
    {
        const int n = letGoes.load();
        const bool any = n != letGoesSeen;
        letGoesSeen = n;
        if (any)
            faceHeld.clear();
        return any;
    }
    std::atomic<int> chordsDown{0}; // the chord parameters sounding, a bit for each step of the scale: their buttons are lit

    riemann::Ring<riemann::Shown, 256> hits; // notes as they start, for the picture
    std::atomic<int> notes{0}, held{0}, voices{0}; // voices: the zeros sounding in all notes (tests/stress, heavy)
    /** the host tells where its song is, and it stands still: Play's chords wait for it (the face's button reads Waiting),
        unless Play was pressed on the face since */
    std::atomic<int> waits{0};
    /** Play was pressed on the face (once "play" is set): it sounds at once, also while the host stands still. Not what a
        host sets: a project that loads, an undo or an automation passed over with the song stopped starts no chords. */
    void playPressed() { pressed = juce::Time::getMillisecondCounterHiRes(); }
    /** `waits` as the face shows it: a press the sound hasn't taken yet counts as taken, for the moment that takes (some
        hosts ask for no sound while they stand still, and Play waits after all) */
    bool waiting() const { return waits.load() != 0 && juce::Time::getMillisecondCounterHiRes() - pressed.load() > 300; }
    std::atomic<long long> tick{0};
    std::atomic<float> wheelHeight{-1};      // the modulation wheel's height, while it is the one that counts
    std::atomic<int> program{0};
    // two things a preset says that are no knobs: a note's height follows its pitch, and the octave Play's chords sit in
    std::atomic<int> follow{0}, up{0};
    /** Play's chords: up to eight steps of the scale, 1 to 7, three bits each from the first on. One number, for the face, the
        window's timer and a host that loads a project meet here on different threads; the sound has its own copy. */
    std::atomic<int> chordSteps{01 | 06 << 3 | 03 << 6 | 07 << 9};
    std::vector<int> progression() const
    {
        std::vector<int> steps;
        for (int s = chordSteps.load(); s > 0; s >>= 3)
            steps.push_back(s & 7);
        return steps;
    }
    std::vector<std::tuple<std::string, int, float>> faceHeld; // what the face holds, to give back when its window reopens

    static juce::String text(const juce::String &id, float x);

  private:
    static juce::AudioProcessorValueTreeState::ParameterLayout layout();
    riemann::Patch patch() const;
    void run() override;
    void clean();
    void midi(const juce::MidiMessage &);
    void octaveNow();
    void buttonsNow(const riemann::Transport &);
    void press(size_t button, bool hold);
    void lift(size_t button);
    bool sounds(size_t button) const;
    void buttonsAsTheyAre();
    void offHand();

    zeta::Zeros zeros;
    std::unique_ptr<riemann::Instrument> inst;
    std::mutex roomLock;                       // the room's thread against prepareToPlay and an export's blocks
    riemann::Ring<Ask, 512> asks;
    std::atomic<float> tempo{124};
    double roomHall = -1, roomTempo = -1;      // what the room's responses were made for
    int roomTime = -1;
    // The sound's thread only: what the echo playing or coming was made for, and when it was asked for (seconds of the
    // song); since when the tempo is what it is; prepareToPlay's hall, its echo's number and whether that echo was a
    // guess (made before the instance knew any song's tempo); the hall last asked for.
    double echoTempo = -1, echoAskedAt = -1e9, lastBpm = -1, bpmSince = 0, madeHall = -1, askedHall = -1, restHall = -1, restSince = -1e9;
    int echoTime = -1, madeEchoId = 0;
    bool guessed = false;
    std::atomic<bool> heard{false};                    // the instance has known a song's tempo (from a host or a project)
    std::atomic<double> restored{0};                   // a restored project's tempo, its echo on the way from the room's thread
    std::atomic<double> askTempo{124};                 // the echo the room's thread is asked to make
    std::atomic<int> askTime{2};
    std::atomic<bool> hallNow{false}, echoNow{false};  // for the room's thread: make these at once
    float lastHeight = -1;
    bool pedal = false, bypassed = false, fresh = true;
    std::atomic<bool> missed{false};           // a request from the face did not fit the queue
    std::atomic<double> pressed{-1e12};        // when Play was pressed on the face, in the computer's ms, until the sound took it
    std::atomic<bool> letGo{false};            // the host stopped the plugin: every note ends at the next block
    void release();                            // every note, the pedal and the pitch wheel
    void roomNow(bool first);
    void roomAsk(bool first);
    void echoRule(bool first);
    std::bitset<128> down, sustained;
    // every parameter's value, in the order of layout(): the sound's 19, then the player's seven
    static constexpr size_t SOUND = 19, PLAY = 19, HOLD = 20, OCTAVE = 21, CHORDS = 22;
    std::array<std::atomic<float> *, 26> raw{};
    std::atomic<int> letGoes{0};               // how often the host let go of what the face holds (letGoOfFace)
    int letGoesSeen = 0;                       // the window's thread only
    /** A chord button as the host presses it, Chord 1 to 4: the sound's thread only. */
    struct Button
    {
        bool on = false;                       // its parameter, as last seen
        bool latched = false;                  // pressed with Hold on: letting go does nothing
        bool spent = false;                    // on, but not to be pressed again when the host starts (buttonsNow)
        int step = 0, count = 0;               // the chord it started, and its notes: they end as they began, whatever moved since
        std::array<int, 5> notes{};
    };
    std::array<Button, 4> buttons;
    bool heldOn = false, hostRan = false;      // Hold, and the host's transport, as the last block saw them

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RiemannProcessor)
};

namespace ids
{
// continuous knobs: positions from 0 to 1
inline const char *const knobs[] = {"height", "shape", "bright", "phase", "attack", "decay", "release", "width", "reverb", "size", "echo"};
// choices
inline const char *const choices[] = {"etime", "voices", "late", "groove", "order", "rhythm", "rate", "oct"};
// the player's hands
inline const char *const hands[] = {"play", "hold", "octave", "chord1", "chord2", "chord3", "chord4"};
} // namespace ids
