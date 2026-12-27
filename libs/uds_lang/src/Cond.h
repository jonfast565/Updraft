// +--------------------------------------------------------------------------------------------------+
// | File:        Cond.h                                                                              |
// | Description: A compiled condition of a script, with its value when that is already known at      |
// |              compile time.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"

#include <cstdlib>

namespace updraft::uds
{

struct Cond
{
    base::Json json;
    std::optional<bool> constant;
};

} // namespace updraft::uds
