// Updraft.app for Mac OS X on PowerPC and Intel: shows what updraft-client found, and starts it.
//   Updraft -folder PATH     another folder than /Library/Application Support/Updraft (for the tests)
#import "Controller.h"
#import "MainMenu.h"
#include "NoRandom.h"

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
