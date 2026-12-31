// +--------------------------------------------------------------------------------------------------+
// | File:        MacPrograms.h                                                                       |
// | Description: macOS: libproc.                                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ProgramList.h"

#include <string>

namespace updraft::agent
{

// macOS: libproc.
class MacPrograms : public ProgramList
{
public:
    Programs programs() const override;
};

} // namespace updraft::agent
