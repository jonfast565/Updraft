// The Rollouts page of the Qt Quick console, against a real in-process fleet server: making a staged rollout, signing its
// rings, what a halted one offers, the commands sent, and the second person's decision.
// UPDRAFT_SCREENSHOTS=<dir> saves the views in light and dark mode.
#include "../support/FleetServerTest.h"
#include "../support/QuickLook.h"
#include "Fetch.h"
#include "FleetServer.h"
#include "Operators.h"
#include "SealedScripts.h"
#include "ThisComputer.h"
#include "Test.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/fleet_ui/FleetWindow.h"
#include "updraft/fleet_ui/Publishing.h"
#include "updraft/fleet_ui/RolloutPlans.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/model/Policy.h"
#include "updraft/publish/PolicyEditor.h"
#include "updraft/secret_store/SecretStore.h"

#include <QDir>
#include <QJsonDocument>
#include <QTemporaryDir>
#include "QtTestUtil.h"

using namespace updraft;
using namespace updraft::fleet_ui;
using base::Json;
using fleet::CommandAction;
using keys::KeyRing;
using rollout::Plan;
using test::Operator;
using test::QuickLook;

namespace
{

struct World
{
    QTemporaryDir dir;
    // `pair` is Kim's, who does the rollouts; two people sign scripts.
    Operator kim{ "Kim", { "install", "rollback", "check-now" } }, alex{ "Alex from IT", { "run-script" } },
        sam{ "Sam", { "run-script" } };
    base::Crypto::KeyPair pair = kim.pair;
    test::ThisComputer here; // knows no fleet yet
    test::TestFleet fleet = test::Operators::fleet({ &kim, &alex, &sam }, { "run-script" });
    FleetServer server
    {
        [this]
        {
            fleet.account(kim.id()).may.insert(fleet.account(kim.id()).may.end(),
                                               { Right::kPolicy, Right::kRelease });
            REQUIRE(QDir().mkpath(dir.filePath("updates")));
            REQUIRE((base::Fs::writeFileAtomic(path("root.pem"), fleet.root.front().pem()) &&
                     base::Fs::writeFileAtomic(path("updates/trust.json"), fleet.json()) &&
                     base::Fs::writeFileAtomic(path("updates/trust.json.sig"), fleet.sig())));
            FleetServer::Options o;
            o.adminToken = "admin";
            o.rootFile = path("root.pem");
            o.updates.folder = path("updates");
            o.automation = { "bot", path("automation") };
            return o;
        }()
    };
    QtFleetClient client;
    ConsoleCore core{ &client };
    std::unique_ptr<RolloutPlans> plans;
    std::unique_ptr<FleetWindow> made;

    explicit World(bool knows = true)
    {
        KeyRing::use(std::make_unique<KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));

        if (knows)
        {
            learn();
        }

        QString err;
        REQUIRE_MESSAGE(FleetServerTest::start(server, &err), qPrintable(err));
        REQUIRE(base::Fs::writeFileAtomic(path("publisher.key"), base::Crypto::toBase64(pair.secretKey)));
        publish::PolicyEditor e = publish::PolicyEditor::empty();
        REQUIRE(e.promote("acme-app", "stable", "2.0.0").empty());
        const auto s = e.finish(pair.secretKey, nullptr);
        REQUIRE((publish::PolicyFile{ s->json, s->signature }.write(path("channels.json"), nullptr)));

        for (int i = 0; i < 8; ++i)
        {
            state(i, "2.0.0");
        }

        REQUIRE(client.setServer(QUrl(base()), "admin").isEmpty());
        plans = std::make_unique<RolloutPlans>(&client, QString::fromStdString(path("plans")));
        core.follow(plans.get());
        made = std::make_unique<FleetWindow>(&core);
        made->desk()->setRolloutPlans(plans.get());
        made->desk()->setPlace(ConsoleDesk::Rollouts);
        made->show();
        client.refresh();
        UPDRAFT_TRY_COMPARE(int(client.machines().size()), 8, 10000);
        UPDRAFT_TRY(w()->isActive(), 5000);
    }

    // This computer is told the fleet's root certificate.
    void learn()
    {
        test::ThisComputer::know(fleet);
        core.fleetTrust()->refresh();
    }

    QQuickWindow* w() const { return made->window(); }

    ConsoleDesk* desk() const { return made->desk(); }

    StagedDesk* staged() const { return desk()->rollouts()->staged(); }

