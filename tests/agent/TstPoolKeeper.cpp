// The thread that looks after the build pools: what it tells the agent, pausing, a record that can't be read, and that
// it goes on where it was. Then the desk's answers to commands for a pool, and github-setup.
#include "Bench.h"
#include "BuildWorld.h"
#include "GitHubOrg.h"
#include "Posts.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_config/MachineIdentity.h"
#include "updraft/agent_work/GitHubSetup.h"
#include "updraft/agent_work/PoolKeeper.h"
#include "updraft/agent_work/VmDesk.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/state/StateDb.h"

using agent::GitHubSetup;
using agent::PoolKeeper;
using base::Fs;
using base::Json;
using base::Text;
using Op = fleet::VmEntry::Op;
using namespace std::chrono_literals;

class TstPoolKeeper
{
public:
    void oneWaits()
    {
        Bench b;

        b.start();

        const auto done = [](const auto& p)
        {
            return p.waiting == 1;
        };

        REQUIRE(b.until(done));
        REQUIRE((b.keeper->state().pools.at("linux").state == "on" && b.keeper->state().pools.at("linux").most == 3));

        const auto hasDays = [&]
        {
            b.posts.run();

            return b.keeper->state().runnerDays.has_value();
        };

        REQUIRE(::updraft::test::Wait::until(hasDays, 20000));
        REQUIRE((*b.keeper->state().runnerDays >= 18 && *b.keeper->state().runnerDays <= 20));
        b.keeper.reset();

        const std::string name = PoolRecord::fromJson(*Fs::readFile(b.file(), 1 << 20))->vms.front().name;

        UPDRAFT_COMPARE(b.world.builds(), 1);
        b.start(); // again: the same one

        const auto l1 = [](const auto& p)
        {
            return p.waiting == 1;
        };

        REQUIRE(b.until(l1));
        b.keeper.reset();
        REQUIRE(b.world.vm(name));
        UPDRAFT_COMPARE(b.world.builds(), 1);
    }

    void pausedAndOn()
    {
        Bench b;

        b.paused["linux"] = true;

        b.start();

        const auto done = [](const auto& p)
        {
            return p.state == "paused" && p.waiting + p.starting == 0;
        };

        REQUIRE(b.until(done));
        b.keeper->pause("linux", false);

        const auto l1 = [](const auto& p)
        {
            return p.state == "on" && p.waiting == 1;
        };

        REQUIRE(b.until(l1));
        b.keeper->pause("linux", true);

        const auto l2 = [](const auto& p)
        {
            return p.state == "paused" && p.waiting == 0;
        };

        REQUIRE(b.until(l2));
        b.keeper.reset();

        // It was told to go on, and the agent ended before its thread had heard of it.
        b.paused.clear();
        b.start();

        const auto l3 = [](const auto& p)
        {
            return p.state == "on" && p.waiting == 1;
        };

        REQUIRE(b.until(l3));
    }

    void threeFailuresStopIt()
    {
        Bench b;

        b.world.copyFails = true;

        b.start();

        const auto done = [](const auto& p)
        {
            return p.state == "stopped";
        };

        REQUIRE(b.until(done));

        const fleet::PoolReport told = b.keeper->state().pools.at("linux");

        REQUIRE((told.last == "copy" && !told.at.empty() && told.failed == 3));
        b.keeper.reset();
        b.world.copyFails = false;
        b.start(); // a restart is no person's word

        const auto l1 = [](const auto& p)
        {
            return p.state == "stopped";
        };

        REQUIRE(b.until(l1));
        b.keeper->pause("linux", false);

        const auto l2 = [](const auto& p)
        {
            return p.state == "on" && p.waiting == 1;
        };

        REQUIRE(b.until(l2));
    }

    void withoutAKeyNothingIsMade()
    {
        Bench b;

        b.hasKey = false;

        b.start();

        const auto done = [](const auto& p)
        {
            return p.state == "key";
        };

        REQUIRE(b.until(done));
        b.keeper.reset();
        UPDRAFT_COMPARE(b.world.builds(), 0);
    }

