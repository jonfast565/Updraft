#include "TaskRunnerTrial.h"

#include "support/Test.h"
#include "support/TestLoop.h"
#include "updraft/agent/TaskRunner.h"

using namespace updraft;
using namespace updraft::agent;

void TaskRunnerTrial::again()
{
    TaskRunner::Host host;

    host.now = [this]
    {
        return now;
    };

    host.trust = [this]() -> const Trust&
    {
        return trust;
    };

    host.refusal = [this](const fleet::Script&)
    {
        return refuses;
    };

    host.start = [this](const fleet::Command& run, const fleet::ApprovedBy& by)
    {
        REQUIRE(saved.find(base::Time::toIso(now).substr(0, 13)) !=
                std::string::npos); // the slot is written down before anything starts
        UPDRAFT_COMPARE(by.describe(), std::string("Alex"));
        ran.push_back(run.id + " " + run.script.body);
        return starts;
    };

    host.result = [this](const std::string& id, const std::string& o, const std::string& code)
    {
        results[id] = o + "/" + code;
    };

    host.save = [this](const std::string& s)
    {
        saved = s;
    };

    host.log = [](const std::string&, const std::string&) {};
    tasks = std::make_unique<TaskRunner>(test::TestLoop::loop(), "ab12", std::move(host));

    if (!saved.empty())
    {
        tasks->resume(saved);
    }
}

std::string TaskRunnerTrial::add(const std::string& id, std::chrono::hours lasts, const std::string& rule)
{
    fleet::Command command;
    command.id = id;
    command.action = fleet::CommandAction::RunScript;
    command.script.interpreter = "sh";
    command.script.body = "true";
    command.issued = issued;

    command.schedule.emplace();
    command.schedule->name = "Clean up";
    command.schedule->kind = fleet::TaskSchedule::Kind::Every;
    command.schedule->until = issued + lasts;

    if (!rule.empty())
    {
        command.schedule->kind = fleet::TaskSchedule::Kind::Rule;
        command.schedule->rule =
            fleet::RuleTimes::make(rule, fleet::RuleTimes::dayOf(issued), issued, command.schedule->until);
        UPDRAFT_COMPARE(command.schedule->problem(issued), std::string());
    }

    fleet::ApprovedBy by;

    by.approvers.push_back({ "alex", {}, {} });
    return tasks->add(command, by);
}
