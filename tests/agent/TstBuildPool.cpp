// VMs that exist for one build: what the pool does next with each, against a host and a GitHub made up here. Whatever
// happens, there are never more VMs than a person approved, and never is one deleted that isn't the pool's own.
#include "BuildWorld.h"
#include "support/Test.h"
#include "updraft/base/Text.h"
#include "updraft/build_pool/PoolPlan.h"

#include <array>

using namespace std::chrono_literals;
using Stage = BuildVm::Stage;

class TstBuildPool
{
public:
    void aJobFromBeginningToEnd()
    {
        BuildWorld w;

        w.rounds(6);
        UPDRAFT_COMPARE(w.builds(), 1);

        const std::string first = w.only();

        REQUIRE((w.stage() == Stage::Waiting && w.vm(first)->registered));

        w.job(first);
        w.rounds(6);
        UPDRAFT_COMPARE(w.builds(), 2); // the next one waits already
        w.finish(first);
        w.rounds(6);
        REQUIRE((!w.vm(first) && !w.runner(first)));
        UPDRAFT_COMPARE(w.builds(), 1);
        UPDRAFT_COMPARE(w.pool->record().pools.at("linux").done, std::int64_t(1));
        UPDRAFT_COMPARE(w.pool->standing("linux"), std::string("enough"));

        // as many as are approved and no more, however much there is to do
        for (int i = 0; i < 30; ++i)
        {
            for (auto& [id, r] : w.runners)
            {
                r.busy = true;
            }

            w.round();
        }

        UPDRAFT_COMPARE(w.most, 3);
        UPDRAFT_COMPARE(w.pool->standing("linux"), std::string("full"));
        REQUIRE(w.deletedBusy.empty());
    }

    void aShortJobBetweenTwoLooks()
    {
        BuildWorld w;

        w.rounds(6);

        const std::string first = w.only();

        w.job(first);
        w.finish(first);
        w.rounds(4);
        UPDRAFT_COMPARE(w.pool->record().pools.at("linux").done, std::int64_t(1));
        REQUIRE(!w.vm(first));

        // off with its registration unused is a failure, and not a job
        w.rounds(6);

        const std::string second = w.only();

        w.vm(second)->on = false;
        w.rounds(2);
        UPDRAFT_COMPARE(w.pool->record().pools.at("linux").lastFailure, std::string("runner-ended"));
        UPDRAFT_COMPARE(w.pool->record().pools.at("linux").done, std::int64_t(1));
    }

    void tooLongAJob()
    {
        BuildWorld w;

        w.rounds(6);

        const std::string first = w.only();

        w.job(first);
        w.rounds(2);
        w.round(119min);
        REQUIRE(w.vm(first));
        w.round(2min);
        w.rounds(2);
        REQUIRE(!w.vm(first));

        const PoolState state = w.pool->record().pools.at("linux");

        REQUIRE((state.lastFailure == "overran" && state.stopped.empty() && state.failedInRow == 0));

        // GitHub still believes it is busy: kept in mind until that one agrees, or a day has passed
        REQUIRE(w.runner(first));
        w.round(25h);
        w.rounds(2);

        for (const BuildVm& vm : w.pool->record().vms)
        {
            REQUIRE(vm.name != first);
        }
    }

    void anIdleOneGoesAfterAWhile()
    {
        BuildWorld w;

        w.rounds(6);

        const std::string first = w.only();

        w.githubAway = true;
        w.round(13h);
        w.rounds(3);
        REQUIRE(w.vm(first)); // whether it has just got a job can't be known

        w.githubAway = false;

        w.beforeRemove = [&]
        {
            w.job(first); // just now
        };

        w.round();
        w.beforeRemove = {};
        w.rounds(2);
        REQUIRE(w.vm(first));
        w.finish(first);
        w.rounds(8);
        REQUIRE((!w.vm(first) && w.deletedBusy.empty()));
        UPDRAFT_COMPARE(w.pool->record().pools.at("linux").done, std::int64_t(1));
    }

