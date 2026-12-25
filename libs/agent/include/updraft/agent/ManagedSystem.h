#pragma once
#include "updraft/agent/Export.h"
#include "updraft/base/Process.h"
#include "updraft/manage/Machine.h"

#include <chrono>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::agent {

// How a system's own tools are run. Tests give their own, so what a tool says is read the same everywhere and nothing is stopped.
struct UPDRAFT_AGENT_EXPORT SystemTools {
    using Line = std::function<void(std::string_view)>;
    std::function<base::Process::Outcome(const std::string &program, const std::vector<std::string> &args)> run;
    // Line by line as it is printed, until the program ends or `stop` says so; `quiet` after each piece of output.
    std::function<base::Process::Outcome(const std::string &program, const std::vector<std::string> &args, const Line &line, const std::function<void()> &quiet,
                                         const std::function<bool()> &stop)> stream;
    std::function<void(std::chrono::milliseconds)> pause;
    std::function<std::vector<manage::Process>()> processes;
    std::function<std::string(std::uint64_t pid, std::uint64_t started, bool force)> end;
    std::uint64_t self = 0;                      // this process: whatever service it belongs to is the agent's

    static SystemTools real(manage::Machine::Stopped stopped);
};

// What systems asked through tools have in common.
class UPDRAFT_AGENT_EXPORT ManagedSystem : public manage::Machine {
public:
    static Make here();                          // this machine; empty where nothing is known of it
    explicit ManagedSystem(SystemTools tools) : m_tools(std::move(tools)) {}
    Found<manage::Process> processes() override;
    std::string end(std::uint64_t pid, std::uint64_t started, bool force) override { return m_tools.end(pid, started, force); }
    std::string act(manage::ServiceOp op, const std::string &name) override;

protected:
    using Service = manage::Service;
    using ServiceOp = manage::ServiceOp;
    using ServiceState = manage::ServiceState;
    using AtStart = manage::AtStart;
    static constexpr auto kSettles = std::chrono::seconds(20);     // how long a service may take to start or stop
    static constexpr auto kPastTime = std::chrono::seconds(45);    // how long lines from before are looked for

    // One service as it is now, under its own name even when asked for by another; without a name when there is none such.
    struct Seen { Service service; std::string run; };             // run: changes each time it starts
    virtual Seen look(const std::string &name) = 0;
    virtual base::Process::Outcome tell(ServiceOp op, const std::string &id) = 0;
    static std::string reason(const base::Process::Outcome &o);    // "" when it worked
    // The newest lines, as many as are asked for, oldest first; `cut` when there are more.
    struct UPDRAFT_AGENT_EXPORT Past {
        std::size_t most;
        std::deque<manage::LogLine> lines = {};
        bool cut = false, early = false;                           // older ones match; the search ended before it was through
        void add(manage::LogLine l);                               // the next one, in the order they were written
        void before(Past older);
        void tellTo(const Sink &sink);
    };
    SystemTools m_tools;

private:
    std::string settle(ServiceOp op, const Seen &before);
    static bool done(ServiceOp op, const Seen &before, const Seen &now);
};

} // namespace updraft::agent
