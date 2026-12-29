// Signing rings: what goes into the policy and the commands, what is refused, the saved plans, and two whole rollouts
// against an in-process fleet server, driven with updraftctl and with machines that check signatures as agents do.
#include "Fleet.h"
#include "Make.h"
#include "Publisher.h"
#include "support/Fetch.h"
#include "support/Process.h"
#include "support/Test.h"
#include "support/TestAdmin.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/ScratchDir.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/CommandVerifier.h"
#include "updraft/model/ChannelTarget.h"
#include "updraft/model/GoingBack.h"
#include "updraft/model/Policy.h"
#include "updraft/model/Resolution.h"
#include "updraft/model/ResolveContext.h"
#include "updraft/publish/PlanStore.h"
#include "updraft/publish/PolicyEditor.h"
#include "updraft/publish/PolicyFile.h"
#include "updraft/publish/RingApproval.h"
#include "updraft/publish/RingResult.h"
#include "updraft/rollout/Judge.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <map>

using namespace rollouttest;
using namespace updraft::publish;
using base::Json;
using Outcome = Answer::Outcome;

namespace
{

// Enough healthy answers, long enough ago, for the newest ring.
Observation passed(const Plan& p)
{
    Observation observation;
    observation.mark = 1000 + std::int64_t(p.approvedRings.size());
    observation.now = kT0 + hours(100 * (1 + int(p.approvedRings.size())));

    observation.reach.assign(p.approvedRings.size(), 10);

    for (int i = 0; i < int(p.approvedRings.size()); ++i)
    {
        Make::answers(&observation, i, Outcome::Healthy, 5, p.approvedRings[std::size_t(i)].at + minutes(5));
    }

    return observation;
}

const ChannelTarget& stable(const Policy& p)
{
    return p.products.at("acme-app").channels.at("stable");
}

Policy parsed(const PolicyFile& f)
{
    const auto policy = Policy::fromJson(f.json);

    REQUIRE(policy);
    return *policy;
}

std::string createdId(const std::string& out)
{
    const std::size_t at = out.find("rollout-");

    REQUIRE_MESSAGE(at != std::string::npos, out.c_str());
    return out.substr(at, 24);
}

}

class TstRolloutFlow
{
public:
    void versionRingsAreEditsOfTheApprovedPolicy()
    {
        const Publisher pub;
        Plan plan = Make::version({ Make::groups({ "lab" }), Make::ring(5), Make::ring(100) });
        const Inventory inv = Make::fleet(200);
        std::optional<PolicyFile> file = pub.policy();

        RingResult result = RingApproval::approve(plan, passed(plan), inv, file, pub.request());

        REQUIRE_MESSAGE(result.ok(), result.error.c_str());
        REQUIRE(result.envelopes.empty());
        REQUIRE(pub.trust.verifyPolicy(result.policy->json, result.policy->signature, "0", base::Time::now()).empty());

        Policy now = parsed(*result.policy);

        UPDRAFT_COMPARE(stable(now).rolloutPct, 0); // the group only: nobody by percentage yet
        UPDRAFT_COMPARE(stable(now).version.toString(), std::string("2.1.0"));
        UPDRAFT_COMPARE(stable(now).previous->toString(), std::string("2.0.0"));
        UPDRAFT_COMPARE(now.products["acme-app"].pins.at("host-group:lab").toString(), std::string("2.1.0"));
        UPDRAFT_COMPARE(result.plan.approvedRings[0].policySerial, now.serial);

        result = RingApproval::approve(result.plan, passed(result.plan), inv, result.policy, pub.request());
        REQUIRE_MESSAGE(result.ok(), result.error.c_str());
        now = parsed(*result.policy);
        UPDRAFT_COMPARE(stable(now).rolloutPct, 5);
        UPDRAFT_COMPARE(now.products["acme-app"].pins.size(), std::size_t(1));

        result = RingApproval::approve(result.plan, passed(result.plan), inv, result.policy, pub.request());
        REQUIRE_MESSAGE(result.ok(), result.error.c_str());
        now = parsed(*result.policy);
        UPDRAFT_COMPARE(stable(now).rolloutPct, 100);
        REQUIRE(now.products["acme-app"].pins.empty()); // a pin left behind would hold back the next version
        REQUIRE(!RingApproval::approve(result.plan, passed(result.plan), inv, result.policy, pub.request())
                     .ok()); // no ring left
    }

