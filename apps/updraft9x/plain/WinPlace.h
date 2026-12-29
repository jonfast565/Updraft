// +--------------------------------------------------------------------------------------------------+
// | File:        WinPlace.h                                                                          |
// | Description: What kind of Windows this is, and where its applications go.                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/plain_setup/SetupList.h"

#include <string>
#include <windows.h>

namespace updraft::plain_setup
{

// What kind of Windows this is, and where its applications go.
class WinPlace
{
public:
    static std::string refusal(const std::string& system); // "" or why a program for that system can't run here
    static bool is64(const std::string& system);
    static bool isAdministrator();
    static std::string folder(const SetupList& list); // the one it goes to if nobody chooses another
    static REGSAM view(const SetupList& list);        // the part of the registry for its kind of program

private:
    static WORD processor(); // the computer's own: an IMAGE_FILE_MACHINE_ number
};

} // namespace updraft::plain_setup
