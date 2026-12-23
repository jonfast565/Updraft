// Updraft.app for Mac OS X on PowerPC and Intel: shows what updraft-client found, and starts it.
//   Updraft -folder PATH     another folder than /Library/Application Support/Updraft (for the tests)
#include "Controller.h"

@interface MainMenu : NSObject
+ (void)build:(id)target;
@end

@implementation MainMenu

+ (NSMenu *)add:(NSString *)title to:(NSMenu *)bar
{
    NSMenuItem *item = [bar addItemWithTitle:title action:NULL keyEquivalent:@""];
    NSMenu *menu = [[[NSMenu alloc] initWithTitle:title] autorelease];
    [bar setSubmenu:menu forItem:item];
    return menu;
}

+ (void)build:(id)target
{
    NSMenu *bar = [[[NSMenu alloc] initWithTitle:@""] autorelease];
    NSMenu *program = [self add:@"Updraft" to:bar], *file = [self add:@"File" to:bar], *edit = [self add:@"Edit" to:bar], *window = [self add:@"Window" to:bar];
    [[program addItemWithTitle:@"About Updraft" action:@selector(about:) keyEquivalent:@""] setTarget:target];
    [program addItem:[NSMenuItem separatorItem]];
    [program addItemWithTitle:@"Hide Updraft" action:@selector(hide:) keyEquivalent:@"h"];
    [[program addItemWithTitle:@"Hide Others" action:@selector(hideOtherApplications:) keyEquivalent:@"h"] setKeyEquivalentModifierMask:NSCommandKeyMask | NSAlternateKeyMask];
    [program addItemWithTitle:@"Show All" action:@selector(unhideAllApplications:) keyEquivalent:@""];
    [program addItem:[NSMenuItem separatorItem]];
    [program addItemWithTitle:@"Quit Updraft" action:@selector(terminate:) keyEquivalent:@"q"];
    [[file addItemWithTitle:@"Check Now" action:@selector(check:) keyEquivalent:@"k"] setTarget:target];
    [[file addItemWithTitle:@"Install Now" action:@selector(install:) keyEquivalent:@"i"] setTarget:target];
    [[file addItemWithTitle:@"Update Now" action:@selector(updateAll:) keyEquivalent:@"u"] setTarget:target];
    [file addItem:[NSMenuItem separatorItem]];
    [file addItemWithTitle:@"Close" action:@selector(performClose:) keyEquivalent:@"w"];
    [edit addItemWithTitle:@"Copy" action:@selector(copy:) keyEquivalent:@"c"];   // from the release notes
    [edit addItemWithTitle:@"Select All" action:@selector(selectAll:) keyEquivalent:@"a"];
    [window addItemWithTitle:@"Minimize" action:@selector(performMiniaturize:) keyEquivalent:@"m"];
    [NSApp setWindowsMenu:window];
    // Until 10.5 the program's own menu has to be named; a nib file does it unseen.
    if ([NSApp respondsToSelector:@selector(setAppleMenu:)]) [NSApp performSelector:@selector(setAppleMenu:) withObject:program];
    [NSApp setMainMenu:bar];
}

@end

int main()
{
    NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];
    [NSApplication sharedApplication];
    // Only from the command line, never from saved preferences: an administrator's password starts what is in there.
    NSString *folder = [[[NSUserDefaults standardUserDefaults] volatileDomainForName:NSArgumentDomain] objectForKey:@"folder"];
    Controller *controller = [[Controller alloc] initWithFolder:folder ? folder : @"/Library/Application Support/Updraft"];
    [MainMenu build:controller];
    [NSApp setDelegate:(id)controller];
    [NSApp run];
    [controller release];
    [pool release];
    return 0;
}
