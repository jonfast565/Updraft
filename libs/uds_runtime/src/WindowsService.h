// +--------------------------------------------------------------------------------------------------+
// | File:        WindowsService.h                                                                    |
// | Description: A Windows service through the Service Control Manager.                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Fs.h"

#include <cmath>
#include <filesystem>
#include <optional>
#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace updraft::uds
{

// A Windows service through the Service Control Manager. Stopping waits until its process has let go of its files.
class WindowsService
{
public:
#ifdef _WIN32
    // Its command line; nullopt when there is no such service (or it cannot be asked).
    static std::optional<std::string> commandLine(const std::string& name)
    {
        const Handle scm(OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT));
        const std::wstring wide(name.begin(), name.end());
        const Handle handle(scm.h ? OpenServiceW(scm.h, wide.c_str(), SERVICE_QUERY_CONFIG) : nullptr);

        if (!handle.h)
        {
            return std::nullopt;
        }

        alignas(QUERY_SERVICE_CONFIGW) BYTE buf[8192]; // the most the system returns

        DWORD size = 0;
        auto* c = reinterpret_cast<QUERY_SERVICE_CONFIGW*>(buf);

        if (!QueryServiceConfigW(handle.h, c, sizeof buf, &size))
        {
            return std::nullopt;
        }

        return base::Fs::utf8(std::filesystem::path(c->lpBinaryPathName));
    }

    static bool running(const std::string& name)
    {
        const Handle scm(OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT));
        const std::wstring wide(name.begin(), name.end());
        const Handle handle(scm.h ? OpenServiceW(scm.h, wide.c_str(), SERVICE_QUERY_STATUS) : nullptr);
        SERVICE_STATUS st{};

        return handle.h && QueryServiceStatus(handle.h, &st) && st.dwCurrentState != SERVICE_STOPPED;
    }

    // An absent or stopped one is fine.
    static bool stop(const std::string& name, std::string* err)
    {
        const Handle scm(OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT));

        if (!scm.h)
        {
            return fail(err, "opening the Service Control Manager");
        }

        const std::wstring wide(name.begin(), name.end());
        const Handle handle(OpenServiceW(scm.h, wide.c_str(), SERVICE_STOP | SERVICE_QUERY_STATUS));

        if (!handle.h)
        {
            return GetLastError() == ERROR_SERVICE_DOES_NOT_EXIST || fail(err, "opening the service");
        }

        stopAndWait(handle.h);
        return true;
    }

    // Stops and deletes it; an absent one is fine.
    static bool remove(const std::string& name, std::string* err)
    {
        const Handle scm(OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT));

        if (!scm.h)
        {
            return fail(err, "opening the Service Control Manager");
        }

        const std::wstring wide(name.begin(), name.end()); // Svc::validName allows ASCII only
        const Handle handle(OpenServiceW(scm.h, wide.c_str(), SERVICE_STOP | SERVICE_QUERY_STATUS | DELETE));

        if (!handle.h)
        {
            return GetLastError() == ERROR_SERVICE_DOES_NOT_EXIST || fail(err, "opening the service");
        }

        stopAndWait(handle.h);
        return DeleteService(handle.h) || GetLastError() == ERROR_SERVICE_MARKED_FOR_DELETE ||
               fail(err, "deleting the service");
    }

private:
    struct Handle
    {
        explicit Handle(SC_HANDLE handle)
            : h(handle)
        {}

        ~Handle()
        {
            if (h)
            {
                CloseServiceHandle(h);
            }
        }

        Handle(const Handle&) = delete;
        Handle& operator=(const Handle&) = delete;
        SC_HANDLE h;
    };

    static void stopAndWait(SC_HANDLE service)
    {
        SERVICE_STATUS_PROCESS st{};
        DWORD size = 0;

        const auto query = [&]
        {
            return QueryServiceStatusEx(service, SC_STATUS_PROCESS_INFO, reinterpret_cast<LPBYTE>(&st), sizeof st,
                                        &size);
        };

        if (!query() || st.dwCurrentState == SERVICE_STOPPED)
        {
            return;
        }

        const HANDLE process = st.dwProcessId ? OpenProcess(SYNCHRONIZE, FALSE, st.dwProcessId) : nullptr;
        SERVICE_STATUS ignored{};

        ControlService(service, SERVICE_CONTROL_STOP, &ignored);

        for (int i = 0; i < 60 && query() && st.dwCurrentState != SERVICE_STOPPED; ++i)
        {
            Sleep(500);
        }

        if (!process)
        {
            return;
        }

        WaitForSingleObject(process, 10000); // "stopped" is reported a moment before the process ends
        CloseHandle(process);
    }

    static bool fail(std::string* err, const char* what)
    {
        if (err)
        {
            *err = std::string(what) + " failed (Windows error " + std::to_string(GetLastError()) + ")";
        }

        return false;
    }
#else
    static std::optional<std::string> commandLine(const std::string&) { return std::nullopt; }

    static bool running(const std::string&) { return false; }

    static bool stop(const std::string&, std::string* err) { return remove({}, err); }

    static bool remove(const std::string&, std::string* err)
    {
        if (err)
        {
            *err = "not a Windows system";
        }

        return false;
    }
#endif
};

} // namespace updraft::uds
