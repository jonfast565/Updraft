#include "WindowsMachine.h"

#include "EventHandle.h"
#include "Events.h"
#include "ServiceHandle.h"
#include "updraft/manage/Limits.h"
#ifdef _WIN32
#include "updraft/agent/ManagedSystem.h"
#include "updraft/agent/SystemTools.h"
#include "updraft/base/Text.h"
#endif

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winevt.h>
#include <winsvc.h>
#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <utility>
#include <vector>
#endif

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
// Windows: the Service Control Manager and the Event Log (Application and System).
#endif
#endif
namespace updraft::agent
{

#ifdef _WIN32
Found<WindowsMachine::Service> WindowsMachine::services()
{
    const ServiceHandle all(OpenSCManagerW(nullptr, nullptr, SC_MANAGER_ENUMERATE_SERVICE | SC_MANAGER_CONNECT));

    if (!all)
    {
        return { code(GetLastError()), {} };
    }

    std::vector<char> room;
    DWORD needed = 0;
    DWORD count = 0;
    DWORD from = 0;
    EnumServicesStatusExW(all.get(), SC_ENUM_PROCESS_INFO, SERVICE_WIN32, SERVICE_STATE_ALL, nullptr, 0, &needed,
                          &count, &from, nullptr);
    room.resize(needed + 64 * 1024);
    from = 0;

    if (!EnumServicesStatusExW(all.get(), SC_ENUM_PROCESS_INFO, SERVICE_WIN32, SERVICE_STATE_ALL,
                               reinterpret_cast<LPBYTE>(room.data()), DWORD(room.size()), &needed, &count, &from,
                               nullptr))
    {
        return { code(GetLastError()), {} };
    }

    const auto* list = reinterpret_cast<const ENUM_SERVICE_STATUS_PROCESSW*>(room.data());
    Found<Service> out;

    for (DWORD i = 0; i < count; ++i)
    {
        out.items.push_back(
            one(all, list[i].lpServiceName, base::Text::fromWide(list[i].lpDisplayName), list[i].ServiceStatusProcess));
    }

    return out;
}

Found<std::string> WindowsMachine::sources()
{
    const EventHandle all(EvtOpenPublisherEnum(nullptr, 0));

    if (!all)
    {
        return { code(GetLastError()), {} };
    }

    Found<std::string> out;

    std::vector<wchar_t> name(512);
    for (DWORD used = 0; EvtNextPublisherId(all.get(), DWORD(name.size()), name.data(), &used);)
    {
        out.items.push_back(base::Text::fromWide(name.data()));
    }

    std::ranges::sort(out.items);
    return out;
}

std::string WindowsMachine::log(const manage::LogFilter& filter, const Sink& sink)
{
    Events events;
    std::map<std::string, std::uint64_t> newest;

    Past past
    {
        filter.most
    };

    const auto until = std::chrono::steady_clock::now() + kPastTime;
    const EventHandle all(query(filter, std::uint64_t(filter.minutes) * 60 * 1000, true));

    if (!all)
    {
        return code(GetLastError());
    }

    const auto from = [&](EVT_HANDLE h)
    {
        auto e = events.read(h);

        if (!e)
        {
            return true;
        }

        auto& last = newest[e->channel];
        last = std::max(last, e->record);
        sink.reached(e->line.ms);

        if (!filter.matches(e->line))
        {
            return true;
        }

        if (past.lines.size() < past.most)
        {
            past.lines.push_front(manage::Limits::tidy(std::move(e->line)));
        }
        else
        {
            past.cut = true;
        }

        past.early = sink.enough() || std::chrono::steady_clock::now() > until;
        return !past.cut && !past.early && !sink.stopped();
    };

    each(all.get(), from);

    if (sink.stopped())
    {
        return {};
    }

    past.tellTo(sink);

    while (filter.follow && !sink.stopped())
    {
        m_tools.pause(std::chrono::seconds(1));
        const EventHandle fresh(query(filter, 60 * 1000, false));

        if (!fresh)
        {
            return code(GetLastError());
        }

        const auto before = newest;
        const auto passEvent = [&](EVT_HANDLE h)
        {
            auto e = events.read(h);

            if (!e)
            {
                return true;
            }

            if (const auto it = before.find(e->channel); it != before.end() && e->record <= it->second)
            {
                return true;
            }

            newest[e->channel] = std::max(newest[e->channel], e->record);

            if (filter.matches(e->line))
            {
                sink.line(std::move(e->line));
            }

            return !sink.stopped();
        };

        each(fresh.get(), passEvent);
        sink.flush();
    }

    return {};
}

WindowsMachine::Seen WindowsMachine::look(const std::string& name)
{
    const ServiceHandle all(OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT));
    const std::wstring w = wide(name);
    const ServiceHandle s(all ? OpenServiceW(all.get(), w.c_str(), SERVICE_QUERY_STATUS | SERVICE_QUERY_CONFIG)
                              : nullptr);
    SERVICE_STATUS_PROCESS now{};

    DWORD needed = 0;
    if (!s ||
        !QueryServiceStatusEx(s.get(), SC_STATUS_PROCESS_INFO, reinterpret_cast<LPBYTE>(&now), sizeof now, &needed))
    {
        return {};
    }

    Service found = one(all, w.c_str(), {}, now);
    const std::string run = std::to_string(found.pid);
    return { std::move(found), run };
}