    CommandsDesk* commands() const { return desk()->rollouts()->commands(); }

    std::string path(const char* name) const { return dir.filePath(name).toStdString(); }

    QString base() const { return QStringLiteral("http://127.0.0.1:%1").arg(server.port()); }

    static std::string machine(int i) { return "00000000000000" + std::to_string(10 + i); }

    void post(const std::string& report) const
    {
        UPDRAFT_COMPARE(
            test::Fetch::run("POST", base().toStdString() + "/v1/report", "", R"({"reports":[)" + report + "]}").status,
            200);
    }

    void state(int i, const std::string& version) const
    {
        post(R"({"type":"state","machine":")" + machine(i) +
             R"(","platform":"macos-arm64","agent":"1.2.0","host_groups":[")" + (i < 3 ? "canary" : "office") +
             R"("],"products":[{"product":"acme-app","installed":")" + version +
             R"(","channel":"stable","install_mode":"auto"}]})");
    }

    void installed(int i, bool well) const
    {
        post(R"({"machine":")" + machine(i) +
             R"(","product":"acme-app","from":"2.0.0","version":"2.1.0","kind":"update","outcome":")" +
             (well ? "succeeded" : "failed") + R"(","error_code":")" + (well ? "" : "health") + "\"}");
        state(i, well ? "2.1.0" : "2.0.0");
    }

    // 2.1.0 to the canaries, then everyone.
    QString plan(int soak = 60) const
    {
        Plan p = plans->fresh();
        p.name = "acme-app 2.1.0";
        p.version = rollout::VersionChange{ "acme-app", "2.1.0", "stable", path("channels.json") };

        p.rings =
        {
            *rollout::PlanCodec::ringFromText("group:canary,soak=" + std::to_string(soak) + "m,min-results=1"),
            *rollout::PlanCodec::ringFromText("everyone")
        };

        REQUIRE(plans->save(p));
        UPDRAFT_TRY(staged()->list()->count() == 1 && !staged()->approve().isEmpty(), 10000);
        return staged()->chosen();
    }

    void useKey() const
    {
        UPDRAFT_TRY(QuickLook::item(w(), "keyFile"), 5000);
        desk()->approving()->key()->use(QString::fromStdString(path("publisher.key")));
        UPDRAFT_COMPARE(desk()->approving()->key()->problem(), QString());
    }

    void approveFirst() const
    {
        REQUIRE(QuickLook::click(w(), "sign"));
        useKey();
        REQUIRE(QuickLook::click(w(), "yes"));
        UPDRAFT_TRY_COMPARE(int(plans->views().first().plan.approvedRings.size()), 1, 10000);
        UPDRAFT_TRY(!staged()->approve().isEmpty() &&
                        staged()->rings()->rows()[0].value("healthy").toString() != QString::fromUtf8("–"),
                    10000);
    }

    void type(const QString& field, const QString& text) const
    {
        QQuickItem* f = QuickLook::item(w(), field);
        REQUIRE_MESSAGE(f, qPrintable(field));
        f->forceActiveFocus();
        QTest::keyClick(w(), Qt::Key_A, Qt::ControlModifier);

        for (const QChar c : text)
        {
            QTest::keyClick(w(), c.toLatin1());
        }

        QuickLook::settle();
    }

    void look(const QString& name) const
    {
        test::Wait::wait(60);
        UPDRAFT_COMPARE(QuickLook::unnamed(w()), QString());
        QuickLook::snapBoth(w(), name);
    }

    fleet::Command command(CommandAction a, const std::string& product = {}, const std::string& version = {}) const
    {
        fleet::Command c = test::Operators::script(100, machine(0));
        c.action = a;
        c.script = {};
        c.product = product;
        c.version = version;
        c.machines.clear();
        c.allMachines = true;
        return c;
    }
};

} // namespace

