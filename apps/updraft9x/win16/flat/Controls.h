// +--------------------------------------------------------------------------------------------------+
// | File:        Controls.h                                                                          |
// | Description: The class Controls                                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
// The controls that came with Windows 95, put together from those that 3.1 has: the list with columns is its list box
// below a row of labels, or of buttons where a click sorts, and the bar is a black rectangle in a frame.
#pragma once
#include "Arg.h"
#include "Export.h"
#include "Exports.h"
#include "Function.h"
#include "Near.h"
#include "Registers.h"

#include <windows.h>

namespace updraft::win16
{

class Controls
{
public:
    static void setUp();
    // What reaches a dialog from one of them; true: nobody else has to hear it.
    static bool heard(UINT message, std::uint32_t w, std::uint32_t l, std::uint32_t* answer);

    // A list has its labels above it, which its place includes and which show and hide with it.
    static bool place(HWND window, RECT* to);
    static bool put(HWND window, int x, int y, int width, int height);
    static void shown(HWND window, bool is);
    static bool style(HWND window, LONG* to);
    static bool setStyle(HWND window, LONG style);
};

} // namespace updraft::win16
