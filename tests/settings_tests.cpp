// What the plugin remembers (plugin/src/Settings.h): one file per computer, shared by all instances and hosts, here one
// of its own in a temporary folder (the second host is this program started once more); and brumm.club's last answer,
// in memory only.
#include "../plugin/src/Settings.h"

#include <juce_events/juce_events.h>

#include <iostream>

static int failures = 0;
static void check(const juce::String &what, bool ok, const juce::String &more = {})
{
    failures += ok ? 0 : 1;
    std::cout << (ok ? "ok    " : "FAIL  ") << what << (ok || more.isEmpty() ? juce::String() : " (" + more + ")") << std::endl;
}

int main(int argc, char *argv[])
{
    if (argc == 4) // the other host: puts messages away, <file> <first letter> <how many>
    {
        Settings s{juce::File(juce::String(argv[1]))};
        for (int i = 0; i < juce::String(argv[3]).getIntValue(); ++i)
            s.putAway(juce::String(argv[2]) + juce::String(i), false);
        return 0;
    }
    juce::ScopedJuceInitialiser_GUI juce;
    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("riemann-settings", "");
    const auto file = dir.getChildFile("Riemann Synth").getChildFile("Riemann Synth.settings");
    {
        Settings a(file), b(file);
        check("no file yet: normal size, nothing put away, and nothing written by looking", a.scale() == 1.0 && a.gone().isEmpty() && !file.exists());
        a.setScale(1.5);
        check("the size one window was given is another's", b.scale() == 1.5, juce::String(b.scale()));
        a.putAway("v0.1.2", false);
        b.putAway("quantum-bass", true);
        b.putAway("v0.1.2", false);
        a.putAway("two words", false);
        a.putAway("v0.1.2:9", false);
        a.putAway({}, true);
        check("a message closed in two windows is closed twice, one whose link was clicked is dealt with; an odd id is not kept", a.gone().joinIntoString(",") == "quantum-bass,v0.1.2:2", a.gone().joinIntoString(","));
        a.putAway("quantum-bass", false);
        for (int i = 0; i < 4; ++i)
            b.putAway("v0.1.2", false);
        const auto thrice = a.gone().joinIntoString(",");
        a.putAway("v0.1.2", true);
        check("three times is as far as it counts, what is dealt with stays so, and looked up it is dealt with too", thrice == "quantum-bass,v0.1.2:3" && b.gone().joinIntoString(",") == "quantum-bass,v0.1.2", thrice + " then " + b.gone().joinIntoString(","));
        check("and the size was not lost on the way", b.scale() == 1.5);
        juce::StringArray kept;
        const auto xml = juce::parseXML(file);
        for (auto *value : xml->getChildIterator())
            kept.add(value->getStringAttribute("name"));
        kept.sort(false);
        check("the file holds those two and nothing else", kept.joinIntoString(",") == "gone,scale", kept.joinIntoString(","));
    }
    {
        // two hosts writing at once: neither undoes the other
        juce::ChildProcess other;
        const auto self = juce::File::getSpecialLocation(juce::File::currentExecutableFile).getFullPathName();
        const bool started = other.start(juce::StringArray{self, file.getFullPathName(), "o", "40"});
        Settings a(file);
        for (int i = 0; i < 40; ++i)
            a.putAway("m" + juce::String(i), false);
        const bool ended = other.waitForProcessToFinish(30000);
        const auto gone = a.gone();
        int mine = 0, others = 0;
        for (auto &id : gone)
        {
            mine += id.startsWith("m") ? 1 : 0;
            others += id.startsWith("o") ? 1 : 0;
        }
        check("two hosts putting messages away at the same moment: both keep all of theirs", started && ended && mine == 40 && others == 40, juce::String(mine) + " and " + juce::String(others));
        for (int i = 0; i < 150; ++i)
            a.putAway("x" + juce::String(i), true);
        check("the list doesn't grow for ever", a.gone().size() == 100 && a.gone().contains("x149"), juce::String(a.gone().size()));
    }
    for (auto &text : juce::StringArray{"", "not xml at all", "<PROPERTIES><VALUE name=\"scale\" val=", "<OTHER/>", "<PROPERTIES><VALUE name=\"scale\" val=\"nan\"/></PROPERTIES>"})
    {
        file.replaceWithText(text);
        Settings a(file);
        const bool empty = a.scale() == 1.0 && a.gone().isEmpty();
        a.setScale(0.75);
        check("a broken file (" + text.substring(0, 24) + ") counts as an empty one and is written anew", empty && Settings(file).scale() == 0.75);
    }
    for (auto [set, got] : {std::pair{"9", 2.0}, {"0.1", 0.6}, {"-1", 1.0}, {"inf", 1.0}})
    {
        file.replaceWithText("<PROPERTIES><VALUE name=\"scale\" val=\"" + juce::String(set) + "\"/></PROPERTIES>");
        check(juce::String("a size of ") + set + " in the file becomes " + juce::String(got), Settings(file).scale() == got, juce::String(Settings(file).scale()));
    }
    {
        // a place that can't be written: a folder where the file should be
        const auto blocked = dir.getChildFile("blocked");
        blocked.createDirectory();
        Settings a(blocked);
        a.setScale(1.5);
        a.putAway("v0.1.2", false);
        check("a file that can't be written: nothing kept, nothing broken", a.scale() == 1.0 && a.gone().isEmpty());
    }
    {
        // what brumm.club said, in this host's memory
        const juce::int64 day = 24 * 3600 * 1000, now = juce::Time::currentTimeMillis();
        auto &a = LastAnswer::inThisHost(), &b = LastAnswer::inThisHost();
        check("a host just started has no answer, so its first window asks", a.old(now) && a.text().isEmpty());
        a.keep({}, now);
        a.keep(juce::String::repeatedString("x", 9000), now);
        check("no answer, or far too long a one, is none: the next window asks again", b.old(now) && b.text().isEmpty());
        a.keep("{\"latest\":{\"version\":\"0.1.2\"}}", now);
        check("an answer serves every window of the host for a day", !b.old(now + 1000) && !b.old(now + day - 1) && b.text().contains("0.1.2"));
        check("a day later, or after the clock was set back, a window asks again", b.old(now + day) && b.old(now - 1000));
        a.keep({}, now + day);
        check("and if that fails the old answer stands, still to be asked again", b.text().contains("0.1.2") && b.old(now + day));
    }
    for (auto *url : {"https://brumm.club/", "https://brumm.club/learn/riemann-synth#write", "https://brumm.club/a?b=c&d=1", "https://github.com/Breysel/riemann-synth", "https://github.com/Breysel/riemann-synth/releases/tag/v0.1.2"})
        check(url, Settings::mayOpen(url));
    for (auto *url : {"", "http://brumm.club/", "https://brumm.club", "https://brumm.club.evil.example/", "https://brumm.club@evil.example/", "https://evil.example/https://brumm.club/", "https://github.com/Breysel/other", "https://github.com/Breysel/riemann-synth/../../evil", "https://github.com/Breysel/riemann-synth/%2E%2E/%2e%2e/evil", "file:///etc/passwd", "javascript:alert(1)", " https://brumm.club/", "https://brumm.club/\"; rm x", "https://brumm.club/$(x)", "https://brumm.club/a\\b"})
        check(juce::String("not opened: ") + url, !Settings::mayOpen(url));
    check("nor one longer than 300 letters", !Settings::mayOpen("https://brumm.club/" + juce::String::repeatedString("a", 300)));
    dir.deleteRecursively();
    std::cout << (failures ? juce::String(failures) + " failed." : juce::String("All passed.")) << std::endl;
    return failures ? 1 : 0;
}
