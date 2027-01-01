// +--------------------------------------------------------------------------------------------------+
// | File:        JobControl.h                                                                        |
// | Description: Stop, pause or resume work an earlier signed command started on the agent (a        |
// |              script, a fetch, an install, a packages command waiting its turn).                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Export.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::fleet
{

// Stop, pause or resume work an earlier signed command started on the agent (a script, a fetch, an install, a
// packages command waiting its turn). It names that command by id; the agent decides what the work allows.
struct UPDRAFT_FLEET_EXPORT JobControl
{
    enum class Op
    {
        Stop,
        Pause,
        Resume
    };
    Op op = Op::Stop;
    std::string command;         // the id of the command whose work it controls, or...
    std::uint64_t operation = 0; // ...the number of a file operation in the machine's queue, whoever asked for it

    std::string describe() const; // "stop <id>", "stop file operation 7"

    static std::string opName(Op op);
    static std::optional<Op> opFromName(std::string_view name);
};

} // namespace updraft::fleet
