// +--------------------------------------------------------------------------------------------------+
// | File:        InputPost.h                                                                         |
// | Description: One piece of input on its way from the window to the device in Haiku's              |
// |              input_server, through a port.                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <OS.h>

#include <cstdint>

namespace updraft::desk
{

// One piece of input on its way from the window to the device in Haiku's input_server, through a port. The name has the
// version of this.
struct InputPost
{
    static constexpr const char* kPort = "updraft input 1";
    static constexpr std::int32_t kCode = 'uinp';

    enum Kind : std::int32_t
    {
        Move = 1,
        Button,
        Scroll,
        Key,
        Text,
        ReleaseAll
    };

    std::int32_t kind = 0;
    team_id owner = 0; // when it is gone, everything it held down is let go of
    // Move: 0..1 of the screen; Scroll: notches
    float x = 0;
    float y = 0;
    std::uint32_t button = 0; // Button: Haiku's own bit
    std::int32_t key = 0;     // Key: Haiku's key code
    std::uint32_t locks = 0;  // Key: the lock keys that are on
    std::int32_t down = 0;
    char text[32] = {}; // Text: one character in UTF-8, ending in 0
};

} // namespace updraft::desk