    // The gate is in the signer, whatever a button or a flag says.
    void nothingIsApprovedThatTheStateMachineDoesNotAllow()
    {
        const Publisher pub;
        const Inventory inv = Make::fleet(200);
        const auto file = std::optional<PolicyFile>(pub.policy());
        const Plan one = RingApproval::approve(Make::version(), passed(Make::version()), inv, file, pub.request()).plan;
        const std::optional<PolicyFile> after =
            RingApproval::approve(Make::version(), passed(Make::version()), inv, file, pub.request()).policy;
        Observation soaking = passed(one);
        soaking.now = one.approvedRings[0].at + minutes(30);

        REQUIRE(!RingApproval::approve(one, soaking, inv, after, pub.request()).ok());
        REQUIRE(
            !RingApproval::approve(one, soaking, inv, after, pub.request("  \n ")).ok()); // a blank reason is no reason

        Observation bad = passed(one);

        Make::answers(&bad, 0, Outcome::Failed, 5, one.approvedRings[0].at + minutes(6));

        Plan halted = one;

        REQUIRE(Judge::record(&halted, bad));

        const RingResult refused = RingApproval::approve(halted, bad, inv, after, pub.request());

        REQUIRE(!refused.ok());
        REQUIRE(!refused.policy);
        REQUIRE(refused.error.find("override") != std::string::npos);

        const RingResult result =
            RingApproval::approve(halted, bad, inv, after, pub.request("Bad disks, not the update"));

        REQUIRE_MESSAGE(result.ok(), result.error.c_str());
        REQUIRE(!result.plan.halt);

        const Override& o = *result.plan.approvedRings[1].override;

        UPDRAFT_COMPARE(o.reason, std::string("Bad disks, not the update"));
        UPDRAFT_COMPARE(o.phase, std::string("halted"));
        UPDRAFT_COMPARE(o.acceptedFailures, (std::vector<int>{ 5 }));

        const auto matches = [](const Event& e)
        {
            return e.text.find("Bad disks") != std::string::npos;
        };

        REQUIRE(std::ranges::any_of(result.plan.events, matches));
    }

    void aPolicySomebodyElseChangedIsLeftAlone()
    {
        const Publisher pub;
        const Publisher other;
        const Inventory inv = Make::fleet(200);
        const Plan version = Make::version();

        const auto why = [&](const Plan& plan, const PolicyFile& f, const Publisher& key)
        {
            const RingResult result = RingApproval::approve(plan, passed(plan), inv, f, key.request());

            REQUIRE(!result.ok());
            REQUIRE(!result.policy);
            return result.error;
        };

        REQUIRE(why(version, pub.policy(), other).find("isn't approved by anybody who may") != std::string::npos);

        PolicyFile edited = pub.policy();
        edited.json += " ";

        REQUIRE(why(version, edited, pub).find("isn't approved by anybody who may") != std::string::npos);

        // both of these would move machines outside the ring at once
        REQUIRE(why(version, pub.policy("2.2.0"), pub).find("newer") != std::string::npos);
        REQUIRE(why(version, pub.policy("2.0.5", 10), pub).find("still at 10%") != std::string::npos);
        REQUIRE(why(Make::version({ Make::groups({ "lab" }), Make::ring(100) }),
                    pub.policy("2.0.0", 100, { { "host-group:lab", "1.9.0" } }), pub)
                    .find("pins host group lab") != std::string::npos);

        const RingResult one = RingApproval::approve(version, passed(version), inv, pub.policy(), pub.request());

        REQUIRE(one.ok());

        std::string bad;
        const auto recalled = RingApproval::recall(*one.policy, one.plan, pub.keys.secretKey, pub.trust, &bad);

        REQUIRE_MESSAGE(recalled, bad.c_str());
        UPDRAFT_COMPARE(stable(parsed(*recalled)).version.toString(), std::string("2.0.0"));
        REQUIRE(why(one.plan, *recalled, pub).find("recalled") != std::string::npos);

        auto parsed = PolicyEditor::parse(one.policy->json);

        REQUIRE(parsed->setRollout("acme-app", "stable", 50).empty());

        const auto widened = parsed->finish(pub.keys.secretKey, nullptr);

        REQUIRE(why(one.plan, { widened->json, widened->signature }, pub).find("already has 2.1.0 at 50%") !=
                std::string::npos);
    }

