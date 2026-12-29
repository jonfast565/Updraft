// +--------------------------------------------------------------------------------------------------+
// | File:        Now.h                                                                               |
// | Description: The class Now                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Said.h"

#include <windows.h>
#include <cstring>
#include <ddeml.h>
#include <cstdint>

namespace updraft::win16
{

struct Now
{
    HWND window;
    Said big;
    std::uint16_t message;
    std::uint16_t w;
    std::uint32_t l;
    Now* outer;
};

} // namespace updraft::win16

using namespace updraft::win16;
