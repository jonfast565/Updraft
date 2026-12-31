// +--------------------------------------------------------------------------------------------------+
// | File:        WindowsPrograms.h                                                                   |
// | Description: Windows: EnumProcesses.                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ProgramList.h"

#include <string>

namespace updraft::agent
{

// Windows: EnumProcesses.
class WindowsPrograms : public ProgramList
{
public:
    Programs programs() const override;
    std::string comparable(std::string path) const override;
};

} // namespace updraft::agent
