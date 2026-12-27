// Updraft.app for Mac OS X on PowerPC and Intel: shows what updraft-client found, and starts it.
//   Updraft -folder PATH     another folder than /Library/Application Support/Updraft (for the tests)
#include "Controller.h"
#include "NoRandom.h"

using Action = updraft::legacy::Contents::Action;

@interface MainMenu : NSObject
+ (void)build:(id)target;
@end

@implementation MainMenu

+ (NSMenu*)add:(NSString*)title to:(NSMenu*)bar
{
    NSMenuItem* item = [bar addItemWithTitle:title action:NULL keyEquivalent:@""];
    NSMenu* menu = [[[NSMenu alloc] initWithTitle:title] autorelease];
    [bar setSubmenu:menu forItem:item];
    return menu;
}

+ (void)item:(NSString *)title in:(NSMenu *)menu does:(SEL)what tag:(int)tag key:(NSString *)key for:(id)target
{
    NSMenuItem* item = [menu addItemWithTitle:title action:what keyEquivalent:key];
    [item setTarget:target];
    [item setTag:tag];
}

+ (void)fill:(NSMenu*)menu with:(id)target
{
    const struct
    {
        NSString* title;
        Action action;
        NSString* key;
        BOOL last;
    } items[] =
    {
        { @"Install Now", Action::Install, @"i", NO },
        { @"Install in the Next Window", Action::NextWindow, @"", NO },
        { @"Install Later...", Action::AtTime, @"", YES },
        { @"Skip This Version", Action::Skip, @"", NO },
        { @"Offer It Again", Action::OfferAgain, @"", NO },
        { @"Channel...", Action::Channel, @"", YES },
        { @"Install Again", Action::Reinstall, @"", NO },
        { @"Roll Back...", Action::RollBack, @"", NO },
    };

    for (const auto& i : items)
    {
        [self item:i.title in:menu does:@selector(perform:) tag:int(i.action) key:i.key for:target];

        if (i.last)
        {
            [menu addItem:[NSMenuItem separatorItem]];
        }
    }
}

+ (void)fillSoftware:(NSMenu*)menu with:(id)target
{
    [self item:@"Show All Software" in:menu does:@selector(showEverything:) tag:0 key:@"" for:target];
    [menu addItem:[NSMenuItem separatorItem]];
    [self item:@"Install" in:menu does:@selector(perform:) tag:int(Action::Get) key:@"" for:target];
    [self item:@"Ask for It..." in:menu does:@selector(perform:) tag:int(Action::Ask) key:@"" for:target];
    [self item:@"Remove..." in:menu does:@selector(perform:) tag:int(Action::Remove) key:@"" for:target];
    [menu addItem:[NSMenuItem separatorItem]];
    [self item:@"as Icons" in:menu does:@selector(view:) tag:0 key:@"1" for:target];
    [self item:@"as List" in:menu does:@selector(view:) tag:1 key:@"2" for:target];
    [menu addItem:[NSMenuItem separatorItem]];

    int column = 0;
    for (NSString* title :
         { @"Sort by Name", @"Sort by Version", @"Sort by Category", @"Sort by Publisher", @"Sort by State" })
    {
[self item:title in:menu does:@selector(sort:) tag:column++ key:@"" for:target];
    }
}

