// Staged rollouts: the state machine, who is in which ring, and the plan file. No server, no files, no clock.
#include "RolloutFixture.h"

#include "updraft/model/Policy.h"

#include "Test.h"

#include <algorithm>
#include <set>

using namespace rollouttest;
using Outcome = Answer::Outcome;

namespace
{

// One ring signed at kT0, seen at `now`.
Observation seen(base::TimePoint now, std::vector<int> reach = { 10 })
{
    Observation o;
    o.now = now;
    o.reach = std::move(reach);
    return o;
}

Plan started(int ringsApproved = 1)
{
    Plan p = Make::version();

    for (int i = 0; i < ringsApproved; ++i)
    {
        p.approvedRings.push_back(Make::record(kT0 + hours(10 * i), i * 100));
    }

    return p;
}

} // namespace

class TstRollout
{
public:
    void aNewPlanIsReadyForItsFirstRingOnly()
    {
        const Verdict v = Judge::evaluate(Make::version(), seen(kT0, {}));
        REQUIRE(v.phase == Phase::Ready);
        UPDRAFT_COMPARE(v.next, 0);
        REQUIRE(v.canApprove());
        REQUIRE(!v.canOverride());
        REQUIRE(v.rings[0].state == RingState::State::Next);
        REQUIRE(v.rings[1].state == RingState::State::Planned);
    }

    void tooFewResultsAreNotJudgedEvenWhenTheyAllFail()
    {
        const Plan p = started();
        Observation o = seen(kT0 + hours(100));
        Make::answers(&o, 0, Outcome::Failed, 2, kT0 + hours(1));
        Verdict v = Judge::evaluate(p, o);
        REQUIRE(v.phase == Phase::Waiting); // however long ago it was signed
        REQUIRE(!v.canApprove());
        REQUIRE(v.canOverride());
        UPDRAFT_COMPARE(v.rings[0].waiting, 8);
        REQUIRE(v.reason.find("2 of the 3 results") != std::string::npos);
        Make::answers(&o, 0, Outcome::Failed, 1, kT0 + hours(1));
        v = Judge::evaluate(p, o);
        REQUIRE(v.phase == Phase::Halted);
        REQUIRE(v.newHalt);
    }

    void unknownNeverCountsAsHealthy()
    {
        const Plan p = started();
        Observation o = seen(kT0 + hours(100));
        Make::answers(&o, 0, Outcome::Healthy, 2, kT0 + hours(1));
        Make::answers(&o, 0, Outcome::Waiting, 5, kT0 + hours(1));
        Make::answers(&o, 0, Outcome::Refused, 1, kT0 + hours(1));
        const Verdict v = Judge::evaluate(p, o);
        REQUIRE(v.phase == Phase::Waiting);
        UPDRAFT_COMPARE(v.rings[0].healthy, 2);
        UPDRAFT_COMPARE(v.rings[0].refused, 1);
        UPDRAFT_COMPARE(v.rings[0].waiting, 7);
    }

    void theGuardRailIsPassedOnlyAboveItsRate()
    {
        const Plan p = started(); // at most 20%
        Observation o = seen(kT0 + hours(2));
        Make::answers(&o, 0, Outcome::Healthy, 8, kT0 + hours(1));
        Make::answers(&o, 0, Outcome::Failed, 2, kT0 + hours(1));
        REQUIRE(Judge::evaluate(p, o).phase == Phase::Soaking); // exactly 20%
        Make::answers(&o, 0, Outcome::Failed, 1, kT0 + hours(1));
        const Verdict v = Judge::evaluate(p, o);
        REQUIRE(v.phase == Phase::Halted);
        UPDRAFT_COMPARE(v.haltedRing, 0);
        REQUIRE(v.reason.find("3 of the 11 machines that answered failed (27%); the guard rail allows 20%") !=
                std::string::npos);
        Plan strict = p;
        strict.rings[0].guard.maxFailurePercent = 0;
        o.answers.resize(9); // 8 healthy, 1 failed
        REQUIRE(Judge::evaluate(strict, o).phase == Phase::Halted);
    }

