#include "WindowsMachine.h"

#include "EventHandle.h"
#include "Events.h"
#include "ServiceHandle.h"
#include "updraft/manage/Limits.h"
#ifdef _WIN32
#include "updraft/base/Text.h"
#include "updraft/machine_care/ManagedSystem.h"
#include "updraft/machine_care/SystemTools.h"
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
WindowsMachine::Found<WindowsMachine::Service> WindowsMachine::services()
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

WindowsMachine::Found<std::string> WindowsMachine::sources()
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

    const auto takePast = [&](EVT_HANDLE handle)
    {
        auto event = events.read(handle);

        if (!event)
        {
            return true;
        }

        auto& last = newest[event->channel];
        last = std::max(last, event->record);

        sink.reached(event->line.ms);

        if (!filter.matches(event->line))
        {
            return true;
        }

        if (past.lines.size() < past.most)
        {
            past.lines.push_front(manage::Limits::tidy(std::move(event->line)));
        }
        else
        {
            past.cut = true;
        }

        past.early = sink.enough() || std::chrono::steady_clock::now() > until;
        return !past.cut && !past.early && !sink.stopped();
    };

    each(all.get(), takePast);

    if (sink.stopped())
    {
        return {};
    }

    past.tellTo(sink);
    return follow(filter, sink, events, std::move(newest));
}