    void aRecordThatCannotBeRead()
    {
        Bench b;

        REQUIRE(Fs::writeFileAtomic(b.file(), "{\"vms\":[{}]}", Fs::Access::Private));
        REQUIRE(PoolKeeper::isLeft(b.file()));
        b.start();

        const auto done = [](const auto& p)
        {
            return p.state == "record";
        };

        REQUIRE(b.until(done));
        b.keeper.reset();
        UPDRAFT_COMPARE(b.world.builds(), 0);
        REQUIRE((b.said.size() == 1 && Text::contains(b.said[0], "can't be read")));
        UPDRAFT_COMPARE(*Fs::readFile(b.file(), 1000), std::string("{\"vms\":[{}]}")); // for a person to look at
    }

    void noPoolAnyMoreClearsUp()
    {
        Bench b;

        b.start();

        const auto done = [](const auto& p)
        {
            return p.waiting == 1;
        };

        REQUIRE(b.until(done));
        b.keeper.reset();
        REQUIRE(PoolKeeper::isLeft(b.file()));
        b.world.pools.clear();
        b.start();

        const auto isGone = [&]
        {
            return !PoolKeeper::isLeft(b.file());
        };

        REQUIRE(::updraft::test::Wait::until(isGone, 20000));
        b.keeper.reset();
        UPDRAFT_COMPARE(b.world.builds(), 0);
    }

    void numbersAloneAreNotToldEachTime()
    {
        Bench b;

        b.start();

        const auto done = [](const auto& p)
        {
            return p.waiting == 1;
        };

        REQUIRE(b.until(done));
        b.keeper.reset();

        const int seconds = int((b.world.clock - base::Time::parseIso("2027-01-02T08:00:00Z").value()) / 1s);

        REQUIRE(b.changes <= seconds / 60 + 4);
    }

    void aReport()
    {
        fleet::PoolReport r;
        r.state = "stopped";
        r.last = "guest-silent";
        r.at = "2027-01-02T08:00:00Z";
        r.starting = r.waiting = r.working = r.leaving = r.most = 32;
        r.done = r.failed = std::int64_t(1) << 40;

        REQUIRE(r.toText().size() <= 120); // as long as a fact may be
        r.done = r.failed = 12;
        REQUIRE(fleet::PoolReport::fromText(r.toText()) == r);
        REQUIRE(fleet::PoolReport::fromText(fleet::PoolReport().toText()) == fleet::PoolReport());

        for (const char* bad :
             {
                 "", "state=on", "state=on vms=1/2/3/4 done=1 failed=1", "state=on vms=1/2/3/4/-5 done=1 failed=1",
                 "state=<b> vms=1/2/3/4/5 done=1 failed=1", "state=on last=copy vms=1/2/3/4/5 done=1 failed=1",
                 "state=on state=on vms=1/2/3/4/5 done=1 failed=1", "state=on vms=1/2/3/4/5 done=x failed=1"
             })
        {
            REQUIRE_MESSAGE(!fleet::PoolReport::fromText(bad), bad);
        }

        for (const char* state : { "paused", "stopped", "disk", "host", "github", "key", "record" })
        {
            REQUIRE_MESSAGE(!fleet::PoolReport::stateReason(state).empty(), state);
        }

        for (const char* code :
             { "copy", "start", "guest-silent", "registration", "handover", "runner-ended", "overran" })
        {
            REQUIRE_MESSAGE(!fleet::PoolReport::failureText(code).empty(), code);
        }
    }

    // Commands for a pool, through the desk. No Proxmox answers here, and none is asked for the answer.
    void commandsForAPool()
    {
        ::updraft::test::TempDir dir;
        StateDb db;

        REQUIRE(db.open(dir.filePath("state.db")));

        agent::AgentConfig config;
        config.stateDir = dir.path();
        config.vms.enabled = true;
        config.vms.manageOthers = true;
        config.vms.hypervisors = { "proxmox" };
        config.vms.proxmox.url = "https://127.0.0.1:1";
        config.pools = BuildWorld().pools;

        Posts posts;
        std::vector<Json> sent;
        const agent::MachineIdentity identity(dir.path());

        agent::CommandReports::Host to
        {
            []
            {
                return std::string("m");
            },
            [&](const Json& j)
            {
                sent.push_back(j);
            },
            [](const std::string&, const std::string&) {},
            [](const std::string&, const std::string&) {}
        };

        agent::CommandReports reports(identity, std::move(to));
        const auto l1 = [] {};
        const auto l2 = [](const std::string&, const std::string&) {};
        agent::VmDesk desk(config, db, posts, reports, { l1, l2 });

        desk.begin();
        UPDRAFT_COMPARE(desk.refusal(entries({ { Op::PausePool, "linux" } })), std::string());
        UPDRAFT_COMPARE(desk.refusal(entries({ { Op::PausePool, "windows" } })), std::string("no-pool"));
        UPDRAFT_COMPARE(desk.refusal(entries({ { Op::PausePool, "linux" }, { Op::Start, "files" } })),
                        std::string("pools-alone"));
        UPDRAFT_COMPARE(desk.refusal(entries({ { Op::Start, "build-linux-0123456789ab" } })), std::string("not-ours"));
        UPDRAFT_COMPARE(desk.refusal(entries({ { Op::Adopt, "build-linux-0123456789ab" } })), std::string("build-vm"));

        fleet::Command command;
        command.id = "c1";
        command.vms = entries({ { Op::PausePool, "linux" } });

        REQUIRE(desk.start(command));
        REQUIRE((sent.size() == 1 && sent[0]["outcome"].asString() == "applied"));
        UPDRAFT_COMPARE(db.setting("vms.paused_pools"), std::string("[\"linux\"]"));
        command.vms = entries({ { Op::ResumePool, "linux" } });
        REQUIRE(desk.start(command));
        UPDRAFT_COMPARE(db.setting("vms.paused_pools"), std::string("[]"));
    }

