#import <CoreGraphics/CoreGraphics.h>
#import <Foundation/Foundation.h>

/// One finger holds `held` for two and a half seconds, another comes down with it and only taps `tapped` (points on an
/// upright screen). A second finger that comes later would touch twice: XCTest sets every finger down at the start.
/// Returns nil, or why it could not. XCTest has no public way to do this; these are its own inner parts, for a test only.
NSString *_Nullable holdAndTap(CGPoint held, CGPoint tapped);
/// One finger taps so many times, a fifth of a second apart.
NSString *_Nullable tapQuickly(CGPoint point, int times);
