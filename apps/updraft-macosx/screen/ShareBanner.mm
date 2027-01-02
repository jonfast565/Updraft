#include "ShareBanner.h"

#import "NSWindow+UpdraftSpaces.h"
#import "Panel.h"

@interface ShareBanner (Private)
- (void)make;
- (void)end:(id)sender;
@end

@implementation ShareBanner

- (void)dealloc
{
    [m_panel release];
    [super dealloc];
}

- (void)make
{
    constexpr NSUInteger kAllSpaces = 1;
    const NSRect screen = [[[NSScreen screens] objectAtIndex:0] visibleFrame];
    const NSSize size = NSMakeSize(420, 48);

    m_panel = [[NSPanel alloc] initWithContentRect:NSMakeRect(NSMaxX(screen) - size.width - 8,
                                                              NSMaxY(screen) - size.height - 8, size.width, size.height)
                                         styleMask:NSBorderlessWindowMask | NSNonactivatingPanelMask
                                           backing:NSBackingStoreBuffered
                                             defer:NO];
    [m_panel setLevel:NSScreenSaverWindowLevel];
    [m_panel setHidesOnDeactivate:NO];
    [m_panel setMovableByWindowBackground:YES];
    [m_panel setHasShadow:YES];

    if ([m_panel respondsToSelector:@selector(setCollectionBehavior:)])
    {
        [m_panel setCollectionBehavior:kAllSpaces];
    }

    NSView* view = [m_panel contentView];

    m_who = [Panel label:NSMakeRect(10, 25, 312, 17) in:view];
    m_more = [Panel label:NSMakeRect(10, 7, 312, 16) in:view];
    [m_more setFont:[NSFont systemFontOfSize:[NSFont smallSystemFontSize]]];
    [Panel button:NSMakeRect(328, 8, 84, 32) title:@"End" target:self action:@selector(end:) in:view];
}

- (void)show:(const updraft::legacy::Screen::Banner&)b
{
    if (!m_panel)
    {
        m_ended = NO;
        [self make];
    }

    const std::string code =
        b.code.size() == 6 ? "Code " + b.code.substr(0, 3) + " " + b.code.substr(3) + "     " : std::string();

    [m_who setStringValue:[Panel string:b.who + " can " + b.what]];
    [m_more setStringValue:[Panel string:code + std::to_string(b.minutes) + " min left"]];
    [m_panel orderFrontRegardless];
}

- (void)hide
{
    [m_panel orderOut:nil];
    [m_panel release];
    m_panel = nil;
}

- (BOOL)ended
{
    return m_ended;
}

- (void)end:(id)sender
{
    (void)sender;
    m_ended = YES;
}

@end
