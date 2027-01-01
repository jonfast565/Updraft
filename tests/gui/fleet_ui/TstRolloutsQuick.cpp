// The Rollouts page of the Qt Quick console, against a real in-process fleet server: making a staged rollout, signing
// its rings, what a halted one offers, the commands sent, and the second person's decision.
// UPDRAFT_SCREENSHOTS=<dir> saves the views in light and dark mode.
#include "../support/QtTestUtil.h"
#include "../support/QuickLook.h"
#include "RolloutsQuickWorld.h"
#include "support/Fetch.h"
#include "support/Operators.h"
#include "support/SealedScripts.h"
#include "support/Test.h"
#include "support/TestAdmin.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/console_core/CommandSender.h"
#include "updraft/console_core/ConsoleCore.h"
#include "updraft/console_core/Publishing.h"
#include "updraft/console_core/ServerAccount.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/model/CarriedStepBack.h"
#include "updraft/model/ChannelTarget.h"
#include "updraft/model/PackagePolicy.h"
#include "updraft/model/PackageTarget.h"
#include "updraft/model/Policy.h"
#include "updraft/model/ProductPolicy.h"
#include "updraft/model/Resolution.h"
#include "updraft/model/ResolveContext.h"
#include "updraft/rollout/PlanCodec.h"
#include "updraft/script_text/ScriptLanguages.h"

#include <QDir>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QWindow>

using namespace updraft;
using namespace updraft::fleet_ui;
using base::Json;
using fleet::CommandAction;
using keys::KeyRing;
using rollout::Plan;
using test::QuickLook;

class TstRolloutsQuick : public QObject
{
public:
    void anEmptyPageOffersTheFirst()
    {
        RolloutsQuickWorld world;

        REQUIRE(QuickLook::item(world.w(), "noStaged"));
        world.look("rollouts-0-empty");
        REQUIRE(QuickLook::click(world.w(), "emptyAction"));
        UPDRAFT_TRY(QuickLook::item(world.w(), "planVersion"), 5000);

        PlanForm* form = world.desk()->plan();

        UPDRAFT_COMPARE(form->whyNot(), QString("Choose the policy file."));
        REQUIRE(!QuickLook::enabled(world.w(), "yes"));
        form->usePolicy(QString::fromStdString(world.path("channels.json")));
        UPDRAFT_COMPARE(form->product(), QString("acme-app"));
        UPDRAFT_COMPARE(form->channel(), QString("stable"));
        world.type("planVersion", "two");
        REQUIRE(!form->versionProblem().isEmpty());
        world.type("planVersion", "2.1.0");
        UPDRAFT_COMPARE(form->whyNot(), QString());
        world.look("rollouts-1-plan");
        REQUIRE(QuickLook::click(world.w(), "yes"));
        UPDRAFT_TRY_COMPARE(world.staged()->list()->count(), 1, 10000);
        UPDRAFT_TRY_COMPARE(QuickLook::text(world.w(), "planTitle"), QString("acme-app 2.1.0 (stable)"), 5000);
        UPDRAFT_TRY(!QuickLook::item(world.w(), "planVersion"), 5000);
    }