    // The healthy hours start when there are enough answers, not when the ring was signed.
    void theSoakCountsFromTheAnswerThatMadeItJudgeable()
    {
        const Plan p = started();
        Observation o = seen(kT0 + hours(7));
        Make::answers(&o, 0, Outcome::Healthy, 2, kT0 + hours(1));
        Make::answers(&o, 0, Outcome::Healthy, 1, kT0 + hours(5));
        Make::answers(&o, 0, Outcome::Healthy, 4, kT0 + hours(6)); // later ones don't start it again
        Verdict v = Judge::evaluate(p, o);
        REQUIRE(v.phase == Phase::Soaking);
        REQUIRE(v.left == hours(2));
        o.now = kT0 + hours(9) - std::chrono::seconds(1);
        REQUIRE(Judge::evaluate(p, o).phase == Phase::Soaking);
        o.now = kT0 + hours(9);
        v = Judge::evaluate(p, o);
        REQUIRE(v.phase == Phase::Ready);
        UPDRAFT_COMPARE(v.next, 1);
        REQUIRE(v.rings[0].state == RingState::State::Passed);
    }

    void aFailureLateInTheSoakHalts()
    {
        const Plan p = started();
        Observation o = seen(kT0 + hours(4) + minutes(55));
        Make::answers(&o, 0, Outcome::Healthy, 4, kT0 + hours(1));
        REQUIRE(Judge::evaluate(p, o).phase == Phase::Soaking);
        o.answers[0].outcome = o.answers[1].outcome = Outcome::Failed; // two went back after all
        REQUIRE(Judge::evaluate(p, o).phase == Phase::Halted);
        o.now = kT0 + hours(50);
        REQUIRE(Judge::evaluate(p, o).phase == Phase::Halted); // the soak running out changes nothing
    }

    void aLateFailureInAnEarlierRingIsNotHiddenByALargerOne()
    {
        const Plan p = started(2);
        Observation o = seen(kT0 + hours(11), { -1, 1000 });
        Make::answers(&o, 0, Outcome::Healthy, 6, kT0 + hours(1));
        Make::answers(&o, 0, Outcome::Failed, 4, kT0 + hours(10) + minutes(30));
        Make::answers(&o, 1, Outcome::Healthy, 900, kT0 + hours(10) + minutes(40));
        const Verdict v = Judge::evaluate(p, o);
        REQUIRE(v.phase == Phase::Halted);
        UPDRAFT_COMPARE(v.haltedRing, 0);
        REQUIRE(!v.canApprove());
        REQUIRE(!v.rings[0].waitingKnown);
    }

    void aClockGoingBackwardsNeverShortensTheSoak()
    {
        const Plan p = started();
        Observation o = seen(kT0 - hours(24 * 365));
        Make::answers(&o, 0, Outcome::Healthy, 5, kT0 + hours(1));
        Verdict v = Judge::evaluate(p, o);
        REQUIRE(v.phase == Phase::Soaking);
        REQUIRE(v.left == hours(4));

        for (Answer& a : o.answers)
        {
            a.at = kT0 - hours(1000); // answers dated before the signature count from the signature
        }

        o.now = kT0 + hours(3);
        v = Judge::evaluate(p, o);
        REQUIRE(v.phase == Phase::Soaking);
        REQUIRE(v.left == hours(1));
    }

    void machinesLeavingTakeTheirAnswersWithThem()
    {
        const Plan p = started();
        Observation o = seen(kT0 + hours(6));
        Make::answers(&o, 0, Outcome::Healthy, 3, kT0 + hours(1));
        REQUIRE(Judge::evaluate(p, o).phase == Phase::Ready);
        o.answers[2].outcome = Outcome::Waiting; // went offline
        REQUIRE(Judge::evaluate(p, o).phase == Phase::Waiting);
        o.answers.pop_back(); // gone from the fleet
        const Verdict v = Judge::evaluate(p, o);
        REQUIRE(v.phase == Phase::Waiting);
        UPDRAFT_COMPARE(v.rings[0].waiting, 8);
    }

