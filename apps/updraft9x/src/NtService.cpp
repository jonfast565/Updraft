#include "NtService.h"

#include "NtFeatures.h"
#include "NtSystem.h"
#include "SystemDll.h"

namespace updraft::win9x
{

namespace
{

constexpr char kName[] = "Updraft", kTitle[] = "Updraft updates";
constexpr DWORD kHour = 60 * 60 * 1000;

struct Services
{
    static const Services* get()
    {
        static Services s;
        static const bool there = UPDRAFT_NT_SERVICE && NtSystem::version() > 0 && s.load();
        return there ? &s : nullptr;
    }

    decltype(::OpenSCManagerA)* manager = nullptr;
    decltype(::CreateServiceA)* create = nullptr;
    decltype(::OpenServiceA)* open = nullptr;
    decltype(::StartServiceA)* start = nullptr;
    decltype(::ControlService)* tell = nullptr;
    decltype(::DeleteService)* erase = nullptr;
    decltype(::CloseServiceHandle)* close = nullptr;
    decltype(::StartServiceCtrlDispatcherA)* serve = nullptr;
    decltype(::RegisterServiceCtrlHandlerA)* listen = nullptr;
    decltype(::SetServiceStatus)* report = nullptr;

private:
    bool load()
    {
        const auto find = [](auto*& f, const char* name)
        {
            return SystemDll::find(f, "advapi32.dll", name);
        };

        return find(manager, "OpenSCManagerA") && find(create, "CreateServiceA") && find(open, "OpenServiceA") &&
               find(start, "StartServiceA") && find(tell, "ControlService") && find(erase, "DeleteService") &&
               find(close, "CloseServiceHandle") && find(serve, "StartServiceCtrlDispatcherA") &&
               find(listen, "RegisterServiceCtrlHandlerA") && find(report, "SetServiceStatus");
    }
};

class Handle
{
public:
    Handle(const Services& s, SC_HANDLE h)
        : m_s(s),
          m_h(h)
    {}

    ~Handle()
    {
        if (m_h)
        {
            m_s.close(m_h);
        }
    }

    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;

