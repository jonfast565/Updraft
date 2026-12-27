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

        RolloutPlansConsole c(world);
        c.version(world,
                  {
                      "group:canary,soak=0m,max-failures=20%,min-results=4",
                      "50%,soak=4h,max-failures=20%,min-results=3", "everyone,soak=0m,max-failures=20%,min-results=3"
                  });
        UPDRAFT_COMPARE(c.desk.approve(), QString::fromUtf8("Approve ring 1…"));
        REQUIRE(c.desk.mayEdit());

        c.approve("/nonexistent/key");
        UPDRAFT_TRY(c.heard("Can't read the key file"), 10000);
        REQUIRE(!c.plan().started());
        c.approve(world.keyFile());
        UPDRAFT_TRY(c.heard("is approved, in "), 10000);
        UPDRAFT_TRY(c.status().contains("0 of the 4 results"), 10000);
        REQUIRE(c.status().contains("publish the approved policy file"));
        REQUIRE(!c.desk.mayEdit());
        UPDRAFT_COMPARE(c.cell(0, "waiting"), QString("4"));

        for (int i = 0; i < 4; ++i)
        {
            world.installed(i, "succeeded");
        }

        c.client.refresh();
        UPDRAFT_TRY(c.status().contains("Ready for ring 2"), 10000);
        UPDRAFT_COMPARE(c.cell(0, "stands"), QString("Passed"));
        UPDRAFT_COMPARE(c.notices.size(), 1);
        UPDRAFT_COMPARE(c.notices[0].title, QString("acme-app 2.1.0 (stable) is ready for ring 2"));
        UPDRAFT_COMPARE(c.notices[0].category, QString("rings"));
        REQUIRE_MESSAGE(c.notices[0].body.contains("Ring 1"), qPrintable(c.notices[0].body));
        c.client.refresh();
        test::Wait::wait(300);
        UPDRAFT_COMPARE(c.notices.size(), 1); // told once

        {
            RolloutPlansConsole later(world); // started when it was ready already: not news
            UPDRAFT_TRY(later.status().contains("Ready for ring 2"), 10000);
            REQUIRE(later.notices.isEmpty());
        }

        c.notices.clear();
        c.approve(world.keyFile());
        UPDRAFT_TRY(c.status().contains("Waiting for results"), 10000);

        for (int i = 4; i < 9; ++i)
        {
            world.installed(i, "succeeded");
        }

        c.client.refresh();
        UPDRAFT_TRY(c.status().contains("Soaking"), 10000);
        REQUIRE(c.cell(1, "soak").contains("h left"));
        UPDRAFT_COMPARE(c.cell(1, "waiting"), QString("About 3"));
        REQUIRE(c.desk.overrides());
        UPDRAFT_COMPARE(c.cell(0, "waiting"), QString("0")); // a host group's machines are known by name
        REQUIRE(c.notices.isEmpty());

        // Deciding on what the page shows while machines fail: the signature is refused, the halt is found and
        // announced.
        const auto shown = *c.plans.view(c.desk.chosen())->verdict();

        for (int i = 9; i < 12; ++i)
        {
            world.installed(i, "failed");
        }

        c.plans.approveRing(c.desk.chosen(), { mine(world), "looks fine to me", shown.phaseName(), shown.failures() });
        UPDRAFT_TRY(c.heard("the rollout has changed"), 10000);
        UPDRAFT_TRY(c.status().contains("Halted"), 10000);
        UPDRAFT_COMPARE(c.notices.size(), 1);
        UPDRAFT_COMPARE(c.notices[0].title, QString("acme-app 2.1.0 (stable) is halted"));
        UPDRAFT_COMPARE(c.notices[0].action, QString("page:rollouts"));
        REQUIRE(c.status().contains("does not undo the machines already changed"));
        REQUIRE((!c.desk.recall().isEmpty() && !c.desk.rollBack().isEmpty()));
        c.client.refresh();
        test::Wait::wait(300);
        UPDRAFT_COMPARE(c.notices.size(), 1);

        c.approve(world.keyFile()); // no reason given
        UPDRAFT_TRY(c.heard("needs an override with a reason"), 10000);
        UPDRAFT_COMPARE(c.plan().approvedRings.size(), std::size_t(2));

        {
            RolloutPlansConsole later(world);
            UPDRAFT_TRY(later.status().contains("Halted"), 10000);
            REQUIRE(later.notices.isEmpty());
        }

        c.approve(world.keyFile(), "Three machines had a full disk");
        UPDRAFT_TRY(c.status().contains("Waiting for results"), 10000);
        UPDRAFT_COMPARE(c.plan().approvedRings[2].override->reason, std::string("Three machines had a full disk"));
        const auto policy = Policy::fromJson(*base::Fs::readFile(world.policyFile(), 1 << 20));
        UPDRAFT_COMPARE(policy->products.at("acme-app").channels.at("stable").rolloutPct, 100);
        REQUIRE(policy->products.at("acme-app").pins.empty());

        // the separate way back, and only to what the person was shown
        c.plans.recall(c.desk.chosen(), mine(world), { "1.0.0" });
        UPDRAFT_TRY(c.heard("machines would go back to another version"), 10000);
        REQUIRE(Policy::fromJson(*base::Fs::readFile(world.policyFile(), 1 << 20))
                    ->products.at("acme-app")
                    .recalled.empty());
        c.plans.recall(c.desk.chosen(), mine(world), { "2.0.0" });
        UPDRAFT_TRY(c.heard("is recalled"), 10000);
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

        RolloutPlansConsole c(world);
        REQUIRE(!c.publishing.on());
        c.publishing.setDestination(folder(site));
        c.version(world,
        {
            "group:canary,soak=0m,max-failures=20%,min-results=4", "everyone,soak=0m,max-failures=20%,min-results=3"
        });
        REQUIRE(!c.desk.mayPublish());
        c.approve(world.keyFile());
        UPDRAFT_TRY(c.heard("and published to"), 10000);
        UPDRAFT_COMPARE(published()->json, *base::Fs::readFile(world.policyFile(), 1 << 20));
        REQUIRE(test::SignedWith::key(world.keys.publicKey, DocumentKind::Policy, published()->json,
                                      published()->signature));
        UPDRAFT_TRY(c.status().contains("Waiting for results"), 10000);
        REQUIRE(!c.status().contains("publish the approved policy file"));

        // the folder goes away while a ring is ready: nothing is signed, and the plan stays where it was
        for (int i = 0; i < 4; ++i)
        {
            world.installed(i, "succeeded");
        }

        c.client.refresh();
        UPDRAFT_TRY(c.status().contains("Ready for ring 2"), 10000);
        REQUIRE(QDir().rename(site, site + "-away"));
        c.approve(world.keyFile());
        UPDRAFT_TRY(c.heard("Nothing was approved. The folder is not there"), 10000);
        UPDRAFT_COMPARE(c.plan().approvedRings.size(), std::size_t(1));
        REQUIRE(QDir().rename(site + "-away", site));

        // somebody else published meanwhile: nothing is signed over it
        const publish::PolicyFile ours = *published();
        auto e = *publish::PolicyEditor::parse(ours.json);
        REQUIRE(e.promote("other-app", "stable", "1.0.0").empty());
        const auto theirs = e.finish(world.keys.secretKey, nullptr);
        REQUIRE((publish::PolicyFile{ theirs->json, theirs->signature }.write((site + "/channels.json").toStdString(),
                                                                              nullptr)));
        c.approve(world.keyFile());
        UPDRAFT_TRY(c.heard("Somebody else published serial"), 10000);
        UPDRAFT_COMPARE(published()->json, theirs->json);
        REQUIRE(ours.write((site + "/channels.json").toStdString(), nullptr));

        // written but lost afterwards: once more, with the signature it has
        REQUIRE(base::Fs::remove((site + "/channels.json.sig").toStdString()));
        REQUIRE(base::Fs::remove((site + "/channels.json").toStdString()));
        UPDRAFT_TRY(c.desk.mayPublish(), 10000);
        keys::KeyRing::use(
            std::make_unique<keys::KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));
        std::string why;
        REQUIRE(keys::KeyRing::shared().add(base::Crypto::generateKeyPair().secretKey,
                                            &why)); // another key is saved: the one that signed counts
        c.publishAgain();
        UPDRAFT_TRY(c.heard("The policy is published to"), 10000);
        keys::KeyRing::use(
            std::make_unique<keys::KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));
        UPDRAFT_COMPARE(published()->signature, ours.signature);

        c.approve(world.keyFile());
        UPDRAFT_TRY(c.heard("Ring 2"), 10000);
        UPDRAFT_COMPARE(stable().rolloutPct, 100);
        UPDRAFT_TRY(c.status().contains("Waiting for results"), 10000);
        c.plans.recall(c.desk.chosen(), mine(world), { "2.0.0" });
        UPDRAFT_TRY(c.heard("The recall of acme-app 2.1.0 is approved and published"), 10000);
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
        RolloutPlansConsole c(world);
        c.publishing.setDestination(folder(QString::fromStdString(site)));
        c.version(world,
        {
            "group:canary,soak=0m,max-failures=20%,min-results=4", "everyone,soak=0m,max-failures=20%,min-results=3"
        });
        const publish::PolicyFile base = *publish::PolicyFile::read(world.policyFile(), nullptr);
        c.approve(world.keyFile());
        UPDRAFT_TRY(c.heard("and published to"), 10000);
        auto e = *publish::PolicyEditor::parse(base.json);
        REQUIRE(e.promote("other-app", "stable", "1.0.0").empty());
        const auto rival = e.finish(world.keys.secretKey, nullptr);
        REQUIRE((publish::PolicyFile{ rival->json, rival->signature }.write(there, nullptr)));
        UPDRAFT_TRY(c.desk.mayPublish(), 10000);
        c.publishAgain();
        UPDRAFT_TRY(c.heard("This ring is open again"), 10000);
        REQUIRE(!c.plan().started());
        UPDRAFT_COMPARE(publish::PolicyFile::read(world.policyFile(), nullptr)->json, rival->json);
        UPDRAFT_COMPARE(publish::PolicyFile::read(there, nullptr)->json, rival->json);
        UPDRAFT_TRY(c.status().contains("Not started"), 10000);
        c.approve(world.keyFile());
        UPDRAFT_TRY(c.heard("and published to"), 10000);
        const auto policy = Policy::fromJson(publish::PolicyFile::read(there, nullptr)->json);
        REQUIRE((policy->product("other-app") &&
                 policy->product("acme-app")->pins.count("host-group:canary") == 1)); // both changes

        // a colleague who built on this ring does not undo it
        auto more = *publish::PolicyEditor::parse(publish::PolicyFile::read(there, nullptr)->json);
        REQUIRE(more.promote("third-app", "stable", "1.0.0").empty());
        const auto newer = more.finish(world.keys.secretKey, nullptr);
        REQUIRE((publish::PolicyFile{ newer->json, newer->signature }.write(there, nullptr)));
        UPDRAFT_TRY(c.desk.mayPublish(), 10000);
        c.publishAgain();
        UPDRAFT_TRY(c.heard("this ring is in it"), 10000);
        UPDRAFT_COMPARE(c.plan().approvedRings.size(), std::size_t(1));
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

        RolloutPlansConsole c(world);
        rollout::Plan p = c.plans.fresh();
        p.name = "hi";
        p.command.emplace();
        p.command->command.action = fleet::CommandAction::RunScript;
        p.command->command.script = test::Operators::script(1, "x", "echo hi\n").script;

        p.rings =
        {
            *rollout::PlanCodec::ringFromText("group:canary,soak=0m"), *rollout::PlanCodec::ringFromText("everyone")
        };

        REQUIRE(c.plans.save(p));
        UPDRAFT_TRY(c.judged() && c.status().contains("Not started"), 10000);
        UPDRAFT_TRY(c.client.connected(), 5000);
        c.approve(world.keyFile());
        UPDRAFT_TRY_MESSAGE(c.status().contains("0 of the 3 results"), qPrintable(c.said.join('|') + c.status()),
                            10000);
        const auto sends = c.plan().approvedRings[0].sends;
        UPDRAFT_COMPARE(sends.size(), std::size_t(1));
        REQUIRE(sends[0].confirmed);
        UPDRAFT_COMPARE(sends[0].machines.size(), std::size_t(4));
        UPDRAFT_TRY_COMPARE(int(c.client.commands().size()), 1, 10000); // an ordinary command, with the others

        for (int i = 0; i < 4; ++i)
        {
            world.result(i, sends[0].command, "applied");
        }

        c.client.refresh();
        UPDRAFT_TRY(c.status().contains("Ready for ring 2"), 10000);
        c.approve(world.keyFile());
        UPDRAFT_TRY(c.cell(1, "waiting") == "8", 10000);
        UPDRAFT_COMPARE(c.plan().addressed().size(), std::size_t(12));
        REQUIRE((c.desk.recall().isEmpty() &&
                 c.desk.approve().isEmpty())); // a script has no version to recall, and no ring is left
    }

    void plansAreEditedBeforeTheyStartAndBadFilesAreShown()
    {
        RolloutPlansWorld world;

        for (int i = 0; i < 6; ++i)
        {
            world.state(i, "2.0.0");
        }

        RolloutPlansConsole c(world);
        c.version(world, { "5%", "everyone" });
        const QString id = c.desk.chosen();
        rollout::Plan edited = c.plan();
        edited.name = "Acme for all";
        edited.rings[0] = *rollout::PlanCodec::ringFromText("60%");
        REQUIRE(c.plans.save(edited));
        UPDRAFT_COMPARE(c.desk.chosen(), id);
        UPDRAFT_COMPARE(c.desk.list()->count(), 1);
        UPDRAFT_COMPARE(c.desk.name(), QString("Acme for all"));
        UPDRAFT_COMPARE(c.cell(0, "name"), QString("Ring 1 (60%)"));
        REQUIRE(base::Fs::writeFileAtomic((world.plans() + "/rollout-00000000000000ff.json").toStdString(), "{}"));
        c.plans.refresh();
        REQUIRE(c.desk.refused().contains("rollout-00000000000000ff.json"));

        // a plan for another server is not judged by this one, and nothing of it can be signed
        rollout::Plan other = edited;
        c.plans.remove(id);
        UPDRAFT_COMPARE(c.desk.list()->count(), 0);
        other.server = "https://elsewhere.example.com";
        other.id = rollout::Plan::newId();
        other.revision = 0;
        REQUIRE(c.plans.save(other));
        REQUIRE(c.desk.reason().contains("another fleet server"));
        REQUIRE(c.desk.approve().isEmpty());

        // without a window to ask in, nothing is saved, signed or deleted
        c.plans.setAsk({});
        c.plans.askCreate();
        c.plans.askEdit(c.desk.chosen());
        c.plans.askDelete(c.desk.chosen());
        c.plans.askApprove(c.desk.chosen());
        c.plans.askRecall(c.desk.chosen());
        UPDRAFT_COMPARE(c.desk.list()->count(), 1);
    }

    void aNewPlanStartsLikeTheLastOne()
    {
        RolloutPlansWorld world;
        world.state(0, "2.0.0");
        RolloutPlansConsole c(world);
        const rollout::Plan first = c.plans.fresh();
        REQUIRE(!first.version);
        UPDRAFT_COMPARE(int(first.rings.size()), 3);
        const rollout::Plan saved = c.version(world,
        {
            "group:canary,soak=2h,max-failures=5%,min-results=1", "everyone,soak=0m,max-failures=5%,min-results=1"
        });
        rollout::Plan elsewhere = saved; // newer, but of another fleet
        elsewhere.id = rollout::Plan::newId();
        elsewhere.server = "https://elsewhere.example.com";
        elsewhere.created += std::chrono::hours(1);
        elsewhere.rings.erase(elsewhere.rings.begin());
        REQUIRE(c.plans.save(elsewhere));

        const rollout::Plan next = c.plans.fresh();
        REQUIRE((next.id != saved.id && next.revision == 0 && !next.started()));
        UPDRAFT_COMPARE(next.version->policyFile, world.policyFile());
        UPDRAFT_COMPARE(next.rings.size(), std::size_t(2));
        UPDRAFT_COMPARE(rollout::PlanCodec::ringToText(next.rings[0]), rollout::PlanCodec::ringToText(saved.rings[0]));
        REQUIRE((next.version->product.empty() && next.version->version.empty())); // what goes out is still chosen
        REQUIRE(base::Fs::remove(world.policyFile()));
        REQUIRE(c.plans.fresh().version->policyFile.empty());
    }
};

UPDRAFT_CASE(TstRolloutPlans, aVersionGoesFromPlanToHaltToOverride)
UPDRAFT_CASE(TstRolloutPlans, anApprovedRingIsPublished)
UPDRAFT_CASE(TstRolloutPlans, aRingSomebodyOvertookIsApprovedAgain)
UPDRAFT_CASE(TstRolloutPlans, aScriptIsSentToEachRingOnce)
UPDRAFT_CASE(TstRolloutPlans, plansAreEditedBeforeTheyStartAndBadFilesAreShown)
UPDRAFT_CASE(TstRolloutPlans, aNewPlanStartsLikeTheLastOne)