+ (void)build:(id)target
{
    NSMenu* bar = [[[NSMenu alloc] initWithTitle:@""] autorelease];
    NSMenu *program = [self add:@"Updraft" to:bar], *file = [self add:@"File" to:bar],
           *edit = [self add:@"Edit" to:bar], *product = [self add:@"Product" to:bar],
           *software = [self add:@"Software" to:bar], *history = [self add:@"History" to:bar],
           *window = [self add:@"Window" to:bar], *help = [self add:@"Help" to:bar];
    [[program addItemWithTitle:@"About Updraft" action:@selector(about:) keyEquivalent:@""] setTarget:target];
    [program addItem:[NSMenuItem separatorItem]];
    [[program addItemWithTitle:@"Preferences..." action:@selector(settings:) keyEquivalent:@","] setTarget:target];
    [program addItem:[NSMenuItem separatorItem]];
    [program addItemWithTitle:@"Hide Updraft" action:@selector(hide:) keyEquivalent:@"h"];
    [[program addItemWithTitle:@"Hide Others" action:@selector(hideOtherApplications:)
                 keyEquivalent:@"h"] setKeyEquivalentModifierMask:NSCommandKeyMask | NSAlternateKeyMask];
    [program addItemWithTitle:@"Show All" action:@selector(unhideAllApplications:) keyEquivalent:@""];
    [program addItem:[NSMenuItem separatorItem]];
    [program addItemWithTitle:@"Quit Updraft" action:@selector(terminate:) keyEquivalent:@"q"];
    [[file addItemWithTitle:@"Check Now" action:@selector(check:) keyEquivalent:@"k"] setTarget:target];
    [[file addItemWithTitle:@"Update Now" action:@selector(updateAll:) keyEquivalent:@"u"] setTarget:target];
    [[file addItemWithTitle:@"Pause Updates" action:@selector(pause:) keyEquivalent:@""] setTarget:target];
    [file addItem:[NSMenuItem separatorItem]];
    [self item:@"End Program..." in:file does:@selector(end:) tag:0 key:@"e" for:target];
    [file addItem:[NSMenuItem separatorItem]];
    [file addItemWithTitle:@"Close" action:@selector(performClose:) keyEquivalent:@"w"];
    [edit addItemWithTitle:@"Copy" action:@selector(copy:) keyEquivalent:@"c"]; // from the release notes
    [edit addItemWithTitle:@"Select All" action:@selector(selectAll:) keyEquivalent:@"a"];
    [edit addItem:[NSMenuItem separatorItem]];
    [self item:@"Find" in:edit does:@selector(find:) tag:0 key:@"f" for:target];
    [self fill:product with:target];
    [self fillSoftware:software with:target];
    [self item:@"Everything" in:history does:@selector(filter:) tag:0 key:@"" for:target];
    [self item:@"Installs" in:history does:@selector(filter:) tag:1 key:@"" for:target];
    [self item:@"Problems" in:history does:@selector(filter:) tag:2 key:@"" for:target];
    [window addItemWithTitle:@"Minimize" action:@selector(performMiniaturize:) keyEquivalent:@"m"];
    [NSApp setWindowsMenu:window];
    NSMenuItem* ask = [help addItemWithTitle:@"Ask for Help" action:NULL keyEquivalent:@""];
    NSMenu* subjects = [[[NSMenu alloc] initWithTitle:@"Ask for Help"] autorelease];
    [Controller addSubjects:subjects to:target];
    [help setSubmenu:subjects forItem:ask];

    // Until 10.5 the program's own menu has to be named; a nib file does it unseen.
    if ([NSApp respondsToSelector:@selector(setAppleMenu:)])
    {
        [NSApp performSelector:@selector(setAppleMenu:) withObject:program];
    }

    [NSApp setMainMenu:bar];
}

@end

int main()
{
    NSAutoreleasePool* pool = [[NSAutoreleasePool alloc] init];
    [NSApplication sharedApplication];
    updraft::legacy::NoRandom::install(); // before anything uses libsodium
    // Only from the command line, never from saved preferences: an administrator's password starts what is in there.
    NSString* folder =
        [[[NSUserDefaults standardUserDefaults] volatileDomainForName:NSArgumentDomain] objectForKey:@"folder"];
    Controller* controller =
        [[Controller alloc] initWithFolder:folder ? folder : @"/Library/Application Support/Updraft"];
    [MainMenu build:controller];
    [NSApp setDelegate:(id)controller];
    [NSApp run];
    [controller release];
    [pool release];
    return 0;
}
