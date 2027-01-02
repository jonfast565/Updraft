// +--------------------------------------------------------------------------------------------------+
// | File:        NtSystem.h                                                                          |
// | Description: For old Windows, tells which version runs and answers what differs between them,    |
// |              down to file rights.                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "NtFeatures.h"

#include <string>
#include <windows.h>

namespace updraft::win9x
{

class NtSystem
{
public:
    static int version();  // 0 = Windows 3.1 to Me, else 3 or 4 (NT), 5 (2000, XP), 6 (Vista to 8.1)
    static bool on64Bit(); // this 32-bit program runs on a 64-bit Windows
    static bool shell95(); // the desktop of Windows 95, with shortcuts; Windows and NT 3.x have the Program Manager
    static bool win31();   // Windows 3.1: a 16-bit program runs this one there (win16/)
    static const char* client(); // the client's file name
    static const char* window(); // the program with the window, and the one that uninstalls
    static const char* remover();
    static const char* keeper();                           // opens the window again, not on NT
    static std::string systemVersion();                    // "4.0.950"
    static bool ended(HANDLE process, DWORD patience);     // waits so many milliseconds for it
    static void yield();                                   // Windows 3.1 runs other programs only when this one lets it
    static std::string shortPath(const std::string& path); // the 8.3 path of something that exists; "" = none
    static std::string wrongProgram();               // "" = this is the client for this Windows, else which one is
    static std::string systemFile(const char* name); // in the system folder; "" = not there
    static const char* lockName(); // one client at a time on the computer, not only in one person's session
    // Files have owners there, and an administrator runs what the settings say: "" when nobody else can change this
    // file or folder, else why not. Also "" for anyone but an administrator, and on a disk without permissions.
    enum class Change
    {
        Any,
        Swap
    }; // Swap: only putting something else in its place counts, not new files in it
    static std::string distrust(const std::string& path, Change what = Change::Any);
    // A new file that only administrators, the system and this person can read, for the key of this computer;
    // INVALID_HANDLE_VALUE where that is not possible.
    static HANDLE createPrivate(const std::string& path);

    static bool administrator();
    static std::string userOf(HANDLE process); // the SID of whoever it runs for, as bytes; "" = not known

private:
    static std::string thisUser();

    static bool trusted(void* sid);
};

} // namespace updraft::win9x
