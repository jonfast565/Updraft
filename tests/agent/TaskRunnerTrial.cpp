#include "TaskRunnerTrial.h"

#include "support/Test.h"
#include "support/TestLoop.h"
#include "updraft/agent/TaskRunner.h"

using namespace updraft;
using namespace updraft::agent;

void TaskRunnerTrial::again()
{
    TaskRunner::Host h;
    h.now = [this]
    {
        return now;
    };

    h.trust = [this]() -> const Trust&
    {
        return trust;
    };

    h.refusal = [this](const fleet::Script&)
    {
        return refuses;
    };

    h.start = [this](const fleet::Command& run, const fleet::ApprovedBy& by)
    {
        REQUIRE(saved.find(base::Time::toIso(now).substr(0, 13)) !=
                std::string::npos); // the slot is written down before anything starts
        UPDRAFT_COMPARE(by.describe(), std::string("Alex"));
        ran.push_back(run.id + " " + run.script.body);
        return starts;
    };

    h.result = [this](const std::string& id, const std::string& o, const std::string& code)
    {
        results[id] = o + "/" + code;
    };

    h.save = [this](const std::string& s)
    {
        saved = s;
    };

    h.log = [](const std::string&, const std::string&) {};
    tasks = std::make_unique<TaskRunner>(test::TestLoop::loop(), "ab12", std::move(h));

    if (!saved.empty())
    {
        tasks->resume(saved);
    }
}

std::string TaskRunnerTrial::add(const std::string& id, std::chrono::hours lasts, const std::string& rule)
{
    fleet::Command c;
    c.id = id;
    c.action = fleet::CommandAction::RunScript;
    c.script.interpreter = "sh";
    c.script.body = "true";
    c.issued = issued;
    c.schedule.emplace();
    c.schedule->name = "Clean up";
    c.schedule->kind = fleet::TaskSchedule::Kind::Every;
    c.schedule->until = issued + lasts;

    if (!rule.empty())
    {
        c.schedule->kind = fleet::TaskSchedule::Kind::Rule;
        c.schedule->rule = fleet::RuleTimes::make(rule, fleet::RuleTimes::dayOf(issued), issued, c.schedule->until);
        UPDRAFT_COMPARE(c.schedule->problem(issued), std::string());
    }

    fleet::ApprovedBy by;
    by.approvers.push_back({ "alex", {}, {} });
    return tasks->add(c, by);
}
