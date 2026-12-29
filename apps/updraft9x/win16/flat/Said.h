// +--------------------------------------------------------------------------------------------------+
// | File:        Said.h                                                                              |
// | Description: A message as each side says it.                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <windows.h>
#include <cstring>
#include <ddeml.h>

namespace updraft::win16
{

// A message as each side says it.
struct Said
{
    UINT message;
    WPARAM w;
    LPARAM l;
};

} // namespace updraft::win16

using namespace updraft::win16;
