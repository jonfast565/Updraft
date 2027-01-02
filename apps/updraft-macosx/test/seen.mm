// Tries the helper that shows this Mac's screen, as the client uses it: a small window in three colours has to come
// back through it, with nothing else read. Nothing is clicked or typed. Needs the permission to record the screen.
//   seen HELPER
#include "../src/ScreenHelper.h"
#include "../src/SteadyTime.h"
#import "Colours.h"
#include "updraft/legacy/FarScreen.h"

#import <Cocoa/Cocoa.h>
#include <algorithm>
#include <cstdio>
#include <dlfcn.h>

using updraft::macosx::ScreenHelper;
using updraft::macosx::SteadyTime;

static void turn(double seconds)
{
    [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:seconds]];
}

int main(int count, char** words)
{
    using Allowed = bool();

    if (count != 2)
    {
        return 2;
    }

    NSAutoreleasePool* pool = [[NSAutoreleasePool alloc] init];

    [NSApplication sharedApplication];

    const auto may = reinterpret_cast<Allowed*>(dlsym(RTLD_DEFAULT, "CGPreflightScreenCaptureAccess"));
    if (may && !may())
    {
        std::puts("not tried: this program may not record the screen");
        return 3;
    }

    NSWindow* window = [[NSWindow alloc] initWithContentRect:NSMakeRect(60, 60, 90, 64)
                                                   styleMask:NSBorderlessWindowMask
                                                     backing:NSBackingStoreBuffered
                                                       defer:NO];

    [window setLevel:NSStatusWindowLevel];
    [window setContentView:[[[Colours alloc] init] autorelease]];
    [window orderFrontRegardless];
    turn(0.5);

    ScreenHelper helper(words[1], "27.0");

    const auto l1 = [&]
    {
        return helper.start();
    };

    const auto l2 = [&]
    {
        helper.stop();
    };

    const auto l3 = []
    {
        return SteadyTime::milliseconds();
    };

    const auto l4 = [](int) {};
    updraft::legacy::FarScreen screen({ l1, l2, l3, l4 });
    const std::string problem = screen.problem(false);

    std::printf("problem: \"%s\", control: \"%s\"\n", problem.c_str(), screen.problem(true).c_str());

    if (!problem.empty())
    {
        return 1;
    }

    screen.show({ "Updraft's test", "see this screen", "123456", 1 });

    const auto shape = screen.shape();
    const int from = shape.height - 60 - 32;
    bool right = shape.width > 0;

    std::printf("size: %d x %d\n", shape.width, shape.height);

    for (int i = 0; i < 3 && right; ++i)
    {
        int stride = 0;
        const std::uint8_t* row = screen.rows(from, 1, &stride);
        const std::uint8_t* at = row ? row + (60 + 15 + 30 * i) * 4 : nullptr;

        right = at && at[1 + i] > 180 && at[1 + (i + 1) % 3] < 140 && at[1 + (i + 2) % 3] < 140;

        if (at)
        {
            std::printf("colour %d: %d %d %d\n", i, at[1], at[2], at[3]);
        }
    }

    const std::uint64_t began = SteadyTime::milliseconds();
    int pictures = 0;

    for (; SteadyTime::milliseconds() - began < 3000; ++pictures)
    {
        for (int y = 0; y < shape.height; y += 64)
        {
            int stride = 0;

            screen.rows(y, std::min(64, shape.height - y), &stride);
        }

        screen.idle(0);
    }

    std::printf("%.1f whole pictures a second\n", pictures * 1000.0 / double(SteadyTime::milliseconds() - began));
    screen.hide();
    std::puts(right ? "right" : "WRONG");
    [window release];
    [pool release];
    return right ? 0 : 1;
}
