#import <CoreGraphics/CoreGraphics.h>
#import <Foundation/Foundation.h>

/// One finger holds `held` for two and a half seconds, another taps `tapped` meanwhile (points on an upright screen).
/// Returns nil, or why it could not. XCTest has no public way to do this; these are its own inner parts, for a test only.
NSString *_Nullable holdAndTap(CGPoint held, CGPoint tapped);
