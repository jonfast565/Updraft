// +--------------------------------------------------------------------------------------------------+
// | File:        Arch.h                                                                              |
// | Description: The processor architectures that are told apart.                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Export.h"

namespace updraft::base
{

enum class Arch
{
    X64,
    Arm64,
    X86,
    Unknown
};

} // namespace updraft::base
