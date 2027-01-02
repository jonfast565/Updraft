// +--------------------------------------------------------------------------------------------------+
// | File:        PoolPlan.h                                                                          |
// | Description: Decides what is done next with one VM of a pool, and whether another one is made.   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/build_pool/BuildHost.h"
#include "updraft/build_pool/BuildVm.h"
#include "updraft/build_pool/Export.h"
#include "updraft/build_pool/PoolRecord.h"
#include "updraft/build_pool/PoolSettings.h"
#include "updraft/build_pool/RunnerSource.h"

#include <string>

namespace updraft::build_pool
{

// Decides what is done next with one VM of a pool, and whether another one is made. It asks nobody and has no clock.
class UPDRAFT_BUILD_POOL_EXPORT PoolPlan
{
public:
    enum class Do
    {
        Nothing,
        Start,
        Join,       // ask for a registration and give it to the VM
        Move,       // only to another stage
        TakeRunner, // off the list of those who get jobs
        DeleteVm,
        Forget
    };

    struct Seen
    {
        BuildHost::Power power = BuildHost::Power::Unknown;
        bool answers = false; // asked only in Starting
        RunnerSource::State runner = RunnerSource::State::Unknown;
    };

    struct Step
    {
        Do act = Do::Nothing;
        BuildVm::Stage to = BuildVm::Stage::Leaving; // for Move
        std::string failure;                         // the code of what went wrong with it, when it did
        bool done = false;                           // its job is done
        bool force = false;
    };

    // `wanted`: the pool is there, goes on, and is as it was when this VM was made.
    static Step next(const BuildVm& vm, const Seen& seen, bool wanted, base::TimePoint now);

    // "" = one more is made now. Else why not: enough, full, paused, stopped, disk, host (it gives no answer), github,
    // later.
    static std::string whyNoMore(const PoolRecord& record, const std::string& pool, const PoolSettings& settings,
                                 std::int64_t freeGib, base::TimePoint now);

    static constexpr std::int64_t kLeastFreeGib = 20;

private:
    static Step leave(std::string failure, bool force = false);
    static Step starting(const BuildVm& vm, const Seen& seen, bool wanted, base::TimePoint now);
    static Step waiting(const BuildVm& vm, const Seen& seen, bool wanted, base::TimePoint now);
    static Step working(const BuildVm& vm, const Seen& seen, base::TimePoint now);
    static Step leaving(const BuildVm& vm, const Seen& seen);
};

} // namespace updraft::build_pool
