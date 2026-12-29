// +--------------------------------------------------------------------------------------------------+
// | File:        Kind.h                                                                              |
// | Description: The class Kind                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <windows.h>
#include <cstring>
#include <ddeml.h>

namespace updraft::win16
{

struct Kind
{
    char name[40];
    WNDPROC procedure;
};

} // namespace updraft::win16

using namespace updraft::win16;
