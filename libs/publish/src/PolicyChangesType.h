// +--------------------------------------------------------------------------------------------------+
// | File:        PolicyChangesType.h                                                                 |
// | Description: The type a field of a policy change has to be.                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Text.h"

namespace updraft::publish
{

enum class PolicyChangesType
{
    Text,
    Number,
    Flag,
    Object,
    Signed
};

} // namespace updraft::publish