class TstRolloutsQuick : public QObject
{
public:
    void anEmptyPageOffersTheFirst()
    {
        World w;
        REQUIRE(QuickLook::item(w.w(), "noStaged"));
        w.look("rollouts-0-empty");
        REQUIRE(QuickLook::click(w.w(), "emptyAction"));
        UPDRAFT_TRY(QuickLook::item(w.w(), "planVersion"), 5000);
        PlanForm* f = w.desk()->plan();
        UPDRAFT_COMPARE(f->whyNot(), QString("Choose the policy file."));
        REQUIRE(!QuickLook::enabled(w.w(), "yes"));
        f->usePolicy(QString::fromStdString(w.path("channels.json")));
        UPDRAFT_COMPARE(f->product(), QString("acme-app"));
        UPDRAFT_COMPARE(f->channel(), QString("stable"));
        w.type("planVersion", "two");
        REQUIRE(!f->versionProblem().isEmpty());
        w.type("planVersion", "2.1.0");
        UPDRAFT_COMPARE(f->whyNot(), QString());
        w.look("rollouts-1-plan");
        REQUIRE(QuickLook::click(w.w(), "yes"));
        UPDRAFT_TRY_COMPARE(w.staged()->list()->count(), 1, 10000);
        UPDRAFT_TRY_COMPARE(QuickLook::text(w.w(), "planTitle"), QString("acme-app 2.1.0 (stable)"), 5000);
        UPDRAFT_TRY(!QuickLook::item(w.w(), "planVersion"), 5000);
    }

    void ringsAreCheckedAsTheyAreEdited()
    {
        World w;
        PlanForm f;
        Plan p = w.plans->fresh();
        p.rings = { *rollout::PlanCodec::ringFromText("5%"), *rollout::PlanCodec::ringFromText("everyone") };
        std::optional<Plan> saved;
        f.ask(w.plans->inventory(), p,
              [&](const Plan& made)
              {
                  saved = made;
              });
        f.usePolicy(QString::fromStdString(w.path("channels.json")));
        f.setVersion("2.1.0");
        const auto key = [&f](int i)
        {
            return f.rings()->rows()[i].value("key").toString();
        };

        const auto problem = [&f](int i)
        {
            return f.rings()->rows()[i].value("problem").toString();
        };

        UPDRAFT_COMPARE(f.whyNot(), QString());
        f.addRing(); // before everyone, who stay last
        UPDRAFT_COMPARE(f.rings()->count(), 3);
        UPDRAFT_COMPARE(f.rings()->rows()[1].value("percent").toString(), QString("10"));
        UPDRAFT_COMPARE(f.rings()->rows()[2].value("who").toInt(), int(PlanForm::Everyone));
        UPDRAFT_COMPARE(f.whyNot(), QString());
        f.setPercent(key(1), "3"); // fewer than the ring before
        REQUIRE(problem(1).contains("larger"));
        UPDRAFT_COMPARE(problem(0), QString());
        REQUIRE(f.whyNot().startsWith("Ring 2"));
        f.setPercent(key(1), "many");
        REQUIRE(!problem(1).isEmpty());
        f.setWho(key(0), PlanForm::Groups);
        UPDRAFT_COMPARE(problem(0), QString("Tick a group."));
        UPDRAFT_COMPARE(f.groups(), QStringList({ "canary", "office" }));
        f.toggleGroup(key(0), "canary");
        UPDRAFT_COMPARE(problem(0), QString());
        REQUIRE(f.rings()->rows()[0].value("adds").toString().contains('3'));
        f.setPercent(key(1), "50");
        f.setNumber(key(0), "soak", 1440);
        UPDRAFT_COMPARE(f.whyNot(), QString());
        f.setWho(key(1), PlanForm::Everyone); // only the last one can be
        REQUIRE(problem(1).contains("last"));
        f.removeRing(key(1));
        f.setWho(key(1), PlanForm::Percent); // a version has to reach everyone in the end
        f.setPercent(key(1), "50");
        REQUIRE(!f.whyNot().isEmpty());
        f.save();
        REQUIRE(!saved);
        f.setWho(key(1), PlanForm::Everyone);
        f.save();
        REQUIRE(saved);
        UPDRAFT_COMPARE(saved->rings[0].target.groups, std::vector<std::string>{ "canary" });
        UPDRAFT_COMPARE(saved->rings[0].soakMinutes, 1440);
        UPDRAFT_COMPARE(saved->problem(), std::string());
    }