    // The canaries have the bad version by their pin. A recall that left the pin in would leave them on it.
    void aRecallBringsThePinnedMachinesBackToo()
    {
        const Publisher pub;
        const Plan plan = Make::version({ Make::groups({ "lab" }), Make::ring(100) });
        const RingResult one = RingApproval::approve(plan, passed(plan), Make::fleet(50), pub.policy(), pub.request());

        REQUIRE_MESSAGE(one.ok(), one.error.c_str());

        ResolveContext context;
        context.product = "acme-app";
        context.machineId = "raw-1";
        context.hostGroups = { "lab" };
        context.installed = base::Version(2, 0, 0);

        REQUIRE(parsed(*one.policy).resolve(context).action == Resolution::Action::Upgrade);
        context.installed = base::Version(2, 1, 0);

        std::string why;
        const auto back = RingApproval::recall(*one.policy, one.plan, pub.keys.secretKey, pub.trust, &why);

        REQUIRE_MESSAGE(back, why.c_str());

        const Resolution resolution = parsed(*back).resolve(context);

        REQUIRE_MESSAGE(resolution.action == Resolution::Action::Downgrade, resolution.reason.c_str());
        UPDRAFT_COMPARE(resolution.target->toString(), std::string("2.0.0"));

        // The person's word for it is in there, for when a server signs the policy after them.
        const auto after = parsed(*back);

        REQUIRE(GoingBack(pub.trust, after, "", "raw-1", base::Time::now())
                    .allowed(ResolveContext{ "acme-app" }, "2.1.0", "2.0.0", {}));
        REQUIRE(RingApproval::recallOf(*back, one.plan).empty());
        REQUIRE(
            !RingApproval::recall(*one.policy, one.plan, base::Crypto::generateKeyPair().secretKey, pub.trust, &why));
        REQUIRE(!RingApproval::recall(*one.policy, Make::script(), pub.keys.secretKey, pub.trust, &why));
    }

    // A pin reaches every channel and platform, but the last ring only its own channel: such machines would go back.
    void groupsThatWouldLoseTheVersionAgainAreRefused()
    {
        const Publisher pub;
        const Plan plan = Make::version({ Make::groups({ "lab" }), Make::ring(100) });
        Inventory inv = Make::fleet(50);
        inv.machines[0].products["acme-app"].channel = "beta"; // in lab
        RingResult result = RingApproval::approve(plan, passed(plan), inv, pub.policy(), pub.request());

        REQUIRE(!result.ok());
        REQUIRE(result.error.find("follow another channel") != std::string::npos);
        REQUIRE(RingApproval::propose(plan, passed(plan), inv, pub.policy()).problem == result.error);
        inv.machines[0].groups = { "office" }; // not in the plan's group: not its business
        REQUIRE(RingApproval::approve(plan, passed(plan), inv, pub.policy(), pub.request()).ok());

        auto parsed = PolicyEditor::parse(pub.policy().json);

        REQUIRE(parsed->setPlatformOverride("acme-app", "linux-x64", "stable", "2.0.0").empty());

        const auto otherResult = parsed->finish(pub.keys.secretKey, nullptr);

        result = RingApproval::approve(plan, passed(plan), inv, PolicyFile{ otherResult->json, otherResult->signature },
                                       pub.request());
        REQUIRE(!result.ok());
        REQUIRE(result.error.find("platform override") != std::string::npos);

        const Plan byShare = Make::version(); // percentages leave such machines alone from first to last

        REQUIRE(RingApproval::approve(byShare, passed(byShare), inv,
                                      PolicyFile{ otherResult->json, otherResult->signature }, pub.request())
                    .ok());
    }