    // A halt is remembered: a machine that recovers, or healthy answers piling up, do not lift it.
    void aRecordedHaltStaysUntilAnOverride()
    {
        Plan p = started();
        Observation o = seen(kT0 + hours(2));
        Make::answers(&o, 0, Outcome::Healthy, 2, kT0 + hours(1));
        Make::answers(&o, 0, Outcome::Failed, 2, kT0 + hours(1));
        REQUIRE(Judge::record(&p, o));
        REQUIRE(p.halt);
        UPDRAFT_COMPARE(p.events.size(), std::size_t(1));
        const std::string reason = p.halt->reason;
        Make::answers(&o, 0, Outcome::Healthy, 200, kT0 + hours(2));
        o.now = kT0 + hours(100);
        Verdict v = Judge::evaluate(p, o);
        REQUIRE(v.phase == Phase::Halted);
        REQUIRE(!v.newHalt);
        UPDRAFT_COMPARE(v.reason, reason);
        REQUIRE(!Judge::record(&p, o));                            // nothing new to write
        const auto back = PlanCodec::decode(PlanCodec::encode(p)); // nor does closing the console
        REQUIRE(back);
        REQUIRE(Judge::evaluate(*back, o).phase == Phase::Halted);
    }

    void anOverrideAcceptsTheFailuresSeenAndNoMore()
    {
        Plan p = started();
        Observation o = seen(kT0 + hours(2));
        Make::answers(&o, 0, Outcome::Healthy, 2, kT0 + hours(1));
        Make::answers(&o, 0, Outcome::Failed, 2, kT0 + hours(1));
        const Verdict halted = Judge::evaluate(p, o);
        UPDRAFT_COMPARE(halted.failures(), (std::vector<int>{ 2 }));
        ApprovedRing next = Make::record(kT0 + hours(2), 100);
        next.override = Override{ "known bad disks", "halted", halted.failures() };
        p.approvedRings.push_back(next);
        o.reach = { -1, 40 };
        REQUIRE(Judge::evaluate(p, o).phase == Phase::Waiting);
        Make::answers(&o, 0, Outcome::Failed, 1, kT0 + hours(3));
        const Verdict v = Judge::evaluate(p, o);
        REQUIRE(v.phase == Phase::Halted);
        UPDRAFT_COMPARE(v.haltedRing, 0);
    }

    void theLastRingIsJudgedTooAndThenItIsDone()
    {
        Plan p = started(3);
        Observation o = seen(kT0 + hours(21), { -1, -1, 10 });
        REQUIRE(Judge::evaluate(p, o).phase == Phase::Waiting);
        Make::answers(&o, 2, Outcome::Healthy, 5, kT0 + hours(20) + minutes(10));
        REQUIRE(Judge::evaluate(p, o).phase == Phase::Soaking);
        Observation bad = o;
        Make::answers(&bad, 2, Outcome::Failed, 5, kT0 + hours(21));
        const Verdict halted = Judge::evaluate(p, bad);
        REQUIRE(halted.phase == Phase::Halted);
        REQUIRE(!halted.canOverride()); // there is no further ring to go on to
        REQUIRE(Judge::haltNote(p).find("nothing left to stop") != std::string::npos);
        REQUIRE(Judge::haltNote(started(2)).find("stops further rings") != std::string::npos);
        o.now = kT0 + hours(30);
        REQUIRE(Judge::evaluate(p, o).phase == Phase::Done);
        REQUIRE(Judge::record(&p, o));
        REQUIRE(p.finished);
        REQUIRE(Judge::evaluate(p, bad).phase == Phase::Done);
    }