    void aScriptIsStagedFromItsFile()
    {
        World w;
        REQUIRE(base::Fs::writeFileAtomic(w.path("tidy.sh"), "#!/bin/bash\necho tidy\n"));
        PlanForm f;
        std::optional<Plan> saved;
        Plan p = w.plans->fresh();
        p.rings = { *rollout::PlanCodec::ringFromText("everyone") };
        f.ask(w.plans->inventory(), p,
              [&](const Plan& made)
              {
                  saved = made;
              });
        f.setWhat(PlanForm::Script);
        UPDRAFT_COMPARE(f.whyNot(), QString("Choose the script."));
        f.useScript(QString::fromStdString(w.path("nowhere.sh")));
        REQUIRE(!f.scriptProblem().isEmpty());
        f.useScript(QString::fromStdString(w.path("tidy.sh")));
        UPDRAFT_COMPARE(f.languages().value(f.language()),
                        QString::fromStdString(fleet::ScriptLanguages::displayName("bash")));
        f.setArguments("--all \"two words");
        REQUIRE(!f.argumentsProblem().isEmpty());
        f.setArguments("--all \"two words\"");
        UPDRAFT_COMPARE(f.whyNot(), QString());
        f.save();
        REQUIRE(saved);
        UPDRAFT_COMPARE(saved->command->command.script.args, std::vector<std::string>({ "--all", "two words" }));
        UPDRAFT_COMPARE(saved->command->command.script.interpreter, std::string("bash"));
    }

    void ringsAreApprovedOneByOne()
    {
        World w;
        w.plan(0);
        UPDRAFT_COMPARE(QuickLook::text(w.w(), "sign"), QString::fromUtf8("Approve ring 1…"));
        REQUIRE(QuickLook::click(w.w(), "sign"));
        UPDRAFT_TRY(QuickLook::item(w.w(), "approveSummary"), 5000);
        REQUIRE(!QuickLook::enabled(w.w(), "yes")); // no key yet
        w.look("rollouts-2-sign");
        REQUIRE(QuickLook::click(w.w(), "no"));
        UPDRAFT_TRY(!QuickLook::item(w.w(), "approveSummary"), 5000);
        UPDRAFT_COMPARE(int(w.plans->views().first().plan.approvedRings.size()), 0);
        w.approveFirst();

        for (int i = 0; i < 3; ++i)
        {
            w.installed(i, true);
        }

        w.client.refresh();
        UPDRAFT_TRY(!w.staged()->overrides() && w.staged()->approve().contains('2'), 10000);
        REQUIRE(!w.staged()->mayEdit());
        w.look("rollouts-3-ready");
    }

    void aReleaseLeadsToItsRollout()
    {
        World w;
        QSettings settings(w.dir.filePath("s.ini"), QSettings::IniFormat);
        Publishing publishing;
        publishing.setSettings(&settings);
        w.plans->setPublishing(&publishing);
        publish::Destination to;
        to.kind = publish::Destination::Kind::Folder;
        to.folder = w.dir.path().toStdString();
        publishing.setDestination(to);
        w.desk()->setPlace(ConsoleDesk::Overview);
        emit w.desk()->packager()->rolloutRequested("acme-app", "2.1.0");
        UPDRAFT_TRY(QuickLook::item(w.w(), "choosePolicy"), 10000);
        UPDRAFT_COMPARE(w.desk()->place(), int(ConsoleDesk::Rollouts));
        const PlanForm* f = w.desk()->plan();
        UPDRAFT_COMPARE(f->product() + '|' + f->version(), QString("acme-app|2.1.0"));
        UPDRAFT_COMPARE(f->policy().toStdString(), w.path("channels.json")); // the published one
        UPDRAFT_COMPARE(f->whyNot(), QString());
        REQUIRE(QuickLook::click(w.w(), "no"));
        QuickLook::settle();
        REQUIRE(w.plans->views().isEmpty()); // cancelled: nothing was saved
    }