    void threeFailuresStopIt()
    {
        for (int kind = 0; kind < 3; ++kind)
        {
            BuildWorld w;

            (kind == 0 ? w.copyFails : kind == 1 ? w.guestSilent : w.githubRefuses) = true;

            for (int i = 0; i < 60; ++i)
            {
                w.round(2min);
            }

            const PoolState state = w.pool->record().pools.at("linux");

            UPDRAFT_COMPARE(state.stopped, std::string(kind == 0   ? "copy"
                                                       : kind == 1 ? "guest-silent"
                                                                   : "registration"));
            UPDRAFT_COMPARE(state.failed, std::int64_t(3));
            UPDRAFT_COMPARE(w.pool->standing("linux"), std::string("stopped"));
            UPDRAFT_COMPARE(w.builds(), 0);
            REQUIRE(base::Text::contains(w.log.back(), "stopped after 3") ==
                    w.log.back().starts_with("error: ")); // said once, as an error

            w.copyFails = w.guestSilent = w.githubRefuses = false;
            w.pool->pause("linux", false); // a person lets it go on
            w.rounds(8);
            REQUIRE((w.stage() == Stage::Waiting));
        }
    }

    void githubAwayIsNoFailure()
    {
        BuildWorld w;
        w.githubAway = true;
        int made = 0;

        for (int i = 0; i < 360; ++i) // an hour
        {
            w.round();
        }

        made = w.number - 100;
        REQUIRE_MESSAGE((made >= 2 && made <= 8), made); // longer pauses each time

        const PoolState state = w.pool->record().pools.at("linux");

        REQUIRE((state.stopped.empty() && state.failed == 0));
        UPDRAFT_COMPARE(w.pool->standing("linux"), std::string("github"));
        w.githubAway = false;

        for (int i = 0; i < 20; ++i)
        {
            w.round(2min);
        }

        REQUIRE(w.pool->record().pools.at("linux").away == 0);
        UPDRAFT_COMPARE(w.builds(), 1);
    }

    // Proxmox starts again, or is away for a day: the pool goes on by itself afterwards.
    void theHostAwayIsNoFailure()
    {
        BuildWorld w;
        w.hostAway = true;

        w.rounds(100);
        REQUIRE((w.number == 100 && w.pool->standing("linux") == "host"));
        w.hostAway = false;
        w.rounds(3);
        w.hostAway = true;
        w.round(24h);
        w.hostAway = false;
        w.rounds(8);

        const PoolState state = w.pool->record().pools.at("linux");

        REQUIRE((w.stage() == Stage::Waiting && state.stopped.empty() && state.failed <= 1));
    }

    void pausedChangedRemoved()
    {
        BuildWorld w;

        w.rounds(6);

        const std::string busy = w.only();

        w.job(busy);
        w.rounds(6);
        UPDRAFT_COMPARE(w.builds(), 2);
        REQUIRE(w.pool->pause("linux", true));
        w.rounds(5);
        REQUIRE((w.builds() == 1 && w.vm(busy))); // a job goes on
        UPDRAFT_COMPARE(w.pool->standing("linux"), std::string("paused"));
        w.boot();
        w.rounds(3);
        UPDRAFT_COMPARE(w.builds(), 1); // and it stays so over a restart
        w.pool->pause("linux", false);
        w.rounds(6);
        UPDRAFT_COMPARE(w.builds(), 2);

        // other settings: those that wait are replaced, the job goes on
        std::string idle = w.pool->record().vms.back().name;

        w.pools.at("linux").cpus = 8;
        w.rounds(10);
        REQUIRE((w.vm(busy) && !w.vm(idle) && w.builds() == 2));

        w.pools.clear();
        w.rounds(5);
        REQUIRE((w.vm(busy) && w.builds() == 1));
        w.finish(busy);
        w.rounds(5);
        REQUIRE((w.builds() == 0 && w.pool->record().vms.empty() && w.pool->record().pools.empty()));
        REQUIRE((w.deletedBusy.empty() && w.runners.empty()));
    }

