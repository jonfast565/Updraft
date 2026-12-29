// +--------------------------------------------------------------------------------------------------+
// | File:        ControlParts.h                                                                      |
// | Description: What the stand-ins for Windows 95's controls share: 3.1's own procedures, and the   |
// |              lists there are.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Arg.h"
#include "Export.h"
#include "List.h"
#include "Near.h"

#include <windows.h>
#include <cstdlib>
#include <cstring>

namespace updraft::win16
{

// What the stand-ins for Windows 95's controls share: 3.1's own procedures, and the lists there are.
class ControlParts
{
public:
    static constexpr int kLists = 6;
    static constexpr const char* kList = "SysListView32";
    static inline std::uint32_t s_listBox = 0; // the procedure of 3.1's own class

    static HINSTANCE self() { return HINSTANCE(std::uint32_t(Near::boot().instance)); }

    static inline List s_lists[kLists];

    static LRESULT original(std::uint32_t procedure, HWND window, UINT message, WPARAM w, LPARAM l)
    {
        return LRESULT(U16("CALLWINDOWPROC")(L(procedure), W(window), W(message), W(w), L(std::uint32_t(l))));
    }
};

} // namespace updraft::win16