    void aHaltedOneIsOverriddenWithAReason()
    {
        World w;
        w.plan();
        w.approveFirst();
        w.installed(0, false);
        w.installed(1, true);
        w.client.refresh();
        UPDRAFT_TRY(w.staged()->recall().contains("2.1.0"), 10000);
        REQUIRE(w.staged()->overrides());
        w.look("rollouts-4-halted");
        // a roll back starts with the machines that got it
        const PushTarget t = StagedDesk::received(w.plans->views().first().plan, w.plans->inventory());
        UPDRAFT_COMPARE(t.machines, std::vector<std::string>{ World::machine(1) });
        REQUIRE(!t.all);
        w.staged()->askToRollBack();
        UPDRAFT_TRY(QuickLook::item(w.w(), "steps"), 5000);
        UPDRAFT_COMPARE(w.desk()->sending()->target()->kind(), int(TargetModel::Chosen));
        REQUIRE(QuickLook::click(w.w(), "no"));
        UPDRAFT_TRY(!QuickLook::item(w.w(), "steps"), 5000);

        REQUIRE(QuickLook::click(w.w(), "sign"));
        w.useKey();
        REQUIRE(!w.desk()->approving()->whyNot().isEmpty()); // a reason is missing
        w.type("approveReason", "Known flaky host");
        UPDRAFT_COMPARE(w.desk()->approving()->whyNot(), QString());
        w.look("rollouts-5-override");
        REQUIRE(QuickLook::click(w.w(), "yes"));
        UPDRAFT_TRY_COMPARE(int(w.plans->views().first().plan.approvedRings.size()), 2, 10000);
        w.staged()->remove();
        UPDRAFT_TRY(QuickLook::item(w.w(), "yes"), 5000);
        REQUIRE(QuickLook::click(w.w(), "no"));
        UPDRAFT_COMPARE(w.staged()->list()->count(), 1);
        UPDRAFT_TRY(!QuickLook::item(w.w(), "yes"), 5000);
        w.staged()->remove();
        UPDRAFT_TRY(QuickLook::item(w.w(), "yes"), 5000);
        REQUIRE(QuickLook::click(w.w(), "yes"));
        UPDRAFT_TRY(QuickLook::item(w.w(), "noStaged"), 5000);
    }

