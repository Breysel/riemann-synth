// The plugin's window with the plugin behind it, without a host: the processor runs on a thread at the speed of a
// sound card, its editor sits in a window. For looking at (scripts/window-check.sh takes pictures under a virtual
// screen and clicks Play), on Linux, where the cloud can open a web view.
#include "../plugin/src/Processor.h"
#include "../plugin/src/Settings.h"

#include <juce_gui_extra/juce_gui_extra.h>

class Sound : public juce::Thread
{
  public:
    explicit Sound(RiemannProcessor &p) : juce::Thread("sound"), synth(p)
    {
        synth.setRateAndBufferSizeDetails(48000, 512);
        synth.prepareToPlay(48000, 512);
        startThread();
    }
    ~Sound() override { stopThread(2000); }
    std::atomic<float> peak{0};
    std::atomic<int> note{-1}; // a MIDI note to send on, as a host would; under zero: none

  private:
    void run() override
    {
        juce::AudioBuffer<float> buffer(2, 512);
        auto next = juce::Time::getMillisecondCounterHiRes();
        while (!threadShouldExit())
        {
            juce::MidiBuffer midi;
            if (const int n = note.exchange(-1); n >= 0)
                midi.addEvent(juce::MidiMessage::noteOn(1, n, juce::uint8(100)), 0);
            synth.processBlock(buffer, midi);
            peak = juce::jmax(peak.load(), buffer.getMagnitude(0, 512));
            next += 512.0 / 48.0;
            juce::Time::waitForMillisecondCounter(juce::uint32(next));
        }
    }
    RiemannProcessor &synth;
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
    void closeButtonPressed() override { juce::JUCEApplication::quit(); }
};

class App : public juce::JUCEApplication, private juce::Timer
{
  public:
    const juce::String getApplicationName() override { return "window"; }
    const juce::String getApplicationVersion() override { return "0"; }
    void initialise(const juce::String &args) override
    {
        // an answer of brumm.club's, so the window doesn't ask the real one: the script's (ANSWER), or that nothing is new
        LastAnswer::inThisHost().keep(juce::SystemStats::getEnvironmentVariable("ANSWER", R"({"latest":{"version":"0.0.1"}})"));
        synth = std::make_unique<RiemannProcessor>();
        sound = std::make_unique<Sound>(*synth);
        window = std::make_unique<Window>(synth->createEditor());
        // "--host": after 12 seconds, what a host does: another program, and a note
        if (args.contains("--host"))
            startTimer(15000);
    }
    void shutdown() override
    {
        std::cout << "peak " << sound->peak.load() << std::endl;
        window.reset();
        sound.reset();
        synth.reset();
    }
    void timerCallback() override
    {
        stopTimer();
        synth->setCurrentProgram(9); // Glass bell
        sound->note = 72;
    }

  private:
    std::unique_ptr<RiemannProcessor> synth;
    std::unique_ptr<Sound> sound;
    std::unique_ptr<Window> window;
};

START_JUCE_APPLICATION(App)
