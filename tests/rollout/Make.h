// +--------------------------------------------------------------------------------------------------+
// | File:        Make.h                                                                              |
// | Description: Short ways to write the rings and plans of rollouts in tests.                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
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
        Plan p;
        p.id = "rollout-0123456789abcdef";
        p.name = "A rollout";
        p.server = "http://127.0.0.1:1";
        p.created = kT0;
        p.rings = std::move(rings);
        return p;
    }

    static Plan version(std::vector<Ring> rings = { ring(5), ring(25), ring(100) })
    {
        Plan p = base(std::move(rings));
        p.version = VersionChange{ "acme-app", "2.1.0", "stable", "/srv/channels.json" };
        return p;
    }

    static Plan script(std::vector<Ring> rings = { ring(5), ring(25), ring(100) })
    {
        Plan p = base(std::move(rings));
        CommandChange c;
        c.command.action = fleet::CommandAction::RunScript;
        c.command.script.interpreter = "sh";
        c.command.script.body = "echo \"hi\"\n";
        c.command.script.args = { "a b" };

        c.command.script.checks =
        {
            {
                "ok",
                fleet::ScriptCheck::Kind::ExitCode,
                "0",
                {}
            }
        };

        p.command = std::move(c);
        return p;
    }

    static ApprovedRing record(base::TimePoint at, std::int64_t mark = 0)
    {
        ApprovedRing r;
        r.at = at;
        r.mark = mark;
        r.policySerial = mark + 1;
        return r;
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
        Inventory::Machine m;
        m.id = id;
        m.offline = offline;
        m.groups = std::move(groups);
        m.products["acme-app"] = { installed, "stable" };
        return m;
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