    // One that signs for people: the question is the same, only without a key.
    void theFleetServerApprovesWithoutAKey()
    {
        World w;
        int yes = 0;
        const auto ask = [&](bool byServer)
        {
            ApprovalQuestion q
            {
                "Ring 1",
                "2.1.0 to 3 machines.",
                {},
                "Approve this ring",
                false,
                false,
                byServer
            };

            w.desk()->approving()->ask(q,
                                       [&](const ApprovalQuestion::Approved& s)
                                       {
                                           REQUIRE(s.key.none());
                                           ++yes;
                                       });
            UPDRAFT_TRY(QuickLook::item(w.w(), "approveSummary"), 5000);
        };

        ask(false);
        REQUIRE((!QuickLook::enabled(w.w(), "yes") && QuickLook::item(w.w(), "keyFile") &&
                 !QuickLook::item(w.w(), "byServer")));
        REQUIRE(QuickLook::click(w.w(), "no"));
        UPDRAFT_TRY(!QuickLook::item(w.w(), "approveSummary"), 5000);
        UPDRAFT_COMPARE(yes, 0);
        ask(true);
        REQUIRE((!QuickLook::item(w.w(), "keyFile") && QuickLook::item(w.w(), "byServer")));
        w.look("rollouts-9-server-signs");
        REQUIRE(QuickLook::click(w.w(), "yes"));
        UPDRAFT_TRY_COMPARE(yes, 1, 5000);

        // Which it is: the server's word and what the trust file lets it do.
        ServerAccount* server = w.core.serverAccount();
        server->set("server-berlin");
        REQUIRE(server->approves()); // its certificate is on its way
        w.fleet.service("server-berlin", { "settings" });
        ++w.fleet.file.serial;
        w.learn();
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
        World w;
        w.core.sendCommand(w.command(CommandAction::Install, "acme-app", "2.0.0"),
                           keys::KeyRef::file(w.path("publisher.key")));
        UPDRAFT_TRY_COMPARE(w.commands()->list()->count(), 1, 10000);
        REQUIRE(QuickLook::click(w.w(), "bannerAction")); // the notice leads to them
        UPDRAFT_TRY(w.desk()->message().isEmpty(), 5000);
        int results = 0;

        for (QWindow* other : QGuiApplication::topLevelWindows())
        {
            if (other != w.w() && other->isVisible() && other->title().contains("Results"))
            {
                ++results;
                other->close();
            }
        }

        UPDRAFT_COMPARE(results, 1);
        w.w()->requestActivate();
        UPDRAFT_TRY(w.w()->isActive(), 5000);

        const std::string id = w.commands()->chosen().toStdString();
        for (int i = 0; i < 3; ++i)
        {
            w.post(R"({"type":"command_result","machine":")" + World::machine(i) + R"(","command":")" + id +
                   R"(","outcome":")" + (i ? "applied" : "failed") + R"(","code":"","final":true})");
        }

        w.client.refresh();
        UPDRAFT_TRY_COMPARE(w.commands()->list()->rows()[0].value("line").toString().section(", ", -1),
                            QString("3 of 8 finished"), 10000);
        const auto fact = [&w](const char* key)
        {
            const int row = w.commands()->facts()->rowOf(QLatin1String(key));
            return row < 0 ? QString() : w.commands()->facts()->rows()[row].value("value").toString();
        };

        UPDRAFT_COMPARE(fact("silent"), QString("5"));
        UPDRAFT_COMPARE(fact("by"), QString("Kim"));
        REQUIRE(!fact("until").isEmpty());
        w.desk()->showCommands(); // what the tile on the overview does
        UPDRAFT_COMPARE(w.desk()->rollouts()->view(), int(RolloutsDesk::Commands));
        w.look("rollouts-9-progress");
        w.type("commandSearch", "acme rate"); // by what it did, and by how it stands
        UPDRAFT_COMPARE(w.commands()->list()->count(), w.commands()->status().contains("rate") ? 1 : 0);
        w.type("commandSearch", "zzz");
        UPDRAFT_COMPARE(w.commands()->state(), int(CommandsDesk::NoMatch));
        UPDRAFT_COMPARE(w.commands()->title(), QString());
        w.look("rollouts-10-nothing-fits");
        REQUIRE(QuickLook::click(w.w(), "emptyAction"));
        UPDRAFT_COMPARE(w.commands()->list()->count(), 1);
    }

    void theCommandsSent()
    {
        World w;
        w.desk()->rollouts()->setView(RolloutsDesk::Commands);
        REQUIRE(QuickLook::item(w.w(), "noCommands"));
        REQUIRE(KeyRing::shared().add(w.pair.secretKey, nullptr)); // only what a known key signed is sent again
        w.core.sendCommand(w.command(CommandAction::Install, "acme-app", "2.0.0"), keys::KeyRef::saved());
        UPDRAFT_TRY_COMPARE(w.commands()->list()->count(), 1, 10000);
        UPDRAFT_TRY_COMPARE(QuickLook::text(w.w(), "commandTitle"), QString("Install acme-app 2.0.0"), 5000);
        UPDRAFT_COMPARE(w.commands()->status(), QString("In progress"));
        UPDRAFT_COMPARE(w.commands()->facts()->rows()[0].value("value").toString(), QString("Every machine"));
        REQUIRE(!w.commands()->mayRetry());
        REQUIRE(QuickLook::enabled(w.w(), "sendAgain"));
        w.look("rollouts-6-commands");
        REQUIRE(QuickLook::click(w.w(), "rollBackCommand"));
        UPDRAFT_TRY(QuickLook::item(w.w(), "steps"), 5000);
        UPDRAFT_COMPARE(w.desk()->sending()->target()->kind(), int(TargetModel::Everyone));
        REQUIRE(QuickLook::click(w.w(), "no"));
        UPDRAFT_TRY(!QuickLook::item(w.w(), "steps"), 5000);
        REQUIRE(QuickLook::click(w.w(), "sendAgain"));
        UPDRAFT_TRY(QuickLook::item(w.w(), "approveSummary"), 10000);
        REQUIRE(QuickLook::click(w.w(), "yes"));
        UPDRAFT_TRY_COMPARE(w.commands()->list()->count(), 2, 10000);
    }

    // What an AI client proposed becomes a command only as one of the person's own.
    void aDraftIsApprovedOrDenied()
    {
        World w;
        const auto post = [&](const std::string& command)
        {
            const auto a = test::Fetch::run(
                "POST", w.base().toStdString() + "/admin/drafts", "admin",
                Json().set("reason", "The old one\xE2\x80\xAE crashes").set("command", *Json::parse(command)).dump());
            REQUIRE_MESSAGE(a.status == 200, a.body);
            return QString::fromStdString((*Json::parse(a.body))["id"].asString());
        };

        const auto state = [&](const QString& id)
        {
            return QString::fromStdString((*Json::parse(
                test::Fetch::run("GET", w.base().toStdString() + "/admin/drafts/" + id.toStdString(), "admin", "")
                    .body))["state"]
                                              .asString());
        };

        const QString install = post(R"({"action":"install","product":"acme-app","version":"2.1.0","machines":[")" +
                                     World::machine(0) + R"("]})");
        const QString script = post(
            R"({"action":"run-script","script":{"interpreter":"sh","body":"echo <b>one</b>\necho two\n"},"all":true})");
        w.desk()->rollouts()->setView(RolloutsDesk::Waiting);
        w.client.refresh();
        UPDRAFT_TRY_COMPARE(w.commands()->waiting()->count(), 2, 10000);

        w.commands()->chooseWaiting(script);
        REQUIRE((w.commands()->drafted() && w.commands()->draftTexts().size() == 1));
        UPDRAFT_TRY_COMPARE(QuickLook::text(w.w(), "draftText"), QString("echo <b>one</b>\necho two\n"), 5000);
        REQUIRE(QuickLook::text(w.w(), "draftReason").contains("<U+202E>"));
        REQUIRE(!QuickLook::item(w.w(), "review"));
        w.look("rollouts-9-draft");
        REQUIRE(QuickLook::click(w.w(), "denyDraft"));
        UPDRAFT_COMPARE(state(script), QString("waiting")); // it asks first
        UPDRAFT_TRY(QuickLook::item(w.w(), "yes"), 5000);
        REQUIRE(QuickLook::click(w.w(), "yes"));
        UPDRAFT_TRY_COMPARE(w.commands()->waiting()->count(), 1, 10000);
        UPDRAFT_COMPARE(state(script), QString("declined"));

        w.commands()->chooseWaiting(install);
        UPDRAFT_COMPARE(w.commands()->waitingTitle(), QString("Install acme-app 2.1.0"));
        REQUIRE(!w.commands()->draftCaution().isEmpty()); // the server alone says which machine that is
        w.core.sendCommand(w.command(CommandAction::Install, "acme-app", "2.1.0"),
                           keys::KeyRef::file(w.path("publisher.key")));
        UPDRAFT_TRY_COMPARE(w.commands()->list()->count(), 1, 10000);
        UPDRAFT_COMPARE(state(install), QString("waiting")); // sent by hand, not from the draft
        REQUIRE(QuickLook::click(w.w(), "approveDraft"));
        UPDRAFT_TRY(QuickLook::item(w.w(), "approveSummary"), 10000); // one question, which says that, too
        REQUIRE(QuickLook::text(w.w(), "approveSummary").contains("Drafted by"));
        REQUIRE(QuickLook::text(w.w(), "approveWarning").contains("Nobody has vouched"));
        w.look("rollouts-10-sign-draft");
        w.useKey();
        REQUIRE(QuickLook::click(w.w(), "yes"));
        UPDRAFT_TRY_COMPARE(w.commands()->list()->count(), 2, 10000);
        UPDRAFT_TRY_COMPARE(state(install), QString("sent"), 10000);
        UPDRAFT_TRY_COMPARE(w.commands()->waiting()->count(), 0, 10000);
    }

    // One that automation signed says so, and is stopped from where it is seen. (That the server signs them: tst_automation_approver.)
    void anAutomaticCommandSaysSo()
    {
        World w;
        w.core.sendCommand(w.command(CommandAction::Install, "acme-app", "2.1.0"),
                           keys::KeyRef::file(w.path("publisher.key")));
        w.desk()->rollouts()->setView(RolloutsDesk::Commands);
        UPDRAFT_TRY_COMPARE(w.commands()->list()->count(), 1, 10000);
        REQUIRE((!w.commands()->automatic() && !QuickLook::item(w.w(), "stopAutomation")));
        const std::string id = w.commands()->chosen().toStdString();
        w.server.exclusively(
            [&]
            {
                REQUIRE(w.server.accounts().store().db().execute(
                    "INSERT INTO automatic_commands(command, made, who, reason) VALUES (?,?,?,?)",
                    { id, std::int64_t(1), "eve via key 'laptop'", "It crashes\xE2\x80\xAE" }));
            });
        w.client.refresh();
        UPDRAFT_TRY(w.commands()->automatic(), 10000);
        REQUIRE(w.commands()->list()->rows()[0].value("line").toString().startsWith("Automatic"));
        QStringList facts;

        for (const QVariantMap& f : w.commands()->facts()->rows())
        {
            facts << f.value("value").toString();
        }

        REQUIRE((facts.contains("eve via key 'laptop'") && facts.contains("It crashes<U+202E>")));
        w.look("rollouts-11-automatic");
        QString said;
        QObject::connect(&w.core, &ConsoleCore::notice, &w.core,
                         [&](const QString& text)
                         {
                             said += text;
                         });
        REQUIRE(QuickLook::click(w.w(), "stopAutomation"));
        UPDRAFT_TRY(said.contains("Automation is stopped"), 10000);
        const auto a =
            Json::parse(test::Fetch::run("GET", w.base().toStdString() + "/admin/automation", "admin", "").body);
        REQUIRE((a && (*a)["automation"].contains("stopped")));
    }

    void theSecondPersonDecides()
    {
        World w(false);
        REQUIRE(base::Fs::writeFileAtomic(w.path("sam.key"), base::Crypto::toBase64(w.sam.pair.secretKey)));
        QString said;
        QObject::connect(&w.core, &ConsoleCore::notice, &w.core,
                         [&](const QString& text)
                         {
                             said += text;
                         });
        const auto first = [&](std::int64_t serial, const std::string& body)
        {
            fleet::Command c = test::Operators::script(serial, World::machine(0), body);
            c.needsTwo = true;
            c.account = w.alex.id();
            c = test::SealedScripts::of(c, { { World::machine(0), base::Crypto::generateKeyPair().publicKey } },
                                        w.alex.pair.secretKey, { w.alex.pair.publicKey, w.sam.pair.publicKey });
            const Json o =
                Json().set("envelope", *Json::parse(fleet::CommandSigner::approveFirst(c, w.alex.pair.secretKey)));
            UPDRAFT_COMPARE(
                test::Fetch::run("POST", w.base().toStdString() + "/admin/pending", "admin", o.dump()).status, 200);
        };

        first(100, "# clean up\nrm -rf /tmp/acme\necho done \xE2\x80\xAE\n");
        first(101, "id\n");
        w.desk()->rollouts()->setView(RolloutsDesk::Waiting);
        w.client.refresh();
        UPDRAFT_TRY_COMPARE(w.commands()->waiting()->count(), 2, 10000);
        REQUIRE(!w.commands()->waitingNote().isEmpty()); // nobody can say who signed yet
        w.learn();
        UPDRAFT_TRY(w.commands()->waitingLine().contains("Alex from IT"), 5000);
        w.look("rollouts-7-waiting");
        ReviewDesk* r = w.desk()->rollouts()->review();
        w.commands()->chooseWaiting("cmd-100");
        REQUIRE(QuickLook::click(w.w(), "review"));
        UPDRAFT_TRY(QuickLook::item(w.w(), "first"), 5000);
        REQUIRE(r->genuine());
        REQUIRE((r->texts().isEmpty() && r->whyNot().contains("read the script"))); // encrypted for the two who sign it
        REQUIRE(!QuickLook::enabled(w.w(), "yes"));
        r->key()->use(QString::fromStdString(w.path("publisher.key"))); // not one of them
        REQUIRE((r->texts().isEmpty() && r->whyNot().contains("can't open")));
        r->approve();
        UPDRAFT_COMPARE(w.commands()->waiting()->count(), 2);
        r->key()->use(QString::fromStdString(w.path("sam.key")));
        REQUIRE(r->texts().first().toMap().value("text").toString().contains("rm -rf"));
        w.look("rollouts-8-review");
        REQUIRE(QuickLook::click(w.w(), "yes"));
        UPDRAFT_TRY_COMPARE(w.commands()->waiting()->count(), 1, 10000);
        UPDRAFT_TRY_COMPARE(w.commands()->list()->count(), 1, 10000); // now it is sent
        UPDRAFT_TRY(said.contains("Approved by two people"), 5000);
        UPDRAFT_TRY(!QuickLook::item(w.w(), "first"), 5000);

        REQUIRE(QuickLook::click(w.w(), "review"));
        UPDRAFT_TRY(QuickLook::item(w.w(), "decline"), 5000);
        REQUIRE(QuickLook::click(w.w(), "decline"));
        UPDRAFT_COMPARE(w.commands()->waiting()->count(), 1); // it asks first
        QQuickItem* sure = nullptr;
        UPDRAFT_TRY((sure = w.w()->activeFocusItem()) && sure->objectName() == "no", 5000); // Cancel has the keyboard
        QTest::keyClick(w.w(), Qt::Key_Backtab);
        QTest::keyClick(w.w(), Qt::Key_Tab);
        QTest::keyClick(w.w(), Qt::Key_Tab);
        QTest::keyClick(w.w(), Qt::Key_Return);
        UPDRAFT_TRY_COMPARE(w.commands()->waiting()->count(), 0, 10000);
        UPDRAFT_COMPARE(w.commands()->list()->count(), 1);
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
