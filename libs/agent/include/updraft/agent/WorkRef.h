// +--------------------------------------------------------------------------------------------------+
// | File:        WorkRef.h                                                                           |
// | Description: Which piece of work is meant: what a signed command started, or an install job that |
// |              the tray app names by its number.                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>

namespace updraft::agent
{

// Which piece of work is meant: what a signed command started, or an install job that the tray app names by its number.
struct WorkRef
{
    std::string command;
    int job = 0; // when there is no command

    std::string key() const { return job ? "job:" + std::to_string(job) : command; }
};

} // namespace updraft::agent
