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
    /** Something the face asks the sound to do; taken at the next block. (Play and Stop set `playing`.) */
    struct Ask
    {
        enum Kind { noteOn, noteOff, allOff, play, stop, chords } kind = allOff;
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
    /** a knob, by the web version's name and value ("height", 1009): sets the host's parameter */
    void setByName(const juce::String &name, double value);
    /** every setting, by the web version's names and values */
    juce::var settings() const;
    /** where a groove, arp order, rhythm or rate sits in its list, by the web version's name for it */
    static int choiceIndex(const juce::String &name, const juce::String &id);
    /** the chords Play runs through, by step of the scale */
    void setChords(const std::vector<int> &steps);
    /** the positions of all the host's parameters, and the three settings that are no parameters, to see which one moved */
    std::array<float, 22> positions() const
    {
        std::array<float, 22> out{};
        for (size_t i = 0; i < raw.size(); ++i)
            out[i] = raw[i]->load();
        out[19] = float(follow.load());
        out[20] = float(up.load());
        out[21] = float(shift.load());
        return out;
    }
    static const char *parameterId(int index);

    riemann::Ring<riemann::Shown, 256> hits; // notes as they start, for the picture
    std::atomic<int> notes{0}, held{0}, voices{0}; // voices: the zeros sounding in all notes (tests/stress, heavy)
    /** Play on (1) or off (0), as the face, a reopened project or a bypass (off) left it; saved with the project. The
        sound takes it over at its next block, also into a new instrument after prepareToPlay. */
    std::atomic<int> playing{0};
    /** the host tells where its song is, and it stands still: Play's chords wait for it (the face's button reads Waiting) */
    std::atomic<int> waits{0};
    std::atomic<long long> tick{0};
    std::atomic<float> wheelHeight{-1};      // the modulation wheel's height, while it is the one that counts
    std::atomic<int> program{0};
    // two things a preset says that are no knobs: a note's height follows its pitch, and the octave Play's chords sit in
    std::atomic<int> follow{0}, up{0};
    /** The octave switch (the face's − and +), −3 to +2: the player's own, not a preset's, so a program leaves it; saved
        with the project, no parameter. The face shifts its keys and chord buttons itself; the sound shifts the host's
        notes and Play's chords, and lets go of what sounds when it moves (processBlock). */
    std::atomic<int> shift{0};
    std::vector<int> progression{1, 6, 3, 7}; // the face's thread only; the sound has its own copy
    bool hold = false;
    std::vector<std::tuple<std::string, int, float>> faceHeld; // what the face holds, to give back when its window reopens

    static juce::String text(const juce::String &id, float x);

  private:
    static juce::AudioProcessorValueTreeState::ParameterLayout layout();
    riemann::Patch patch() const;
    void run() override;
    void midi(const juce::MidiMessage &);
    void octaveNow();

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
    double echoTempo = -1, echoAskedAt = -1e9, lastBpm = -1, bpmSince = 0, madeHall = -1, askedHall = -1;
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
    std::atomic<bool> letGo{false};            // the host stopped the plugin: every note ends at the next block
    void release();                            // every note, the pedal and the pitch wheel
    void roomNow();
    void roomAsk(bool first);
    void echoRule(bool first);
    std::bitset<128> down, sustained;
    std::array<std::atomic<float> *, 19> raw{};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RiemannProcessor)
};

namespace ids
{
// continuous knobs: positions from 0 to 1
inline const char *const knobs[] = {"height", "shape", "bright", "phase", "attack", "decay", "release", "width", "reverb", "size", "echo"};
// choices
inline const char *const choices[] = {"etime", "voices", "late", "groove", "order", "rhythm", "rate", "oct"};
} // namespace ids
