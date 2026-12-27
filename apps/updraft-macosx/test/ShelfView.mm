#include "../window/ShelfView.h"

#include "MainView+Private.h"
#include "ShelfView+Private.h"
#include "ShelfView+Snap.h"

#include <cstdio>
#include <cstdlib>

@implementation ShelfView (Snap)

- (void)type:(NSString*)letters
{
    NSView* to = [self packages];
    [[self window] makeFirstResponder:to];
    [to keyDown:[NSEvent keyEventWithType:NSKeyDown
                                       location:NSZeroPoint
                                  modifierFlags:0
                                      timestamp:[[NSProcessInfo processInfo] systemUptime]
                                   windowNumber:[[self window] windowNumber]
                                        context:nil
                                     characters:letters
                    charactersIgnoringModifiers:letters
                                      isARepeat:NO
                                        keyCode:0]];
}

- (void)lookFor:(NSString*)words
{
    [m_search setStringValue:words];
    [self seek:m_search];
}

- (void)choose:(int)choice of:(int)filter
{
    [m_filters[filter] selectItemAtIndex:choice];
    [self filter:m_filters[filter]];
}

@end
