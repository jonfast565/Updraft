// snap FOLDER OUT.png [STEP...]: draws the window as Updraft.app would show FOLDER's status.ini, after the steps:
//   program:NAME (chooses it on the open tab of programs)   end (asks it to close, or forces it: without the question)   wait:SECONDS
//   tab:N (0 to 4)   row:N (of the products, or of the software when that is open)   press (what Return presses) and wait for the client
//   press:SECONDS (the same, only so long)   press:Title (a button by its name)   icons   list   sort:N   all   seek:TEXT
//   find:TEXT (in the open tab: updates or history)   return (the key, in that field)
//   settings:FOLDER (opens the settings of that client; what follows with "set-" is done there)   set-names: (says them)   set-view:N   set-row:N   set-pick:N   set-check:0|1
//   set-type:TEXT   set-press:Title   set-shot:OUT.png
//   filter:N,CHOICE (0 category, 1 state, 2 publisher)   type:TEXT and key:NUMBER (to the software)   shot:OUT.png (one more picture)
// It says what is chosen after every step. Nothing opens on the screen, and the view is not remembered.
// For this Mac only: the controls look as they do here today, not as on the Mac OS X the program is for.
#include "../window/Controller.h"
#include "../window/MainView.h"
#include "../window/SettingsPanel.h"
#include "../window/ShelfView.h"
#include "NoRandom.h"

#include <cstdio>
#include <cstdlib>
#include <string>

using updraft::legacy::Contents;

@interface Controller (Private)
- (void)reload;
- (void)look;
@end

@interface Controller (Snap)
- (MainView*)view;
- (void)endNow;
@end

@implementation Controller (Snap)

- (MainView*)view
{
    return m_view;
}

- (void)endNow
{
    m_contents->endProgram(*m_programs);
    [m_view showPrograms];
}

@end

@interface ShelfView (Private)
- (void)seek:(id)sender;
- (void)filter:(id)sender;
@end

@interface ShelfView (Snap)
- (void)type:(NSString*)letters;
- (void)lookFor:(NSString*)words;
- (void)choose:(int)choice of:(int)filter;
@end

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

@interface MainView (Private)
- (void)seek:(id)sender;
@end

@interface MainView (Snap)
- (BOOL)lookFor:(NSString*)words;
- (void)pressReturn;
- (int)rowsShown;
@end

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

class Snap
{
public:
    explicit Snap(Controller* controller)
        : m_controller(controller),
          m_view([controller view])
    {}

    bool step(const std::string& step)
    {
        const std::size_t colon = step.find(':');
        const std::string what = step.substr(0, colon),
                          with = colon == std::string::npos ? std::string() : step.substr(colon + 1);
        ShelfView* shelf = [m_view shelf];
        const int number = std::atoi(with.c_str());
        if (what == "tab")
        {
            [[m_view tabs] selectTabViewItemAtIndex:number];
        }
        else if (what == "row")
        {
            row(number);
        }
        else if (what == "program")
        {
            return program(with);
        }
        else if (what == "end")
        {
            [m_controller endNow];
        }
        else if (what == "wait")
        {
            [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:number]];
        }
        else if (what == "press")
        {
            return press(with);
        }
        else if (what == "icons" || what == "list")
        {
            [shelf setIcons:what == "icons"];
        }
        else if (what == "sort")
        {
            [shelf sort:number];
        }
        else if (what == "all")
        {
            [shelf showEverything];
        }
        else if (what == "seek")
        {
            [shelf lookFor:[MainView string:with]];
        }
        else if (what == "find")
        {
            return [m_view lookFor:[MainView string:with]];
        }
        else if (what == "return")
        {
            [m_view pressReturn];
            return ![m_controller contents]->isBusy();
        }
        else if (what == "filter")
        {
            [shelf choose:std::atoi(with.substr(with.find(',') + 1).c_str()) of:number];
        }
        else if (what == "type")
        {
            for (const char c : with)
            {
                [shelf type:[MainView string:std::string(1, c)]];
            }
        }
        else if (what == "key")
        {
            [shelf type:[NSString stringWithFormat:@"%C", (unichar)number]];
        }
        else if (what == "shot")
        {
            draw(with, m_view);
        }
        else if (what == "settings")
        {
            m_settings = [[SettingsPanel alloc] initWithFolder:with];
            [[m_settings panel] setFrameOrigin:NSMakePoint(-9000, -9000)];
            [[m_settings panel] orderBack:nil];
        }
        else if (what.rfind("set-", 0) == 0)
        {
            return m_settings && set(what.substr(4), with, number);
        }
        else
        {
            return false;
        }