    void commandRingsNameTheMachinesInBatches()
    {
        const Publisher pub;
        Plan plan = Make::script({ Make::ring(50), Make::ring(100) });
        const Inventory inv = Make::fleet(1000);
        RingApproval::Request req = pub.request();
        req.lastSerial = std::chrono::duration_cast<std::chrono::seconds>(req.localNow.time_since_epoch()).count() +
                         100; // somebody was faster

        // The list of machines is the server's word: with another one than was shown, or none, nothing is approved.
        RingResult one = RingApproval::approve(plan, passed(plan), inv, std::nullopt, req);

        REQUIRE_MESSAGE((!one.ok() && one.envelopes.empty() &&
                         one.error.find("changed since they were shown") != std::string::npos),
                        one.error.c_str());
        req.seen = RingApproval::propose(plan, passed(plan), Make::fleet(999), std::nullopt).machines;
        REQUIRE(!RingApproval::approve(plan, passed(plan), inv, std::nullopt, req).ok());
        req.seen = RingApproval::propose(plan, passed(plan), inv, std::nullopt).machines;
        one = RingApproval::approve(plan, passed(plan), inv, std::nullopt, req);
        REQUIRE_MESSAGE(one.ok(), one.error.c_str());
        REQUIRE(one.envelopes.size() >= 2); // about 500 machines, 200 to a command

        std::int64_t serial = req.lastSerial;
        for (std::size_t i = 0; i < one.envelopes.size(); ++i)
        {
            const Send& send = one.plan.approvedRings[0].sends[i];
            const auto verified = fleet::CommandVerifier::verify(
                one.envelopes[i], pub.trust,
                { send.machines[0], {}, base::Time::now(), { { pub.pat.id(), serial } }, {} });

            REQUIRE_MESSAGE(verified.command, verified.error.c_str());
            UPDRAFT_COMPARE(verified.command->id, send.command);
            UPDRAFT_COMPARE(verified.command->machines, send.machines);
            REQUIRE(!verified.command->allMachines);
            REQUIRE(!send.confirmed);
            serial = verified.command->serial;
        }

        req.seen = RingApproval::propose(one.plan, passed(one.plan), inv, std::nullopt).machines;

        const RingResult two = RingApproval::approve(one.plan, passed(one.plan), inv, std::nullopt, req);

        REQUIRE(two.ok());

        std::vector<std::string> all = two.plan.addressed();

        std::ranges::sort(all);
        REQUIRE(std::ranges::adjacent_find(all) == all.end());
        UPDRAFT_COMPARE(all.size(), std::size_t(1000));
    }

    // A ring that machines would refuse is not signed.
    void commandRingsRespectTheAccounts()
    {
        Publisher pub;
        const Plan plan = Make::script({ Make::ring(50), Make::ring(100) });
        const Inventory inv = Make::fleet(20);

        const auto with = [&](std::vector<std::string> actions, const std::vector<std::string>& needsTwo)
        {
            pub.pat.actions = std::move(actions);
            pub.trust = Publisher::fleetOf(pub.pat, needsTwo).trust();

            RingApproval::Request request = pub.request();
            request.seen = RingApproval::propose(plan, passed(plan), inv, std::nullopt).machines;

            return RingApproval::approve(plan, passed(plan), inv, std::nullopt, request);
        };

        REQUIRE(with({ "run-script" }, {}).ok());

        const RingResult two = with({ "run-script" }, { "run-script" });

        REQUIRE(!two.ok());
        REQUIRE_MESSAGE(two.error.find("two approvals") != std::string::npos, two.error.c_str());
        REQUIRE(two.envelopes.empty());

        const RingResult other = with({ "check-now" }, {});

        REQUIRE(!other.ok());
        REQUIRE(other.envelopes.empty());
    }

