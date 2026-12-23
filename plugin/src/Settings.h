// What the plugin remembers on a computer, for every project: one small file per user, "Riemann Synth.settings" in the
// usual application data folder, shared by all instances in all hosts. It holds the window's size. Only the
// window (Editor.cpp) reads and writes it, on the message thread. Every call reads the file afresh and writes under a
// lock between processes, so two hosts can't undo each other's words; a broken file counts as an empty one, and a file
// that can't be written changes nothing.
#pragma once

#include <juce_data_structures/juce_data_structures.h>

class Settings
{
  public:
    explicit Settings(const juce::File &f = usualFile()) : file(f) {}

    static juce::File usualFile()
    {
        auto dir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory);
#if JUCE_MAC
        dir = dir.getChildFile("Application Support");
#endif
        return dir.getChildFile("Riemann Synth").getChildFile("Riemann Synth.settings");
    }

    /** how large the window was last made: 1 is its normal size */
    double scale() const
    {
        const double s = read().getDoubleValue("scale", 1.0);
        return s > 0 && std::isfinite(s) ? juce::jlimit(0.6, 2.0, s) : 1.0;
    }
    void setScale(double s)
    {
        change([&](juce::PropertySet &p) { p.setValue("scale", s); });
    }

  private:
    struct File : juce::PropertiesFile
    {
        explicit File(const juce::File &f) : PropertiesFile(f, options()) {}
        ~File() override { setNeedsToBeSaved(false); } // written where change() says, never on the way out
        static Options options()
        {
            Options o;
            o.millisecondsBeforeSaving = -1;
            return o;
        }
    };
    juce::PropertySet read() const { return File(file); }

    /** read, change, write, with other processes kept out meanwhile; false if it could not be written */
    template <typename F> bool change(F &&make)
    {
        if (!lock.enter(250)) // another host is busy with it for a quarter of a second: rather lose this word than wait
        {
            File p(file);
            make(p);
            return false;
        }
        bool written;
        {
            File p(file);
            make(p);
            written = p.saveIfNeeded();
        }
        lock.exit();
        return written;
    }

    juce::File file;
    juce::InterProcessLock lock{"club.brumm.riemann-synth.settings"};
};
