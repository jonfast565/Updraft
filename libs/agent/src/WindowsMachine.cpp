// Windows: the Service Control Manager and the Event Log (Application and System).
#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winevt.h>
#include <winsvc.h>

#include "updraft/agent/ManagedSystem.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <utility>
#include <vector>

namespace updraft::agent
{

using base::Text;
using manage::LogFilter;
using manage::LogLevel;
using manage::LogLine;

namespace
{

std::wstring wide(const std::string& s)
{
    const std::u16string u = Text::toUtf16(s);
    return { u.begin(), u.end() };
}

class ServiceHandle
{
public:
    explicit ServiceHandle(SC_HANDLE h)
        : m_h(h)
    {}

    ~ServiceHandle()
    {
        if (m_h)
        {
            CloseServiceHandle(m_h);
        }
    }

    ServiceHandle(const ServiceHandle&) = delete;
    ServiceHandle& operator=(const ServiceHandle&) = delete;

    SC_HANDLE get() const { return m_h; }

    explicit operator bool() const { return m_h != nullptr; }

private:
    SC_HANDLE m_h;
};

class EventHandle
{
public:
    explicit EventHandle(EVT_HANDLE h)
        : m_h(h)
    {}

    ~EventHandle()
    {
        if (m_h)
        {
            EvtClose(m_h);
        }
    }

    EventHandle(EventHandle&& o) noexcept
        : m_h(std::exchange(o.m_h, nullptr))
    {}

    EventHandle& operator=(EventHandle&&) = delete;

    EVT_HANDLE get() const { return m_h; }

    explicit operator bool() const { return m_h != nullptr; }

private:
    EVT_HANDLE m_h;
};

// Reads events out of one query. A publisher's texts are opened once each.
class Events
{
public:
    struct One
    {
        LogLine line;
        std::uint64_t record = 0;
        std::string channel;
    };

    std::optional<One> read(EVT_HANDLE event)
    {
        std::vector<char> room(64 * 1024);

        DWORD size = 0, count = 0;
        if (!EvtRender(m_system.get(), event, EvtRenderEventValues, DWORD(room.size()), room.data(), &size, &count) ||
            count <= EvtSystemChannel)
        {
            return std::nullopt;
        }

        const auto* v = reinterpret_cast<const EVT_VARIANT*>(room.data());
        One e;
        const std::wstring provider = text(v[EvtSystemProviderName]);
        e.line.source = Text::fromWide(provider.c_str());
        e.line.ms = std::int64_t(v[EvtSystemTimeCreated].FileTimeVal / 10000) - 11644473600000LL;
        const int level = v[EvtSystemLevel].Type == EvtVarTypeByte ? v[EvtSystemLevel].ByteVal : 4;
        e.line.level = level == 1 || level == 2 ? LogLevel::Error
                       : level == 3             ? LogLevel::Warning
                       : level == 5             ? LogLevel::Debug
                                                : LogLevel::Info;
        e.record = v[EvtSystemEventRecordId].UInt64Val;
        e.channel = Text::fromWide(text(v[EvtSystemChannel]).c_str());
        const unsigned id = v[EvtSystemEventID].Type == EvtVarTypeUInt16 ? v[EvtSystemEventID].UInt16Val : 0;
        e.line.text = std::to_string(id) + ": " + message(provider, event);
        return e;
    }

private:
    static std::wstring text(const EVT_VARIANT& v)
    {
        return v.Type == EvtVarTypeString && v.StringVal ? v.StringVal : L"";
    }

    std::string message(const std::wstring& provider, EVT_HANDLE event)
    {
        auto it = m_texts.find(provider);

        if (it == m_texts.end())
        {
            it = m_texts
                     .emplace(provider, EventHandle(EvtOpenPublisherMetadata(nullptr, provider.c_str(), nullptr, 0, 0)))
                     .first;
        }

        std::vector<wchar_t> room(16 * 1024);
        DWORD used = 0;
        if (it->second && EvtFormatMessage(it->second.get(), event, 0, 0, nullptr, EvtFormatMessageEvent,
                                           DWORD(room.size()), room.data(), &used))
        {
            return Text::fromWide(room.data());
        }

        return "(its program's texts are missing)";
    }

