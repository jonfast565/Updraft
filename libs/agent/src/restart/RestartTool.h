// +--------------------------------------------------------------------------------------------------+
// | File:        RestartTool.h                                                                       |
// | Description: A system's own tool for restarting the machine, and whether it waits for that.      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

#include <string>
#include <vector>

namespace updraft::agent
{

// A system's own tool for restarting the machine, and whether it waits for that. RestartTool::here() is the one place
// that chooses.
class RestartTool
{
public:
    RestartTool() = default;
    RestartTool(const RestartTool&) = delete;
    RestartTool& operator=(const RestartTool&) = delete;
    virtual ~RestartTool() = default;

    static const RestartTool& here();

    virtual std::vector<std::string> command() const = 0; // the absolute program and its arguments; empty: none found

    virtual bool wanted() const { return false; } // the system says that an update waits for it
};

} // namespace updraft::agent
