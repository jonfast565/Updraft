// +--------------------------------------------------------------------------------------------------+
// | File:        FontStyle.h                                                                         |
// | Description: On a classic Mac, the Appearance Manager's record of a control's font, size, style  |
// |              and colours.                                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <Dialogs.h>
#include <Events.h>
#include <Windows.h>

namespace updraft::macos9::platinum
{

struct FontStyle
{
    short flags;
    short font;
    short size;
    short style;
    short mode;
    short just;
    RGBColor fore;
    RGBColor back;
};

} // namespace updraft::macos9::platinum
