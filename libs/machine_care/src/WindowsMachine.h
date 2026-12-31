// +--------------------------------------------------------------------------------------------------+
// | File:        WindowsMachine.h                                                                    |
// | Description: Windows: lists, forbids and controls services and follows the event log.            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "EventHandle.h"
#include "ServiceHandle.h"
#ifdef _WIN32
#include "updraft/base/Text.h"
#include "updraft/machine_care/ManagedSystem.h"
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

namespace updraft::agent
{

#ifdef _WIN32
class Events;

class WindowsMachine : public ManagedSystem
{
    static std::wstring wide(const std::string& s)
    {
        const std::u16string text = base::Text::toUtf16(s);

        return { text.begin(), text.end() };
    }

public:
    using ManagedSystem::ManagedSystem;

    Found<Service> services() override;

    Found<std::string> sources() override;

    // The past from its end, then every second what came since: by record number, so nothing is missed or shown twice.
    std::string log(const manage::LogFilter& filter, const Sink& sink) override;

protected:
    Seen look(const std::string& name) override;

    std::string forbid(const std::string& name) override
    {
        const ServiceHandle all(OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT));
        const ServiceHandle handle(all ? OpenServiceW(all.get(), wide(name).c_str(), SERVICE_CHANGE_CONFIG) : nullptr);
        const bool ok =
            handle && ChangeServiceConfigW(handle.get(), SERVICE_NO_CHANGE, SERVICE_DISABLED, SERVICE_NO_CHANGE,
                                           nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);

        return ok ? "" : code(GetLastError());
    }

    base::Process::Outcome tell(ServiceOp op, const std::string& id) override;

private:
    static std::string code(DWORD error) { return error == ERROR_ACCESS_DENIED ? "permission" : "failed"; }

    static base::Process::Outcome outcome(DWORD error);

    Service one(const ServiceHandle& all, const wchar_t* name, std::string title,
                const SERVICE_STATUS_PROCESS& now) const;

    // Only numbers go into it: what the operator looks for is looked for here, never in a query.
    static EVT_HANDLE query(const manage::LogFilter& filter, std::uint64_t ms, bool newestFirst);

    // What comes after the past. `newest`: the last record number of each channel that was seen.
    std::string follow(const manage::LogFilter& filter, const Sink& sink, Events& events,
                       std::map<std::string, std::uint64_t> newest);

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

                more = more && f(one.get());
            }
        }
    }
};

#endif

} // namespace updraft::agent