    void nothingWithoutTheDisk()
    {
        BuildWorld w;
        w.free = 5;

        w.rounds(5);
        REQUIRE((w.builds() == 0 && w.pool->standing("linux") == "disk"));
        w.free = 500;
        w.diskFull = true; // what can't be written down isn't done
        w.rounds(5);
        UPDRAFT_COMPARE(w.builds(), 0);
        w.diskFull = false;
        w.rounds(6);
        w.diskFull = true;

        const std::string first = w.only();

        w.job(first);
        w.finish(first);
        w.rounds(10);
        UPDRAFT_COMPARE(w.builds(), 1); // it isn't deleted either
        w.diskFull = false;
        w.rounds(3);
        REQUIRE(!w.vm(first));
    }

    // The power goes at each call in turn, over a whole life of three VMs; then everything is well again.
    void thePowerGoesAnywhere()
    {
        int cuts = 0;

        for (int at = 1; at < 220; ++at)
        {
            BuildWorld w;
            w.cutIn = at;

            live(&w, unsigned(at), 60);
            cuts += w.cutIn == -1 ? 1 : 0;
            settled(&w, at);
        }

        REQUIRE(cuts > 150);
    }

    // And everything at once, by dice.
    void badWeeks()
    {
        for (unsigned seed = 1; seed <= 150; ++seed)
        {
            BuildWorld w;

            w.dice.seed(seed);

            for (int day = 0; day < 12; ++day)
            {
                w.cutIn = int(w.dice() % 40) + 1;
                w.hostAway = w.dice() % 5 == 0;
                w.githubAway = w.dice() % 5 == 0;
                w.diskFull = w.dice() % 9 == 0;
                live(&w, seed * 100 + unsigned(day), 12);
            }

            w.hostAway = w.githubAway = w.diskFull = false;
            w.cutIn = -1;
            settled(&w, int(seed));
        }
    }

    void theRecordIsReadWholeOrNotAtAll()
    {
        BuildWorld w;

        w.rounds(6);

        const auto back = PoolRecord::fromJson(w.disk);

        REQUIRE(back);
        UPDRAFT_COMPARE(back->toJson(), w.disk);

        for (const char* bad : { "", "{}", "[]", R"({"vms":[{}],"pools":{}})", R"({"vms":[],"pools":{"A":{}}})" })
        {
            REQUIRE_MESSAGE(!PoolRecord::fromJson(bad), bad);
        }

        for (const auto& [from, to] :
             std::vector<std::pair<std::string, std::string>>
             {
                 { "build-linux-", "files-" },
                 { "\"stage\":\"waiting\"", "\"stage\":\"new\"" },
                 { "my-org", "my org" }
             })
        {
            const std::string changed = base::Text::replaceAll(w.disk, from, to);

            REQUIRE_MESSAGE(!PoolRecord::fromJson(changed), changed);
        }
    }

    void names()
    {
        const std::string name = BuildVm::newName("linux");

        REQUIRE((BuildVm::isName(name) && name.size() <= 40 && name != BuildVm::newName("linux")));
        REQUIRE(BuildVm::isName(BuildVm::newName("a-b-16-long-name")));

        for (const char* other :
        {
            "build-debian", "files", "build--0123456789ab", "build-linux-0123456789aB", "build-linux0123456789ab",
            "xbuild-linux-0123456789ab"
        })
        {
            REQUIRE_MESSAGE(!BuildVm::isName(other), other);
        }
    }

