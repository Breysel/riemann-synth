// The app of its own on an iPad and an iPhone, which also brings the plugin along (the AUv3 inside it). Two things:
//
//   the synth, full screen: the plugin's window and its sound, no menu, no settings. Every MIDI keyboard plugged in plays it.
//   news by notification, for whoever says yes to it in the window (Ios.h says who asks what). On yes the app tells
//   brumm.club the address Apple gives this device (its token), again only when it changed or the last try failed; on no
//   it sends nothing, and takes back what it once sent.
//
// JUCE's own app for this (juce_audio_plugin_client_Standalone.cpp) has no way in for the second, so this one takes its
// place (JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP); JUCE's app delegate still does all it does, behind ours.
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_extra/juce_gui_extra.h>

#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>

#include "../src/Settings.h"
#include "Ios.h"

#import <UIKit/UIKit.h>
#import <UserNotifications/UserNotifications.h>

// In a simulator only: what the test reads in the system log, and what it hands in through the environment (ios-try/).
#if TARGET_OS_SIMULATOR
 #import <WebKit/WebKit.h>
 #include <os/log.h>
#endif

namespace
{
juce::String text(NSString *s) { return juce::String::fromUTF8(s.UTF8String); }
NSString *ns(const juce::String &s) { return [NSString stringWithUTF8String:s.toRawUTF8()]; }

#if TARGET_OS_SIMULATOR
void trace(const juce::String &what) { os_log(OS_LOG_DEFAULT, "RIEMANN-APP %{public}s", what.toRawUTF8()); }
juce::String fromTest(NSString *name) { return text(NSProcessInfo.processInfo.environment[name]); }
#else
void trace(const juce::String &) {}
#endif

// ---------- the synth, full screen ----------
class Screen : public juce::Component, private juce::Timer
{
  public:
    Screen() : synth(nullptr), editor(synth.processor->createEditorAndMakeActive())
    {
        setOpaque(true);
        addAndMakeVisible(*editor);
        addToDesktop(0);
        juce::Desktop::getInstance().setKioskModeComponent(this, false); // all of it: no clock and battery, and the home bar fades
        setVisible(true);
#if TARGET_OS_SIMULATOR
        level = synth.deviceManager.getOutputLevelGetter();
        startTimer(500);
#endif
    }
    ~Screen() override
    {
        juce::Desktop::getInstance().setKioskModeComponent(nullptr);
        synth.stopPlaying();
        synth.processor->editorBeingDeleted(editor.get());
    }
    void paint(juce::Graphics &g) override { g.fillAll(juce::Colour(0xff0b0e0c)); }
    void resized() override { editor->setBounds(getLocalBounds()); }

    /** Back in front: while the app was away iOS took the sound's device from it and does not always say when it gives
        it back. If it is not running by now, it is opened again. */
    void back()
    {
        juce::Component::SafePointer<Screen> here(this);
        juce::Timer::callAfterDelay(700, [here] {
            if (here == nullptr)
                return;
            auto &devices = here->synth.deviceManager;
            if (auto *d = devices.getCurrentAudioDevice(); d != nullptr && d->isPlaying())
                return;
            trace("sound opened again");
            devices.closeAudioDevice();
            devices.restartLastAudioDevice();
        });
    }

  private:
    void timerCallback() override
    {
#if TARGET_OS_SIMULATOR
        auto *d = synth.deviceManager.getCurrentAudioDevice();
        trace("level " + juce::String(juce::Decibels::gainToDecibels(level->getCurrentLevel(), -120.0), 1) + " dB, " +
              (d == nullptr ? juce::String("no sound device") : juce::String(d->isPlaying() ? "running" : "stopped") + " at " + juce::String(d->getCurrentSampleRate(), 0) + " Hz, " + juce::String(d->getCurrentBufferSizeSamples())));
        // a script the test wants in the window's page, once that is there
        if (const auto script = fromTest(@"RIEMANN_TEST_PAGE"); script.isNotEmpty() && !scripted)
            if (auto *page = webView(static_cast<UIView *>(getPeer()->getNativeHandle())); page != nil && !page.loading && ++loaded > 3)
            {
                scripted = true;
                [page evaluateJavaScript:ns(script) completionHandler:^(id, NSError *e) { trace(e == nil ? juce::String("test page: in") : "test page: " + text(e.description)); }];
            }
#endif
    }
#if TARGET_OS_SIMULATOR
    static WKWebView *webView(UIView *in)
    {
        if ([in isKindOfClass:WKWebView.class])
            return static_cast<WKWebView *>(in);
        for (UIView *v in in.subviews)
            if (auto *found = webView(v))
                return found;
        return nil;
    }
    juce::AudioDeviceManager::LevelMeter::Ptr level;
    bool scripted = false;
    int loaded = 0;
#endif

