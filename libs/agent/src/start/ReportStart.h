// +--------------------------------------------------------------------------------------------------+
// | File:        ReportStart.h                                                                       |
// | Description: What the fleet hears of its commands.                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PartContext.h"

#include <memory>

namespace updraft::agent
{

class CommandReports;

// What the fleet hears of its commands.
class ReportStart
{
public:
    static std::unique_ptr<CommandReports> make(const PartContext& c);
};

} // namespace updraft::agent
