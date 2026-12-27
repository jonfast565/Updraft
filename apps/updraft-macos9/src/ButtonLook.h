// +--------------------------------------------------------------------------------------------------+
// | File:        ButtonLook.h                                                                        |
// | Description: On a classic Mac, the Appearance Manager's record of a themed button's state, value |
// |              and adornment.                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <Dialogs.h>
#include <Events.h>
#include <Windows.h>

namespace updraft::macos9::platinum
{

struct ButtonLook
{
    unsigned long state;
    unsigned short value;
    unsigned short adornment;
};

} // namespace updraft::macos9::platinum
