// +--------------------------------------------------------------------------------------------------+
// | File:        BuildWorld.h                                                                        |
// | Description: A host and GitHub, made up, whose truth is known: what the pool believes is         |
// |              compared with it after every call.                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/build_pool/Pool.h"

#include <functional>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::build_pool;

// A host and GitHub, made up, whose truth is known: what the pool believes is compared with it after every call. The
// power can go at any of them, before or after it took effect.
struct BuildWorld : BuildHost, RunnerSource
{
    struct Cut
    {};

    struct Vm
    {
        std::string name;
        bool on = false;
        bool registered = false; // the service in it has a registration
        base::TimePoint upAt{};
    };

    struct Runner
    {
        std::string name;
        bool busy = false;
    };

    base::TimePoint clock = base::Time::parseIso("2027-01-02T08:00:00Z").value();
    std::map<std::string, Vm> vms; // by id
    std::map<std::int64_t, Runner> runners;
    std::set<std::string> foreign;     // ids nobody may touch
    std::set<std::string> deletedBusy; // names of VMs that were deleted with a job in them
    std::string disk;                  // the record
    std::vector<std::string> log;
    std::map<std::string, PoolSettings> pools;
    std::unique_ptr<Pool> pool;
    std::mt19937 dice{ 1 };
    int number = 100;
    std::int64_t lastRunner = 0;
    int most = 0;   // VMs of builds there were at the same time
    int cutIn = -1; // calls until the power goes; -1 = it stays
    bool hostAway = false;
    bool githubAway = false;
    bool githubRefuses = false;
    bool copyFails = false;
    bool guestSilent = false;
    bool diskFull = false; // for the record
    std::int64_t free = 500;
    std::function<void()> beforeRemove; // a job starts just then

    BuildWorld();
    void boot(); // the agent starts, with what is on the disk
    void round(std::chrono::seconds after = std::chrono::seconds(10));
    void rounds(int n);
    int builds() const;
    Vm* vm(const std::string& name);
    Runner* runner(const std::string& name);
    std::string only() const; // the name of the one VM in the record
    BuildVm::Stage stage() const;
    void job(const std::string& name);    // GitHub gives the VM one
    void finish(const std::string& name); // it is done: the runner goes, the VM shuts down

    Found find(const std::string& name) override;
    Power power(const std::string& id) override;
    std::string copy(const std::string& name, const PoolSettings& p, std::string* why) override;
    std::string start(const std::string& id) override;
    std::string remove(const std::string& id) override;
    bool answers(const std::string& id) override;
    std::string give(const std::string& id, const std::string& registration) override;
    std::int64_t freeGib() override;
    Registration join(const std::string& name, const PoolSettings& p) override;
    State state(const std::string& name, std::int64_t runner, const std::string& organization) override;
    Outcome remove(const std::string& name, std::int64_t runner, const std::string& organization) override;

private:
    void may(); // one call: the power may go here
};
