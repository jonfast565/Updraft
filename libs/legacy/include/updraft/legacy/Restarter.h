// +--------------------------------------------------------------------------------------------------+
// | File:        Restarter.h                                                                         |
// | Description: How this computer is started again, a class for each system.                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>

namespace updraft::legacy
{

// How this computer is started again, a class for each system. Whoever works there was warned before.
class Restarter
{
public:
    Restarter() = default;
    Restarter(const Restarter&) = delete;
    Restarter& operator=(const Restarter&) = delete;
    virtual ~Restarter() = default;

    virtual bool may() const { return true; } // false: this client runs for one user only

    virtual std::string restart() = 0; // "" when it is on its way down, which may take a while; else why not
};

} // namespace updraft::legacy
