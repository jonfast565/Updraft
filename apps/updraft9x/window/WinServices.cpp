#include "WinServices.h"

#include "SystemDll.h"

#include <winsvc.h>

#include <algorithm>

namespace updraft::win9x
{

namespace
{

struct Calls
{
    static const Calls* get()
    {
        static Calls c;
        static const bool there = c.load();
        return there ? &c : nullptr;
    }

    decltype(::OpenSCManagerA)* manager = nullptr;
    decltype(::OpenServiceA)* open = nullptr;
    decltype(::QueryServiceStatus)* ask = nullptr;
    decltype(::ControlService)* tell = nullptr;
    decltype(::StartServiceA)* start = nullptr;
    decltype(::CloseServiceHandle)* close = nullptr;
    decltype(::EnumServicesStatusA)* list = nullptr;

private:
    bool load()
    {
        const auto find = [](auto*& f, const char* name)
        {
            return SystemDll::find(f, "advapi32.dll", name);
        };

        return find(manager, "OpenSCManagerA") && find(open, "OpenServiceA") && find(ask, "QueryServiceStatus") &&
               find(tell, "ControlService") && find(start, "StartServiceA") && find(close, "CloseServiceHandle") &&
               find(list, "EnumServicesStatusA");
    }
};

class Service
{
public:
    Service(const std::string& name, DWORD rights)
        : m_c(Calls::get())
    {
        m_manager = m_c ? m_c->manager(nullptr, nullptr, SC_MANAGER_CONNECT) : nullptr;
        m_service = m_manager ? m_c->open(m_manager, name.c_str(), rights) : nullptr;
        m_error = m_service ? 0 : GetLastError();
    }

    ~Service()
    {
        if (m_service)
        {
            m_c->close(m_service);
        }

        if (m_manager)
        {
            m_c->close(m_manager);
        }
    }

    Service(const Service&) = delete;
    Service& operator=(const Service&) = delete;

    explicit operator bool() const { return m_service != nullptr; }

    DWORD error() const { return m_error; }

    DWORD state() const
    {
        SERVICE_STATUS s = {};
        return m_c->ask(m_service, &s) ? s.dwCurrentState : 0;
    }

    bool stop()
    {
        SERVICE_STATUS s = {};
        if (m_c->tell(m_service, SERVICE_CONTROL_STOP, &s))
        {
            return true;
        }

        m_error = GetLastError();
        return m_error == ERROR_SERVICE_NOT_ACTIVE;
    }

    bool start() const { return m_c->start(m_service, 0, nullptr); }

    bool comesTo(DWORD wanted) const
    {
        constexpr int kPatience = 100; // tenths of a second
        for (int i = 0; i < kPatience; ++i, Sleep(100))
        {
            if (state() == wanted)
            {
                return true;
            }
        }

        return false;
    }

private:
    const Calls* m_c;
    SC_HANDLE m_manager = nullptr, m_service = nullptr;
    DWORD m_error = 0;
};

std::string reason(DWORD error)
{
    if (error == ERROR_ACCESS_DENIED)
    {
        return "Only an administrator can restart it here.";
    }

    if (error == ERROR_SERVICE_DOES_NOT_EXIST)
    {
        return "There is no such service here.";
    }

    if (error == ERROR_DEPENDENT_SERVICES_RUNNING)
    {
        return "Other services need it, so an administrator has to do it.";
    }

    return "Windows did not allow it.";
}

} // namespace

std::vector<std::string> WinServices::names()
{
    constexpr DWORD kPart = 32 * 1024; // NT 3.x and XP take no more than 64 KB at once
    std::vector<std::string> out;
    const Calls* c = Calls::get();
    const SC_HANDLE manager =
        c ? c->manager(nullptr, nullptr, SC_MANAGER_CONNECT | SC_MANAGER_ENUMERATE_SERVICE) : nullptr;

    std::vector<ENUM_SERVICE_STATUSA> part(kPart / sizeof(ENUM_SERVICE_STATUSA));
    DWORD needed = 0, count = 0, next = 0;
    for (bool more = manager != nullptr; more;)
    {
        const bool all = c->list(manager, SERVICE_WIN32, SERVICE_STATE_ALL, part.data(), kPart, &needed, &count, &next);
        more = !all && GetLastError() == ERROR_MORE_DATA && count > 0;

        for (DWORD i = 0; (all || more) && i < count; ++i)
        {
            out.emplace_back(part[i].lpServiceName);
        }
    }

    if (manager)
    {
        c->close(manager);
    }

    std::sort(out.begin(), out.end());
    return out;
}

legacy::Program WinServices::about(const std::string& name)
{
    legacy::Program p;
    p.id = "service " + name;
    p.name = name;
    p.service = true;
    const Service s(name, SERVICE_QUERY_STATUS);

    if (!s)
    {
        return p.window = "Service", p.fixed = reason(s.error()), p;
    }

    const DWORD state = s.state();
    p.window = state == SERVICE_RUNNING   ? "Service, runs"
               : state == SERVICE_STOPPED ? "Service, stopped"
                                          : "Service, busy";
    return p;
}

std::string WinServices::restart(const std::string& name)
{
    Service s(name, SERVICE_QUERY_STATUS | SERVICE_START | SERVICE_STOP);

    if (!s || !s.stop())
    {
        return reason(s.error());
    }

    if (!s.comesTo(SERVICE_STOPPED))
    {
        return "It did not stop in time.";
    }

    return s.start() && s.comesTo(SERVICE_RUNNING) ? "" : "It stopped, but did not start again. Tell an administrator.";
}

} // namespace updraft::win9x