    juce::StandalonePluginHolder synth; // no settings file: the app opens as the plugin does, with the first preset
    std::unique_ptr<juce::AudioProcessorEditor> editor;
};

// ---------- news by notification ----------
/** What this device said and what brumm.club was told, in the app's own defaults:
      SAID  the player's word in the window, once the system's question is behind it too: yes, no
      TOLD  the token brumm.club last heard of, with whose it is ("production 4f1a…"). Written before it is sent: an
            answer can get lost on its way back, and a no must take the token back then too
      KEPT  yes, once brumm.club answered that it has that token */
NSString *const SAID = @"news", *const TOLD = @"token told", *const KEPT = @"token kept";
juce::String get(NSString *key) { return text([NSUserDefaults.standardUserDefaults stringForKey:key]); }
void put(NSString *key, const juce::String &value)
{
    if (value.isEmpty())
        [NSUserDefaults.standardUserDefaults removeObjectForKey:key];
    else
        [NSUserDefaults.standardUserDefaults setObject:ns(value) forKey:key];
}

/** Whose tokens Apple gives this build, set as it is built (CMakeLists.txt), for it goes by how it is signed. In one piece
    in the program, so that ios-try/check_app.py can read it there. */
__attribute__((used)) const char ENV[] = "push:" RIEMANN_PUSH_ENV;

class News : public Push
{
  public:
    News() { inApp = it = this; }
    ~News() override { inApp = it = nullptr; }
    static inline News *it = nullptr;

    juce::String now() const override
    {
        const auto said = get(SAID);
        if (said != "yes")
            return said == "no" ? "off" : "ask";
        return allowed ? "on" : "blocked";
    }

    void want(bool on) override
    {
        if (!on)
        {
            put(SAID, "no");
            [UIApplication.sharedApplication unregisterForRemoteNotifications];
            settle();
            say();
            return;
        }
        // iOS puts its question to the player once; from then on this passes in silence. No sound: this is an instrument,
        // and whoever records it wants nothing else on the tape.
        [UNUserNotificationCenter.currentNotificationCenter requestAuthorizationWithOptions:UNAuthorizationOptionAlert
                                                                          completionHandler:^(BOOL, NSError *) { look(true); }];
    }

    /** At every start, and each time the app comes back in front: what the device's settings say today. Nothing is asked,
        and brumm.club hears nothing unless there is something to say. */
    static void look(bool answered)
    {
        [UNUserNotificationCenter.currentNotificationCenter getNotificationSettingsWithCompletionHandler:^(UNNotificationSettings *settings) {
            const auto status = settings.authorizationStatus;
            juce::MessageManager::callAsync([status, answered] {
                if (it != nullptr)
                    it->found(status, answered);
            });
        }];
    }

    /** Apple's word for this device, today */
    void hasToken(const juce::String &hex)
    {
        token = hex;
        settle();
    }

  private:
    void found(UNAuthorizationStatus status, bool answered)
    {
        if (status == UNAuthorizationStatusNotDetermined)
        {
            // Never asked on this device: a yes that is here came with the backup of another one, and so did its token
            if (get(SAID) == "yes")
                for (auto *key : {SAID, TOLD, KEPT})
                    put(key, {});
        }
        else if (answered)
            put(SAID, "yes");
        allowed = status == UNAuthorizationStatusAuthorized;
        trace("push " + now());
        if (now() == "on")
        {
#if TARGET_OS_SIMULATOR // Apple gives a cloud Mac's simulator no token, so the test does
            if (const auto pretend = fromTest(@"RIEMANN_PUSH_TOKEN"); pretend.isNotEmpty())
                token = pretend;
            else
#endif
                [UIApplication.sharedApplication registerForRemoteNotifications];
        }
        settle();
        say();
    }
    void say() const
    {
        if (told)
            told();
    }

    /** What brumm.club was told and what is so: if they differ, one request puts it right. One at a time, so that a no
        never overtakes the yes before it. Failed: nobody hears of it, and the next look tries again. */
    void settle()
    {
        const bool on = now() == "on";
        const auto last = get(TOLD), mine = juce::String(ENV).fromFirstOccurrenceOf(":", false, false) + " " + token;
        if (busy || (on ? token.isEmpty() || (last == mine && get(KEPT) == "yes") : last.isEmpty() || now() == "ask"))
            return;
        busy = true;
        const auto what = on ? mine : last;
        put(KEPT, {});
        put(TOLD, what);
        send(on ? @"POST" : @"DELETE", what, [this, on](bool taken) {
            busy = false;
            if (taken)
                put(on ? KEPT : TOLD, on ? "yes" : "");
            if (taken || on != (now() == "on")) // or he changed his mind meanwhile
                settle();
        });
    }

