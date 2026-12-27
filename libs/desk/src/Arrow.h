// +--------------------------------------------------------------------------------------------------+
// | File:        Arrow.h                                                                             |
// | Description: The pointer everybody knows, 12 by 19.                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/PointerShape.h"

#include <cstring>

namespace updraft::desk
{

// The pointer everybody knows, 12 by 19.
struct Arrow
{
    static PointerShape shape();
};

} // namespace updraft::desk
