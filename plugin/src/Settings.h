// What the plugin remembers on a computer, for every project: one small file per user, "Riemann Synth.settings" in the
// usual application data folder, shared by all instances in all hosts. It holds the player's own choices and nothing
// else (brumm.club's privacy notice says so): the window's size and what the player did with
// each message (closed it, clicked it). Only the window (Editor.cpp) reads and writes it, on the message thread. Every call reads the file afresh and writes under a
// lock between processes, so two hosts can't undo each other's words; a broken file counts as an empty one, and a file
// that can't be written changes nothing. What brumm.club last answered is never written down: LastAnswer, below.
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

    /** What the player did with each message: "id:1" to "id:3", how often it was closed, or "id" alone once it is dealt
        with: its link was clicked, or it was looked up with Mika after the third time. Only the player's own acts, never
        how often a message was shown: noting that on somebody's computer may need their consent (§ 25 TDDDG). */
    juce::StringArray gone() const { return juce::StringArray::fromTokens(read().getValue("gone"), " ", ""); }
    /** closed once more, or (`seen`) dealt with */
    void putAway(const juce::String &id, bool seen)
    {
        if (id.isEmpty() || id.length() > 64 || id.containsAnyOf(" :\t\r\n"))
            return;
        change([&](juce::PropertySet &p) {
            auto all = juce::StringArray::fromTokens(p.getValue("gone"), " ", "");
            int closed = 0;
            for (int i = all.size(); --i >= 0;)
                if (all[i].upToFirstOccurrenceOf(":", false, false) == id)
                {
                    closed = juce::jlimit(0, 3, all[i].fromFirstOccurrenceOf(":", false, false).getIntValue());
                    seen = seen || !all[i].containsChar(':');
                    all.remove(i);
                }
            all.add(seen ? id : id + ":" + juce::String(juce::jmin(closed + 1, 3)));
            while (all.size() > 100) // the oldest are long out of the file on brumm.club
                all.remove(0);
            p.setValue("gone", all.joinIntoString(" "));
        });
    }

    /** The window opens these in the browser and nothing else: brumm.club and the synth's own pages on GitHub. */
    static bool mayOpen(const juce::String &url)
    {
        return url.length() <= 300 && url.containsOnly("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-._~:/?#=&%+,") && !url.contains("..") && !url.containsIgnoreCase("%2e") &&
               (url.startsWith("https://brumm.club/") || url.startsWith("https://github.com/Breysel/riemann-synth"));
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

/** The last good answer of brumm.club about new versions and news. In memory only, shared by all windows of all instances
    in one host and gone with it: the first window that opens asks, and later ones do only once the answer is a day old. */
class LastAnswer
{
  public:
    static LastAnswer &inThisHost()
    {
        static LastAnswer it;
        return it;
    }
    void keep(const juce::String &text, juce::int64 now = juce::Time::currentTimeMillis())
    {
        const juce::ScopedLock sl(lock);
        if (text.isEmpty() || text.length() > 8000) // no network, or an odd answer: the next window asks again
            return;
        last = text;
        at = now;
    }
    juce::String text() const
    {
        const juce::ScopedLock sl(lock);
        return last;
    }
    bool old(juce::int64 now = juce::Time::currentTimeMillis()) const
    {
        const juce::ScopedLock sl(lock);
        return last.isEmpty() || now < at || now - at >= 24 * 3600 * 1000;
    }

  private:
    juce::CriticalSection lock;
    juce::String last;
    juce::int64 at = 0;
};
