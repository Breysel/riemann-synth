#import "TwoFingers.h"

#import <XCTest/XCTest.h>

@interface NSObject (InsideXCTest)
- (instancetype)initForTouchAtPoint:(CGPoint)point offset:(double)seconds;
- (void)liftUpAtOffset:(double)seconds;
- (instancetype)initWithName:(NSString *)name interfaceOrientation:(NSInteger)orientation;
- (void)addPointerEventPath:(id)path;
- (BOOL)synthesizeWithError:(NSError **)error;
@end

NSString *holdAndTap(CGPoint held, CGPoint tapped)
{
    Class path = NSClassFromString(@"XCPointerEventPath"), record = NSClassFromString(@"XCSynthesizedEventRecord");
    if (![path instancesRespondToSelector:@selector(initForTouchAtPoint:offset:)] || ![record instancesRespondToSelector:@selector(initWithName:interfaceOrientation:)] || ![record instancesRespondToSelector:@selector(synthesizeWithError:)])
        return @"this XCTest has other inner parts";
    id first = [[path alloc] initForTouchAtPoint:held offset:0];
    [first liftUpAtOffset:2.5];
    id second = [[path alloc] initForTouchAtPoint:tapped offset:0];
    [second liftUpAtOffset:0.1];
    id both = [[record alloc] initWithName:@"hold and tap" interfaceOrientation:1];
    [both addPointerEventPath:first];
    [both addPointerEventPath:second];
    NSError *error = nil;
    return [both synthesizeWithError:&error] ? nil : error.description ?: @"no reason given";
}
