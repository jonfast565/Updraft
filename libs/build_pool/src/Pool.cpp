#include "updraft/build_pool/Pool.h"

#include <vector>

namespace updraft::build_pool
{

using Power = BuildHost::Power;
using Stage = BuildVm::Stage;
using Outcome = RunnerSource::Outcome;
using namespace std::chrono_literals;

namespace
{

constexpr auto kMayStillAppear = 5min; // a copy whose making was cut off
constexpr auto kGiveUpRunner = 24h;    // GitHub drops one that never comes back by itself

} // namespace

bool Pool::save()
{
    m_unsaved = !m_agent.save(m_record.toJson());

    return !m_unsaved;
}

bool Pool::to(BuildVm* vm, Stage stage)
{
    vm->stage = stage;
    vm->since = m_agent.now();

    return save();
}

std::string Pool::standing(const std::string& pool) const
{
    const auto it = m_standing.find(pool);

    return it == m_standing.end() ? std::string() : it->second;
}

bool Pool::pause(const std::string& pool, bool on)
{
    PoolState& state = m_record.pools[pool];
    state.paused = on;

    if (!on)
    {
        state.stopped.clear();
        state.failedInRow = 0;
        state.away = 0;
    }

    return save();
}

void Pool::round(const std::map<std::string, PoolSettings>& pools)
{
    std::vector<std::string> names;

    for (const BuildVm& vm : m_record.vms)
    {
        names.push_back(vm.name);
    }

    for (const std::string& name : names)
    {
        if (leaves() || (m_unsaved && !save()))
        {
            return;
        }

        oneVm(name, pools);
    }

    forgetPools(pools);

    for (const auto& [name, settings] : pools)
    {
        if (leaves() || (m_unsaved && !save()))
        {
            return;
        }

        std::string& standing = m_standing[name];
        standing = PoolPlan::whyNoMore(m_record, name, settings, 0, m_agent.now());

        if (standing == "disk") // everything else allows one more: only now the host is asked
        {
            standing = PoolPlan::whyNoMore(m_record, name, settings, m_host.freeGib(), m_agent.now());
        }

        if (standing.empty())
        {
            makeOne(name, settings);
        }
    }
}

void Pool::forgetPools(const std::map<std::string, PoolSettings>& pools)
{
    const auto isGone = [&](const auto& entry)
    {
        return !pools.contains(entry.first) && m_record.countIn(entry.first) == 0;
    };

    if (std::erase_if(m_record.pools, isGone) > 0)
    {
        save();
    }
}

Power Pool::powerOf(BuildVm* vm)
{
    if (vm->vmOff)
    {
        return Power::Gone;
    }

    if (!vm->id.empty())
    {
        return m_host.power(vm->id);
    }

    const BuildHost::Found found = m_host.find(vm->name);

    if (found.power == Power::Gone)
    {
        return m_agent.now() - vm->since > kMayStillAppear ? Power::Gone : Power::Unknown;
    }

    if (found.power == Power::Unknown || found.id.empty())
    {
        return Power::Unknown;
    }

    vm->id = found.id;

    return save() ? found.power : Power::Unknown;
}

PoolPlan::Seen Pool::look(BuildVm* vm)
{
    PoolPlan::Seen seen;

    if (vm->stage == Stage::Making || vm->stage == Stage::Joining)
    {
        return seen;
    }

    seen.power = powerOf(vm);

    if (vm->stage == Stage::Starting && seen.power == Power::On)
    {
        seen.answers = m_host.answers(vm->id);
    }

    if (vm->stage == Stage::Waiting || vm->stage == Stage::Working)
    {
        seen.runner = m_runners.state(vm->name, vm->runner, vm->with.organization);
    }

    return seen;
}

void Pool::oneVm(const std::string& name, const std::map<std::string, PoolSettings>& pools)
{
    BuildVm* vm = m_record.find(name);

    if (!vm)
    {
        return;
    }

    const auto pool = pools.find(vm->pool);
    const bool wanted = pool != pools.end() && pool->second == vm->with && !m_record.pools[vm->pool].paused;
    const PoolPlan::Seen seen = look(vm);

    if (m_unsaved)
    {
        return;
    }

    const PoolPlan::Step step = PoolPlan::next(*vm, seen, wanted, m_agent.now());
    switch (step.act)
    {
    case PoolPlan::Do::Nothing:
        return;
    case PoolPlan::Do::Start:
        if (const std::string why = m_host.start(vm->id); !why.empty())
        {
            m_agent.log("warning", "build VM " + name + " does not start: " + why);
        }

        return;
    case PoolPlan::Do::Join:
        return join(vm);
    case PoolPlan::Do::Move:
        return move(vm, step);
    case PoolPlan::Do::TakeRunner:
        return takeRunner(vm);
    case PoolPlan::Do::DeleteVm:
        return deleteVm(vm, seen.power);
    case PoolPlan::Do::Forget:
        std::erase_if(m_record.vms,
                      [&](const BuildVm& one)
                      {
                          return one.name == name;
                      });
        save();
        return;
    }
}

void Pool::move(BuildVm* vm, const PoolPlan::Step& step)
{
    vm->force |= step.force;

    if (step.done)
    {
        PoolState& state = m_record.pools[vm->pool];

        ++state.done;
        state.failedInRow = 0;
    }

    if (!step.failure.empty())
    {
        failed(vm->pool, step.failure);
    }

    to(vm, step.to);
}

// A job that took too long is the job's failure: it doesn't stop the pool.
void Pool::failed(const std::string& pool, const std::string& code, const std::string& why)
{
    PoolState& state = m_record.pools[pool];

    ++state.failed;
    state.lastFailure = code;
    state.failedAt = m_agent.now();
    m_agent.log("warning", "build pool " + pool + ": " + code + (why.empty() ? "" : " (" + why + ")"));

    if (code == "overran" || ++state.failedInRow < PoolState::kFailuresToStop || !state.stopped.empty())
    {
        return;
    }

    state.stopped = code;
    m_agent.log("error", "build pool " + pool + " stopped after " + std::to_string(state.failedInRow) +
                             " failures in a row; the last one: " + code);
}

void Pool::join(BuildVm* vm)
{
    vm->joined = true;

    if (!to(vm, Stage::Joining))
    {
        return;
    }

    const RunnerSource::Registration made = m_runners.join(vm->name, vm->with);
    PoolState& state = m_record.pools[vm->pool];

    if (made.outcome != Outcome::Done)
    {
        const bool away = made.outcome == Outcome::NotNow;

        state.away = away ? state.away + 1 : 0;
        state.failedAt = m_agent.now();

        if (away)
        {
            m_agent.log("warning", "build pool " + vm->pool + ": GitHub gives no registration now: " + made.why);
        }
        else
        {
            failed(vm->pool, "registration", made.why);
        }

        to(vm, Stage::Leaving);
        return;
    }

    state.away = 0;
    vm->runner = made.runner;
    vm->handed = true;

    if (!save())
    {
        return;
    }

    if (const std::string why = m_host.give(vm->id, made.secret); !why.empty())
    {
        failed(vm->pool, "handover", why);
        to(vm, Stage::Leaving);
        return;
    }

    to(vm, Stage::Waiting);
}

void Pool::takeRunner(BuildVm* vm)
{
    const Outcome outcome = m_runners.remove(vm->name, vm->runner, vm->with.organization);

    if (outcome == Outcome::Busy && !vm->vmOff && !vm->force)
    {
        to(vm, Stage::Working); // it has just been given one
        return;
    }

    if (outcome == Outcome::Done || (vm->vmOff && m_agent.now() - vm->since > kGiveUpRunner))
    {
        vm->runnerOff = true;
        save();
    }
}

void Pool::deleteVm(BuildVm* vm, Power power)
{
    if (power != Power::Gone)
    {
        if (const std::string why = m_host.remove(vm->id); !why.empty())
        {
            m_agent.log("warning", "build VM " + vm->name + " is not deleted yet: " + why);
            return;
        }
    }

    vm->vmOff = true;
    save();
}

void Pool::makeOne(const std::string& pool, const PoolSettings& settings)
{
    BuildVm vm;
    vm.pool = pool;
    vm.name = BuildVm::newName(pool);
    vm.since = m_agent.now();
    vm.with = settings;
    const std::string name = vm.name;

    m_record.pools[pool];
    m_record.vms.push_back(std::move(vm));

    if (!save())
    {
        m_record.vms.pop_back(); // nothing was asked for yet
        return;
    }

    std::string why;
    const std::string id = m_host.copy(name, settings, &why);
    BuildVm* made = m_record.find(name);

    if (id.empty())
    {
        failed(pool, "copy", why);
        to(made, Stage::Leaving);
        return;
    }

    made->id = id;
    to(made, Stage::Starting);
}

} // namespace updraft::build_pool