    operator SC_HANDLE() const { return m_h; }

private:
    const Services& m_s;
    SC_HANDLE m_h;
};

std::string failure(const char* what)
{
    const DWORD e = GetLastError();

    if (e == ERROR_ACCESS_DENIED)
    {
        return "Only an administrator can do that";
    }

    if (e == ERROR_SERVICE_EXISTS)
    {
        return "The service is there already";
    }

    if (e == ERROR_SERVICE_DOES_NOT_EXIST)
    {
        return "There is no such service";
    }

    return std::string(what) + " (Windows error " + std::to_string(e) + ")";
}

} // namespace

bool NtService::there()
{
    return Services::get() != nullptr;
}

std::string NtService::install()
{
    const Services* s = Services::get();

    if (!s)
    {
        return "This Windows has no services";
    }

    char path[MAX_PATH] = {};
    GetModuleFileNameA(nullptr, path, sizeof path - 1);
    const std::string line = "\"" + std::string(path) + "\" service";
    const Handle manager(*s, s->manager(nullptr, nullptr, SC_MANAGER_CREATE_SERVICE));

    if (!manager)
    {
        return failure("Cannot reach Windows' services");
    }

    const Handle service(*s,
                         s->create(manager, kName, kTitle, SERVICE_START, SERVICE_WIN32_OWN_PROCESS, SERVICE_AUTO_START,
                                   SERVICE_ERROR_NORMAL, line.c_str(), nullptr, nullptr, nullptr, nullptr, nullptr));

    if (!service)
    {
        return failure("Cannot make the service");
    }

    return s->start(service, 0, nullptr) ? std::string() : failure("The service was made, but did not start");
}

std::string NtService::remove()
{
    const Services* s = Services::get();

    if (!s)
    {
        return "This Windows has no services";
    }

    const Handle manager(*s, s->manager(nullptr, nullptr, SC_MANAGER_CONNECT));

    if (!manager)
    {
        return failure("Cannot reach Windows' services");
    }

    const Handle service(*s, s->open(manager, kName, SERVICE_STOP | DELETE));

    if (!service)
    {
        return failure("Cannot open the service");
    }

    SERVICE_STATUS state = {};
    s->tell(service, SERVICE_CONTROL_STOP, &state); // it may not be running
    return s->erase(service) ? std::string() : failure("Cannot remove the service");
}

// Started by the service that ends, so it is waited for.
std::string NtService::restart()
{
    const Services* s = Services::get();

    if (!s)
    {
        return "This Windows has no services";
    }

    const Handle manager(*s, s->manager(nullptr, nullptr, SC_MANAGER_CONNECT));

    if (!manager)
    {
        return failure("Cannot reach Windows' services");
    }

    const Handle service(*s, s->open(manager, kName, SERVICE_START));

    if (!service)
    {
        return failure("Cannot open the service");
    }

    for (int i = 0; i < 60; ++i, Sleep(1000))
    {
        if (s->start(service, 0, nullptr))
        {
            return {};
        }

        if (GetLastError() != ERROR_SERVICE_ALREADY_RUNNING)
        {
            break;
        }
    }

    return failure("The service did not start again");
}

FILETIME NtService::stamp()
{
    char path[MAX_PATH] = {};
    GetModuleFileNameA(nullptr, path, sizeof path - 1);
    WIN32_FIND_DATAA found = {};

    const HANDLE h = FindFirstFileA(path, &found);
    if (h != INVALID_HANDLE_VALUE)
    {
        FindClose(h);
    }

    return found.ftLastWriteTime;
}

std::string NtService::serve(Work work)
{
    const Services* s = Services::get();

    if (!s)
    {
        return "This Windows has no services";
    }

    s_work = work;

    char name[] = "Updraft";
    const SERVICE_TABLE_ENTRYA table[] =
    {
        {
            name,
            &NtService::main
        },
        {
            nullptr,
            nullptr
        }
    };

    return s->serve(table) ? std::string() : "Windows starts this by itself: use service-install";
}

void NtService::report(DWORD state)
{
    SERVICE_STATUS s = {};
    s.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
    s.dwCurrentState = state;
    s.dwControlsAccepted = state == SERVICE_RUNNING ? SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN : 0;
    s.dwWaitHint = state == SERVICE_STOP_PENDING ? 60 * 1000 : 0;
    Services::get()->report(s_status, &s);
}

void NtService::goOnAsNew()
{
    char path[MAX_PATH] = {};
    GetModuleFileNameA(nullptr, path, sizeof path - 1);
    std::string line = "\"" + std::string(path) + "\" service-restart";
    STARTUPINFOA how = {};
    how.cb = sizeof how;
    PROCESS_INFORMATION made = {};

    if (!CreateProcessA(path, line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &how, &made))
    {
        return;
    }

    CloseHandle(made.hThread);
    CloseHandle(made.hProcess);
}

// On another thread than the work: it only leaves a note. An installer that runs is not cut off; Windows waits, or ends us, and the
// next start finds the install interrupted.
void WINAPI NtService::control(DWORD what)
{
    if (what != SERVICE_CONTROL_STOP && what != SERVICE_CONTROL_SHUTDOWN)
    {
        return report(SERVICE_RUNNING);
    }

    report(SERVICE_STOP_PENDING);
    SetEvent(s_stop);
}

void WINAPI NtService::main(DWORD, char**)
{
    s_stop = CreateEventA(nullptr, TRUE, FALSE, nullptr);
    s_status = Services::get()->listen(kName, &NtService::control);

    if (!s_status || !s_stop)
    {
        return;
    }

    report(SERVICE_RUNNING);
    const FILETIME mine = stamp();
    const auto replaced = [&mine]
    {
        const FILETIME now = stamp();
        return CompareFileTime(&now, &mine) != 0;
    };

    do
    {
        s_work();
    } while (!replaced() && WaitForSingleObject(s_stop, kHour) == WAIT_TIMEOUT);

    if (replaced())
    {
        goOnAsNew();
    }

    report(SERVICE_STOPPED);
}

} // namespace updraft::win9x
