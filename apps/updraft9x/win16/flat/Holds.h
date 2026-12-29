// +--------------------------------------------------------------------------------------------------+
// | File:        Holds.h                                                                             |
// | Description: The enum Holds                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <windows.h>
#include <cstring>
#include <ddeml.h>

namespace updraft::win16
{

enum class Holds
{
    Number,
    Text,
    Rect,
    Numbers
};

} // namespace updraft::win16

using namespace updraft::win16;
