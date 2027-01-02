// +--------------------------------------------------------------------------------------------------+
// | File:        NtService.h                                                                         |
// | Description: updraftnt.exe as a Windows service: a check at the start, every hour and when the   |
// |              fleet has something, as SYSTEM and whoever is signed in.                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Services.h"

#include <functional>
#include <string>
#include <windows.h>

namespace updraft::win9x
{

// updraftnt.exe as a Windows service: a check at the start, every hour and when the fleet has something, as SYSTEM and
// whoever is signed in. What asks questions is never started by it. `updraftnt.exe service-install` sets it up,
// `service-remove` takes it away.
class NtService
{
public:
    using Pause = std::function<bool(DWORD)>; // so many milliseconds; false: it has to end
    using Work = void (*)(const Pause& pause);
    static bool there();
    static std::string install(); // "" or why not
    static std::string remove();  // it has ended by then
    static bool installed();
    static std::string stop();           // and waits for the end; "" also when there is none
    static std::string start();          // "" also when it runs
    static std::string restart();        // for the new version of the program that serves
    static std::string serve(Work work); // returns when Windows stops the service

private:
    static void keepRunning(SC_HANDLE service);
    static std::string failure(const char* what);
    static bool ends(const Services& services, SC_HANDLE service);

    static FILETIME stamp(); // of this program's file
    static void WINAPI main(DWORD count, char** words);
    static void WINAPI control(DWORD what);
    static void report(DWORD state);
    static void goOnAsNew(); // the file was replaced: the new version serves from here on
    static inline Work s_work = nullptr;
    static inline HANDLE s_stop = nullptr;
    static inline SERVICE_STATUS_HANDLE s_status = nullptr;
};

} // namespace updraft::win9x
