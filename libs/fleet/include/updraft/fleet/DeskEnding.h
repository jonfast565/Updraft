// +--------------------------------------------------------------------------------------------------+
// | File:        DeskEnding.h                                                                        |
// | Description: How a desktop session or macro can end: the outcome that is reported, and the words |
// |              for the history.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Export.h"

#include <cstdint>
#include <string>

namespace updraft::fleet
{

// How a desktop session or macro can end: the outcome that is reported, and the words for the history. The agent and
// the clients for old systems say it the same way.
struct UPDRAFT_FLEET_EXPORT DeskEnding
{
    std::string reason;
    std::string outcome;
    std::string words;
    static DeskEnding of(const std::string& reason);

    std::string code() const { return reason == "done" ? "" : reason; }

    // How much was done, never what was typed.
    struct UPDRAFT_FLEET_EXPORT Counts
    {
        std::int64_t seconds = 0;
        std::int64_t characters = 0;
        std::int64_t keys = 0;
        std::int64_t clicks = 0;
        std::int64_t controlled = 0; // seconds of it with control
        std::int64_t heard = 0;      // likewise, the machine's sound
        std::int64_t listened = 0;   // its microphone
        std::int64_t spoke = 0;      // the viewer's own
        std::string text() const;    // ", 184 seconds, controlled for 60 seconds, 41 key presses, 12 clicks"
    };

    static std::string plural(std::int64_t n, const std::string& one)
    {
        return std::to_string(n) + " " + one + (n == 1 ? "" : "s");
    }
};

} // namespace updraft::fleet
