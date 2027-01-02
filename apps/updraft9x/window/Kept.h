// +--------------------------------------------------------------------------------------------------+
// | File:        Kept.h                                                                              |
// | Description: The window's side of its keeper (keeper/KeeperWindow): that it runs, that a person  |
// |              quit it, and why it fell.                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/KeeperMark.h"

#include <string>

namespace updraft::win9x
{

// The window's side of its keeper (keeper/KeeperWindow): that it runs, that a person quit it, and why it fell. On NT
// the service does the work, and Windows itself starts that again.
class Kept
{
public:
    static void begin(const std::string& folder); // the window is there, and a keeper from here on
    static void end(const std::string& folder);   // a person quit it

private:
    static bool works();
    static legacy::KeeperMark mark(const std::string& folder);
    [[noreturn]] static void giveUp();

    static inline std::string s_folder; // for giveUp()
};

} // namespace updraft::win9x