std::string WindowsMachine::follow(const manage::LogFilter& filter, const Sink& sink, Events& events,
                                   std::map<std::string, std::uint64_t> newest)
{
    while (filter.follow && !sink.stopped())
    {
        m_tools.pause(std::chrono::seconds(1));

        const EventHandle fresh(query(filter, 60 * 1000, false));

        if (!fresh)
        {
            return code(GetLastError());
        }

        const auto before = newest;

        const auto passEvent = [&](EVT_HANDLE handle)
        {
            auto event = events.read(handle);

            if (!event)
            {
                return true;
            }

            if (const auto it = before.find(event->channel); it != before.end() && event->record <= it->second)
            {
                return true;
            }

            newest[event->channel] = std::max(newest[event->channel], event->record);

            if (filter.matches(event->line))
            {
                sink.line(std::move(event->line));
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
    const std::wstring text = wide(name);
    const ServiceHandle handle(all ? OpenServiceW(all.get(), text.c_str(), SERVICE_QUERY_STATUS | SERVICE_QUERY_CONFIG)
                                   : nullptr);
    SERVICE_STATUS_PROCESS now{};

    DWORD needed = 0;
    if (!handle || !QueryServiceStatusEx(handle.get(), SC_STATUS_PROCESS_INFO, reinterpret_cast<LPBYTE>(&now),
                                         sizeof now, &needed))
    {
        return {};
    }

    Service found = one(all, text.c_str(), {}, now);
    const std::string run = std::to_string(found.pid);

    return { std::move(found), run };
}

base::Process::Outcome WindowsMachine::tell(ServiceOp op, const std::string& id)
{
    const ServiceHandle all(OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT));
    const std::wstring text = wide(id);
    const DWORD rights = op == ServiceOp::Enable || op == ServiceOp::Disable
                             ? SERVICE_CHANGE_CONFIG
                             : SERVICE_START | SERVICE_STOP | SERVICE_QUERY_STATUS;
    const ServiceHandle handle(all ? OpenServiceW(all.get(), text.c_str(), rights) : nullptr);

    if (!handle)
    {
        return outcome(GetLastError());
    }

    if (op == ServiceOp::Enable || op == ServiceOp::Disable)
    {
        const DWORD start = op == ServiceOp::Enable ? SERVICE_AUTO_START : SERVICE_DEMAND_START;

        return outcome(ChangeServiceConfigW(handle.get(), SERVICE_NO_CHANGE, start, SERVICE_NO_CHANGE, nullptr, nullptr,
                                            nullptr, nullptr, nullptr, nullptr, nullptr)
                           ? 0
                           : GetLastError());
    }

    if (op == ServiceOp::Stop || op == ServiceOp::Restart)
    {
        SERVICE_STATUS status{};

        const DWORD e = ControlService(handle.get(), SERVICE_CONTROL_STOP, &status) ? 0 : GetLastError();
        if (e && e != ERROR_SERVICE_NOT_ACTIVE)
        {
            return outcome(e);
        }

        if (op == ServiceOp::Stop)
        {
            return outcome(0);
        }

        for (int i = 0; i < 40 && QueryServiceStatus(handle.get(), &status) && status.dwCurrentState != SERVICE_STOPPED;
             ++i)
        {
            m_tools.pause(std::chrono::milliseconds(500));
        }
    }

    const DWORD e = StartServiceW(handle.get(), 0, nullptr) ? 0 : GetLastError();

    return outcome(e == ERROR_SERVICE_ALREADY_RUNNING ? 0 : e);
}

base::Process::Outcome WindowsMachine::outcome(DWORD error)
{
    base::Process::Outcome outcome;
    outcome.started = true;
    outcome.exitCode = int(error);

    if (error == ERROR_ACCESS_DENIED)
    {
        outcome.output = "access denied";
    }

    return outcome;
}

WindowsMachine::Service WindowsMachine::one(const ServiceHandle& all, const wchar_t* name, std::string title,
                                            const SERVICE_STATUS_PROCESS& now) const
{
    Service service;
    service.name = base::Text::fromWide(name);
    service.title = std::move(title);
    service.pid = now.dwProcessId;
    service.state = now.dwCurrentState == SERVICE_RUNNING   ? ServiceState::Running
                    : now.dwCurrentState != SERVICE_STOPPED ? ServiceState::Busy
                    : now.dwWin32ExitCode != 0 && now.dwWin32ExitCode != ERROR_SERVICE_NEVER_STARTED
                        ? ServiceState::Failed
                        : ServiceState::Stopped;
    const ServiceHandle handle(OpenServiceW(all.get(), name, SERVICE_QUERY_CONFIG));
    std::vector<char> room(8 * 1024); // the most that call gives
    DWORD needed = 0;
    const auto* c = reinterpret_cast<const QUERY_SERVICE_CONFIGW*>(room.data());

    if (handle && QueryServiceConfigW(handle.get(), reinterpret_cast<QUERY_SERVICE_CONFIGW*>(room.data()),
                                      DWORD(room.size()), &needed))
    {
        service.atStart = c->dwStartType == SERVICE_AUTO_START ? AtStart::On
                          : c->dwStartType == SERVICE_DEMAND_START || c->dwStartType == SERVICE_DISABLED
                              ? AtStart::Off
                              : AtStart::Fixed;
    }

    service.forbidden = service.atStart == AtStart::Off && c->dwStartType == SERVICE_DISABLED;

    if (now.dwCurrentState == SERVICE_RUNNING && !(now.dwControlsAccepted & SERVICE_ACCEPT_STOP))
    {
        service.fixed = "system-service";
    }

    if (m_tools.self && service.pid == m_tools.self)
    {
        service.fixed = "own-service";
    }

    return service;
}

EVT_HANDLE WindowsMachine::query(const manage::LogFilter& filter, std::uint64_t ms, bool newestFirst)
{
    static constexpr const wchar_t* kLevels[] =
    {
        L"(Level=1 or Level=2)", L"(Level=1 or Level=2 or Level=3)", L"(Level&lt;=4)", L"(Level&lt;=5)"
    };

    std::wstring select = L"*[System[" + std::wstring(kLevels[std::size_t(filter.level)]) +
                          L" and TimeCreated[timediff(@SystemTime) &lt;= " + std::to_wstring(ms) + L"]]]";
    std::wstring text = L"<QueryList><Query Id=\"0\">";

    for (const wchar_t* channel : { L"Application", L"System" })
    {
        text += L"<Select Path=\"" + std::wstring(channel) + L"\">" + select + L"</Select>";
    }

    text += L"</Query></QueryList>";
    return EvtQuery(nullptr, nullptr, text.c_str(),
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