    void aCommandThatNeverArrivedIsTakenOutAfterAGraceTime()
    {
        Plan p = Make::script({ Make::ring(50), Make::ring(100) });
        ApprovedRing r;
        r.at = kT0;

        r.sends =
        {
            {
                "cmd-a",
                { Make::id(1) },
                false
            },
            {
                "cmd-b",
                { Make::id(2) },
                false
            }
        };

        p.approvedRings.push_back(r);
        Observation o = seen(kT0 + minutes(5), { 2 });
        o.known = { "cmd-a" };
        REQUIRE(Judge::record(&p, o));
        REQUIRE(p.approvedRings[0].sends[0].confirmed);
        UPDRAFT_COMPARE(p.approvedRings[0].sends.size(), std::size_t(2)); // it may still be on its way
        o.now = kT0 + minutes(11);
        REQUIRE(Judge::record(&p, o));
        UPDRAFT_COMPARE(p.addressed(), (std::vector<std::string>{ Make::id(1) }));
        // all of a ring lost: it is unsigned again, and a halt it had overridden is back
        Plan q = p;
        ApprovedRing second;
        second.at = kT0 + hours(1);

        second.sends =
        {
            {
                "cmd-c",
                { Make::id(3) },
                false
            }
        };

        second.override = Override
        {
            "x",
            "halted",
            {
                0
            }
        };

        q.approvedRings.push_back(second);
        Judge::forgetSends(&q, { "cmd-c" }, kT0 + hours(1));
        UPDRAFT_COMPARE(q.approvedRings.size(), std::size_t(1));
        REQUIRE(q.halt);
    }

    void aRingThatAddsNobodyWaitsForAPerson()
    {
        Plan p = Make::script();
        ApprovedRing r;
        r.at = kT0;
        p.approvedRings.push_back(r);
        const Verdict v = Judge::evaluate(p, seen(kT0 + hours(99), { 0 }));
        REQUIRE(v.phase == Phase::Waiting);
        REQUIRE(v.canOverride());
        REQUIRE(v.reason.find("nothing to judge") != std::string::npos);
    }

    // ------------------------------------------------------------------------------------------------ membership

    void commandRingsOnlyEverAddMachines()
    {
        const Plan p = Make::script({ Make::groups({ "lab" }), Make::ring(5), Make::ring(25), Make::ring(100) });
        const Inventory inv = Make::fleet(500);
        std::set<std::string> before;

        for (int i = 0; i < 4; ++i)
        {
            const auto now = Members::through(p, i, inv);
            const std::set<std::string> set(now.begin(), now.end());
            REQUIRE(std::includes(set.begin(), set.end(), before.begin(), before.end()));
            before = set;
        }

        UPDRAFT_COMPARE(before.size(), std::size_t(500));
        UPDRAFT_COMPARE(Members::through(p, 0, inv).size(), std::size_t(50));
        // asked again, and with other machines around: the same choice
        Inventory more = inv;

        for (int i = 500; i < 700; ++i)
        {
            more.machines.push_back(Make::machine(Make::id(i)));
        }

        std::reverse(more.machines.begin(), more.machines.end());

        const auto small = Members::through(p, 2, inv), large = Members::through(p, 2, more);
        for (const std::string& m : small)
        {
            REQUIRE(std::find(large.begin(), large.end(), m) != large.end());
        }
    }

    void aMachineIsNeverSentTheSameJobTwice()
    {
        Plan p = Make::script();
        const Inventory inv = Make::fleet(400);
        std::set<std::string> all;

        for (int i = 0; i < 3; ++i)
        {
            ApprovedRing r;

            r.sends =
            {
                {
                    "cmd-" + std::to_string(i),
                    Members::added(p, i, inv),
                    true
                }
            };

            for (const std::string& m : r.sends[0].machines)
            {
                REQUIRE(all.insert(m).second);
            }

            p.approvedRings.push_back(r);
        }

        UPDRAFT_COMPARE(all.size(), std::size_t(400));
        Inventory joined = inv;
        joined.machines.push_back(Make::machine("ffffffffffffffff"));
        UPDRAFT_COMPARE(Members::added(p, 2, joined), (std::vector<std::string>{ "ffffffffffffffff" }));
    }