    void savedPlansSurviveAndCannotOverwriteEachOther()
    {
        const base::ScratchDir dir;
        const PlanStore store(dir.path() + "/plans");

        REQUIRE(store.list().empty());

        Plan plan = Make::script();
        std::string why;

        REQUIRE_MESSAGE(store.save(&plan, &why), why.c_str());

        Plan console = *store.load(plan.id);
        Plan cli = *store.load(plan.id);
        console.name = "Renamed";

        REQUIRE(store.save(&console));
        REQUIRE(!store.save(&cli, &why));
        REQUIRE(why.find("somewhere else") != std::string::npos);
        UPDRAFT_COMPARE(store.load(plan.id)->name, std::string("Renamed"));
        REQUIRE(base::Fs::writeFileAtomic(store.dir() + "/rollout-ffffffffffffffff.json", "{\"format\":1"));

        const auto all = store.list();

        UPDRAFT_COMPARE(all.size(), std::size_t(2));
        REQUIRE(all[0].plan);
        REQUIRE(!all[1].plan);
        REQUIRE(!all[1].error.empty()); // a damaged file is shown with its reason, not hidden
        REQUIRE(!store.load("../" + plan.id));

        Plan gone = *store.load(plan.id);

        REQUIRE(store.remove(plan.id));
        REQUIRE(!store.save(&gone)); // deleted elsewhere: not brought back
    }

    void aVersionGoesOutRingByRingHaltsAndGoesOnWithAReason()
    {
        const Publisher pub;
        Fleet fleet(pub);

        fleet.add(4, { "canary" });
        fleet.add(56);

        const base::ScratchDir dir;
        const std::string policy = dir.path() + "/channels.json";
        const std::string key = dir.path() + "/key";
        const std::string plans = dir.path() + "/plans";
        std::string why;

        REQUIRE(pub.policy().write(policy, &why));
        REQUIRE(base::Fs::writeFileAtomic(key, base::Crypto::toBase64(pub.keys.secretKey)));

        const auto ctl = [&](std::vector<std::string> args)
        {
            return fleet.ctl(std::move(args), plans);
        };

        auto out = ctl(
        {
            "create", "--server", fleet.url(), "--product", "acme-app", "--version", "2.1.0", "--policy-file", policy,
            "--ring", "group:canary,soak=0,min-results=4", "--ring", "50%,soak=0,min-results=5,max-failures=20%",
            "--ring", "everyone,soak=0,min-results=5"
        });

        REQUIRE_MESSAGE(out.first == 0, out.second.c_str());

        const std::string id = createdId(out.second);

        UPDRAFT_COMPARE(fleet.pollPolicy(policy), 0); // a plan alone changes nothing

        out = ctl({ "advance", id, "--key", key, "--dry-run" });
        UPDRAFT_COMPARE(out.first, 0);
        UPDRAFT_COMPARE(fleet.pollPolicy(policy), 0);
        out = ctl({ "advance", id, "--key", key });
        REQUIRE_MESSAGE(out.first == 0, out.second.c_str());
        REQUIRE(ctl({ "advance", id, "--key", key }).first == 1);      // no results yet
        REQUIRE(ctl({ "edit", id, "--ring", "everyone" }).first == 1); // started: fixed

        UPDRAFT_COMPARE(fleet.pollPolicy(policy), 4); // the canaries, by their pin
        out = ctl({ "show", id });
        UPDRAFT_COMPARE(out.first, 0);
        REQUIRE_MESSAGE(out.second.find("Ready for ring 2") != std::string::npos, out.second.c_str());
        UPDRAFT_COMPARE(ctl({ "advance", id, "--key", key }).first, 0);

        const int half = fleet.pollPolicy(policy, "failed");

        REQUIRE((half > 5 && half < 56));

        out = ctl({ "show", id });
        UPDRAFT_COMPARE(out.first, 3);
        REQUIRE_MESSAGE(out.second.find("Halted") != std::string::npos, out.second.c_str());
        REQUIRE(out.second.find("does not undo") != std::string::npos);

        const std::string before = *base::Fs::readFile(policy, 1 << 20);

        UPDRAFT_COMPARE(ctl({ "advance", id, "--key", key }).first, 3);
        UPDRAFT_COMPARE(*base::Fs::readFile(policy, 1 << 20), before); // refused: not a byte signed

        // the machines recover, the halt stays, and a person goes on with a reason
        UPDRAFT_COMPARE(fleet.pollPolicy(policy), half);
        UPDRAFT_COMPARE(ctl({ "show", id }).first, 3);
        out = ctl({ "advance", id, "--key", key, "--override", "The license server was down" });
        REQUIRE_MESSAGE(out.first == 0, out.second.c_str());
        UPDRAFT_COMPARE(fleet.pollPolicy(policy), 56 - half);
        out = ctl({ "show", id });
        REQUIRE_MESSAGE(out.second.find("Done") != std::string::npos, out.second.c_str());
        REQUIRE(out.second.find("The license server was down") != std::string::npos);
        UPDRAFT_COMPARE(fleet.pollPolicy(policy), 0);
        REQUIRE(parsed(*PolicyFile::read(policy, &why)).products.at("acme-app").pins.empty());
    }

