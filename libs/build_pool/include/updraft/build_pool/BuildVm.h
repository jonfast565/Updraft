// +--------------------------------------------------------------------------------------------------+
// | File:        BuildVm.h                                                                           |
// | Description: One VM of a pool as the record has it.                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/build_pool/Export.h"
#include "updraft/build_pool/PoolSettings.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace updraft::build_pool
{

// One VM of a pool as the record has it. What is written here was written before it was done.
struct UPDRAFT_BUILD_POOL_EXPORT BuildVm
{
    enum class Stage
    {
        Making,   // the copy is being made; `id` is empty until it is there
        Starting, // it is there, and its guest agent doesn't answer yet
        Joining,  // a registration was asked for, and isn't in the VM for certain
        Waiting,  // ready for a job
        Working,  // has one
        Ending,   // its job is over, and it shuts itself down
        Leaving   // to be taken away
    };

    std::string pool;
    std::string name; // build-<pool>-<12 hex digits>, made up before the VM is: by this alone it is found after a crash
    std::string id;   // as the host knows it for certain: number and hardware UUID
    Stage stage = Stage::Making;
    base::TimePoint since;   // in this stage
    std::int64_t runner = 0; // GitHub's number for it
    bool joined = false;     // a registration was asked for, so there may be a runner of this name
    bool handed = false;     // it was, or may have been, given to the VM: before that no job can begin there
    bool runnerOff = false;  // the runner is gone for certain
    bool vmOff = false;      // the VM is gone for certain
    bool force = false;      // it goes also when it has a job
    PoolSettings with;       // what it was made with: it ends by these, also when the pool is another by then or gone

    static std::string newName(const std::string& pool);
    // Whether a VM of this name is, or was, a build's: everything else keeps its hands off it.
    static bool isName(std::string_view name);
    static std::string stageName(Stage stage);
    static bool stageFrom(std::string_view name, Stage* out);
};

} // namespace updraft::build_pool