    // The policy a version plan writes, resolved by the agents' own code on their raw ids.
    void policyRingsOnlyEverAddMachines()
    {
        const auto policy = [](const std::string& pct, const std::string& pins)
        {
            const auto p = Policy::fromJson(
                R"({"serial":1,"products":{"acme-app":{"channels":{"stable":{"version":"2.1.0","previous":"2.0.0","rollout_pct":)" +
                pct + "}}" + pins + "}}}");
            REQUIRE(p);
            return *p;
        };

        const std::string pin = R"(,"pins":{"host-group:lab":"2.1.0"})";
        std::set<int> before;

        for (const Policy& p : { policy("0", pin), policy("5", pin), policy("25", pin), policy("100", "") })
        {
            std::set<int> now;

            for (int i = 0; i < 1000; ++i)
            {
                ResolveContext c;
                c.product = "acme-app";
                c.machineId = "raw-" + std::to_string(i);

                if (i % 50 == 0)
                {
                    c.hostGroups = { "lab" };
                }

                c.installed = base::Version(2, 0, 0);

                if (p.resolve(c).target == base::Version(2, 1, 0))
                {
                    now.insert(i);
                }
            }

            REQUIRE(std::includes(now.begin(), now.end(), before.begin(), before.end()));
            REQUIRE(now.size() > before.size());
            before = now;
        }

        UPDRAFT_COMPARE(before.size(), std::size_t(1000));
    }

    void reachAndItsWarnings()
    {
        const Inventory inv = Make::fleet(200); // 20 in lab
        const Plan p = Make::version({ Make::groups({ "lab" }), Make::ring(5), Make::ring(100) });
        const auto lab = Members::reachOf(p, 0, inv), five = Members::reachOf(p, 1, inv),
                   rest = Members::reachThrough(p, 2, inv);
        UPDRAFT_COMPARE(lab.text(), std::string("20"));
        UPDRAFT_COMPARE(five.text(), std::string("about 9")); // 5% of the other 180
        UPDRAFT_COMPARE(rest.text(), std::string("200"));
        REQUIRE(Members::warnings(p, inv).empty());
        const auto few = Members::warnings(Make::version(), Make::fleet(10));
        REQUIRE(few.size() == 2); // 5% and 25% of ten machines
        REQUIRE(few[0].find("Ring 1") != std::string::npos);
    }

    // ------------------------------------------------------------------------------------------------ evidence

