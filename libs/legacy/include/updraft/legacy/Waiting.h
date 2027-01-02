// +--------------------------------------------------------------------------------------------------+
// | File:        Waiting.h                                                                           |
// | Description: What the fleet server said when it was asked whether anything waits for this        |
// |              computer.                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdint>
#include <string>

namespace updraft::legacy
{

// What the fleet server said when it was asked whether anything waits for this computer.
struct Waiting
{
    enum class End
    {
        Off,    // this computer doesn't ask: no fleet, or its settings say so
        Failed, // nobody answered as they should
        Answered
    };

    End end = End::Off;
    std::string what;         // a mark of what waits, "" = nothing
    std::int64_t again = 0;   // seconds the server wants to be left alone, 0 = it didn't say
    std::int64_t signing = 0; // milliseconds this computer needed for its signature
};

} // namespace updraft::legacy
