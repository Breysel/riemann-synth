#import "TwoFingers.h"

#import <XCTest/XCTest.h>

@interface NSObject (InsideXCTest)
- (instancetype)initForTouchAtPoint:(CGPoint)point offset:(double)seconds;
- (void)liftUpAtOffset:(double)seconds;
- (instancetype)initWithName:(NSString *)name interfaceOrientation:(NSInteger)orientation;
- (void)addPointerEventPath:(id)path;
- (BOOL)synthesizeWithError:(NSError **)error;
@end

static NSString *play(NSArray *fingers)
{
    Class record = NSClassFromString(@"XCSynthesizedEventRecord");
    if (![record instancesRespondToSelector:@selector(initWithName:interfaceOrientation:)] || ![record instancesRespondToSelector:@selector(synthesizeWithError:)])
        return @"this XCTest has other inner parts";
    id all = [[record alloc] initWithName:@"fingers" interfaceOrientation:1];
    for (id finger in fingers)
        [all addPointerEventPath:finger];
    NSError *error = nil;
    return [all synthesizeWithError:&error] ? nil : error.description ?: @"no reason given";
}

static id finger(CGPoint at)
{
    return [[NSClassFromString(@"XCPointerEventPath") alloc] initForTouchAtPoint:at offset:0];
}

NSString *holdAndTap(CGPoint held, CGPoint tapped)
{
    id first = finger(held), second = finger(tapped);
    [first liftUpAtOffset:2.5];
    [second liftUpAtOffset:0.1];
    return play(@[ first, second ]);
}

NSString *tapQuickly(CGPoint point, int times)
{
    NSString *wrong = nil;
    for (int i = 0; i < times && wrong == nil; ++i)
    {
        id one = finger(point); // a finger that comes down twice in one event stays down for XCTest
        [one liftUpAtOffset:0.05];
        wrong = play(@[ one ]);
    }
    return wrong;
}
