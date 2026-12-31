// +--------------------------------------------------------------------------------------------------+
// | File:        CommandResult.h                                                                     |
// | Description: The first thing the fleet hears of a command.                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>

namespace updraft::agent
{

// The first thing the fleet hears of a command. What goes on in the background has its own last result later.
struct CommandResult
{
    std::string outcome; // applied | refused | failed
    std::string code;    // short, no paths or messages: "held", "no-product", "install", "rollback", ""

    static CommandResult applied(const std::string& code = {}) { return { "applied", code }; }

    static CommandResult refused(const std::string& why) { return { "refused", why }; }

    // `why`: "" = it was taken.
    static CommandResult unless(const std::string& why, const std::string& code)
    {
        return why.empty() ? applied(code) : refused(why);
    }
};

} // namespace updraft::agent
