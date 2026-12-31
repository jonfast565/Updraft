// +--------------------------------------------------------------------------------------------------+
// | File:        InPlaceChange.h                                                                     |
// | Description: A system that lets a program's file be replaced while it runs: Windows NT, Mac OS   |
// |              and RISC OS.                                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "OwnChange.h"

#include <string>

namespace updraft::legacy
{

// A system that lets a program's file be replaced while it runs: Windows NT, Mac OS and RISC OS.
class InPlaceChange final : public OwnChange
{
public:
    using OwnChange::OwnChange;

    bool inPlace() const override { return true; }
};

} // namespace updraft::legacy
