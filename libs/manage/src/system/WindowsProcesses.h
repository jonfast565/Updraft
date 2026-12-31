// +--------------------------------------------------------------------------------------------------+
// | File:        WindowsProcesses.h                                                                  |
// | Description: Windows: the tool help snapshot, and handles.                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ProcessSource.h"

#include <string>
#include <vector>

namespace updraft::manage
{

// Windows: the tool help snapshot, and handles.
class WindowsProcesses : public ProcessSource
{
public:
    std::vector<Process> list() const override;
    std::string end(std::uint64_t pid, std::uint64_t started, bool force) const override;
    std::string ask(const Process& p) const override;
};

} // namespace updraft::manage
