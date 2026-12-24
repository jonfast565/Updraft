// snap FOLDER OUT.png [TAB [ROW [press|SECONDS]]]: draws the window as Updraft.app would show FOLDER's status.ini, with a tab (0 to 2)
// open and a product selected; "press" presses "Update Now" first and waits for the client, SECONDS only for
// so long, to see it at work. Nothing opens on the screen.
// For this Mac only: the controls look as they do here today, not as on the Mac OS X the program is for.
#include "../window/Controller.h"
#include "../window/MainView.h"

@interface Controller (Private)
- (void)reload;
@end

@interface Controller (Snap)
- (NSView *)view;
@end

@implementation Controller (Snap)
- (NSView *)view { return m_view; }
@end

int main(int argc, char **argv)
{
    if (argc < 3) return 2;
    NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];
    [NSApplication sharedApplication];
    [NSApp setAppearance:[NSAppearance appearanceNamed:NSAppearanceNameAqua]];
    Controller *controller = [[Controller alloc] initWithFolder:[NSString stringWithUTF8String:argv[1]]];
    MainView *view = (MainView *)[controller view];
    [controller reload];
    if (argc > 4) {
        [controller contents]->select(atoi(argv[4]));
        [view showAll];
    }
    if (argc > 5) {
        [[view defaultButton] performClick:nil];
        if (![controller contents]->isBusy()) return 3;   // the button rests, or the client did not start
        const double most = atof(argv[5]);
        NSDate *start = [NSDate date];
        while ([controller contents]->isBusy() && !(most > 0 && -[start timeIntervalSinceNow] > most)) [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.1]];
    }
    if (argc > 3) [[view tabs] selectTabViewItemAtIndex:atoi(argv[3])];
    [[view window] setFrameOrigin:NSMakePoint(-9000, -9000)];   // off every screen: tabs are only drawn in a window that is open
    [[view window] orderBack:nil];
    [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.3]];
    NSBitmapImageRep *picture = [view bitmapImageRepForCachingDisplayInRect:[view bounds]];
    [view cacheDisplayInRect:[view bounds] toBitmapImageRep:picture];
    [[picture representationUsingType:NSPNGFileType properties:[NSDictionary dictionary]] writeToFile:[NSString stringWithUTF8String:argv[2]] atomically:YES];
    [controller release];
    [pool release];
    return 0;
}
