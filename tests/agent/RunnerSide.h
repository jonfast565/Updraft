// +--------------------------------------------------------------------------------------------------+
// | File:        RunnerSide.h                                                                        |
// | Description: The class RunnerSide                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "BuildWorld.h"

struct RunnerSide : RunnerSource
{
    explicit RunnerSide(BuildWorld* world)
        : w(world)
    {}

    Registration join(const std::string& name, const PoolSettings& p) override { return w->join(name, p); }

    State state(const std::string& name, std::int64_t r, const std::string& o) override { return w->state(name, r, o); }

    Outcome remove(const std::string& name, std::int64_t r, const std::string& o) override
    {
        return w->BuildWorld::remove(name, r, o);
    }

    std::optional<base::TimePoint> endOfVersion(const std::string&) override
    {
        return w->clock + std::chrono::days(20);
    }

    BuildWorld* w;
};