        return true;
    }

    bool set(const std::string& what, const std::string& with, int number)
    {
        auto* book = [m_settings book];
        NSView* view = [[m_settings panel] contentView];
        if (what == "view")
        {
            book->setView(number);
        }
        else if (what == "row")
        {
            book->choose(number);
        }
        else if (what == "names")
        {
            for (const auto& l : book->lines())
            {
                std::printf("name: %s\n", l.name.c_str());
            }
        }
        else if (what == "pick")
        {
            book->pick(number);
        }
        else if (what == "check")
        {
            book->check(number != 0);
        }
        else if (what == "type")
        {
            book->type([MainView bytes:[MainView string:with]]);
        }
        else if (what == "shot")
        {
            return draw(with, view), true;
        }
        else if (what == "press")
        {
            NSButton* b = button(view, [MainView string:with]);

            if (!b || ![b isEnabled])
            {
                return false;
            }

            [b performClick:nil];

            while ([m_settings isSaving])
            {
                [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.1]];
            }
        }
        else
        {
            return false;
        }

        [m_settings show];
        return true;
    }

    void say(const std::string& step) const
    {
        if (step.rfind("set", 0) == 0)
        {
            const auto* book = [m_settings book];
            const auto lines = book->lines();
            const int n = book->chosen();
            std::printf("%s: %s, %d lines, %s, %d not saved, %s\n", step.c_str(), book->title().c_str(),
                        int(lines.size()),
                        n < 0 ? "none chosen"
                              : (lines[std::size_t(n)].name + " = " + lines[std::size_t(n)].value + " (" +
                                 lines[std::size_t(n)].from + ")")
                                    .c_str(),
                        book->waiting(), book->about().c_str());
            return;
        }

        const auto& software = [m_controller contents]->shelf();

        if (step.rfind("program", 0) == 0 || step == "end" || step.rfind("wait", 0) == 0)
        {
            const auto* p = [m_controller contents]->running().chosen();
            std::printf("%s: %s, %s\n", step.c_str(), p ? p->name.c_str() : "none chosen",
                        [m_controller contents]->mainButton(Contents::Tab::Programs).title.c_str());
            return;
        }

        if (step.rfind("find", 0) == 0 || step == "return")
        {
            std::printf("%s: %d rows, %s\n", step.c_str(), [m_view rowsShown],
                        [m_controller contents]->selected().c_str());
            return;
        }

        std::printf("%s: %d shown, %s\n", step.c_str(), software.count(),
                    software.chosen() ? software.chosen()->name.c_str() : "none chosen");
    }

    void draw(const std::string& to, NSView* view)
    {
        [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.3]];
        NSBitmapImageRep* picture = [view bitmapImageRepForCachingDisplayInRect:[view bounds]];
        [view cacheDisplayInRect:[view bounds] toBitmapImageRep:picture];
        [[picture representationUsingType:NSPNGFileType properties:[NSDictionary dictionary]]
            writeToFile:[NSString stringWithUTF8String:to.c_str()]
             atomically:YES];
    }

private:
    void row(int number)
    {
        Contents* contents = [m_controller contents];
        [m_view defaultButton] == [[m_view shelf] firstButton] ? contents->choose(number) : contents->select(number);
        [m_view showAll];
    }

    bool program(const std::string& name)
    {
        updraft::legacy::Running& all = [m_controller contents]->running();

        for (std::size_t i = 0; i < all.shown().size(); ++i)
        {
            if (all.shown()[i]->name == name)
            {
                all.choose(int(i));
            }
        }

        [m_view showPrograms];
        return all.chosen() && all.chosen()->name == name;
    }

    static NSButton* button(NSView* in, NSString* title)
    {
        if ([in isKindOfClass:[NSButton class]] && [[(NSButton*)in title] isEqualToString:title] &&
            ![in isHiddenOrHasHiddenAncestor])
        {
            return (NSButton*)in;
        }

        for (NSView* v in [in subviews])
        {
            if (NSButton* b = button(v, title))
            {
                return b;
            }
        }

        return nil;
    }

    bool press(const std::string& with)
    {
        const double most = std::atof(with.c_str());
        [(with.empty() || most > 0 ? [m_view defaultButton] : button(m_view, [MainView string:with])) performClick:nil];

        if (![m_controller contents]->isBusy())
        {
            return false; // the button rests, or the client did not start
        }

        NSDate* start = [NSDate date];
        while ([m_controller contents]->isBusy() && !(most > 0 && - [start timeIntervalSinceNow] > most))
        {
            [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.1]];
        }

        return true;
    }

    Controller* m_controller;
    MainView* m_view;
    SettingsPanel* m_settings = nil;
};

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
