// +--------------------------------------------------------------------------------------------------+
// | File:        RunnerSource.h                                                                      |
// | Description: Whoever gives out the jobs: registers a VM for one of them, and says whether it has |
// |              it.                                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/build_pool/Export.h"
#include "updraft/build_pool/PoolSettings.h"

#include <cstdint>
#include <optional>
#include <string>

namespace updraft::build_pool
{

// Whoever gives out the jobs: registers a VM for one of them, and says whether it has it.
class UPDRAFT_BUILD_POOL_EXPORT RunnerSource
{
public:
    enum class State
    {
        Unknown, // no answer
        Gone,    // none of this name or number
        There,
        Busy
    };

    enum class Outcome
    {
        Done,
        NotNow, // not reached, or too much asked: later
        Refused,
        Busy // it has a job
    };

    struct Registration
    {
        Outcome outcome = Outcome::NotNow;
        std::int64_t runner = 0;
        std::string secret; // for the VM and nobody else
        std::string why;
    };

    virtual ~RunnerSource() = default;
    virtual Registration join(const std::string& name, const PoolSettings& pool) = 0; // for one job
    virtual State state(const std::string& name, std::int64_t runner, const std::string& organization) = 0;
    virtual Outcome remove(const std::string& name, std::int64_t runner,
                           const std::string& organization) = 0; // gone is Done

    // When jobs stop coming to the version of the runner that was seen last; nullopt = not known.
    virtual std::optional<base::TimePoint> endOfVersion(const std::string&) { return std::nullopt; }
};

} // namespace updraft::build_pool
