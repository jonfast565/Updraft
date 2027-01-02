// +--------------------------------------------------------------------------------------------------+
// | File:        HostSide.h                                                                          |
// | Description: The world is one object for both sides; the keeper wants to own what it gets.       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "BuildWorld.h"

// The world is one object for both sides; the keeper wants to own what it gets.
struct HostSide : BuildHost
{
    explicit HostSide(BuildWorld* world)
        : w(world)
    {}

    Found find(const std::string& name) override { return w->find(name); }

    Power power(const std::string& id) override { return w->power(id); }

    std::string copy(const std::string& name, const PoolSettings& p, std::string* why) override
    {
        return w->copy(name, p, why);
    }

    std::string start(const std::string& id) override { return w->start(id); }

    std::string remove(const std::string& id) override { return w->BuildWorld::remove(id); }

    bool answers(const std::string& id) override { return w->answers(id); }

    std::string give(const std::string& id, const std::string& r) override { return w->give(id, r); }

    std::int64_t freeGib() override { return w->freeGib(); }

    BuildWorld* w;
};
