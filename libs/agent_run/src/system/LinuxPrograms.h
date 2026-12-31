// +--------------------------------------------------------------------------------------------------+
// | File:        LinuxPrograms.h                                                                     |
// | Description: Linux: /proc.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ProgramList.h"

#include <string>

namespace updraft::agent
{

// Linux: /proc.
class LinuxPrograms : public ProgramList
{
public:
    Programs programs() const override;
};

} // namespace updraft::agent