    void ringsAreCheckedAsTheyAreEdited()
    {
        RolloutsQuickWorld world;
        PlanForm form;
        Plan plan = world.plans->fresh();
        plan.rings = { *rollout::PlanCodec::ringFromText("5%"), *rollout::PlanCodec::ringFromText("everyone") };
        std::optional<Plan> saved;

        const auto body = [&](const Plan& made)
        {
            saved = made;
        };

        form.ask(world.plans->inventory(), plan, body);
        form.usePolicy(QString::fromStdString(world.path("channels.json")));
        form.setVersion("2.1.0");

        const auto key = [&form](int i)
        {
            return form.rings()->rows()[i].value("key").toString();
        };

        const auto problem = [&form](int i)
        {
            return form.rings()->rows()[i].value("problem").toString();
        };

        UPDRAFT_COMPARE(form.whyNot(), QString());
        form.addRing(); // before everyone, who stay last
        UPDRAFT_COMPARE(form.rings()->count(), 3);
        UPDRAFT_COMPARE(form.rings()->rows()[1].value("percent").toString(), QString("10"));
        UPDRAFT_COMPARE(form.rings()->rows()[2].value("who").toInt(), int(PlanForm::Everyone));
        UPDRAFT_COMPARE(form.whyNot(), QString());
        form.setPercent(key(1), "3"); // fewer than the ring before
        REQUIRE(problem(1).contains("larger"));
        UPDRAFT_COMPARE(problem(0), QString());
        REQUIRE(form.whyNot().startsWith("Ring 2"));
        form.setPercent(key(1), "many");
        REQUIRE(!problem(1).isEmpty());
        form.setWho(key(0), PlanForm::Groups);
        UPDRAFT_COMPARE(problem(0), QString("Tick a group."));
        UPDRAFT_COMPARE(form.groups(), QStringList({ "canary", "office" }));
        form.toggleGroup(key(0), "canary");
        UPDRAFT_COMPARE(problem(0), QString());
        REQUIRE(form.rings()->rows()[0].value("adds").toString().contains('3'));
        form.setPercent(key(1), "50");
        form.setNumber(key(0), "soak", 1440);
        UPDRAFT_COMPARE(form.whyNot(), QString());
        form.setWho(key(1), PlanForm::Everyone); // only the last one can be
        REQUIRE(problem(1).contains("last"));
        form.removeRing(key(1));
        form.setWho(key(1), PlanForm::Percent); // a version has to reach everyone in the end
        form.setPercent(key(1), "50");
        REQUIRE(!form.whyNot().isEmpty());
        form.save();
        REQUIRE(!saved);
        form.setWho(key(1), PlanForm::Everyone);
        form.save();
        REQUIRE(saved);
        UPDRAFT_COMPARE(saved->rings[0].target.groups, std::vector<std::string>{ "canary" });
        UPDRAFT_COMPARE(saved->rings[0].soakMinutes, 1440);
        UPDRAFT_COMPARE(saved->problem(), std::string());
    }

    void aScriptIsStagedFromItsFile()
    {
        RolloutsQuickWorld world;

        REQUIRE(base::Fs::writeFileAtomic(world.path("tidy.sh"), "#!/bin/bash\necho tidy\n"));

        PlanForm form;
        std::optional<Plan> saved;
        Plan plan = world.plans->fresh();
        plan.rings = { *rollout::PlanCodec::ringFromText("everyone") };

        const auto body = [&](const Plan& made)
        {
            saved = made;
        };

        form.ask(world.plans->inventory(), plan, body);
        form.setWhat(PlanForm::Script);
        UPDRAFT_COMPARE(form.whyNot(), QString("Choose the script."));
        form.useScript(QString::fromStdString(world.path("nowhere.sh")));
        REQUIRE(!form.scriptProblem().isEmpty());
        form.useScript(QString::fromStdString(world.path("tidy.sh")));
        UPDRAFT_COMPARE(form.languages().value(form.language()),
                        QString::fromStdString(fleet::ScriptLanguages::displayName("bash")));
        form.setArguments("--all \"two words");
        REQUIRE(!form.argumentsProblem().isEmpty());
        form.setArguments("--all \"two words\"");
        UPDRAFT_COMPARE(form.whyNot(), QString());
        form.save();
        REQUIRE(saved);
        UPDRAFT_COMPARE(saved->command->command.script.args, std::vector<std::string>({ "--all", "two words" }));
        UPDRAFT_COMPARE(saved->command->command.script.interpreter, std::string("bash"));
    }

