// +--------------------------------------------------------------------------------------------------+
// | File:        Push.h                                                                              |
// | Description: One signed command of the set.                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/results/Export.h"

#include <string>

namespace updraft::results
{

// One signed command of the set.
struct UPDRAFT_RESULTS_EXPORT Push
{
    std::string id;
    std::string action;
    std::string subject;
    std::string version;
    std::string sent;
    std::string expires;
    bool expired = false;
    bool known = true;         // false: the server does not have it (any more)
    bool removed = false;      // it had it, and removed it with its results (retention)
    std::string title() const; // "Script", "Install acme 2.1.0"

private:
    static std::string wordFor(const std::string& action); // "Install"; the action itself when it has none here
};

} // namespace updraft::results
