// Staged rollouts without a window, against a real in-process fleet server: what the page would show, one ring signed
// at a time, a halt that is told once and passed only with a reason, and the policy put where machines look.
#include "../support/QtKeys.h"
#include "../support/QtTestUtil.h"
#include "RolloutPlansConsole.h"
#include "RolloutPlansWorld.h"
#include "support/Operators.h"
#include "support/SignedWith.h"
#include "support/Test.h"
#include "support/Vouching.h"
#include "support/Wait.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/model/Policy.h"
#include "updraft/model/StepBack.h"
#include "updraft/publish/PolicyEditor.h"
#include "updraft/rollout/PlanCodec.h"

#include <QDir>
#include <QSettings>

using namespace updraft;

namespace
{

keys::KeyRef mine(const RolloutPlansWorld& w)
{
    return keys::KeyRef::file(w.keyFile().toStdString());
}

publish::Destination folder(const QString& path)
{
    publish::Destination to;
    to.kind = publish::Destination::Kind::Folder;
    to.folder = path.toStdString();

    return to;
}

}

class TstRolloutPlans : public QObject
{
public:
    void aVersionGoesFromPlanToHaltToOverride()
    {
        RolloutPlansWorld world;

        for (int i = 0; i < 20; ++i)
        {
            world.state(i, "2.0.0");
        }

        RolloutPlansConsole console(world);

        console.version(world,
        {
            "group:canary,soak=0m,max-failures=20%,min-results=4", "50%,soak=4h,max-failures=20%,min-results=3",
            "everyone,soak=0m,max-failures=20%,min-results=3"
        });
        UPDRAFT_COMPARE(console.desk.approve(), QString::fromUtf8("Approve ring 1…"));
        REQUIRE(console.desk.mayEdit());

        console.approve("/nonexistent/key");
        UPDRAFT_TRY(console.heard("Can't read the key file"), 10000);
        REQUIRE(!console.plan().started());
        console.approve(world.keyFile());
        UPDRAFT_TRY(console.heard("is approved, in "), 10000);
        UPDRAFT_TRY(console.status().contains("0 of the 4 results"), 10000);
        REQUIRE(console.status().contains("publish the approved policy file"));
        REQUIRE(!console.desk.mayEdit());
        UPDRAFT_COMPARE(console.cell(0, "waiting"), QString("4"));

        for (int i = 0; i < 4; ++i)
        {
            world.installed(i, "succeeded");
        }

        console.client.refresh();
        UPDRAFT_TRY(console.status().contains("Ready for ring 2"), 10000);
        UPDRAFT_COMPARE(console.cell(0, "stands"), QString("Passed"));
        UPDRAFT_COMPARE(console.notices.size(), 1);
        UPDRAFT_COMPARE(console.notices[0].title, QString("acme-app 2.1.0 (stable) is ready for ring 2"));
        UPDRAFT_COMPARE(console.notices[0].category, QString("rings"));
        REQUIRE_MESSAGE(console.notices[0].body.contains("Ring 1"), qPrintable(console.notices[0].body));
        console.client.refresh();
        test::Wait::wait(300);
        UPDRAFT_COMPARE(console.notices.size(), 1); // told once

        {
            RolloutPlansConsole later(world); // started when it was ready already: not news

            UPDRAFT_TRY(later.status().contains("Ready for ring 2"), 10000);
            REQUIRE(later.notices.isEmpty());
        }

        console.notices.clear();
        console.approve(world.keyFile());
        UPDRAFT_TRY(console.status().contains("Waiting for results"), 10000);

        for (int i = 4; i < 9; ++i)
        {
            world.installed(i, "succeeded");
        }

        console.client.refresh();
        UPDRAFT_TRY(console.status().contains("Soaking"), 10000);
        REQUIRE(console.cell(1, "soak").contains("h left"));
        UPDRAFT_COMPARE(console.cell(1, "waiting"), QString("About 3"));
        REQUIRE(console.desk.overrides());
        UPDRAFT_COMPARE(console.cell(0, "waiting"), QString("0")); // a host group's machines are known by name
        REQUIRE(console.notices.isEmpty());

        // Deciding on what the page shows while machines fail: the signature is refused, the halt is found and
        // announced.
        const auto shown = *console.plans.view(console.desk.chosen())->verdict();

        for (int i = 9; i < 12; ++i)
        {
            world.installed(i, "failed");
        }

        console.plans.approveRing(console.desk.chosen(),
                                  { mine(world), "looks fine to me", shown.phaseName(), shown.failures() });
        UPDRAFT_TRY(console.heard("the rollout has changed"), 10000);
        UPDRAFT_TRY(console.status().contains("Halted"), 10000);
        UPDRAFT_COMPARE(console.notices.size(), 1);
        UPDRAFT_COMPARE(console.notices[0].title, QString("acme-app 2.1.0 (stable) is halted"));
        UPDRAFT_COMPARE(console.notices[0].action, QString("page:rollouts"));
        REQUIRE(console.status().contains("does not undo the machines already changed"));
        REQUIRE((!console.desk.recall().isEmpty() && !console.desk.rollBack().isEmpty()));
        console.client.refresh();
        test::Wait::wait(300);
        UPDRAFT_COMPARE(console.notices.size(), 1);

        console.approve(world.keyFile()); // no reason given
        UPDRAFT_TRY(console.heard("needs an override with a reason"), 10000);
        UPDRAFT_COMPARE(console.plan().approvedRings.size(), std::size_t(2));

        {
            RolloutPlansConsole later(world);

            UPDRAFT_TRY(later.status().contains("Halted"), 10000);
            REQUIRE(later.notices.isEmpty());
        }

        console.approve(world.keyFile(), "Three machines had a full disk");
        UPDRAFT_TRY(console.status().contains("Waiting for results"), 10000);
        UPDRAFT_COMPARE(console.plan().approvedRings[2].override->reason,
                        std::string("Three machines had a full disk"));

        const auto policy = Policy::fromJson(*base::Fs::readFile(world.policyFile(), 1 << 20));

        UPDRAFT_COMPARE(policy->products.at("acme-app").channels.at("stable").rolloutPct, 100);
        REQUIRE(policy->products.at("acme-app").pins.empty());

        // the separate way back, and only to what the person was shown
        console.plans.recall(console.desk.chosen(), mine(world), { "1.0.0" });
        UPDRAFT_TRY(console.heard("machines would go back to another version"), 10000);
        REQUIRE(Policy::fromJson(*base::Fs::readFile(world.policyFile(), 1 << 20))
                    ->products.at("acme-app")
                    .recalled.empty());
        console.plans.recall(console.desk.chosen(), mine(world), { "2.0.0" });
        UPDRAFT_TRY(console.heard("is recalled"), 10000);
        REQUIRE(Policy::fromJson(*base::Fs::readFile(world.policyFile(), 1 << 20))
                    ->products.at("acme-app")
                    .recalled.count("2.1.0") == 1);

        const auto after = Policy::fromJson(*base::Fs::readFile(world.policyFile(), 1 << 20));

        REQUIRE(after->stepBacks.size() == 1);
        UPDRAFT_COMPARE(StepBack::parse(after->stepBacks[0].document, nullptr)->to, std::string("2.0.0"));
    }