    void gitHubSetup()
    {
        GitHubOrg org;
        std::vector<std::string> log;
        std::string why;

        const auto run = [&](GitHubSetup::Options o, const std::string& config)
        {
            const auto send =
                [&](const std::string& m, const std::string& p, const std::string& b, const std::string& t)
            {
                return org.run(m, p, b, t);
            };

            why.clear();

            const auto now = [&]
            {
                return org.clock;
            };

            const auto l1 = [&](const std::string& l)
            {
                log.push_back(l);
            };

            return GitHubSetup(std::move(o), send, now, l1).run(config, &why);
        };

        const GitHubSetup::Options good
        {
            "my-org",
            "Iv23abc",
            org.key,
            "basement"
        };

        const auto made = run(good, R"({"vms":{"enabled":true},"scope":"system"})");

        REQUIRE_MESSAGE(made, why);

        const auto json = Json::parse(*made);

        REQUIRE(((*json)["vms"]["github"]["app"].asString() == good.app && (*json)["vms"]["enabled"].asBool() &&
                 (*json)["vms"]["github"]["key"].asString() == org.key && (*json)["scope"].asString() == "system"));
        REQUIRE(!Text::contains(Text::join(log, "\n"), "PRIVATE"));
        REQUIRE(!Text::contains(Text::join(log, "\n"), "warning"));
        org.isPublic = true;
        REQUIRE((run(good, "{}") && Text::contains(Text::join(log, "\n"), "stranger")));

        for (const int wrong : { 0, 1, 2, 3 })
        {
            GitHubSetup::Options o = good;

            (wrong == 0 ? o.organization : wrong == 1 ? o.app : wrong == 2 ? o.key : o.group) = "no such/thing\n";
            REQUIRE((!run(o, "{}") && !why.empty()));
        }

        org.noRight = true;
        REQUIRE((!run(good, "{}") && !why.empty()));
        REQUIRE((!run(good, "[") && !why.empty()));
    }

private:
    static fleet::Vms entries(const std::vector<std::pair<Op, std::string>>& all)
    {
        fleet::Vms out;

        for (const auto& [op, name] : all)
        {
            fleet::VmEntry e;
            e.op = op;
            e.name = name;
            e.hypervisor = op == Op::Adopt ? "proxmox" : "";

            out.vms.push_back(std::move(e));
        }

        return out;
    }
};

UPDRAFT_CASE(TstPoolKeeper, oneWaits)
UPDRAFT_CASE(TstPoolKeeper, pausedAndOn)
UPDRAFT_CASE(TstPoolKeeper, threeFailuresStopIt)
UPDRAFT_CASE(TstPoolKeeper, withoutAKeyNothingIsMade)
UPDRAFT_CASE(TstPoolKeeper, aRecordThatCannotBeRead)
UPDRAFT_CASE(TstPoolKeeper, noPoolAnyMoreClearsUp)
UPDRAFT_CASE(TstPoolKeeper, numbersAloneAreNotToldEachTime)
UPDRAFT_CASE(TstPoolKeeper, aReport)
UPDRAFT_CASE(TstPoolKeeper, commandsForAPool)
UPDRAFT_CASE(TstPoolKeeper, gitHubSetup)