    void aHaltedVersionIsTakenBackFromEveryRing()
    {
        const Publisher pub;
        Fleet fleet(pub);

        fleet.add(4, { "canary" });
        fleet.add(40);

        const base::ScratchDir dir;
        const std::string policy = dir.path() + "/channels.json";
        const std::string key = dir.path() + "/key";
        const std::string plans = dir.path() + "/plans";
        std::string why;

        REQUIRE(pub.policy().write(policy, &why));
        REQUIRE(base::Fs::writeFileAtomic(key, base::Crypto::toBase64(pub.keys.secretKey)));

        const auto ctl = [&](std::vector<std::string> args)
        {
            return fleet.ctl(std::move(args), plans);
        };

        const std::string id = createdId(
            ctl(
            {
                "create", "--server", fleet.url(), "--product", "acme-app", "--version", "2.1.0", "--policy-file",
                policy, "--ring", "group:canary,soak=0", "--ring", "50%,soak=0", "--ring", "everyone"
            })
                .second);

        REQUIRE(ctl({ "advance", id, "--key", key }).first == 0);
        UPDRAFT_COMPARE(fleet.pollPolicy(policy), 4);
        REQUIRE(ctl({ "advance", id, "--key", key }).first == 0);

        const int half = fleet.pollPolicy(policy);

        REQUIRE(half > 0);

        const auto out = ctl({ "recall", id, "--key", key });

        REQUIRE_MESSAGE(out.first == 0, out.second.c_str());
        UPDRAFT_COMPARE(fleet.pollPolicy(policy), 4 + half); // the pinned canaries as well
        UPDRAFT_COMPARE(fleet.pollPolicy(policy), 0);

        const auto shown = ctl({ "show", id });

        UPDRAFT_COMPARE(shown.first, 3); // going back is not healthy
        REQUIRE(shown.second.find("Recalled acme-app 2.1.0") != std::string::npos);
        REQUIRE(ctl({ "advance", id, "--key", key, "--override", "try anyway" }).second.find("is recalled") !=
                std::string::npos);
    }

    void aScriptRunsOnceOnEveryMachineRingByRing()
    {
        const Publisher pub;
        Fleet fleet(pub);

        fleet.add(3, { "canary" });
        fleet.add(12);

        const base::ScratchDir dir;
        const std::string key = dir.path() + "/key";
        const std::string script = dir.path() + "/hi.sh";
        const std::string plans = dir.path() + "/plans";

        REQUIRE(base::Fs::writeFileAtomic(key, base::Crypto::toBase64(pub.keys.secretKey)));
        REQUIRE(base::Fs::writeFileAtomic(script, "echo hi\n"));

        const auto ctl = [&](std::vector<std::string> args)
        {
            return fleet.ctl(std::move(args), plans);
        };

        auto out = ctl(
        {
            "create", "--server", fleet.url(), "--script", script, "--ring", "group:canary,soak=0", "--ring",
            "everyone,soak=0"
        });

        REQUIRE_MESSAGE(out.first == 0, out.second.c_str());

        const std::string id = createdId(out.second);

        REQUIRE(base::Fs::writeFileAtomic(script, "echo changed\n")); // the plan carries the script it was made with
        REQUIRE(fleet.pollCommands().empty());
        out = ctl({ "advance", id, "--key", key }); // nobody answers
        REQUIRE_MESSAGE(
            (out.first == 1 && out.second.find("not approved") != std::string::npos && fleet.pollCommands().empty()),
            out.second);
        out = fleet.ctl({ "advance", id, "--key", key }, plans, true);
        REQUIRE_MESSAGE(out.first == 0, out.second.c_str());

        std::vector<std::string> ran = fleet.pollCommands();

        UPDRAFT_COMPARE(ran.size(), std::size_t(3));
        REQUIRE(fleet.pollCommands().empty());
        fleet.add(1); // joins between the rings: the next one takes it along
        out = fleet.ctl({ "advance", id, "--key", key }, plans, true);
        REQUIRE_MESSAGE(out.first == 0, out.second.c_str());

        const std::vector<std::string> rest = fleet.pollCommands();

        UPDRAFT_COMPARE(rest.size(), std::size_t(13));

        for (const std::string& m : rest)
        {
            REQUIRE(std::ranges::find(ran, m) == ran.end());
        }

        REQUIRE(ctl({ "show", id }).second.find("Done") != std::string::npos);
        UPDRAFT_COMPARE(ctl({ "delete", id }).first, 0);
        UPDRAFT_COMPARE(ctl({ "show", id }).first, 1);
    }

