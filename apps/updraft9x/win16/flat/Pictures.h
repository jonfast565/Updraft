// +--------------------------------------------------------------------------------------------------+
// | File:        Pictures.h                                                                          |
// | Description: The class Pictures                                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <windows.h>
#include <cstdlib>
#include <cstring>

namespace updraft::win16
{

struct Pictures
{
    int side;
    int count;
    HBITMAP all[96];
};

} // namespace updraft::win16

using namespace updraft::win16;
