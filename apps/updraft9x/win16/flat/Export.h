// +--------------------------------------------------------------------------------------------------+
// | File:        Export.h                                                                            |
// | Description: The class Export                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../boot.h"
#include "Function.h"

namespace updraft::win16
{

#define NEAR16(MODULE, NAME) ([]() -> const Function& { static const Function f(MODULE, NAME); return f; }())
#define K16(NAME) NEAR16("KERNEL", NAME)
#define U16(NAME) NEAR16("USER", NAME)
#define G16(NAME) NEAR16("GDI", NAME)

struct Export
{
    const char* name;
    const void* at;
};

} // namespace updraft::win16
