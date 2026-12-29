// What the plugin's window asks of iOS (Editor.cpp) and plain C++ can't do.
#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

/** News by notification. Only the app of its own can have it (App.mm); in a host there is no `inApp`: a plugin in another
    app may not even ask. The window puts the question and has the switch, for Apple wants both on the app's own face and
    not only in the system's; the app does the rest. */
struct Push
{
    virtual ~Push() = default;
    /** "ask": the player hasn't said; "on"; "off": he said no; "blocked": he said yes, but the device's settings say no */
    virtual juce::String now() const = 0;
    /** the player's yes or no. The answer comes through `told`, after the system's own question if that is still to come. */
    virtual void want(bool on) = 0;
    std::function<void()> told; // the window's: now() may say something new

    static inline Push *inApp = nullptr;
};

// In Ios.mm:
/** the licences of what the app is built from (Licences.txt.in), on a sheet over the window */
void showLicences(const juce::Component &window);
/** one of our addresses, in the browser. iOS lets a plugin inside a host open nothing: there it shows the address, to copy */
void openInBrowser(const juce::Component &window, const juce::String &address);
/** the face's dark ground under a web view, for the moment before its page is painted: by itself iOS shows white */
void darken(const juce::WebBrowserComponent &web);
