// +--------------------------------------------------------------------------------------------------+
// | File:        ManagedSystem.h                                                                     |
// | Description: What systems asked through tools have in common.                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Process.h"
#include "updraft/machine_care/Export.h"
#include "updraft/machine_care/SystemTools.h"
#include "updraft/manage/Machine.h"

#include <chrono>
#include <deque>
#include <string>

namespace updraft::agent
{

// What systems asked through tools have in common.
class UPDRAFT_MACHINE_CARE_EXPORT ManagedSystem : public manage::Machine
{
public:
    static Make here(); // this machine; empty where nothing is known of it

    explicit ManagedSystem(SystemTools tools)
        : m_tools(std::move(tools))
    {}

    Found<manage::Process> processes() override;

    std::string end(std::uint64_t pid, std::uint64_t started, bool force) override
    {
        return m_tools.end(pid, started, force);
    }

    std::string act(manage::ServiceOp op, const std::string& name) override;

protected:
    using Service = manage::Service;
    using ServiceOp = manage::ServiceOp;
    using ServiceState = manage::ServiceState;
    using AtStart = manage::AtStart;
    static constexpr auto kSettles = std::chrono::seconds(20);  // how long a service may take to start or stop
    static constexpr auto kPastTime = std::chrono::seconds(45); // how long lines from before are looked for

    // One service as it is now, under its own name even when asked for by another; without a name when there is none
    // such.
    struct Seen
    {
        Service service;
        std::string run;
    }; // run: changes each time it starts

    virtual Seen look(const std::string& name) = 0;
    virtual base::Process::Outcome tell(ServiceOp op, const std::string& id) = 0;
    static std::string reason(const base::Process::Outcome& o); // "" when it worked

    // The newest lines, as many as are asked for, oldest first; `cut` when there are more.
    struct UPDRAFT_MACHINE_CARE_EXPORT Past
    {
        std::size_t most;
        std::deque<manage::LogLine> lines = {};
        // older ones match; the search ended before it was through
        bool cut = false;
        bool early = false;
        void add(manage::LogLine l); // the next one, in the order they were written
        void before(Past older);
        void tellTo(const Sink& sink);
    };

    SystemTools m_tools;

private:
    std::string settle(ServiceOp op, const Seen& before);
    std::string stayed(ServiceOp op, const std::string& name); // a second look at what was done
    static bool done(ServiceOp op, const Seen& before, const Seen& now);
};

} // namespace updraft::agent