    void badCommandLinesChangeNothing()
    {
        const base::ScratchDir dir;

        const auto rc = [&](std::vector<std::string> args)
        {
            args.insert(args.begin(), { "fleet", "rollout" });
            args.insert(args.end(), { "--dir", dir.path() + "/plans" });

            test::Process process;

            process.start(UPDRAFTCTL_EXE, args);
            REQUIRE(process.waitForFinished(30000));
            return process.exitCode();
        };

        const std::vector<std::string> base
        {
            "create",    "--server", "http://127.0.0.1:1", "--product",       "p",
            "--version", "1.0.0",    "--policy-file",      "/x/channels.json"
        };

        const auto with = [&](std::vector<std::string> more)
        {
            std::vector<std::string> all = base;

            all.insert(all.end(), more.begin(), more.end());
            return rc(all);
        };

        UPDRAFT_COMPARE(with({ "--ring", "50%", "--ring", "5%" }), 2);
        UPDRAFT_COMPARE(with({ "--ring", "50%" }), 2);     // never reaches everyone
        UPDRAFT_COMPARE(with({ "--script", "/x.sh" }), 2); // two changes
        UPDRAFT_COMPARE(rc({ "create", "--server", "http://127.0.0.1:1" }), 2);
        UPDRAFT_COMPARE(rc({ "advance", "rollout-0000000000000000" }), 1);
        UPDRAFT_COMPARE(rc({ "dance" }), 2);
        REQUIRE(PlanStore(dir.path() + "/plans").list().empty());
        UPDRAFT_COMPARE(with({}), 0); // no server needed to write one down
        UPDRAFT_COMPARE(PlanStore(dir.path() + "/plans").list().size(), std::size_t(1));
    }

    // The agents' real sequences: a failed health check reports the failure and then the way back.
    void theServerTellsGoingBackFromMovingOn()
    {
        const Publisher pub;
        Fleet fleet(pub);

        const auto job = [&](const std::string& machine, const std::string& from, const std::string& to,
                             const std::string& kind, const std::string& outcome, const std::string& code = {})
        {
            fleet.report(Json()
                             .set("machine", machine)
                             .set("product", "acme-app")
                             .set("from", from)
                             .set("version", to)
                             .set("kind", kind)
                             .set("outcome", outcome)
                             .set("error_code", code));
        };

        const std::string health = "00000000000000a1";
        const std::string moved = "00000000000000a2";
        const std::string retried = "00000000000000a3";
        const std::string undone = "00000000000000a4";
        const std::string kept = "00000000000000a5";

        const auto outcomes = [&](std::int64_t after)
        {
            const auto result = test::Fetch::run(
                "GET", fleet.url() + "/admin/rollout?product=acme-app&version=2.1.0&after=" + std::to_string(after),
                ::updraft::test::TestAdmin::kToken, "");
            std::map<std::string, std::string> by;
            const Json reply = *Json::parse(result.body);

            for (const Json& r : reply["results"].array())
            {
                by[r["machine"].asString()] = r["outcome"].asString();
            }

            by["mark"] = std::to_string(reply["mark"].asInt());
            return by;
        };

        job(health, "2.0.0", "2.1.0", "update", "failed", "health");
        UPDRAFT_COMPARE(outcomes(0)[health], std::string("failed"));
        job(health, "2.1.0", "2.0.0", "rollback", "succeeded");
        job(moved, "2.0.0", "2.1.0", "update", "succeeded");
        job(moved, "2.1.0", "2.2.0", "update", "succeeded");
        job(retried, "2.0.0", "2.1.0", "update", "failed", "download");
        job(retried, "2.0.0", "2.1.0", "update", "succeeded");
        job(undone, "2.0.0", "2.1.0", "update", "succeeded");

        const std::int64_t mark = std::stoll(outcomes(0)["mark"]);

        job(undone, "2.1.0", "2.0.0", "rollback", "succeeded");
        job(kept, "2.0.0", "2.1.0", "update", "succeeded");
        job(kept, "2.1.0", "2.0.0", "rollback", "failed", "cancelled");

        const auto all = outcomes(0);

        UPDRAFT_COMPARE(all.at(health), std::string("rolledback"));
        UPDRAFT_COMPARE(all.at(moved), std::string("succeeded")); // the machine list then says it is no longer on 2.1.0
        UPDRAFT_COMPARE(all.at(retried), std::string("succeeded"));
        UPDRAFT_COMPARE(all.at(undone), std::string("rolledback"));
        UPDRAFT_COMPARE(all.at(kept), std::string("succeeded")); // a roll back that was cancelled changed nothing

        const auto later = outcomes(mark);

        UPDRAFT_COMPARE(later.size(), std::size_t(3)); // undone, kept, and the mark
        REQUIRE(!later.count(health));
    }