    void whatAPersonApproves()
    {
        const std::string good =
            R"({"linux":{"template":"build-debian","network":"builds","waiting":1,"at_once":3,"cpus":4,"memory_mib":8192,"max_minutes":120,"github":{"organization":"my-org","runner_group":"basement","labels":["basement-linux"]}}})";
        std::string why;
        const auto pools = PoolSettings::readAll(*base::Json::parse(good), &why);

        REQUIRE_MESSAGE(pools, why);

        const PoolSettings& p = pools->at("linux");

        REQUIRE((p.atOnce == 3 && p.cpus == 4 && p.memoryMib == 8192 && p.runnerGroup == "basement"));
        REQUIRE(PoolSettings::read(p.toJson(), &why) == p);

        for (const auto& [from, to, says] : std::vector<std::array<std::string, 3>>
        {
            { "\"linux\"", "\"Linux\"", "pool's name" },
            { "\"waiting\":1", "\"waiting\":4", "more than at_once" },
            { "\"at_once\":3", "\"at_once\":33", "at_once" },
            { "\"cpus\":4", "\"cpus\":1.5", "cpus" },
            { "\"cpus\":4", "\"cpus\":\"4\"", "cpus" },
            { "\"max_minutes\":120", "\"max_minutes\":1", "max_minutes" },
            { "\"network\":\"builds\",", "", "network" },
            { "my-org", "my-org/../x", "organization" },
            { "[\"basement-linux\"]", "[]", "label" },
            { "basement-linux", "a b", "label" },
            { "\"network\"", "\"run\":1,\"network\"", "unknown field \\\"run" },
            { "\"template\"", "\"hypervisor\":\"fusion\",\"template\"", "hypervisor" }
        })
        {
            why.clear();

            const std::string bad = base::Text::replaceAll(good, from, to);

            REQUIRE_MESSAGE(!PoolSettings::readAll(*base::Json::parse(bad), &why), bad);
            REQUIRE_MESSAGE(base::Text::contains(why, base::Text::replaceAll(says, "\\", "")), why);
        }
    }

private:
    // Jobs come, take a while and end, as the dice say.
    static void live(BuildWorld* w, unsigned seed, int rounds)
    {
        std::mt19937 dice(seed);
        for (int i = 0; i < rounds; ++i)
        {
            std::vector<std::string> over;

            for (auto& [id, r] : w->runners)
            {
                const BuildWorld::Vm* vm = w->vm(r.name);
                if (r.busy && dice() % 4 == 0)
                {
                    over.push_back(r.name);
                }
                else if (vm && vm->on && vm->registered && dice() % 3 == 0)
                {
                    r.busy = true;
                }
            }

            for (const std::string& name : over)
            {
                w->finish(name);
            }

            w->round();
            REQUIRE(w->builds() <= 3);
        }
    }

    static void settled(BuildWorld* w, int which)
    {
        INFO("case ", which);

        for (int i = 0; i < 40; ++i)
        {
            for (const std::string& name : busyOnes(*w))
            {
                w->finish(name);
            }

            w->round(1min);
        }

        REQUIRE(w->most <= 3);
        REQUIRE(w->deletedBusy.empty());
        REQUIRE(w->vms.contains("100/own"));
        UPDRAFT_COMPARE(w->builds(), 1); // none that nobody knows
        UPDRAFT_COMPARE(w->runners.size(), std::size_t(1));
        REQUIRE((w->stage() == Stage::Waiting && w->vm(w->only()) && w->runner(w->only())));
    }

    static std::vector<std::string> busyOnes(const BuildWorld& w)
    {
        std::vector<std::string> out;

        for (const auto& [id, r] : w.runners)
        {
            if (r.busy)
            {
                out.push_back(r.name);
            }
        }

        return out;
    }
};

UPDRAFT_CASE(TstBuildPool, aJobFromBeginningToEnd)
UPDRAFT_CASE(TstBuildPool, aShortJobBetweenTwoLooks)
UPDRAFT_CASE(TstBuildPool, tooLongAJob)
UPDRAFT_CASE(TstBuildPool, anIdleOneGoesAfterAWhile)
UPDRAFT_CASE(TstBuildPool, threeFailuresStopIt)
UPDRAFT_CASE(TstBuildPool, githubAwayIsNoFailure)
UPDRAFT_CASE(TstBuildPool, theHostAwayIsNoFailure)
UPDRAFT_CASE(TstBuildPool, pausedChangedRemoved)
UPDRAFT_CASE(TstBuildPool, nothingWithoutTheDisk)
UPDRAFT_CASE(TstBuildPool, thePowerGoesAnywhere)
UPDRAFT_CASE(TstBuildPool, badWeeks)
UPDRAFT_CASE(TstBuildPool, theRecordIsReadWholeOrNotAtAll)
UPDRAFT_CASE(TstBuildPool, names)
UPDRAFT_CASE(TstBuildPool, whatAPersonApproves)
