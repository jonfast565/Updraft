// +--------------------------------------------------------------------------------------------------+
// | File:        FolderChoice.h                                                                      |
// | Description: Windows' own question for a folder.                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>
#include <windows.h>

namespace updraft::plain_setup
{

// Windows' own question for a folder.
class FolderChoice
{
public:
    static std::string ask(HWND window, const std::string& text); // "" = none
};

} // namespace updraft::plain_setup