    // With a place set once, a ring and a recall end up where machines look, without a file copied by hand.
    void anApprovedRingIsPublished()
    {
        RolloutPlansWorld world;

        for (int i = 0; i < 20; ++i)
        {
            world.state(i, "2.0.0");
        }

        const QString site = world.dir.filePath("site");

        REQUIRE(QDir().mkpath(site));

        const auto published = [&]
        {
            return publish::PolicyFile::read((site + "/channels.json").toStdString(), nullptr);
        };

        const auto stable = [&]
        {
            return Policy::fromJson(published()->json)->products.at("acme-app").channels.at("stable");
        };

        RolloutPlansConsole console(world);

        REQUIRE(!console.publishing.on());
        console.publishing.setDestination(folder(site));
        console.version(world,
        {
            "group:canary,soak=0m,max-failures=20%,min-results=4", "everyone,soak=0m,max-failures=20%,min-results=3"
        });
        REQUIRE(!console.desk.mayPublish());
        console.approve(world.keyFile());
        UPDRAFT_TRY(console.heard("and published to"), 10000);
        UPDRAFT_COMPARE(published()->json, *base::Fs::readFile(world.policyFile(), 1 << 20));
        REQUIRE(test::SignedWith::key(world.keys.publicKey, DocumentKind::Policy, published()->json,
                                      published()->signature));
        UPDRAFT_TRY(console.status().contains("Waiting for results"), 10000);
        REQUIRE(!console.status().contains("publish the approved policy file"));

        // the folder goes away while a ring is ready: nothing is signed, and the plan stays where it was
        for (int i = 0; i < 4; ++i)
        {
            world.installed(i, "succeeded");
        }

        console.client.refresh();
        UPDRAFT_TRY(console.status().contains("Ready for ring 2"), 10000);
        REQUIRE(QDir().rename(site, site + "-away"));
        console.approve(world.keyFile());
        UPDRAFT_TRY(console.heard("Nothing was approved. The folder is not there"), 10000);
        UPDRAFT_COMPARE(console.plan().approvedRings.size(), std::size_t(1));
        REQUIRE(QDir().rename(site + "-away", site));

        // somebody else published meanwhile: nothing is signed over it
        const publish::PolicyFile ours = *published();
        auto parsed = *publish::PolicyEditor::parse(ours.json);

        REQUIRE(parsed.promote("other-app", "stable", "1.0.0").empty());

        const auto theirs = parsed.finish(world.keys.secretKey, nullptr);

        REQUIRE((publish::PolicyFile{ theirs->json, theirs->signature }.write((site + "/channels.json").toStdString(),
                                                                              nullptr)));
        console.approve(world.keyFile());
        UPDRAFT_TRY(console.heard("Somebody else published serial"), 10000);
        UPDRAFT_COMPARE(published()->json, theirs->json);
        REQUIRE(ours.write((site + "/channels.json").toStdString(), nullptr));

        // written but lost afterwards: once more, with the signature it has
        REQUIRE(base::Fs::remove((site + "/channels.json.sig").toStdString()));
        REQUIRE(base::Fs::remove((site + "/channels.json").toStdString()));
        UPDRAFT_TRY(console.desk.mayPublish(), 10000);
        keys::KeyRing::use(
            std::make_unique<keys::KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));

