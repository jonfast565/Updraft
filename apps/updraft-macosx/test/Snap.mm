#include "Snap.h"

#import "../window/HelpPanel.h"
#import "../window/MainView.h"
#import "../window/SettingsPanel.h"
#include "../window/ShelfView.h"
#import "Controller+Snap.h"
#import "MainView+Snap.h"
#import "ShelfView+Snap.h"

#include <cstdio>
#include <cstdlib>
#include <string>

bool Snap::step(const std::string& step)
{
    const std::size_t colon = step.find(':');
    const std::string what = step.substr(0, colon);
    const std::string with = colon == std::string::npos ? std::string() : step.substr(colon + 1);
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
    else if (what == "file") // chooses one of the operations
    {
        [m_controller contents]->files().choose(number);
        [m_view showLive:updraft::legacy::Contents::Tab::Files];
    }
    else if (what == "stop")
    {
        [m_controller stopFiles:nil];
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
    else if (what == "find")
    {
        return [m_view lookFor:[MainView string:with]];
    }
    else if (what == "return")
    {
        [m_view pressReturn];
        return ![m_controller contents]->isBusy();
    }
    else if (what == "shot")
    {
        draw(with, m_view);
    }
    else if (what == "help") // PAGE,OUT.png
    {
        HelpPanel* help = [[[HelpPanel alloc] init] autorelease];

        [[help panel] setFrameOrigin:NSMakePoint(-9000, -9000)];
        [help choose:number];
        [[help panel] orderBack:nil];
        draw(with.substr(with.find(',') + 1), [[help panel] contentView]);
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
        return shelfStep(what, with, number);
    }

    return true;
}

bool Snap::shelfStep(const std::string& what, const std::string& with, int number)
{
    ShelfView* shelf = [m_view shelf];
    if (what == "icons" || what == "list")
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
    else
    {
        return false;
    }

    return true;
}

bool Snap::set(const std::string& what, const std::string& with, int number)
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
        NSButton* nsButton = button(view, [MainView string:with]);

        if (!nsButton || ![nsButton isEnabled])
        {
            return false;
        }

        [nsButton performClick:nil];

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

void Snap::say(const std::string& step) const
{
    if (step.rfind("set", 0) == 0)
    {
        const auto* book = [m_settings book];
        const auto lines = book->lines();
        const int n = book->chosen();

        std::printf("%s: %s, %d lines, %s, %d not saved, %s\n", step.c_str(), book->title().c_str(), int(lines.size()),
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
        const auto* chosen = [m_controller contents]->running().chosen();

        std::printf("%s: %s, %s\n", step.c_str(), chosen ? chosen->name.c_str() : "none chosen",
                    [m_controller contents]->mainButton(updraft::legacy::Contents::Tab::Programs).title.c_str());
        return;
    }

    if (step.rfind("find", 0) == 0 || step == "return")
    {
        std::printf("%s: %d rows, %s\n", step.c_str(), [m_view rowsShown], [m_controller contents]->selected().c_str());
        return;
    }

    std::printf("%s: %d shown, %s\n", step.c_str(), software.count(),
                software.chosen() ? software.chosen()->name.c_str() : "none chosen");
}

void Snap::draw(const std::string& to, NSView* view)
{
    [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.3]];

    NSBitmapImageRep* picture = [view bitmapImageRepForCachingDisplayInRect:[view bounds]];

    [view cacheDisplayInRect:[view bounds] toBitmapImageRep:picture];
    [[picture representationUsingType:NSPNGFileType
                           properties:[NSDictionary dictionary]] writeToFile:[NSString stringWithUTF8String:to.c_str()]
                                                                  atomically:YES];
}

bool Snap::program(const std::string& name)
{
    updraft::legacy::Running& all = [m_controller contents]->running();

    for (std::size_t i = 0; i < all.shown().size(); ++i)
    {
        if (all.shown()[i]->name == name)
        {
            all.choose(int(i));
        }
    }

    [m_view showLive:updraft::legacy::Contents::Tab::Programs];
    return all.chosen() && all.chosen()->name == name;
}

NSButton* Snap::button(NSView* in, NSString* title)
{
    if ([in isKindOfClass:[NSButton class]] && [[(NSButton*)in title] isEqualToString:title] &&
        ![in isHiddenOrHasHiddenAncestor])
    {
        return (NSButton*)in;
    }

    for (NSView* v in [in subviews])
    {
        if (NSButton* nsButton = button(v, title))
        {
            return nsButton;
        }
    }

    return nil;
}

bool Snap::press(const std::string& with)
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
