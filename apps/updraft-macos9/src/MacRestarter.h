// +--------------------------------------------------------------------------------------------------+
// | File:        MacRestarter.h                                                                      |
// | Description: The Finder restarts the Mac, as its Special menu does: it asks every application to |
// |              quit first.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Restarter.h"

#include <Files.h>

namespace updraft::macos9
{

// The Finder restarts the Mac, as its Special menu does: it asks every application to quit first. System 6, and a Mac
// whose Finder doesn't run, goes down without that.
class MacRestarter : public legacy::Restarter
{
public:
    std::string restart() override;

private:
    static bool askFinder();
};

} // namespace updraft::macos9
