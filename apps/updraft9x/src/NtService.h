#pragma once
#include <string>
#include <windows.h>

namespace updraft::win9x {

// updraftnt.exe as a Windows service: a check at the start and then every hour, as SYSTEM and whoever is signed in. What asks
// questions is never started by it. `updraftnt.exe service-install` sets it up, `service-remove` takes it away.
class NtService {
public:
    using Work = void (*)();
    static bool there();
    static std::string install();    // "" or why not
    static std::string remove();
    static std::string serve(Work work);   // returns when Windows stops the service

private:
    static void WINAPI main(DWORD count, char **words);
    static void WINAPI control(DWORD what);
    static void report(DWORD state);
    static inline Work s_work = nullptr;
    static inline HANDLE s_stop = nullptr;
    static inline SERVICE_STATUS_HANDLE s_status = nullptr;
};

} // namespace updraft::win9x