    void reportsBecomeOutcomes()
    {
        Plan p = Make::version();
        p.approvedRings = { Make::record(kT0, 10), Make::record(kT0 + hours(5), 50) };
        Inventory inv;

        inv.machines =
        {
            Make::machine("ok", {}, "2.1.0"), Make::machine("ok2", {}, "2.1.0"),
            Make::machine("offline", {}, "2.1.0", true), Make::machine("moved", {}, "2.2.0"),
            Make::machine("health", {}, "2.1.0"), Make::machine("silent", {}, "2.1.0"),
            Make::machine("old", {}, "2.0.0")
        };

        const auto reply = base::Json::parse(R"({"now":"2026-12-20T16:00:00Z","mark":90,"results":[
            {"machine":"ok","first":11,"outcome":"succeeded","code":"","at":"2026-12-20T11:00:00Z"},
            {"machine":"ok2","first":51,"outcome":"succeeded","code":"","at":"2026-12-20T15:30:00Z"},
            {"machine":"offline","first":12,"outcome":"succeeded","code":"","at":"2026-12-20T11:00:00Z"},
            {"machine":"moved","first":13,"outcome":"succeeded","code":"","at":"2026-12-20T11:00:00Z"},
            {"machine":"unlisted","first":13,"outcome":"succeeded","code":"","at":"2026-12-20T11:00:00Z"},
            {"machine":"health","first":14,"outcome":"failed","code":"health","at":"2026-12-20T11:00:00Z"},
            {"machine":"back","first":15,"outcome":"rolledback","code":"","at":"2026-12-20T11:00:00Z"},
            {"machine":"stopped","first":16,"outcome":"failed","code":"cancelled","at":"2026-12-20T11:00:00Z"},
            {"machine":"held","first":17,"outcome":"awaiting-approval","code":"","at":"2026-12-20T11:00:00Z"},
            {"machine":"odd","first":18,"outcome":"exploded","code":"","at":"2026-12-20T11:00:00Z"}]})");
        const auto o = Evidence::read(p, *reply, inv);
        REQUIRE(o);
        std::map<std::string, Answer> by;

        for (const Answer& a : o->answers)
        {
            by[a.machine] = a;
        }

        REQUIRE(by["ok"].outcome == Outcome::Healthy);
        UPDRAFT_COMPARE(by["ok"].ring, 0);
        UPDRAFT_COMPARE(by["ok2"].ring, 1); // it first tried after the second ring was signed

        for (const char* m : { "offline", "moved", "unlisted", "stopped", "held", "odd" })
        {
            REQUIRE_MESSAGE(by[m].outcome == Outcome::Waiting, m);
        }

        REQUIRE(by["health"].outcome == Outcome::Failed); // although its snapshot shows the new version
        REQUIRE(by["back"].outcome == Outcome::Failed);
        UPDRAFT_COMPARE(o->already, 1);   // "silent" has it and never said how
        UPDRAFT_COMPARE(o->reach[0], -1); // who was in an earlier percentage, nobody can say
        Plan byGroup = p;
        byGroup.rings[0] = Make::groups({ "lab" });

        for (const char* m : { "ok", "old" })
        {
            std::find_if(inv.machines.begin(), inv.machines.end(),
                         [&](const auto& x)
                         {
                             return x.id == m;
                         })
                ->groups = { "lab" };
        }

        UPDRAFT_COMPARE(
            Judge::evaluate(byGroup,
                            *Evidence::read(byGroup,
                                            *base::Json::parse(R"({"now":"2026-12-20T16:00:00Z","mark":90,"results":[
            {"machine":"ok","first":11,"outcome":"succeeded","code":"","at":"2026-12-20T11:00:00Z"}]})"),
                                            inv))
                .rings[0]
                .waiting,
            1); // "old", by name
        std::string why;
        REQUIRE(!Evidence::read(p, *base::Json::parse(R"({"message":"not found","ok":false})"), inv, &why));
        REQUIRE(!why.empty());
    }

    void appliedIsNotHealthyUntilItIsFinal()
    {
        Plan p = Make::script();
        ApprovedRing r;
        r.at = kT0;

        r.sends =
        {
            {
                "cmd-a",
                { "m1", "m2", "m3", "m4", "m5" },
                true
            }
        };

        p.approvedRings.push_back(r);
        Inventory inv;

        for (const char* m : { "m1", "m2", "m3", "m4", "m5", "other" })
        {
            inv.machines.push_back(Make::machine(m));
        }

        const auto reply = base::Json::parse(R"({"now":"2026-12-20T16:00:00Z","mark":0,"commands":["cmd-a"],"results":[
            {"machine":"m1","command":"cmd-a","outcome":"applied","code":"","final":true,"at":"2026-12-20T11:00:00Z"},
            {"machine":"m2","command":"cmd-a","outcome":"applied","code":"started","final":false,"at":"2026-12-20T11:00:00Z"},
            {"machine":"m3","command":"cmd-a","outcome":"refused","code":"scripts-off","final":true,"at":"2026-12-20T11:00:00Z"},
            {"machine":"m4","command":"cmd-a","outcome":"failed","code":"exit","final":true,"at":"2026-12-20T11:00:00Z"},
            {"machine":"other","command":"cmd-a","outcome":"applied","code":"","final":true,"at":"2026-12-20T11:00:00Z"}]})");
        const auto o = Evidence::read(p, *reply, inv);
        REQUIRE(o);
        const RingState s = Judge::evaluate(p, *o).rings[0];
        UPDRAFT_COMPARE(s.healthy, 1); // m1; "other" was never named by this ring
        UPDRAFT_COMPARE(s.failed, 1);
        UPDRAFT_COMPARE(s.refused, 1);
        UPDRAFT_COMPARE(s.waiting, 2); // m2 is running, m5 said nothing
    }

    // ------------------------------------------------------------------------------------------------ the plan file

    void plansReadBackAsWritten()
    {
        Plan v = started(2);

        v.approvedRings[1].override = Override
        {
            "we looked",
            "soaking",
            {
                1
            }
        };

        v.halt = Halt{ kT0, 1, "Ring 2 failed" };
        v.note(kT0, "Approved");
        Plan c = Make::script({ Make::groups({ "lab", "qa" }, 0, 0, 1), Make::ring(100) });
        c.approvedRings.push_back({ kT0, 0, 0, { { "cmd-1", { "aa", "bb" }, true } }, std::nullopt });

        for (const Plan& p : { Make::version(), Make::script(), v, c })
        {
            const std::string text = PlanCodec::encode(p);
            std::string why;
            const auto back = PlanCodec::decode(text, &why);
            REQUIRE_MESSAGE(back, why.c_str());
            UPDRAFT_COMPARE(PlanCodec::encode(*back), text);
        }
    }

    void aBadPlanIsRefusedWholeWithAReason()
    {
        struct Case
        {
            const char *from, *to, *reason;
        };

        const Case cases[] =
        {
            {
                "\"format\": 1",
                "\"format\": 2",
                "format"
            },
            {
                "\"percent\": 25",
                "\"percent\": 5",
                "larger than the one before"
            },
            {
                "\"percent\": 25",
                "\"percent\": 0",
                "percent"
            },
            {
                "\"percent\": 25",
                "\"percent\": 25.5",
                "percent"
            },
            {
                "\"percent\": 100",
                "\"percent\": 90",
                "must be everyone"
            },
            {
                "\"percent\": 25",
                "\"percent\": 25, \"host_groups\": [\"lab\"]",
                "not both"
            },
            {
                "\"min_results\": 3",
                "\"min_results\": 0",
                "min_results"
            },
            {
                "\"min_results\": 3",
                "\"min_result\": 3",
                "unknown key"
            },
            {
                "\"max_failure_percent\": 20",
                "\"max_failure_percent\": 100",
                "max_failure_percent"
            },
            {
                "\"soak_minutes\": 240",
                "\"soak_minutes\": -1",
                "soak_minutes"
            },
            {
                "\"soak_minutes\": 240",
                "\"soak_minutes\": \"240\"",
                "soak_minutes"
            },
            {
                "\"version\": \"2.1.0\"",
                "\"version\": \"latest\"",
                "version"
            },
            {
                "\"policy_file\": \"/srv/",
                "\"policy_file\": \"srv/",
                "full path"
            },
            {
                "\"type\": \"version\"",
                "\"type\": \"install\"",
                "type"
            },
            {
                "rollout-0123456789abcdef",
                "../../etc/passwd",
                "id"
            },
            {
                "\"signed\": []",
                "\"signed\": [{\"at\":\"2026-12-20T10:00:00Z\",\"mark\":0,\"policy_serial\":1,\"sends\":[]}]",
                "sends no commands"
            },
            {
                "\"signed\": []",
                "\"signed\": [], \"finished\": \"2026-12-20T10:00:00Z\"",
                "still open"
            },
            {
                "\"signed\": []",
                "\"signed\": [], \"halt\": {\"at\":\"2026-12-20T10:00:00Z\",\"ring\":1,\"reason\":\"x\"}",
                "never approved"
            },
        };

        const std::string good = PlanCodec::encode(Make::version());
        for (const Case& c : cases)
        {
            std::string text = good, why;
            const std::size_t at = text.find(c.from);
            REQUIRE_MESSAGE(at != std::string::npos, c.from);
            text.replace(at, std::string(c.from).size(), c.to);
            REQUIRE_MESSAGE(!PlanCodec::decode(text, &why), c.to);
            REQUIRE_MESSAGE(why.find(c.reason) != std::string::npos, (std::string(c.to) + " -> " + why).c_str());
        }

        std::string why;

        for (const char* text : { "", "[]", "null", "{}", "{\"format\":1", "\xff" })
        {
            REQUIRE(!PlanCodec::decode(text, &why));
        }

        // an install command is not something to stage: the next policy check would undo it
        std::string install = PlanCodec::encode(Make::script());
        install.replace(install.find("run-script"), 10, "install");
        REQUIRE(!PlanCodec::decode(install, &why));
        // one machine in two commands would run the script twice
        Plan twice = Make::script();

        twice.approvedRings =
        {
            {
                kT0,
                0,
                0,
                { { "cmd-1", { "aa" }, true }, { "cmd-2", { "aa" }, true } },
                std::nullopt
            }
        };

        REQUIRE(!PlanCodec::decode(PlanCodec::encode(twice), &why));
        REQUIRE(why.find("named twice") != std::string::npos);
    }

    void ringsFromTheCommandLine()
    {
        const auto r = PlanCodec::ringFromText("5%,soak=4h,max-failures=10%,min-results=7");
        REQUIRE(r);
        UPDRAFT_COMPARE(r->target.percent, 5);
        UPDRAFT_COMPARE(r->soakMinutes, 240);
        UPDRAFT_COMPARE(r->guard.maxFailurePercent, 10);
        UPDRAFT_COMPARE(r->guard.minResults, 7);
        UPDRAFT_COMPARE(PlanCodec::ringFromText("group:lab+qa,soak=2d")->target.groups,
                        (std::vector<std::string>{ "lab", "qa" }));
        REQUIRE(PlanCodec::ringFromText("everyone")->target.everyone());

        for (const char* full :
             {
                 "5%,soak=4h,max-failures=10%,min-results=7", "group:lab+qa,soak=30m,max-failures=0%,min-results=1",
                 "everyone,soak=0m,max-failures=99%,min-results=3"
             })
        {
            UPDRAFT_COMPARE(PlanCodec::ringToText(*PlanCodec::ringFromText(full)), std::string(full));
        }

        std::string why;

        for (const char* bad :
        {
            "", "5", "%", "0%", "-5%", "5%,", "5%,soak", "5%,soak=4x", "5%,soak=99999999999h", "group:", "group:a++b",
            "5%,nap=4h", "everybody"
        })
        {
            REQUIRE_MESSAGE(!PlanCodec::ringFromText(bad, &why), bad);
        }

        REQUIRE(!why.empty());
    }
};

