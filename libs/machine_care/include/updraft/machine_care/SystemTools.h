// +--------------------------------------------------------------------------------------------------+
// | File:        SystemTools.h                                                                       |
// | Description: How a system's own tools are run.                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Process.h"
#include "updraft/machine_care/Export.h"
#include "updraft/manage/Machine.h"

#include <chrono>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::agent
{

// How a system's own tools are run. Tests give their own, so what a tool says is read the same everywhere and nothing
// is stopped.
struct UPDRAFT_MACHINE_CARE_EXPORT SystemTools
{
    using Line = std::function<void(std::string_view)>;
    std::function<base::Process::Outcome(const std::string& program, const std::vector<std::string>& args)> run;
    // Line by line as it is printed, until the program ends or `stop` says so; `quiet` after each piece of output.
    std::function<base::Process::Outcome(const std::string& program, const std::vector<std::string>& args,
                                         const Line& line, const std::function<void()>& quiet,
                                         const std::function<bool()>& stop)>
        stream;
    std::function<void(std::chrono::milliseconds)> pause;
    std::function<std::vector<manage::Process>()> processes;
    std::function<std::string(std::uint64_t pid, std::uint64_t started, bool force)> end;
    std::uint64_t self = 0; // this process: whatever service it belongs to is the agent's

    static SystemTools real(manage::Machine::Stopped stopped);

    static base::Process::Options toolOptions();
};

} // namespace updraft::agent
