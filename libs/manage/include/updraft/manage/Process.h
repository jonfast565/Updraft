// +--------------------------------------------------------------------------------------------------+
// | File:        Process.h                                                                           |
// | Description: A running process of a machine, identified by number and start time, and why it may |
// |              not be ended.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/manage/Export.h"

#include <cstdint>
#include <string>

namespace updraft::manage
{

struct Process
{
    std::uint64_t pid = 0;
    std::uint64_t parent = 0;
    std::uint64_t started = 0; // when, in the system's own unit: with the number, it is one process and no other
    std::uint64_t cpuMs = 0;   // processor time used so far
    std::uint64_t memory = 0;  // bytes
    // command: with its arguments, which may hold secrets: only ever inside the session
    std::string user;
    std::string name;
    std::string command;
    std::string fixed; // why it is not to be ended: own-process, system-process; "" = it is
};

} // namespace updraft::manage
