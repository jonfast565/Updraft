// +--------------------------------------------------------------------------------------------------+
// | File:        MacProcesses.h                                                                      |
// | Description: macOS: sysctl.                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PosixProcesses.h"

#include <optional>
#include <vector>

namespace updraft::manage
{

// macOS: sysctl.
class MacProcesses : public PosixProcesses
{
public:
    std::vector<Process> list() const override;

protected:
    std::optional<Process> one(std::uint64_t pid) const override;
};

} // namespace updraft::manage