    void theServerListsWhatWasReportedAndNothingElse()
    {
        const Publisher pub;
        Fleet fleet(pub);

        const auto get = [&](const std::string& path, const std::string& token = ::updraft::test::TestAdmin::kToken)
        {
            return test::Fetch::run("GET", fleet.url() + path, token, "").status;
        };

        UPDRAFT_COMPARE(get("/admin/rollout?product=a&version=1.0.0"), 200);
        UPDRAFT_COMPARE(get("/admin/rollout?product=a&version=1.0.0", "wrong"), 401);
        UPDRAFT_COMPARE(get("/admin/rollout?product=a"), 400);
        UPDRAFT_COMPARE(get("/admin/rollout?product=a&version=1.0.0&after=x"), 400);
        UPDRAFT_COMPARE(get("/admin/rollout?commands=" + std::string(100, ',')), 400);
        UPDRAFT_COMPARE(
            test::Fetch::run("POST", fleet.url() + "/admin/rollout", ::updraft::test::TestAdmin::kToken, "{}").status,
            405);
    }
};

UPDRAFT_CASE(TstRolloutFlow, versionRingsAreEditsOfTheApprovedPolicy)
UPDRAFT_CASE(TstRolloutFlow, nothingIsApprovedThatTheStateMachineDoesNotAllow)
UPDRAFT_CASE(TstRolloutFlow, aPolicySomebodyElseChangedIsLeftAlone)
UPDRAFT_CASE(TstRolloutFlow, aRecallBringsThePinnedMachinesBackToo)
UPDRAFT_CASE(TstRolloutFlow, groupsThatWouldLoseTheVersionAgainAreRefused)
UPDRAFT_CASE(TstRolloutFlow, commandRingsNameTheMachinesInBatches)
UPDRAFT_CASE(TstRolloutFlow, commandRingsRespectTheAccounts)
UPDRAFT_CASE(TstRolloutFlow, savedPlansSurviveAndCannotOverwriteEachOther)
UPDRAFT_CASE(TstRolloutFlow, aVersionGoesOutRingByRingHaltsAndGoesOnWithAReason)
UPDRAFT_CASE(TstRolloutFlow, aHaltedVersionIsTakenBackFromEveryRing)
UPDRAFT_CASE(TstRolloutFlow, aScriptRunsOnceOnEveryMachineRingByRing)
UPDRAFT_CASE(TstRolloutFlow, badCommandLinesChangeNothing)
UPDRAFT_CASE(TstRolloutFlow, theServerTellsGoingBackFromMovingOn)
UPDRAFT_CASE(TstRolloutFlow, theServerListsWhatWasReportedAndNothingElse)