    void ringsAreApprovedOneByOne()
    {
        RolloutsQuickWorld world;

        world.plan(0);
        UPDRAFT_COMPARE(QuickLook::text(world.w(), "sign"), QString::fromUtf8("Approve ring 1…"));
        REQUIRE(QuickLook::click(world.w(), "sign"));
        UPDRAFT_TRY(QuickLook::item(world.w(), "approveSummary"), 5000);
        REQUIRE(!QuickLook::enabled(world.w(), "yes")); // no key yet
        world.look("rollouts-2-sign");
        REQUIRE(QuickLook::click(world.w(), "no"));
        UPDRAFT_TRY(!QuickLook::item(world.w(), "approveSummary"), 5000);
        UPDRAFT_COMPARE(int(world.plans->views().first().plan.approvedRings.size()), 0);
        world.approveFirst();

        for (int i = 0; i < 3; ++i)
        {
            world.installed(i, true);
        }

        world.client.refresh();
        UPDRAFT_TRY(!world.staged()->overrides() && world.staged()->approve().contains('2'), 10000);
        REQUIRE(!world.staged()->mayEdit());
        world.look("rollouts-3-ready");
    }

    void aReleaseLeadsToItsRollout()
    {
        RolloutsQuickWorld world;
        QSettings settings(world.dir.filePath("s.ini"), QSettings::IniFormat);
        Publishing publishing;

        publishing.setSettings(&settings);
        world.plans->setPublishing(&publishing);

        publish::Destination to;
        to.kind = publish::Destination::Kind::Folder;
        to.folder = world.dir.path().toStdString();

        publishing.setDestination(to);
        world.desk()->setPlace(ConsoleDesk::Overview);
        emit world.desk()->packager()->rolloutRequested("acme-app", "2.1.0");
        UPDRAFT_TRY(QuickLook::item(world.w(), "choosePolicy"), 10000);
        UPDRAFT_COMPARE(world.desk()->place(), int(ConsoleDesk::Rollouts));

        const PlanForm* form = world.desk()->plan();

        UPDRAFT_COMPARE(form->product() + '|' + form->version(), QString("acme-app|2.1.0"));
        UPDRAFT_COMPARE(form->policy().toStdString(), world.path("channels.json")); // the published one
        UPDRAFT_COMPARE(form->whyNot(), QString());
        REQUIRE(QuickLook::click(world.w(), "no"));
        QuickLook::settle();
        REQUIRE(world.plans->views().isEmpty()); // cancelled: nothing was saved
    }

    void aHaltedOneIsOverriddenWithAReason()
    {
        RolloutsQuickWorld world;

        world.plan();
        world.approveFirst();
        world.installed(0, false);
        world.installed(1, true);
        world.client.refresh();
        UPDRAFT_TRY(world.staged()->recall().contains("2.1.0"), 10000);
        REQUIRE(world.staged()->overrides());
        world.look("rollouts-4-halted");

        // a roll back starts with the machines that got it; the list of machines is an answer of its own and may come
        // later
        const auto target = [&]
        {
            return StagedDesk::received(world.plans->views().first().plan, world.plans->inventory());
        };

        UPDRAFT_TRY_COMPARE(target().machines, std::vector<std::string>{ RolloutsQuickWorld::machine(1) }, 10000);
        REQUIRE(!target().all);
        world.staged()->askToRollBack();
        UPDRAFT_TRY(QuickLook::item(world.w(), "steps"), 5000);
        UPDRAFT_COMPARE(world.desk()->sending()->target()->kind(), int(TargetModel::Chosen));
        REQUIRE(QuickLook::click(world.w(), "no"));
        UPDRAFT_TRY(!QuickLook::item(world.w(), "steps"), 5000);

        REQUIRE(QuickLook::click(world.w(), "sign"));
        world.useKey();
        REQUIRE(!world.desk()->approving()->whyNot().isEmpty()); // a reason is missing
        world.type("approveReason", "Known flaky host");
        UPDRAFT_COMPARE(world.desk()->approving()->whyNot(), QString());
        world.look("rollouts-5-override");
        REQUIRE(QuickLook::click(world.w(), "yes"));
        UPDRAFT_TRY_COMPARE(int(world.plans->views().first().plan.approvedRings.size()), 2, 10000);
        world.staged()->remove();
        UPDRAFT_TRY(QuickLook::item(world.w(), "yes"), 5000);
        REQUIRE(QuickLook::click(world.w(), "no"));
        UPDRAFT_COMPARE(world.staged()->list()->count(), 1);
        UPDRAFT_TRY(!QuickLook::item(world.w(), "yes"), 5000);
        world.staged()->remove();
        UPDRAFT_TRY(QuickLook::item(world.w(), "yes"), 5000);
        REQUIRE(QuickLook::click(world.w(), "yes"));
        UPDRAFT_TRY(QuickLook::item(world.w(), "noStaged"), 5000);
    }