    /** One word to brumm.club about this device's token. Nothing else goes along: no cookie, no name of the device, its
        system or its language. */
    static void send(NSString *method, const juce::String &what, std::function<void(bool)> done)
    {
        const auto env = what.upToFirstOccurrenceOf(" ", false, false), hex = what.fromFirstOccurrenceOf(" ", false, false);
        auto *request = [NSMutableURLRequest requestWithURL:[NSURL URLWithString:@"https://brumm.club/plugin/push"]
                                                cachePolicy:NSURLRequestReloadIgnoringLocalCacheData
                                            timeoutInterval:20];
        request.HTTPMethod = method;
        request.HTTPShouldHandleCookies = NO;
        request.HTTPBody = [ns("{\"app\":\"riemann-synth\",\"token\":\"" + hex + "\",\"env\":\"" + env + "\"}") dataUsingEncoding:NSUTF8StringEncoding];
        [request setValue:@"application/json" forHTTPHeaderField:@"Content-Type"];
        [request setValue:@"Riemann Synth" forHTTPHeaderField:@"User-Agent"]; // else: its version, the system's
        [request setValue:@"*" forHTTPHeaderField:@"Accept-Language"];        // else: the player's languages
        auto *config = NSURLSessionConfiguration.ephemeralSessionConfiguration;
        config.HTTPShouldSetCookies = NO;
        auto *session = [NSURLSession sessionWithConfiguration:config];
        [[session dataTaskWithRequest:request
                    completionHandler:^(NSData *, NSURLResponse *answer, NSError *) {
                        const bool taken = [answer isKindOfClass:NSHTTPURLResponse.class] && static_cast<NSHTTPURLResponse *>(answer).statusCode == 204;
                        juce::MessageManager::callAsync([done, taken] {
                            if (it != nullptr)
                                done(taken);
                        });
                    }] resume];
        [session finishTasksAndInvalidate];
    }

    bool allowed = true; // by the device's settings; until those have answered, as last time
    bool busy = false;
    juce::String token;
};

class App : public juce::JUCEApplication
{
  public:
    const juce::String getApplicationName() override { return JucePlugin_Name; }
    const juce::String getApplicationVersion() override { return JucePlugin_VersionString; }
    void initialise(const juce::String &) override
    {
        News::look(false);
        screen = std::make_unique<Screen>();
        juce::Desktop::getInstance().setScreenSaverEnabled(false); // whoever plays it from a keyboard touches no screen
    }
    void shutdown() override { screen = nullptr; }
    void resumed() override
    {
        if (screen == nullptr)
            return;
        screen->back();
        News::look(false);
    }

  private:
    News news;
    std::unique_ptr<Screen> screen;
};
} // namespace

// ---------- iOS's side of it: JUCE's app delegate, and in front of it what is about notifications ----------
@interface RiemannDelegate : NSObject <UIApplicationDelegate, UNUserNotificationCenterDelegate>
@end

@implementation RiemannDelegate
{
    NSObject<UIApplicationDelegate> *juces; // as long as the app runs
}
- (instancetype)init
{
    if ((self = [super init]))
    {
        juces = [[NSClassFromString(@"JuceAppStartupDelegate") alloc] init];
        UNUserNotificationCenter.currentNotificationCenter.delegate = self; // before the start is over, or a tap that opened the app is lost
    }
    return self;
}
- (BOOL)respondsToSelector:(SEL)what { return [super respondsToSelector:what] || [juces respondsToSelector:what]; }
- (id)forwardingTargetForSelector:(SEL)what { return [juces respondsToSelector:what] ? juces : [super forwardingTargetForSelector:what]; }

- (void)application:(UIApplication *)application didRegisterForRemoteNotificationsWithDeviceToken:(NSData *)token
{
    if (News::it != nullptr)
        News::it->hasToken(juce::String::toHexString(token.bytes, int(token.length), 0));
}
- (void)application:(UIApplication *)application didFailToRegisterForRemoteNotificationsWithError:(NSError *)error
{
    trace("no token from Apple"); // no network, for one: the next start asks again
}

// a notification that comes while the synth is open is shown too, silently
- (void)userNotificationCenter:(UNUserNotificationCenter *)center
       willPresentNotification:(UNNotification *)notification
         withCompletionHandler:(void (^)(UNNotificationPresentationOptions))show
{
    show(UNNotificationPresentationOptionBanner | UNNotificationPresentationOptionList);
}
// a tap on one opens its page in the browser, if it is one of ours: the same rule as for the window's links
- (void)userNotificationCenter:(UNUserNotificationCenter *)center
    didReceiveNotificationResponse:(UNNotificationResponse *)tap
             withCompletionHandler:(void (^)(void))done
{
    id url = tap.notification.request.content.userInfo[@"url"];
    if ([tap.actionIdentifier isEqualToString:UNNotificationDefaultActionIdentifier] && [url isKindOfClass:NSString.class] &&
        Settings::mayOpen(text(url)))
    {
        trace("a notification's page opened");
        [UIApplication.sharedApplication openURL:[NSURL URLWithString:url] options:@{} completionHandler:nil];
    }
    done();
}
@end

// ---------- what JUCE's main() and its modules ask for ----------
START_JUCE_APPLICATION_WITH_CUSTOM_DELEGATE(App, RiemannDelegate)
// Inter-App Audio, which this app never had (and iOS no longer wants)
#pragma clang diagnostic ignored "-Wmissing-prototypes"
bool JUCE_CALLTYPE juce_isInterAppAudioConnected() { return false; }
void JUCE_CALLTYPE juce_switchToHostApplication() {}
juce::Image JUCE_CALLTYPE juce_getIAAHostIcon(int) { return {}; }
