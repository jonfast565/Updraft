// +--------------------------------------------------------------------------------------------------+
// | File:        Uninstaller.h                                                                       |
// | Description: UNINST.EXE is this program without packages.                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>
#include <windows.h>

namespace updraft::win9x
{

// UNINST.EXE is this program without packages. It can't delete itself, so it goes on as a copy in the folder for
// temporary files.
class Uninstaller
{
public:
    static bool isIt();                                     // by its name
    static std::string folderFrom(const std::string& line); // what the copy was told; "" = this isn't the copy
    static bool goOnAsCopy();
    static void waitFor(const std::string& folder); // until the first one has ended
    static void removeCopy();                       // with the next start of Windows

private:
    static std::string self();
    static constexpr const char* kFrom = "/from ";
};

} // namespace updraft::win9x
