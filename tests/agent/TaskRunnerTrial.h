// +--------------------------------------------------------------------------------------------------+
// | File:        TaskRunnerTrial.h                                                                   |
// | Description: A test setup for scheduled scripts, with a test fleet, a clock to move and a record |
// |              of what ran.                                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "support/TestFleet.h"
#include "updraft/agent/TaskRunner.h"

#include <map>

using namespace updraft;
using namespace updraft::agent;

struct TaskRunnerTrial
{
    base::TimePoint issued = *base::Time::parseIso("2026-12-20T12:00:00Z");
    base::TimePoint now = issued;
    test::TestFleet fleet{ now };
    Trust trust;
    std::string refuses;
    std::string saved;
    bool starts = true;
    std::vector<std::string> ran;
    std::map<std::string, std::string> results;
    std::unique_ptr<TaskRunner> tasks;

    TaskRunnerTrial()
    {
        fleet.person("alex", { "command:run-script" }, "Alex");
        trust = fleet.trust();
        again();
    }

    void again(); // the agent stops and starts

    std::string add(const std::string& id = "cmd-1", std::chrono::hours lasts = std::chrono::hours(3),
                    const std::string& rule = {});

    void at(std::chrono::minutes after)
    {
        now = issued + after;
        tasks->look();
    }
};