        std::string why;

        REQUIRE(keys::KeyRing::shared().add(base::Crypto::generateKeyPair().secretKey,
                                            &why)); // another key is saved: the one that signed counts
        console.publishAgain();
        UPDRAFT_TRY(console.heard("The policy is published to"), 10000);
        keys::KeyRing::use(
            std::make_unique<keys::KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));
        UPDRAFT_COMPARE(published()->signature, ours.signature);

        console.approve(world.keyFile());
        UPDRAFT_TRY(console.heard("Ring 2"), 10000);
        UPDRAFT_COMPARE(stable().rolloutPct, 100);
        UPDRAFT_TRY(console.status().contains("Waiting for results"), 10000);
        console.plans.recall(console.desk.chosen(), mine(world), { "2.0.0" });
        UPDRAFT_TRY(console.heard("The recall of acme-app 2.1.0 is approved and published"), 10000);
        REQUIRE(Policy::fromJson(published()->json)->products.at("acme-app").recalled.count("2.1.0") == 1);
    }

    // Signed and published, and then a colleague's policy is there instead: that ring is taken back and signed again.
    void aRingSomebodyOvertookIsApprovedAgain()
    {
        RolloutPlansWorld world;

        for (int i = 0; i < 20; ++i)
        {
            world.state(i, "2.0.0");
        }

        const std::string site = world.dir.filePath("site").toStdString();
        const std::string there = site + "/channels.json";

        REQUIRE(QDir().mkpath(QString::fromStdString(site)));
        REQUIRE(publish::PolicyFile::read(world.policyFile(), nullptr)->write(there, nullptr));

        RolloutPlansConsole console(world);

        console.publishing.setDestination(folder(QString::fromStdString(site)));
        console.version(world,
        {
            "group:canary,soak=0m,max-failures=20%,min-results=4", "everyone,soak=0m,max-failures=20%,min-results=3"
        });

        const publish::PolicyFile base = *publish::PolicyFile::read(world.policyFile(), nullptr);

        console.approve(world.keyFile());
        UPDRAFT_TRY(console.heard("and published to"), 10000);

        auto parsed = *publish::PolicyEditor::parse(base.json);

        REQUIRE(parsed.promote("other-app", "stable", "1.0.0").empty());

        const auto rival = parsed.finish(world.keys.secretKey, nullptr);

        REQUIRE((publish::PolicyFile{ rival->json, rival->signature }.write(there, nullptr)));
        UPDRAFT_TRY(console.desk.mayPublish(), 10000);
        console.publishAgain();
        UPDRAFT_TRY(console.heard("This ring is open again"), 10000);
        REQUIRE(!console.plan().started());
        UPDRAFT_COMPARE(publish::PolicyFile::read(world.policyFile(), nullptr)->json, rival->json);
        UPDRAFT_COMPARE(publish::PolicyFile::read(there, nullptr)->json, rival->json);
        UPDRAFT_TRY(console.status().contains("Not started"), 10000);
        console.approve(world.keyFile());
        UPDRAFT_TRY(console.heard("and published to"), 10000);

        const auto policy = Policy::fromJson(publish::PolicyFile::read(there, nullptr)->json);

        REQUIRE((policy->product("other-app") &&
                 policy->product("acme-app")->pins.count("host-group:canary") == 1)); // both changes

        // a colleague who built on this ring does not undo it
        auto more = *publish::PolicyEditor::parse(publish::PolicyFile::read(there, nullptr)->json);

        REQUIRE(more.promote("third-app", "stable", "1.0.0").empty());

        const auto newer = more.finish(world.keys.secretKey, nullptr);

        REQUIRE((publish::PolicyFile{ newer->json, newer->signature }.write(there, nullptr)));
        UPDRAFT_TRY(console.desk.mayPublish(), 10000);
        console.publishAgain();
        UPDRAFT_TRY(console.heard("this ring is in it"), 10000);
        UPDRAFT_COMPARE(console.plan().approvedRings.size(), std::size_t(1));
    }

    void aScriptIsSentToEachRingOnce()
    {
        RolloutPlansWorld world;

        for (int i = 0; i < 12; ++i)
        {
            world.state(i, "2.0.0");
        }

        for (int i = 0; i < 12; ++i)
        {
            test::Vouching::by(world.me.fleet, world.me.who, *world.server, RolloutPlansWorld::machine(i));
        }

        RolloutPlansConsole console(world);
        rollout::Plan plan = console.plans.fresh();
        plan.name = "hi";

        plan.command.emplace();
        plan.command->command.action = fleet::CommandAction::RunScript;
        plan.command->command.script = test::Operators::script(1, "x", "echo hi\n").script;

        plan.rings =
        {
            *rollout::PlanCodec::ringFromText("group:canary,soak=0m"), *rollout::PlanCodec::ringFromText("everyone")
        };

        REQUIRE(console.plans.save(plan));
        UPDRAFT_TRY(console.judged() && console.status().contains("Not started"), 10000);
        UPDRAFT_TRY(console.client.connected(), 5000);
        console.approve(world.keyFile());
        UPDRAFT_TRY_MESSAGE(console.status().contains("0 of the 3 results"),
                            qPrintable(console.said.join('|') + console.status()), 10000);

        const auto sends = console.plan().approvedRings[0].sends;

        UPDRAFT_COMPARE(sends.size(), std::size_t(1));
        REQUIRE(sends[0].confirmed);
        UPDRAFT_COMPARE(sends[0].machines.size(), std::size_t(4));
        UPDRAFT_TRY_COMPARE(int(console.client.commands().size()), 1, 10000); // an ordinary command, with the others

        for (int i = 0; i < 4; ++i)
        {
            world.result(i, sends[0].command, "applied");
        }

        console.client.refresh();
        UPDRAFT_TRY(console.status().contains("Ready for ring 2"), 10000);
        console.approve(world.keyFile());
        UPDRAFT_TRY(console.cell(1, "waiting") == "8", 10000);
        UPDRAFT_COMPARE(console.plan().addressed().size(), std::size_t(12));
        REQUIRE((console.desk.recall().isEmpty() &&
                 console.desk.approve().isEmpty())); // a script has no version to recall, and no ring is left
    }

    void plansAreEditedBeforeTheyStartAndBadFilesAreShown()
    {
        RolloutPlansWorld world;

        for (int i = 0; i < 6; ++i)
        {
            world.state(i, "2.0.0");
        }

        RolloutPlansConsole console(world);

        console.version(world, { "5%", "everyone" });

        const QString id = console.desk.chosen();
        rollout::Plan edited = console.plan();
        edited.name = "Acme for all";
        edited.rings[0] = *rollout::PlanCodec::ringFromText("60%");

        REQUIRE(console.plans.save(edited));
        UPDRAFT_COMPARE(console.desk.chosen(), id);
        UPDRAFT_COMPARE(console.desk.list()->count(), 1);
        UPDRAFT_COMPARE(console.desk.name(), QString("Acme for all"));
        UPDRAFT_COMPARE(console.cell(0, "name"), QString("Ring 1 (60%)"));
        REQUIRE(base::Fs::writeFileAtomic((world.plans() + "/rollout-00000000000000ff.json").toStdString(), "{}"));
        console.plans.refresh();
        REQUIRE(console.desk.refused().contains("rollout-00000000000000ff.json"));

        // a plan for another server is not judged by this one, and nothing of it can be signed
        rollout::Plan other = edited;

        console.plans.remove(id);
        UPDRAFT_COMPARE(console.desk.list()->count(), 0);
        other.server = "https://elsewhere.example.com";
        other.id = rollout::Plan::newId();
        other.revision = 0;
        REQUIRE(console.plans.save(other));
        REQUIRE(console.desk.reason().contains("another fleet server"));
        REQUIRE(console.desk.approve().isEmpty());

        // without a window to ask in, nothing is saved, signed or deleted
        console.plans.setAsk({});
        console.plans.askCreate();
        console.plans.askEdit(console.desk.chosen());
        console.plans.askDelete(console.desk.chosen());
        console.plans.askApprove(console.desk.chosen());
        console.plans.askRecall(console.desk.chosen());
        UPDRAFT_COMPARE(console.desk.list()->count(), 1);
    }

    void aNewPlanStartsLikeTheLastOne()
    {
        RolloutPlansWorld world;

        world.state(0, "2.0.0");

        RolloutPlansConsole console(world);
        const rollout::Plan first = console.plans.fresh();

        REQUIRE(!first.version);
        UPDRAFT_COMPARE(int(first.rings.size()), 3);

        const rollout::Plan saved = console.version(world,
        {
            "group:canary,soak=2h,max-failures=5%,min-results=1", "everyone,soak=0m,max-failures=5%,min-results=1"
        });
        rollout::Plan elsewhere = saved; // newer, but of another fleet
        elsewhere.id = rollout::Plan::newId();
        elsewhere.server = "https://elsewhere.example.com";
        elsewhere.created += std::chrono::hours(1);

        elsewhere.rings.erase(elsewhere.rings.begin());
        REQUIRE(console.plans.save(elsewhere));

        const rollout::Plan next = console.plans.fresh();

        REQUIRE((next.id != saved.id && next.revision == 0 && !next.started()));
        UPDRAFT_COMPARE(next.version->policyFile, world.policyFile());
        UPDRAFT_COMPARE(next.rings.size(), std::size_t(2));
        UPDRAFT_COMPARE(rollout::PlanCodec::ringToText(next.rings[0]), rollout::PlanCodec::ringToText(saved.rings[0]));
        REQUIRE((next.version->product.empty() && next.version->version.empty())); // what goes out is still chosen
        REQUIRE(base::Fs::remove(world.policyFile()));
        REQUIRE(console.plans.fresh().version->policyFile.empty());
    }
};

UPDRAFT_CASE(TstRolloutPlans, aVersionGoesFromPlanToHaltToOverride)
UPDRAFT_CASE(TstRolloutPlans, anApprovedRingIsPublished)
UPDRAFT_CASE(TstRolloutPlans, aRingSomebodyOvertookIsApprovedAgain)
UPDRAFT_CASE(TstRolloutPlans, aScriptIsSentToEachRingOnce)
UPDRAFT_CASE(TstRolloutPlans, plansAreEditedBeforeTheyStartAndBadFilesAreShown)
UPDRAFT_CASE(TstRolloutPlans, aNewPlanStartsLikeTheLastOne)
