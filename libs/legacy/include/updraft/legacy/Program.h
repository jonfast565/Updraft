// +--------------------------------------------------------------------------------------------------+
// | File:        Program.h                                                                           |
// | Description: A program that runs here for the person at the screen, or a service that people     |
// |              here may restart.                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"

#include <cstdint>
#include <string>

namespace updraft::legacy
{

// A program that runs here for the person at the screen, or a service that people here may restart.
struct UPDRAFT_LEGACY_EXPORT Program
{
    std::string id; // what the system knows it by; checked again before it is ended, as numbers are used again
    // the title of its window, or how a service is
    std::string name;
    std::string window;
    std::int64_t bytes = -1; // of memory; -1 = not known
    bool service = false;
    bool asks = true;   // it can be asked to close
    bool force = false; // the system can end it without asking, and lives on
    std::string fixed;  // why it can't be ended from here; "" = it can
    bool operator==(const Program&) const = default;
};

} // namespace updraft::legacy
