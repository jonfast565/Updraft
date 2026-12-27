// +--------------------------------------------------------------------------------------------------+
// | File:        EmbeddedErrand.h                                                                    |
// | Description: The agent inside this window is this program, so the window runs it for what it     |
// |              would have updraftd do.                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string_view>

// The agent inside this window is this program, so the window runs it for what it would have updraftd do.
class EmbeddedErrand
{
public:
    static bool is(int argc, char** argv)
    {
        return argc > 1 &&
               (std::string_view(argv[1]) == "settings-apply" || std::string_view(argv[1]) == "setting-choices");
    }

    static int run(int argc, char** argv);
};
