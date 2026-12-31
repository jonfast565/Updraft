// +--------------------------------------------------------------------------------------------------+
// | File:        HaikuProcesses.h                                                                    |
// | Description: Haiku: its list is not read yet, so nothing is offered.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PosixProcesses.h"

#include <optional>
#include <string>
#include <vector>

namespace updraft::manage
{

// Haiku: its list is not read yet, so nothing is offered.
class HaikuProcesses : public PosixProcesses
{
public:
    std::vector<Process> list() const override { return {}; }

    bool forPerson() const override { return true; } // its one user

protected:
    std::optional<Process> one(std::uint64_t) const override { return std::nullopt; }

    std::string tell(const Process&, bool) const override { return "unsupported"; }
};

} // namespace updraft::manage
