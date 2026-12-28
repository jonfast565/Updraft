// +--------------------------------------------------------------------------------------------------+
// | File:        Make.h                                                                              |
// | Description: Short ways to write the rings and plans of rollouts in tests.                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/CommandAction.h"
#include "updraft/rollout/Answer.h"
#include "updraft/rollout/ApprovedRing.h"
#include "updraft/rollout/CommandChange.h"
#include "updraft/rollout/Inventory.h"
#include "updraft/rollout/Observation.h"
#include "updraft/rollout/Plan.h"

#include <string>
#include <vector>

// Plans, answers and fleets for the staged rollout suites, built in a line or two.
namespace rollouttest
{

using namespace updraft;
using namespace updraft::rollout;
using std::chrono::hours;
using std::chrono::minutes;
inline const base::TimePoint kT0 = *base::Time::parseIso("2026-12-20T10:00:00Z");

class Make
{
public:
    static Ring ring(int percent, int soakMinutes = 240, int maxFail = 20, int minResults = 3)
    {
        return { { percent, {} }, soakMinutes, { maxFail, minResults } };
    }

    static Ring groups(std::vector<std::string> g, int soakMinutes = 240, int maxFail = 20, int minResults = 3)
    {
        return { { 0, std::move(g) }, soakMinutes, { maxFail, minResults } };
    }

    static Plan base(std::vector<Ring> rings)
    {
        Plan plan;
        plan.id = "rollout-0123456789abcdef";
        plan.name = "A rollout";
        plan.server = "http://127.0.0.1:1";
        plan.created = kT0;
        plan.rings = std::move(rings);

        return plan;
    }

    static Plan version(std::vector<Ring> rings = { ring(5), ring(25), ring(100) })
    {
        Plan plan = base(std::move(rings));
        plan.version = VersionChange{ "acme-app", "2.1.0", "stable", "/srv/channels.json" };

        return plan;
    }

    static Plan script(std::vector<Ring> rings = { ring(5), ring(25), ring(100) })
    {
        Plan plan = base(std::move(rings));
        CommandChange change;
        change.command.action = fleet::CommandAction::RunScript;
        change.command.script.interpreter = "sh";
        change.command.script.body = "echo \"hi\"\n";
        change.command.script.args = { "a b" };

        change.command.script.checks =
        {
            {
                "ok",
                fleet::ScriptCheck::Kind::ExitCode,
                "0",
                {}
            }
        };

        plan.command = std::move(change);
        return plan;
    }

    static ApprovedRing record(base::TimePoint at, std::int64_t mark = 0)
    {
        ApprovedRing approvedRing;
        approvedRing.at = at;
        approvedRing.mark = mark;
        approvedRing.policySerial = mark + 1;

        return approvedRing;
    }

    static std::string id(int n)
    {
        const std::string hex = std::to_string(n);

        return std::string(16 - hex.size(), '0') + hex;
    }

    static void answers(Observation* o, int ring, Answer::Outcome outcome, int count, base::TimePoint at)
    {
        for (int i = 0; i < count; ++i)
        {
            o->answers.push_back({ id(int(o->answers.size())), ring, outcome, at, {} });
        }
    }

    static Inventory::Machine machine(const std::string& id, std::vector<std::string> groups = {},
                                      const std::string& installed = "2.0.0", bool offline = false)
    {
        Inventory::Machine currentMachine;
        currentMachine.id = id;
        currentMachine.offline = offline;
        currentMachine.groups = std::move(groups);
        currentMachine.products["acme-app"] = { installed, "stable" };

        return currentMachine;
    }

    static Inventory fleet(int n)
    {
        Inventory inv;

        for (int i = 0; i < n; ++i)
        {
            inv.machines.push_back(
                machine(id(i), i % 10 == 0 ? std::vector<std::string>{ "lab" } : std::vector<std::string>{}));
        }

        return inv;
    }
};

} // namespace rollouttest