    EventHandle m_system{ EvtCreateRenderContext(0, nullptr, EvtRenderContextSystem) };
    std::map<std::wstring, EventHandle> m_texts;
};

class WindowsMachine : public ManagedSystem
{
public:
    using ManagedSystem::ManagedSystem;

    Found<Service> services() override
    {
        const ServiceHandle all(OpenSCManagerW(nullptr, nullptr, SC_MANAGER_ENUMERATE_SERVICE | SC_MANAGER_CONNECT));

        if (!all)
        {
            return { code(GetLastError()), {} };
        }

        std::vector<char> room;
        DWORD needed = 0, count = 0, from = 0;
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
                one(all, list[i].lpServiceName, Text::fromWide(list[i].lpDisplayName), list[i].ServiceStatusProcess));
        }

        return out;
    }

    Found<std::string> sources() override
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
            out.items.push_back(Text::fromWide(name.data()));
        }

        std::sort(out.items.begin(), out.items.end());
        return out;
    }

    // The past from its end, then every second what came since: by record number, so nothing is missed or shown twice.
    std::string log(const LogFilter& filter, const Sink& sink) override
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

        each(all.get(),
             [&](EVT_HANDLE h)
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
             });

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
            each(fresh.get(),
                 [&](EVT_HANDLE h)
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
                 });
            sink.flush();
        }

        return {};
    }

protected:
    Seen look(const std::string& name) override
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

    std::string forbid(const std::string& name) override
    {
        const ServiceHandle all(OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT));
        const ServiceHandle s(all ? OpenServiceW(all.get(), wide(name).c_str(), SERVICE_CHANGE_CONFIG) : nullptr);
        const bool ok = s && ChangeServiceConfigW(s.get(), SERVICE_NO_CHANGE, SERVICE_DISABLED, SERVICE_NO_CHANGE,
                                                  nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
        return ok ? "" : code(GetLastError());
    }

    base::Process::Outcome tell(ServiceOp op, const std::string& id) override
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

            for (int i = 0; i < 40 && QueryServiceStatus(s.get(), &status) && status.dwCurrentState != SERVICE_STOPPED;
                 ++i)
            {
                m_tools.pause(std::chrono::milliseconds(500));
            }
        }

        const DWORD e = StartServiceW(s.get(), 0, nullptr) ? 0 : GetLastError();
        return outcome(e == ERROR_SERVICE_ALREADY_RUNNING ? 0 : e);
    }

private:
    static std::string code(DWORD error) { return error == ERROR_ACCESS_DENIED ? "permission" : "failed"; }

    static base::Process::Outcome outcome(DWORD error)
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

    Service one(const ServiceHandle& all, const wchar_t* name, std::string title,
                const SERVICE_STATUS_PROCESS& now) const
    {
        Service s;
        s.name = Text::fromWide(name);
        s.title = std::move(title);
        s.pid = now.dwProcessId;
        s.state = now.dwCurrentState == SERVICE_RUNNING   ? ServiceState::Running
                  : now.dwCurrentState != SERVICE_STOPPED ? ServiceState::Busy
                  : now.dwWin32ExitCode != 0 && now.dwWin32ExitCode != ERROR_SERVICE_NEVER_STARTED
                      ? ServiceState::Failed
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

    // Only numbers go into it: what the operator looks for is looked for here, never in a query.
    static EVT_HANDLE query(const LogFilter& filter, std::uint64_t ms, bool newestFirst)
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

    template <class F>
    static void each(EVT_HANDLE all, F f)
    {
        EVT_HANDLE some[64];
        DWORD count = 0;
        for (bool more = true; more && EvtNext(all, 64, some, INFINITE, 0, &count);)
        {
            for (DWORD i = 0; i < count; ++i)
            {
                const EventHandle one(some[i]);
                if (more)
                {
                    more = f(one.get());
                }
            }
        }
    }
};

} // namespace

manage::Machine::Make ManagedSystem::here()
{
    return [](Stopped stopped) -> std::unique_ptr<Machine>
    {
        return std::make_unique<WindowsMachine>(SystemTools::real(std::move(stopped)));
    };
}

} // namespace updraft::agent

#endif