UPDRAFT_CASE(TstRollout, aNewPlanIsReadyForItsFirstRingOnly)
UPDRAFT_CASE(TstRollout, tooFewResultsAreNotJudgedEvenWhenTheyAllFail)
UPDRAFT_CASE(TstRollout, unknownNeverCountsAsHealthy)
UPDRAFT_CASE(TstRollout, theGuardRailIsPassedOnlyAboveItsRate)
UPDRAFT_CASE(TstRollout, theSoakCountsFromTheAnswerThatMadeItJudgeable)
UPDRAFT_CASE(TstRollout, aFailureLateInTheSoakHalts)
UPDRAFT_CASE(TstRollout, aLateFailureInAnEarlierRingIsNotHiddenByALargerOne)
UPDRAFT_CASE(TstRollout, aClockGoingBackwardsNeverShortensTheSoak)
UPDRAFT_CASE(TstRollout, machinesLeavingTakeTheirAnswersWithThem)
UPDRAFT_CASE(TstRollout, aRecordedHaltStaysUntilAnOverride)
UPDRAFT_CASE(TstRollout, anOverrideAcceptsTheFailuresSeenAndNoMore)
UPDRAFT_CASE(TstRollout, theLastRingIsJudgedTooAndThenItIsDone)
UPDRAFT_CASE(TstRollout, aCommandThatNeverArrivedIsTakenOutAfterAGraceTime)
UPDRAFT_CASE(TstRollout, aRingThatAddsNobodyWaitsForAPerson)
UPDRAFT_CASE(TstRollout, commandRingsOnlyEverAddMachines)
UPDRAFT_CASE(TstRollout, aMachineIsNeverSentTheSameJobTwice)
UPDRAFT_CASE(TstRollout, policyRingsOnlyEverAddMachines)
UPDRAFT_CASE(TstRollout, reachAndItsWarnings)
UPDRAFT_CASE(TstRollout, reportsBecomeOutcomes)
UPDRAFT_CASE(TstRollout, appliedIsNotHealthyUntilItIsFinal)
UPDRAFT_CASE(TstRollout, plansReadBackAsWritten)
UPDRAFT_CASE(TstRollout, aBadPlanIsRefusedWholeWithAReason)
UPDRAFT_CASE(TstRollout, ringsFromTheCommandLine)
