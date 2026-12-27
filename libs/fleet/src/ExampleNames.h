// +--------------------------------------------------------------------------------------------------+
// | File:        ExampleNames.h                                                                      |
// | Description: Adapts the file names and command lines of example boot profiles to the processor   |
// |              architecture.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet/BootProfile.h"

namespace updraft::fleet
{

class ExampleNames
{
public:
    static std::string forArch(const std::string& text, bool arm, bool fileName);
    static base::Json windowsProfile(bool arm, BootProfile::Hypervisor hv);
};

} // namespace updraft::fleet
