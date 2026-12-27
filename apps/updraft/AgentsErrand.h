// +--------------------------------------------------------------------------------------------------+
// | File:        AgentsErrand.h                                                                      |
// | Description: What the agent starts this program for on a Mac (agent::SessionHelper), without any |
// |              window: macOS lets only the app that was allowed to see the screen see it, so the   |
// |              helper is the app itself.                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string_view>
#ifdef __APPLE__
#include <dlfcn.h>
#endif

#ifdef __APPLE__
// What the agent starts this program for on a Mac (agent::SessionHelper), without any window: macOS lets only the app
// that was allowed to see the screen see it, so the helper is the app itself.
class AgentsErrand
{
public:
    static bool is(int argc, char** argv)
    {
        return argc > 1 &&
               (std::string_view(argv[1]) == "--unattended" || std::string_view(argv[1]) == "--lock-screen");
    }

    static int run(int argc, char** argv);
};

#endif