    // One that signs for people: the question is the same, only without a key.
    void theFleetServerApprovesWithoutAKey()
    {
        RolloutsQuickWorld world;
        int yes = 0;

        const auto ask = [&](bool byServer)
        {
            ApprovalQuestion question
            {
                "Ring 1",
                "2.1.0 to 3 machines.",
                {},
                "Approve this ring",
                false,
                false,
                byServer
            };

            const auto peer = [&](const ApprovalQuestion::Approved& s)
            {
                REQUIRE(s.key.none());
                ++yes;
            };

            world.desk()->approving()->ask(question, peer);
            UPDRAFT_TRY(QuickLook::item(world.w(), "approveSummary"), 5000);
        };

        ask(false);
        REQUIRE((!QuickLook::enabled(world.w(), "yes") && QuickLook::item(world.w(), "keyFile") &&
                 !QuickLook::item(world.w(), "byServer")));
        REQUIRE(QuickLook::click(world.w(), "no"));
        UPDRAFT_TRY(!QuickLook::item(world.w(), "approveSummary"), 5000);
        UPDRAFT_COMPARE(yes, 0);
        ask(true);
        REQUIRE((!QuickLook::item(world.w(), "keyFile") && QuickLook::item(world.w(), "byServer")));
        world.look("rollouts-9-server-signs");
        REQUIRE(QuickLook::click(world.w(), "yes"));
        UPDRAFT_TRY_COMPARE(yes, 1, 5000);

        // Which it is: the server's word and what the trust file lets it do.
        ServerAccount* server = world.core.serverAccount();

        server->set("server-berlin");
        REQUIRE(server->approves()); // its certificate is on its way
        world.fleet.service("server-berlin", { "settings" });
        ++world.fleet.file.serial;
        world.learn();
        REQUIRE(!server->approves());
        server->set({});
        REQUIRE(!server->approves());
    }

    void aFinishedCommandSaysSo()
    {
        const auto state = [](const char* json, int targeted)
        {
            return CommandsDesk::stateOf(QJsonDocument::fromJson(json).object(), targeted).text;
        };

        UPDRAFT_COMPARE(state(R"({"applied":2})", 3), QString("In progress"));
        UPDRAFT_COMPARE(state(R"({"applied":3})", 3), QString("Done"));
        UPDRAFT_COMPARE(state(R"({"applied":2,"refused":1})", 3), QString("Done, 1 did not do it"));
        UPDRAFT_COMPARE(state(R"({"applied":2,"running":1})", 3), QString("Running on 1"));
        UPDRAFT_COMPARE(state(R"({"applied":1,"expired":true})", 3), QString("Expired"));
        UPDRAFT_COMPARE(state(R"({"applied":0})", 0), QString("In progress")); // nobody known is not everybody done
    }

