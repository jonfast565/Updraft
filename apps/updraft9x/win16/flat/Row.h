// +--------------------------------------------------------------------------------------------------+
// | File:        Row.h                                                                               |
// | Description: The class Row                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdlib>
#include <cstring>

namespace updraft::win16
{

struct Row
{
    static constexpr int kColumns = 8;

    char* cell[kColumns];
    int picture;
};

} // namespace updraft::win16

using namespace updraft::win16;
