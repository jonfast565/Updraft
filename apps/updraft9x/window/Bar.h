// +--------------------------------------------------------------------------------------------------+
// | File:        Bar.h                                                                               |
// | Description: A bar for how far something is, drawn by the program: Windows 3.1 has none, and     |
// |              Windows 95's looks foreign there.                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <windows.h>

namespace updraft::win9x
{

// A bar for how far something is, drawn by the program: Windows 3.1 has none, and Windows 95's looks foreign there.
class Bar
{
public:
    static void paint(const DRAWITEMSTRUCT& field, int percent); // -1 = not known: an empty one

private:
    static void flat(HDC on, RECT where, int percent);
    static void sunken(HDC on, RECT where, int percent);
};

} // namespace updraft::win9x