    void aCommandSaysHowFarItIs()
    {
        const auto far = [](const char* json, int targeted)
        {
            return CommandsDesk::progress(QJsonDocument::fromJson(json).object(), targeted);
        };

        UPDRAFT_COMPARE(far(R"({"applied":26,"failed":1,"refused":1,"running":3})", 40), QString("28 of 40 finished"));
        UPDRAFT_COMPARE(far(R"({"applied":40})", 40), QString());
        UPDRAFT_COMPARE(far(R"({"applied":0})", 0), QString()); // nobody known: nothing to count

        RolloutsQuickWorld world;

        world.core.sender()->sendCommand(world.command(CommandAction::Install, "acme-app", "2.0.0"),
                                         keys::KeyRef::file(world.path("publisher.key")));
        UPDRAFT_TRY_COMPARE(world.commands()->list()->count(), 1, 10000);
        REQUIRE(QuickLook::click(world.w(), "bannerAction")); // the notice leads to them
        UPDRAFT_TRY(world.desk()->message().isEmpty(), 5000);

        int results = 0;

        for (QWindow* other : QGuiApplication::topLevelWindows())
        {
            if (other != world.w() && other->isVisible() && other->title().contains("Results"))
            {
                ++results;
                other->close();
            }
        }

        UPDRAFT_COMPARE(results, 1);
        world.w()->requestActivate();
        UPDRAFT_TRY(world.w()->isActive(), 5000);

        const std::string id = world.commands()->chosen().toStdString();
        for (int i = 0; i < 3; ++i)
        {
            world.post(R"({"type":"command_result","machine":")" + RolloutsQuickWorld::machine(i) + R"(","command":")" +
                       id + R"(","outcome":")" + (i ? "applied" : "failed") + R"(","code":"","final":true})");
        }

        world.client.refresh();
        UPDRAFT_TRY_COMPARE(world.commands()->list()->rows()[0].value("line").toString().section(", ", -1),
                            QString("3 of 8 finished"), 10000);

        const auto fact = [&world](const char* key)
        {
            const int row = world.commands()->facts()->rowOf(QLatin1String(key));

            return row < 0 ? QString() : world.commands()->facts()->rows()[row].value("value").toString();
        };

        UPDRAFT_COMPARE(fact("silent"), QString("5"));
        UPDRAFT_COMPARE(fact("by"), QString("Kim"));
        REQUIRE(!fact("until").isEmpty());
        world.desk()->showCommands(); // what the tile on the overview does
        UPDRAFT_COMPARE(world.desk()->rollouts()->view(), int(RolloutsDesk::Commands));
        world.look("rollouts-9-progress");
        world.type("commandSearch", "acme rate"); // by what it did, and by how it stands
        UPDRAFT_COMPARE(world.commands()->list()->count(), world.commands()->status().contains("rate") ? 1 : 0);
        world.type("commandSearch", "zzz");
        UPDRAFT_COMPARE(world.commands()->state(), int(CommandsDesk::NoMatch));
        UPDRAFT_COMPARE(world.commands()->title(), QString());
        world.look("rollouts-10-nothing-fits");
        REQUIRE(QuickLook::click(world.w(), "emptyAction"));
        UPDRAFT_COMPARE(world.commands()->list()->count(), 1);
    }

    void theCommandsSent()
    {
        RolloutsQuickWorld world;

        world.desk()->rollouts()->setView(RolloutsDesk::Commands);
        REQUIRE(QuickLook::item(world.w(), "noCommands"));
        REQUIRE(KeyRing::shared().add(world.pair.secretKey, nullptr)); // only what a known key signed is sent again
        world.core.sender()->sendCommand(world.command(CommandAction::Install, "acme-app", "2.0.0"),
                                         keys::KeyRef::saved());
        UPDRAFT_TRY_COMPARE(world.commands()->list()->count(), 1, 10000);
        UPDRAFT_TRY_COMPARE(QuickLook::text(world.w(), "commandTitle"), QString("Install acme-app 2.0.0"), 5000);
        UPDRAFT_COMPARE(world.commands()->status(), QString("In progress"));
        UPDRAFT_COMPARE(world.commands()->facts()->rows()[0].value("value").toString(), QString("Every machine"));
        REQUIRE(!world.commands()->mayRetry());
        REQUIRE(QuickLook::enabled(world.w(), "sendAgain"));
        world.look("rollouts-6-commands");
        REQUIRE(QuickLook::click(world.w(), "rollBackCommand"));
        UPDRAFT_TRY(QuickLook::item(world.w(), "steps"), 5000);
        UPDRAFT_COMPARE(world.desk()->sending()->target()->kind(), int(TargetModel::Everyone));
        REQUIRE(QuickLook::click(world.w(), "no"));
        UPDRAFT_TRY(!QuickLook::item(world.w(), "steps"), 5000);
        REQUIRE(QuickLook::click(world.w(), "sendAgain"));
        UPDRAFT_TRY(QuickLook::item(world.w(), "approveSummary"), 10000);
        REQUIRE(QuickLook::click(world.w(), "yes"));
        UPDRAFT_TRY_COMPARE(world.commands()->list()->count(), 2, 10000);
    }

    // What an AI client proposed becomes a command only as one of the person's own.
    void aDraftIsApprovedOrDenied()
    {
        RolloutsQuickWorld world;

        const auto post = [&](const std::string& command)
        {
            const auto result = test::Fetch::run(
                "POST", world.base().toStdString() + "/admin/drafts", ::updraft::test::TestAdmin::kToken,
                Json().set("reason", "The old one\xE2\x80\xAE crashes").set("command", *Json::parse(command)).dump());

            REQUIRE_MESSAGE(result.status == 200, result.body);
            return QString::fromStdString((*Json::parse(result.body))["id"].asString());
        };

        const auto state = [&](const QString& id)
        {
            return QString::fromStdString(
                (*Json::parse(test::Fetch::run("GET", world.base().toStdString() + "/admin/drafts/" + id.toStdString(),
                                               ::updraft::test::TestAdmin::kToken, "")
                                  .body))["state"]
                    .asString());
        };

        const QString install = post(R"({"action":"install","product":"acme-app","version":"2.1.0","machines":[")" +
                                     RolloutsQuickWorld::machine(0) + R"("]})");
        const QString script = post(
            R"({"action":"run-script","script":{"interpreter":"sh","body":"echo <b>one</b>\necho two\n"},"all":true})");

        world.desk()->rollouts()->setView(RolloutsDesk::Waiting);
        world.client.refresh();
        UPDRAFT_TRY_COMPARE(world.commands()->waiting()->count(), 2, 10000);

        world.commands()->chooseWaiting(script);
        REQUIRE((world.commands()->drafted() && world.commands()->draftTexts().size() == 1));
        UPDRAFT_TRY_COMPARE(QuickLook::text(world.w(), "draftText"), QString("echo <b>one</b>\necho two\n"), 5000);
        REQUIRE(QuickLook::text(world.w(), "draftReason").contains("<U+202E>"));
        REQUIRE(!QuickLook::item(world.w(), "review"));
        world.look("rollouts-9-draft");
        REQUIRE(QuickLook::click(world.w(), "denyDraft"));
        UPDRAFT_COMPARE(state(script), QString("waiting")); // it asks first
        UPDRAFT_TRY(QuickLook::item(world.w(), "yes"), 5000);
        REQUIRE(QuickLook::click(world.w(), "yes"));
        UPDRAFT_TRY_COMPARE(world.commands()->waiting()->count(), 1, 10000);
        UPDRAFT_COMPARE(state(script), QString("declined"));

        world.commands()->chooseWaiting(install);
        UPDRAFT_COMPARE(world.commands()->waitingTitle(), QString("Install acme-app 2.1.0"));
        REQUIRE(!world.commands()->draftCaution().isEmpty()); // the server alone says which machine that is
        world.core.sender()->sendCommand(world.command(CommandAction::Install, "acme-app", "2.1.0"),
                                         keys::KeyRef::file(world.path("publisher.key")));
        UPDRAFT_TRY_COMPARE(world.commands()->list()->count(), 1, 10000);
        UPDRAFT_COMPARE(state(install), QString("waiting")); // sent by hand, not from the draft
        REQUIRE(QuickLook::click(world.w(), "approveDraft"));
        UPDRAFT_TRY(QuickLook::item(world.w(), "approveSummary"), 10000); // one question, which says that, too
        REQUIRE(QuickLook::text(world.w(), "approveSummary").contains("Drafted by"));
        REQUIRE(QuickLook::text(world.w(), "approveWarning").contains("Nobody has vouched"));
        world.look("rollouts-10-sign-draft");
        world.useKey();
        REQUIRE(QuickLook::click(world.w(), "yes"));
        UPDRAFT_TRY_COMPARE(world.commands()->list()->count(), 2, 10000);
        UPDRAFT_TRY_COMPARE(state(install), QString("sent"), 10000);
        UPDRAFT_TRY_COMPARE(world.commands()->waiting()->count(), 0, 10000);
    }

    // One that automation signed says so, and is stopped from where it is seen. (That the server signs them:
    // tst_automation_approver.)
    void anAutomaticCommandSaysSo()
    {
        RolloutsQuickWorld world;

        world.core.sender()->sendCommand(world.command(CommandAction::Install, "acme-app", "2.1.0"),
                                         keys::KeyRef::file(world.path("publisher.key")));
        world.desk()->rollouts()->setView(RolloutsDesk::Commands);
        UPDRAFT_TRY_COMPARE(world.commands()->list()->count(), 1, 10000);
        REQUIRE((!world.commands()->automatic() && !QuickLook::item(world.w(), "stopAutomation")));

        const std::string id = world.commands()->chosen().toStdString();

        const auto addAutomaticCommand = [&]
        {
            REQUIRE(world.server.accounts().store().db().execute(
                "INSERT INTO automatic_commands(command, made, who, reason) VALUES (?,?,?,?)",
                { id, std::int64_t(1), "eve via key 'laptop'", "It crashes\xE2\x80\xAE" }));
        };

        world.server.exclusively(addAutomaticCommand);
        world.client.refresh();
        UPDRAFT_TRY(world.commands()->automatic(), 10000);
        REQUIRE(world.commands()->list()->rows()[0].value("line").toString().startsWith("Automatic"));

        QStringList facts;

        for (const QVariantMap& f : world.commands()->facts()->rows())
        {
            facts << f.value("value").toString();
        }

        REQUIRE((facts.contains("eve via key 'laptop'") && facts.contains("It crashes<U+202E>")));
        world.look("rollouts-11-automatic");

        QString said;

        const auto onNotice = [&](const QString& text)
        {
            said += text;
        };

        QObject::connect(&world.core, &ConsoleCore::notice, &world.core, onNotice);
        REQUIRE(QuickLook::click(world.w(), "stopAutomation"));
        UPDRAFT_TRY(said.contains("Automation is stopped"), 10000);

        const auto parsed = Json::parse(test::Fetch::run("GET", world.base().toStdString() + "/admin/automation",
                                                         ::updraft::test::TestAdmin::kToken, "")
                                            .body);

        REQUIRE((parsed && (*parsed)["automation"].contains("stopped")));
    }

    void theSecondPersonDecides()
    {
        RolloutsQuickWorld world(false);

        REQUIRE(base::Fs::writeFileAtomic(world.path("sam.key"), base::Crypto::toBase64(world.sam.pair.secretKey)));

        QString said;

        const auto onNotice = [&](const QString& text)
        {
            said += text;
        };

        QObject::connect(&world.core, &ConsoleCore::notice, &world.core, onNotice);

        const auto first = [&](std::int64_t serial, const std::string& body)
        {
            fleet::Command command = test::Operators::script(serial, RolloutsQuickWorld::machine(0), body);
            command.needsTwo = true;
            command.account = world.alex.id();
            command = test::SealedScripts::of(
                command, { { RolloutsQuickWorld::machine(0), base::Crypto::generateKeyPair().publicKey } },
                world.alex.pair.secretKey, { world.alex.pair.publicKey, world.sam.pair.publicKey });
            const Json json = Json().set(
                "envelope", *Json::parse(fleet::CommandSigner::approveFirst(command, world.alex.pair.secretKey)));

            UPDRAFT_COMPARE(test::Fetch::run("POST", world.base().toStdString() + "/admin/pending",
                                             ::updraft::test::TestAdmin::kToken, json.dump())
                                .status,
                            200);
        };

        first(100, "# clean up\nrm -rf /tmp/acme\necho done \xE2\x80\xAE\n");
        first(101, "id\n");
        world.desk()->rollouts()->setView(RolloutsDesk::Waiting);
        world.client.refresh();
        UPDRAFT_TRY_COMPARE(world.commands()->waiting()->count(), 2, 10000);
        REQUIRE(!world.commands()->waitingNote().isEmpty()); // nobody can say who signed yet
        world.learn();
        UPDRAFT_TRY(world.commands()->waitingLine().contains("Alex from IT"), 5000);
        world.look("rollouts-7-waiting");

        ReviewDesk* desk = world.desk()->rollouts()->review();

        world.commands()->chooseWaiting("cmd-100");
        REQUIRE(QuickLook::click(world.w(), "review"));
        UPDRAFT_TRY(QuickLook::item(world.w(), "first"), 5000);
        REQUIRE(desk->genuine());
        REQUIRE((desk->texts().isEmpty() &&
                 desk->whyNot().contains("read what it does"))); // encrypted for the two who sign it
        REQUIRE(!QuickLook::enabled(world.w(), "yes"));
        desk->key()->use(QString::fromStdString(world.path("publisher.key"))); // not one of them
        REQUIRE((desk->texts().isEmpty() && desk->whyNot().contains("can't open")));
        desk->approve();
        UPDRAFT_COMPARE(world.commands()->waiting()->count(), 2);
        desk->key()->use(QString::fromStdString(world.path("sam.key")));
        REQUIRE(desk->texts().first().toMap().value("text").toString().contains("rm -rf"));
        world.look("rollouts-8-review");
        REQUIRE(QuickLook::click(world.w(), "yes"));
        UPDRAFT_TRY_COMPARE(world.commands()->waiting()->count(), 1, 10000);
        UPDRAFT_TRY_COMPARE(world.commands()->list()->count(), 1, 10000); // now it is sent
        UPDRAFT_TRY(said.contains("Approved by two people"), 5000);
        UPDRAFT_TRY(!QuickLook::item(world.w(), "first"), 5000);

        REQUIRE(QuickLook::click(world.w(), "review"));
        UPDRAFT_TRY(QuickLook::item(world.w(), "decline"), 5000);
        REQUIRE(QuickLook::click(world.w(), "decline"));
        UPDRAFT_COMPARE(world.commands()->waiting()->count(), 1); // it asks first

        QQuickItem* sure = nullptr;

        UPDRAFT_TRY((sure = world.w()->activeFocusItem()) && sure->objectName() == "no",
                    5000); // Cancel has the keyboard
        QTest::keyClick(world.w(), Qt::Key_Backtab);
        QTest::keyClick(world.w(), Qt::Key_Tab);
        QTest::keyClick(world.w(), Qt::Key_Tab);
        QTest::keyClick(world.w(), Qt::Key_Return);
        UPDRAFT_TRY_COMPARE(world.commands()->waiting()->count(), 0, 10000);
        UPDRAFT_COMPARE(world.commands()->list()->count(), 1);
        REQUIRE(said.contains("Denied"));
    }
};

