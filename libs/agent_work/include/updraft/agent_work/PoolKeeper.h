// +--------------------------------------------------------------------------------------------------+
// | File:        PoolKeeper.h                                                                        |
// | Description: The build pools of this machine: one thread looks after all their VMs, every ten    |
// |              seconds, for as long as the agent runs.                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_work/Export.h"
#include "updraft/base/ThreadHandle.h"
#include "updraft/build_pool/Pool.h"
#include "updraft/fleet/PoolReport.h"
#include "updraft/io/Scheduler.h"

#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

namespace updraft::agent
{

// The build pools of this machine: one thread looks after all their VMs, every ten seconds, for as long as the agent
// runs. What it knows of them is in a file of its own, written before each step.
class UPDRAFT_AGENT_WORK_EXPORT PoolKeeper
{
public:
    using Pools = std::map<std::string, build_pool::PoolSettings>;

    // How the pools stand. All of it is for the fleet to know.
    struct State
    {
        std::map<std::string, fleet::PoolReport> pools;
        std::optional<int> runnerDays; // until GitHub stops giving jobs to the runner in the templates

        bool operator==(const State&) const = default;
    };

    struct Host
    {
        std::function<void()> changed; // on the engine's thread, as the next
        std::function<void(const std::string& level, const std::string& text)> record;
    };

    struct Options
    {
        Pools pools;
        std::string file;                   // the record
        bool hasKey = false;                // a GitHub App is set up; without one nothing new is made
        std::map<std::string, bool> paused; // as a person left them
        std::chrono::milliseconds pace = std::chrono::seconds(10);
        std::function<base::TimePoint()> now = &base::Time::now;
    };

    // Both are made on and for the keeper's thread, and told when to let go of something that takes long.
    using MakeHost = std::function<std::unique_ptr<build_pool::BuildHost>(std::function<bool()> leave)>;
    using MakeRunners = std::function<std::unique_ptr<build_pool::RunnerSource>()>;

    PoolKeeper(io::Scheduler& scheduler, Options options, Host host, MakeHost makeHost, MakeRunners makeRunners);
    ~PoolKeeper();
    PoolKeeper(const PoolKeeper&) = delete;
    PoolKeeper& operator=(const PoolKeeper&) = delete;

    void begin(); // does nothing when there is neither a pool nor a VM left of one

    bool has(const std::string& pool) const { return m_opt.pools.contains(pool); }

    void pause(const std::string& pool, bool on);

    const State& state() const { return m_state; }

    static bool isLeft(const std::string& file); // VMs are in this record, or it can't be read

private:
    void work();
    void takeWishes(build_pool::Pool* pool);
    State look(const build_pool::Pool& pool) const;
    void askVersion(build_pool::RunnerSource& runners);
    void tell(const State& now);
    void say(const std::string& level, const std::string& text);

    io::Scheduler& m_scheduler;
    Options m_opt;
    Host m_host;
    MakeHost m_makeHost;
    MakeRunners m_makeRunners;
    State m_state; // engine thread only
    std::mutex m_lock;
    std::map<std::string, bool> m_wishes; // with m_lock: pools to pause or to go on with
    State m_told;                         // the keeper's thread only, as the next three
    base::TimePoint m_toldAt{};
    std::optional<base::TimePoint> m_versionEnds;
    base::TimePoint m_versionAsked{};
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
    base::ThreadHandle m_thread; // last: it ends before what it uses
};

} // namespace updraft::agent
