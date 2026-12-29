// snap FOLDER OUT.png [STEP...]: draws the window as Updraft.app would show FOLDER's status.ini, after the steps:
//   program:NAME (chooses it on the open tab of programs)   end (asks it to close, or forces it: without the question)
//    wait:SECONDS tab:N (0 to 4)   row:N (of the products, or of the software when that is open)   press (what Return
//    presses) and wait for the client
//   press:SECONDS (the same, only so long)   press:Title (a button by its name)   icons   list   sort:N   all
//   seek:TEXT find:TEXT (in the open tab: updates or history)   return (the key, in that field)
//   help:PAGE,OUT.png (a picture of the help, too)
//   settings:FOLDER (opens the settings of that client; what follows with "set-" is done there)   set-names: (says
//   them)   set-view:N   set-row:N   set-pick:N   set-check:0|1 set-type:TEXT   set-press:Title   set-shot:OUT.png
//   filter:N,CHOICE (0 category, 1 state, 2 publisher)   type:TEXT and key:NUMBER (to the software)   shot:OUT.png (one
//   more picture)
// It says what is chosen after every step. Nothing opens on the screen, and the view is not remembered.
// For this Mac only: the controls look as they do here today, not as on the Mac OS X the program is for.
#import "../window/Controller.h"
#import "../window/MainView.h"
#import "../window/SettingsPanel.h"
#include "../window/ShelfView.h"
#import "Controller+Private.h"
#import "Controller+Snap.h"
#include "NoRandom.h"
#include "Snap.h"

#include <cstdio>
#include <cstdlib>

int main(int argc, char** argv)
{
    if (argc < 3)
    {
        return 2;
    }

    NSAutoreleasePool* pool = [[NSAutoreleasePool alloc] init];

    updraft::legacy::NoRandom::install();
    [NSApplication sharedApplication];
    [NSApp setAppearance:[NSAppearance appearanceNamed:NSAppearanceNameAqua]];

    Controller* controller = [[Controller alloc] initWithFolder:[NSString stringWithUTF8String:argv[1]]];

    [controller reload];

    NSWindow* window = [[controller view] window];

    [window setFrameOrigin:NSMakePoint(-9000, -9000)]; // off every screen: tabs are only drawn in a window that is open
    [window orderBack:nil];

    Snap snap(controller);
    int result = 0;

    for (int i = 3; i < argc && result == 0; ++i)
    {
        if (!snap.step(argv[i]))
        {
            result = 3;
        }

        snap.say(argv[i]);
    }

    snap.draw(argv[2], [controller view]);
    [[NSUserDefaults standardUserDefaults] removeObjectForKey:@"SoftwareView"];
    [controller release];
    [pool release];
    return result;
}
