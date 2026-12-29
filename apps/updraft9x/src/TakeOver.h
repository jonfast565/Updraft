// +--------------------------------------------------------------------------------------------------+
// | File:        TakeOver.h                                                                          |
// | Description: The new client's side of replacing the old one on Windows 95 to Me, where neither   |
// |              that client nor the window can be replaced while they run.                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "OpenWindow.h"
#include "updraft/legacy/Host.h"

#include <string>
#include <string_view>
#include <windows.h>

namespace updraft::win9x
{

// The new client's side of replacing the old one on Windows 95 to Me, where neither that client nor the window can be
// replaced while they run. The new one runs from the folder "next" in the old one's folder.
class TakeOver
{
public:
    static std::string folder(); // the old client's; "" when this program is not in such a place

    static std::string startable(legacy::Host& host, const std::string& file); // for the new client: what to start
    static void clear(const std::string& folder);                              // what that left there

    using Window = OpenWindow;

private:
    static constexpr const char* kStarter = "updnext.exe";
    static constexpr std::string_view kInside = "\x08UPDRAFT3"; // its length, then the module's name
    static constexpr std::string_view kOther = "\x08UPDNEXT3";
};

} // namespace updraft::win9x
