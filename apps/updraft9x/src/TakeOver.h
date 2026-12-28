// +--------------------------------------------------------------------------------------------------+
// | File:        TakeOver.h                                                                          |
// | Description: The new client's side of replacing the old one on Windows 95 to Me, where neither   |
// |              that client nor the window can be replaced while they run.                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "OpenWindow.h"

#include <string>
#include <windows.h>

namespace updraft::win9x
{

// The new client's side of replacing the old one on Windows 95 to Me, where neither that client nor the window can be
// replaced while they run. The new one runs from the folder "next" in the old one's folder.
class TakeOver
{
public:
    static std::string folder(); // the old client's; "" when this program is not in such a place

    using Window = OpenWindow;
};

} // namespace updraft::win9x