base::Process::Outcome WindowsMachine::tell(ServiceOp op, const std::string& id)
{
    const ServiceHandle all(OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT));
    const std::wstring w = wide(id);
    const DWORD rights = op == ServiceOp::Enable || op == ServiceOp::Disable
                             ? SERVICE_CHANGE_CONFIG
                             : SERVICE_START | SERVICE_STOP | SERVICE_QUERY_STATUS;
    const ServiceHandle s(all ? OpenServiceW(all.get(), w.c_str(), rights) : nullptr);

    if (!s)
    {
        return outcome(GetLastError());
    }

    if (op == ServiceOp::Enable || op == ServiceOp::Disable)
    {
        const DWORD start = op == ServiceOp::Enable ? SERVICE_AUTO_START : SERVICE_DEMAND_START;
        return outcome(ChangeServiceConfigW(s.get(), SERVICE_NO_CHANGE, start, SERVICE_NO_CHANGE, nullptr, nullptr,
                                            nullptr, nullptr, nullptr, nullptr, nullptr)
                           ? 0
                           : GetLastError());
    }

    if (op == ServiceOp::Stop || op == ServiceOp::Restart)
    {
        SERVICE_STATUS status{};

        const DWORD e = ControlService(s.get(), SERVICE_CONTROL_STOP, &status) ? 0 : GetLastError();
        if (e && e != ERROR_SERVICE_NOT_ACTIVE)
        {
            return outcome(e);
        }

        if (op == ServiceOp::Stop)
        {
            return outcome(0);
        }

        for (int i = 0; i < 40 && QueryServiceStatus(s.get(), &status) && status.dwCurrentState != SERVICE_STOPPED; ++i)
        {
            m_tools.pause(std::chrono::milliseconds(500));
        }
    }

    const DWORD e = StartServiceW(s.get(), 0, nullptr) ? 0 : GetLastError();
    return outcome(e == ERROR_SERVICE_ALREADY_RUNNING ? 0 : e);
}

base::Process::Outcome WindowsMachine::outcome(DWORD error)
{
    base::Process::Outcome o;
    o.started = true;
    o.exitCode = int(error);

    if (error == ERROR_ACCESS_DENIED)
    {
        o.output = "access denied";
    }

    return o;
}

WindowsMachine::Service WindowsMachine::one(const ServiceHandle& all, const wchar_t* name, std::string title,
                                            const SERVICE_STATUS_PROCESS& now) const
{
    Service s;
    s.name = base::Text::fromWide(name);
    s.title = std::move(title);
    s.pid = now.dwProcessId;
    s.state = now.dwCurrentState == SERVICE_RUNNING                                            ? ServiceState::Running
              : now.dwCurrentState != SERVICE_STOPPED                                          ? ServiceState::Busy
              : now.dwWin32ExitCode != 0 && now.dwWin32ExitCode != ERROR_SERVICE_NEVER_STARTED ? ServiceState::Failed
                                                                                               : ServiceState::Stopped;
    const ServiceHandle h(OpenServiceW(all.get(), name, SERVICE_QUERY_CONFIG));
    std::vector<char> room(8 * 1024); // the most that call gives
    DWORD needed = 0;
    const auto* c = reinterpret_cast<const QUERY_SERVICE_CONFIGW*>(room.data());

    if (h && QueryServiceConfigW(h.get(), reinterpret_cast<QUERY_SERVICE_CONFIGW*>(room.data()), DWORD(room.size()),
                                 &needed))
    {
        s.atStart = c->dwStartType == SERVICE_AUTO_START                                           ? AtStart::On
                    : c->dwStartType == SERVICE_DEMAND_START || c->dwStartType == SERVICE_DISABLED ? AtStart::Off
                                                                                                   : AtStart::Fixed;
    }

    s.forbidden = s.atStart == AtStart::Off && c->dwStartType == SERVICE_DISABLED;

    if (now.dwCurrentState == SERVICE_RUNNING && !(now.dwControlsAccepted & SERVICE_ACCEPT_STOP))
    {
        s.fixed = "system-service";
    }

    if (m_tools.self && s.pid == m_tools.self)
    {
        s.fixed = "own-service";
    }

    return s;
}

EVT_HANDLE WindowsMachine::query(const manage::LogFilter& filter, std::uint64_t ms, bool newestFirst)
{
    static constexpr const wchar_t* kLevels[] =
    {
        L"(Level=1 or Level=2)", L"(Level=1 or Level=2 or Level=3)", L"(Level&lt;=4)", L"(Level&lt;=5)"
    };

    std::wstring select = L"*[System[" + std::wstring(kLevels[std::size_t(filter.level)]) +
                          L" and TimeCreated[timediff(@SystemTime) &lt;= " + std::to_wstring(ms) + L"]]]";
    std::wstring q = L"<QueryList><Query Id=\"0\">";

    for (const wchar_t* channel : { L"Application", L"System" })
    {
        q += L"<Select Path=\"" + std::wstring(channel) + L"\">" + select + L"</Select>";
    }

    q += L"</Query></QueryList>";
    return EvtQuery(nullptr, nullptr, q.c_str(),
                    EvtQueryChannelPath | (newestFirst ? EvtQueryReverseDirection : EvtQueryForwardDirection));
}

manage::Machine::Make ManagedSystem::here()
{
    return [](Stopped stopped) -> std::unique_ptr<Machine>
    {
        return std::make_unique<WindowsMachine>(SystemTools::real(std::move(stopped)));
    };
}

#endif

} // namespace updraft::agent
