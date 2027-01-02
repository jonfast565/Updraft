#include "updraft/build_pool/PoolPlan.h"

#include <algorithm>

namespace updraft::build_pool
{

using Power = BuildHost::Power;
using Runner = RunnerSource::State;
using Stage = BuildVm::Stage;
using namespace std::chrono_literals;

namespace
{

constexpr auto kToStart = 10min;
constexpr auto kToShutDown = 5min;
constexpr auto kIdle = 12h;
constexpr auto kAfterFailure = 1min;
constexpr std::chrono::minutes kLongestAway = 30min;

} // namespace

PoolPlan::Step PoolPlan::leave(std::string failure, bool force)
{
    return { Do::Move, Stage::Leaving, std::move(failure), false, force };
}

PoolPlan::Step PoolPlan::starting(const BuildVm& vm, const Seen& seen, bool wanted, base::TimePoint now)
{
    if (seen.power == Power::Gone)
    {
        return leave("start");
    }

    if (!wanted)
    {
        return leave({});
    }

    if (seen.power == Power::On && seen.answers) // late is good enough
    {
        return { Do::Join };
    }

    if (now - vm.since > kToStart && seen.power != Power::Unknown)
    {
        return leave("guest-silent");
    }

    return seen.power == Power::Off ? Step{ Do::Start } : Step{};
}

PoolPlan::Step PoolPlan::waiting(const BuildVm& vm, const Seen& seen, bool wanted, base::TimePoint now)
{
    if (seen.runner == Runner::Busy)
    {
        return { Do::Move, Stage::Working };
    }

    if (seen.power == Power::Off || seen.power == Power::Gone)
    {
        // a short job may have come and gone between two looks: then GitHub has taken the runner off by itself
        return seen.runner == Runner::Gone    ? Step{ Do::Move, Stage::Leaving, {}, true }
               : seen.runner == Runner::There ? leave("runner-ended")
                                              : Step{};
    }

    if (seen.runner == Runner::Gone)
    {
        return { Do::Move, Stage::Ending };
    }

    return !wanted || now - vm.since > kIdle ? leave({}) : Step{};
}

PoolPlan::Step PoolPlan::working(const BuildVm& vm, const Seen& seen, base::TimePoint now)
{
    if (seen.power == Power::Off || seen.power == Power::Gone)
    {
        return { Do::Move, Stage::Leaving, {}, true };
    }

    if (now - vm.since > std::chrono::minutes(vm.with.maxMinutes))
    {
        return leave("overran", true);
    }

    return seen.runner == Runner::Gone ? Step{ Do::Move, Stage::Ending } : Step{};
}

// The runner first: only when GitHub has taken it off, no job can have begun in there a moment ago. A VM that is off,
// that never got a registration, or whose time is over, goes without waiting for that.
PoolPlan::Step PoolPlan::leaving(const BuildVm& vm, const Seen& seen)
{
    const bool runnerOff = !vm.joined || vm.runnerOff;

    if (!vm.vmOff && seen.power != Power::Unknown && (runnerOff || !vm.handed || vm.force || seen.power != Power::On))
    {
        return { Do::DeleteVm };
    }

    if (!runnerOff)
    {
        return { Do::TakeRunner };
    }

    return vm.vmOff ? Step{ Do::Forget } : Step{};
}

PoolPlan::Step PoolPlan::next(const BuildVm& vm, const Seen& seen, bool wanted, base::TimePoint now)
{
    switch (vm.stage)
    {
    case Stage::Making:  // the agent ended while the copy was made
    case Stage::Joining: // or before the registration was in the VM: it can't be asked for again
        return leave({});
    case Stage::Starting:
        return starting(vm, seen, wanted, now);
    case Stage::Waiting:
        return waiting(vm, seen, wanted, now);
    case Stage::Working:
        return working(vm, seen, now);
    case Stage::Ending:
        return seen.power == Power::Off || seen.power == Power::Gone || now - vm.since > kToShutDown
                   ? Step{ Do::Move, Stage::Leaving, {}, true }
                   : Step{};
    case Stage::Leaving:
        return leaving(vm, seen);
    }

    return {};
}

std::string PoolPlan::whyNoMore(const PoolRecord& record, const std::string& pool, const PoolSettings& settings,
                                std::int64_t freeGib, base::TimePoint now)
{
    const auto it = record.pools.find(pool);
    const PoolState state = it == record.pools.end() ? PoolState{} : it->second;

    if (state.paused)
    {
        return "paused";
    }

    if (!state.stopped.empty())
    {
        return "stopped";
    }

    const auto ready = [&](const BuildVm& vm)
    {
        return vm.pool == pool && vm.stage <= Stage::Waiting;
    };

    if (std::ranges::count_if(record.vms, ready) >= settings.waiting)
    {
        return "enough";
    }

    if (record.countIn(pool) >= settings.atOnce)
    {
        return "full";
    }

    if (state.away > 0 &&
        now - state.failedAt < std::min(kLongestAway, kAfterFailure * (1 << std::min(state.away, 10))))
    {
        return "github";
    }

    if (state.failedInRow > 0 && now - state.failedAt < kAfterFailure)
    {
        return "later";
    }

    return freeGib < 0 ? "host" : freeGib < kLeastFreeGib ? "disk" : "";
}

} // namespace updraft::build_pool
