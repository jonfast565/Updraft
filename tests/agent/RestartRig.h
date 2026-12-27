// +--------------------------------------------------------------------------------------------------+
// | File:        RestartRig.h                                                                        |
// | Description: A test setup for restarts, with a clock and boot mark to move and an agent that can |
// |              start again.                                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/RestartKeeper.h"

#include <cmath>
#include <map>
#include <memory>

using namespace updraft;
using namespace updraft::agent;

struct RestartRig
{
    base::TimePoint now = base::Time::now();
    BootMark boot{ "boot-1", 1000000 };
    int restarts = 0;
    std::string refuses;
    std::string busy;
    std::string saved;
    std::string output;
    std::map<std::string, std::string> results;
    std::unique_ptr<RestartKeeper> keeper;

    explicit RestartRig(AgentConfig::Restart c = { true, 8, 10, {} }, bool root = true)
        : config(c),
          isRoot(root)
    {
        again();
    }

    // The agent stops and starts, with what it had saved.
    void again();

    void pass(std::chrono::seconds s)
    {
        now += s;
        keeper->tick();
    }

    std::string phase() const { return keeper->view()["phase"].asString(); }

    std::chrono::minutes left() const
    {
        return std::chrono::duration_cast<std::chrono::minutes>(*base::Time::parseIso(keeper->view()["at"].asString()) -
                                                                now + std::chrono::seconds(1));
    }

    AgentConfig::Restart config;
    bool isRoot;
    std::int64_t lines = 0;
};
