// +--------------------------------------------------------------------------------------------------+
// | File:        Backdrop.h                                                                          |
// | Description: The blue behind the wizard, as installers of that time had it.                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <windows.h>

namespace updraft::win9x
{

// The blue behind the wizard, as installers of that time had it. It is an ordinary window: other programs come in front
// of it, and it goes with the wizard, which it owns.
class Backdrop
{
public:
    static HWND open(HINSTANCE program);

private:
    static LRESULT CALLBACK procedure(HWND window, UINT message, WPARAM w, LPARAM l);
    static void paint(HWND window);
    static void bands(HDC on, const RECT& all, const RECT& dirty);
    static int count(HDC on);
    static COLORREF blue(HDC on, int band);
    static HPALETTE palette(HDC on); // null: this screen has none
    static void name(HDC on, const RECT& all);
    static RECT place();
};

} // namespace updraft::win9x
