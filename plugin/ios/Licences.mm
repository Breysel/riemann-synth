#include "Ios.h"

#import <UIKit/UIKit.h>

void showLicences(const juce::Component &window)
{
    auto *peer = window.getPeer();
    if (peer == nullptr)
        return;
    UIResponder *from = static_cast<UIView *>(peer->getNativeHandle());
    while (from != nil && ![from isKindOfClass:UIViewController.class])
        from = from.nextResponder;
    auto *below = static_cast<UIViewController *>(from);
    if (below == nil || below.presentedViewController != nil)
        return;

    auto *text = [[[UITextView alloc] init] autorelease];
    text.text = [NSString stringWithContentsOfURL:[NSBundle.mainBundle URLForResource:@"Licences" withExtension:@"txt"] encoding:NSUTF8StringEncoding error:nil];
    text.font = [UIFont preferredFontForTextStyle:UIFontTextStyleFootnote];
    text.editable = NO;
    text.textContainerInset = UIEdgeInsetsMake(16, 16, 16, 16);
    text.overrideUserInterfaceStyle = UIUserInterfaceStyleDark;
    auto *page = [[[UIViewController alloc] init] autorelease];
    page.view = text;
    page.title = @"Licences";
    __block auto *sheet = [[[UINavigationController alloc] initWithRootViewController:page] autorelease]; // __block: the button does not keep its own sheet alive
    sheet.overrideUserInterfaceStyle = UIUserInterfaceStyleDark;
    page.navigationItem.rightBarButtonItem = [[[UIBarButtonItem alloc] initWithBarButtonSystemItem:UIBarButtonSystemItemDone
                                                                                     primaryAction:[UIAction actionWithHandler:^(UIAction *) {
                                                                                         [sheet dismissViewControllerAnimated:YES completion:nil];
                                                                                     }]] autorelease];
    [below presentViewController:sheet animated:YES completion:nil];
}
