// +--------------------------------------------------------------------------------------------------+
// | File:        Pool.h                                                                              |
// | Description: Carries out what PoolPlan decides for every pool of a machine: looks, writes down   |
// |              what comes next, does it.                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/build_pool/BuildHost.h"
#include "updraft/build_pool/Export.h"
#include "updraft/build_pool/PoolPlan.h"
#include "updraft/build_pool/PoolRecord.h"
#include "updraft/build_pool/PoolSettings.h"
#include "updraft/build_pool/RunnerSource.h"

#include <functional>
#include <map>
#include <string>

namespace updraft::build_pool
{

// Carries out what PoolPlan decides for every pool of a machine: looks, writes down what comes next, does it. Used by
// one thread; each round ends by itself.
class UPDRAFT_BUILD_POOL_EXPORT Pool
{
public:
    struct Host
    {
        std::function<bool(const std::string& record)> save; // false: not on the disk, so the step is not taken
        std::function<base::TimePoint()> now;
        std::function<void(const std::string& level, const std::string& text)> log;
        std::function<bool()> leave; // true: the agent ends, no further step
    };

    Pool(BuildHost& host, RunnerSource& runners, Host agent, PoolRecord record)
        : m_host(host),
          m_runners(runners),
          m_agent(std::move(agent)),
          m_record(std::move(record))
    {}

    // Looks at every VM once and takes the next step for it, then makes what is missing.
    void round(const std::map<std::string, PoolSettings>& pools);
    bool pause(const std::string& pool, bool on); // off also lets a stopped pool go on. false: not saved

    const PoolRecord& record() const { return m_record; }

    // Why a pool makes no VM now, as PoolPlan::whyNoMore says it.
    std::string standing(const std::string& pool) const; // "" = it makes one, or isn't known

private:
    void oneVm(const std::string& name, const std::map<std::string, PoolSettings>& pools);
    PoolPlan::Seen look(BuildVm* vm);
    BuildHost::Power powerOf(BuildVm* vm); // finds it by its name while its id isn't known
    void move(BuildVm* vm, const PoolPlan::Step& step);
    void join(BuildVm* vm);
    void takeRunner(BuildVm* vm);
    void deleteVm(BuildVm* vm, BuildHost::Power power);
    void makeOne(const std::string& pool, const PoolSettings& settings);
    void failed(const std::string& pool, const std::string& code, const std::string& why = {});
    void forgetPools(const std::map<std::string, PoolSettings>& pools);
    bool to(BuildVm* vm, BuildVm::Stage stage); // false: not saved
    bool save();

    bool leaves() const { return m_agent.leave && m_agent.leave(); }

    BuildHost& m_host;
    RunnerSource& m_runners;
    Host m_agent;
    PoolRecord m_record;
    std::map<std::string, std::string> m_standing;
    bool m_unsaved = false; // the record here is ahead of the disk: nothing is done before it isn't
};

} // namespace updraft::build_pool
