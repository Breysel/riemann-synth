#include "Ios.h"

#import <UIKit/UIKit.h>

namespace
{
/** what holds the window on the screen: the app's own, or in a host the plugin's */
UIViewController *controller(const juce::Component &window)
{
    auto *peer = window.getPeer();
    UIResponder *from = peer == nullptr ? nil : static_cast<UIView *>(peer->getNativeHandle());
    while (from != nil && ![from isKindOfClass:UIViewController.class])
        from = from.nextResponder;
    return static_cast<UIViewController *>(from);
}
} // namespace

void darken(const juce::WebBrowserComponent &web)
{
    for (auto *child : web.getChildren())
        if (auto *holds = dynamic_cast<juce::UIViewComponent *>(child))
        {
            auto *view = static_cast<UIView *>(holds->getView());
            view.opaque = NO; // else its own white is under a page that isn't there yet
            view.backgroundColor = [UIColor colorWithRed:0x0b / 255.0 green:0x0e / 255.0 blue:0x0c / 255.0 alpha:1];
        }
}

void openInBrowser(const juce::Component &window, const juce::String &address)
{
    auto *url = [NSURL URLWithString:[NSString stringWithUTF8String:address.toRawUTF8()]];
    if (![NSBundle.mainBundle.bundlePath hasSuffix:@".appex"])
    {
        [UIApplication.sharedApplication openURL:url options:@{} completionHandler:nil];
        return;
    }
    auto *below = controller(window);
    if (below == nil || below.presentedViewController != nil)
        return;
    auto *says = [UIAlertController alertControllerWithTitle:nil message:url.absoluteString preferredStyle:UIAlertControllerStyleAlert];
    [says addAction:[UIAlertAction actionWithTitle:@"Copy" style:UIAlertActionStyleDefault handler:^(UIAlertAction *) { UIPasteboard.generalPasteboard.URL = url; }]];
    [says addAction:[UIAlertAction actionWithTitle:@"Close" style:UIAlertActionStyleCancel handler:nil]];
    [below presentViewController:says animated:YES completion:nil];
}

void showLicences(const juce::Component &window)
{
    auto *below = controller(window);
    if (below == nil || below.presentedViewController != nil)
        return;
    auto *text = [[[UITextView alloc] init] autorelease];
    text.text = [NSString stringWithContentsOfURL:[NSBundle.mainBundle URLForResource:@"Licences" withExtension:@"txt"] encoding:NSUTF8StringEncoding error:nil];
    text.font = [UIFont preferredFontForTextStyle:UIFontTextStyleFootnote];
    text.editable = NO;
    text.textContainerInset = UIEdgeInsetsMake(16, 16, 16, 16);
    auto *page = [[[UIViewController alloc] init] autorelease];
    page.view = text;
    page.title = @"Licences";
    __block auto *sheet = [[[UINavigationController alloc] initWithRootViewController:page] autorelease]; // __block: its own button does not keep it alive
    sheet.overrideUserInterfaceStyle = UIUserInterfaceStyleDark;
    page.navigationItem.rightBarButtonItem = [[[UIBarButtonItem alloc] initWithBarButtonSystemItem:UIBarButtonSystemItemDone
                                                                                     primaryAction:[UIAction actionWithHandler:^(UIAction *) {
                                                                                         [sheet dismissViewControllerAnimated:YES completion:nil];
                                                                                     }]] autorelease];
    [below presentViewController:sheet animated:YES completion:nil];
}