UPDRAFT_CASE(TstRolloutsQuick, anEmptyPageOffersTheFirst)
UPDRAFT_CASE(TstRolloutsQuick, ringsAreCheckedAsTheyAreEdited)
UPDRAFT_CASE(TstRolloutsQuick, aScriptIsStagedFromItsFile)
UPDRAFT_CASE(TstRolloutsQuick, ringsAreApprovedOneByOne)
UPDRAFT_CASE(TstRolloutsQuick, aReleaseLeadsToItsRollout)
UPDRAFT_CASE(TstRolloutsQuick, aHaltedOneIsOverriddenWithAReason)
UPDRAFT_CASE(TstRolloutsQuick, theFleetServerApprovesWithoutAKey)
UPDRAFT_CASE(TstRolloutsQuick, aFinishedCommandSaysSo)
UPDRAFT_CASE(TstRolloutsQuick, aCommandSaysHowFarItIs)
UPDRAFT_CASE(TstRolloutsQuick, theCommandsSent)
UPDRAFT_CASE(TstRolloutsQuick, aDraftIsApprovedOrDenied)
UPDRAFT_CASE(TstRolloutsQuick, anAutomaticCommandSaysSo)
UPDRAFT_CASE(TstRolloutsQuick, theSecondPersonDecides)
