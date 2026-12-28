#import "../window/MainView.h"

#import "MainView+Private.h"
#import "MainView+Snap.h"
#import "ShelfView+Private.h"

#include <cstdio>
#include <cstdlib>

@implementation MainView (Snap)

- (NSSearchField*)openSearch
{
    for (NSSearchField* s : m_search)
    {
        if (s && ![s isHiddenOrHasHiddenAncestor] && [s window])
        {
            return s;
        }
    }

    return nil;
}

- (BOOL)lookFor:(NSString*)words
{
    NSSearchField* field = [self openSearch];

    if (!field || ![self find])
    {
        return NO;
    }

    [field setStringValue:words];
    [self seek:field];
    return YES;
}

- (void)pressReturn
{
    [[self window] sendEvent:[NSEvent keyEventWithType:NSKeyDown
                                                    location:NSZeroPoint
                                               modifierFlags:0
                                                   timestamp:[[NSProcessInfo processInfo] systemUptime]
                                                windowNumber:[[self window] windowNumber]
                                                     context:nil
                                                  characters:@"\r"
                                 charactersIgnoringModifiers:@"\r"
                                                   isARepeat:NO
                                                     keyCode:36]];
}

- (int)rowsShown
{
    return int(m_rows[[m_tabs indexOfTabViewItem:[m_tabs selectedTabViewItem]]].size());
}

@end
