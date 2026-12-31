// +--------------------------------------------------------------------------------------------------+
// | File:        LinuxProcesses.h                                                                    |
// | Description: Linux: /proc.                                                                       |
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

// Linux: /proc.
class LinuxProcesses : public PosixProcesses
{
public:
    std::vector<Process> list() const override;

protected:
    std::optional<Process> one(std::uint64_t pid) const override;
    std::string tell(const Process& p, bool force) const override;
};

} // namespace updraft::manage
