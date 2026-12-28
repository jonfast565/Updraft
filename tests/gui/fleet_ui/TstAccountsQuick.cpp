// The Accounts page and "My account" of the Qt Quick console, against a real in-process fleet server: who may use it,
// who may sign, and one's own account. The root's key is only ever in this process and its scratch folder; every name
// and password is made up. UPDRAFT_SCREENSHOTS=<dir> saves the windows in light and dark mode.
#include "AccountsQuickLasting.h"
#include "AccountsQuickWorld.h"
#include "Approvals.h"
#include "Company.h"
#include "support/Fetch.h"
#include "support/ThisComputer.h"
#include "TrustFolder.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/fleet_client/SavedSession.h"
#include "updraft/fleet_ui/AccountsDesk.h"
#include "updraft/fleet_ui/CertificateKeeper.h"
#include "updraft/fleet_ui/FleetEvents.h"
#include "updraft/fleet_ui/Publishing.h"
#include "updraft/fleet_ui/RolloutPlans.h"
#include "updraft/model/GoingBack.h"
#include "updraft/model/Policy.h"
#include "updraft/model/ResolveContext.h"
#include "updraft/publish/PolicyEditor.h"
#include "updraft/publish/PolicyPublisher.h"
#include "updraft/rollout/PlanCodec.h"

#include <QAccessible>
#include <QClipboard>
#include <QGuiApplication>

using namespace updraft;
using namespace updraft::fleet_ui;
using accounts::Role;
using base::Crypto;
using base::Fs;
using base::Json;
using certs::Renewal;
using keys::KeyRing;
using test::AccountsServer;
using test::QuickLook;
using test::TestFleet;

class TstAccountsQuick
{
public:
    void aFormChecksAsTheServerDoes()
    {
        QtFleetClient client;
        AccountForm form(&client);

        form.begin({ "vera" });
        REQUIRE((form.fresh() && !form.made() && !form.whyNot().isEmpty()));

        for (int i = 0; i < 20; ++i)
        {
            UPDRAFT_COMPARE(accounts::AccountRules::checkPassword(AccountForm::freshPassword().toStdString(), "vera"),
                            std::string());
        }

        REQUIRE(AccountForm::freshPassword() != AccountForm::freshPassword());
        UPDRAFT_COMPARE(form.userProblem(), QString()); // nothing is wrong with a field nobody touched
        form.setUser("Vera V");
        REQUIRE(form.userProblem().contains("a-z"));
        form.setUser("VERA");
        UPDRAFT_COMPARE(form.userProblem(), QString("That name is taken."));
        form.setUser("otto");
        UPDRAFT_COMPARE(form.whyNot(), QString());
        form.setName(QString("Otto") + QChar(0x202e));
        REQUIRE(form.nameProblem().contains("do not show"));
        form.setName("Otto");

        for (const char* bad : { "short", "password1234", "aaaaaaaaaaaaaa", "ottoottootto" })
        {
            form.setPassword(bad);
            REQUIRE_MESSAGE(
                form.passwordProblem().isEmpty() == accounts::AccountRules::checkPassword(bad, "otto").empty(), bad);
        }

        form.setPassword("short");
        REQUIRE(!form.whyNot().isEmpty());
        form.close();
        UPDRAFT_COMPARE(form.password(), QString());
    }

    void rightsFollowTheKind()
    {
        TestFleet fleet;

        fleet.person("olga", { "command:run-script" }, "Olga");

        std::string why;
        const auto request = Renewal::parse(Renewal::make("server", Crypto::generateKeyPair().secretKey, {}), &why);

        REQUIRE_MESSAGE(request, why);

        RightsForm form;
        std::vector<ApproverChange> wanted;

        const auto onWanted = [&](const ApproverChange& c)
        {
            wanted.push_back(c);
        };

        QObject::connect(&form, &RightsForm::wanted, &form, onWanted);
        form.begin(*request, fleet.file);
        REQUIRE(form.whyNot().contains("Tick")); // a person starts with nothing
        form.setKind(1);
        UPDRAFT_COMPARE(form.whyNot(), QString()); // a service with what a fleet server holds
        form.toggle("release");
        REQUIRE(!form.rightsProblem().isEmpty()); // which does not go with it
        form.submit();
        REQUIRE(wanted.empty());
        form.toggle("release");
        form.setLabel("OLGA");
        REQUIRE(form.labelProblem().contains("looks the same"));
        form.setLabel("Berlin");
        form.submit();
        REQUIRE((wanted.size() == 1 && !wanted[0].lossy));
        UPDRAFT_COMPARE(wanted[0].summary, QString("server may approve: policy, settings, software."));
        UPDRAFT_COMPARE(wanted[0].readOut, request->fingerprint()); // where the root's key is asked for
        form.begin(*request, fleet.file);
        form.setPlace(1);
        REQUIRE(form.takes().contains("rights of Olga: run-script"));
        form.submit();
        REQUIRE((!wanted.back().readOut.empty() && wanted.back().lossy &&
                 wanted.back().warning.contains("counts no longer")));
        form.begin(fleet.account("olga"));
        REQUIRE(form.whyNot().contains("different"));
        form.toggle("command:run-script");
        form.submit(); // nothing at all is allowed for one that is there
        UPDRAFT_COMPARE(wanted.back().summary, QString("Olga may approve: nothing."));
    }

    // Commands without a person: for machines that are ticked, and what that means is said before the root signs.
    void automationNeedsItsMachines()
    {
        TestFleet fleet;

        fleet.automation("bot", { "command:check-now" }, { "m1" });

        std::string why;
        const auto request = Renewal::parse(Renewal::make("robot", Crypto::generateKeyPair().secretKey, {}), &why);

        REQUIRE_MESSAGE(request, why);

        RightsForm form;
        std::vector<ApproverChange> wanted;

        const auto onWanted = [&](const ApproverChange& c)
        {
            wanted.push_back(c);
        };

        QObject::connect(&form, &RightsForm::wanted, &form, onWanted);

        const auto one = [](const char* id, const char* label)
        {
            return QJsonObject{ { "id", id }, { "label", label } };
        };

        const auto body = [](const QString& id)
        {
            return id == "m2" ? QString("Nobody vouched for Hall.") : QString();
        };

        form.offer({ one("m1", "Lab"), one("m2", "Hall") }, body);
        form.begin(*request, fleet.file);
        form.setKind(2);
        REQUIRE((form.automation() && form.whyNot().contains("Tick")));
        UPDRAFT_COMPARE(form.rights()->count(), 7);
        form.toggle("command:check-now");
        REQUIRE(form.whyNot().contains("machines"));
        form.machines()->toggle("m2");
        UPDRAFT_COMPARE(form.whyNot(), QString());
        REQUIRE(form.doubt().contains("Nobody vouched"));
        form.submit();
        REQUIRE(wanted.size() == 1);
        REQUIRE_MESSAGE((wanted[0].summary.contains("without a person") && wanted[0].warning.contains("fleet server") &&
                         wanted[0].warning.contains("Nobody vouched")),
                        qPrintable(wanted[0].summary + wanted[0].warning));

        form.begin(fleet.account("bot")); // its machines can be changed, too
        UPDRAFT_COMPARE(form.machines()->ticked(), 1);
        REQUIRE(form.whyNot().contains("different"));
        form.machines()->toggle("m2");
        UPDRAFT_COMPARE(form.whyNot(), QString());
        form.machines()->clear();
        REQUIRE(!form.whyNot().isEmpty());
        form.begin(*request, fleet.file);
        REQUIRE((form.kind() == 0 && form.machines()->ticked() == 0)); // nothing is left from before

        Account two = fleet.account("bot");
        two.machines = { "m1", "gone" };

        form.begin(two);
        UPDRAFT_COMPARE(form.machines()->ticked(), 2); // also one that the server doesn't list
        form.machines()->toggle("gone");
        REQUIRE((form.machines()->ticked() == 1 && form.whyNot().isEmpty()));
        form.begin(fleet.account("bot"));
        UPDRAFT_COMPARE(form.machines()->machines()->count(), 2);
    }

    // What is said before the root signs: where it would reach more than the machine itself, and that there are too
    // many.
    void automationSaysHowFarItReaches()
    {
        TestFleet fleet;
        std::vector<std::string> ids;
        QJsonArray known;

        for (int i = 0; i < 60; ++i)
        {
            ids.push_back("00112233445566" + QString::number(i + 100).rightJustified(4, '0').toStdString());

            QJsonObject object
            {
                {
                    "id",
                    QString::fromStdString(ids.back())
                },
                {
                    "label",
                    QString("PC %1").arg(i)
                }
            };

            if (i == 1)
            {
                object.insert("facts", QJsonObject{ { "vm.build", "started" } });
            }

            if (i == 2)
            {
                object.insert("computer", QJsonObject{ { "addresses", QJsonArray{ "10.0.0.7" } } });
            }

            if (i == 3)
            {
                object.insert("hostname", "Fleet");
            }

            known.append(object);
        }

        fleet.automation("one", { "command:check-now" }, { ids.begin() + 10, ids.begin() + 50 });
        fleet.automation("two", { "command:check-now" }, { ids[0] });

        RightsForm form;

        const auto nothing = [](const QString&)
        {
            return QString();
        };

        form.offer(known, nothing, "10.0.0.7");
        form.begin(fleet.account("two"), fleet.file);
        UPDRAFT_COMPARE(form.doubt(), QString());

        for (int i : { 1, 2 })
        {
            form.machines()->toggle(QString::fromStdString(ids[std::size_t(i)]));
        }

        REQUIRE_MESSAGE((form.doubt().contains("Virtual machines run on PC 1") &&
                         form.doubt().contains("The fleet server runs on PC 2")),
                        qPrintable(form.doubt()));
        form.offer(known, nothing, "fleet.example.com");
        form.begin(fleet.account("two"), fleet.file);
        form.machines()->toggle(QString::fromStdString(ids[3]));
        REQUIRE(form.doubt().contains("runs on PC 3"));

        for (int i = 4; i < 10; ++i)
        {
            form.machines()->toggle(QString::fromStdString(ids[std::size_t(i)]));
        }

        UPDRAFT_COMPARE(form.whyNot(), QString()); // 8 and 40

        for (int i = 50; i < 53; ++i)
        {
            form.machines()->toggle(QString::fromStdString(ids[std::size_t(i)]));
        }

        REQUIRE_MESSAGE((form.whyNot().contains("at most 50") && form.whyNot().contains("51")),
                        qPrintable(form.whyNot()));
    }

    // The trust file may have changed since the form was opened: other rights bring no old machines back.
    void otherRightsLeaveTheMachinesAlone()
    {
        TestFleet fleet;

        fleet.person("olga", { "command:run-script" }, "Olga");

        const std::string text = "0011223344556677";
        const std::string otherText = "8899aabbccddeeff";

        fleet.automation("bot", { "command:check-now" }, { text, otherText });

        RightsForm form;
        std::vector<ApproverChange> wanted;

        const auto onWanted = [&](const ApproverChange& c)
        {
            wanted.push_back(c);
        };

        QObject::connect(&form, &RightsForm::wanted, &form, onWanted);

        for (const char* id : { "olga", "bot" })
        {
            form.begin(fleet.account(id));
            form.toggle("command:install");
            form.submit();
        }

        form.machines()->toggle(QString::fromStdString(text));
        form.submit();
        REQUIRE(wanted.size() == 3);

        std::string why;
        auto opened = certs::TrustEditor::open(*certs::Issuer::with(fleet.root.back(), fleet.rootPair.secretKey, &why),
                                               fleet.json(), fleet.sig(), &why);

        REQUIRE_MESSAGE(opened, why);
        REQUIRE((opened->reach("olga", { text }).empty() && opened->reach("bot", { text }).empty()));

        for (int i = 0; i < 2; ++i)
        {
            UPDRAFT_COMPARE(wanted[std::size_t(i)].edit(*opened, {}), std::string());
        }

        for (const char* id : { "olga", "bot" })
        {
            REQUIRE((opened->file().find(id)->allows("command:install") &&
                     opened->file().find(id)->machines == std::vector<std::string>{ text }));
        }

        UPDRAFT_COMPARE(wanted[2].edit(*opened, {}), std::string());
        UPDRAFT_COMPARE(opened->file().find("bot")->machines,
                        std::vector<std::string>{ otherText }); // these were chosen
    }

    // Every 30 days, by a person who picks it. What the server says about the proof counts only when the root vouched
    // for its list.
    void automationIsRenewedOneByOne()
    {
        Approvals approvals;
        const std::string now = approvals.fleet.automation("bot", { "command:check-now" }, { "0011223344556677" });
        const std::string next = Crypto::generateKeyPair().secretKey;

        ++approvals.fleet.file.serial;

        for (const auto& [name, text] :
        {
            std::pair<std::string, std::string>{ "trust.json", approvals.fleet.json() },
            { "trust.json.sig", approvals.fleet.sig() }
        })
        {
            REQUIRE(Fs::writeFileAtomic(approvals.updates() + "/" + name, text));
        }

        const Renewal asked = *Renewal::parse(Renewal::make("bot", next, now), nullptr);

        approvals.ask(Renewal::make("bot", next, now));
        approvals.openApprovals();
        UPDRAFT_TRY_COMPARE(approvals.waitsAs("bot"), QString("Renewal of automation"), 10000);
        REQUIRE(!approvals.approvers()->whyNotRenew().isEmpty()); // it is not one of "all"
        approvals.pick("bot");
        test::ThisComputer::forget();
        approvals.approvers()->setSearch("bot");
        UPDRAFT_COMPARE(approvals.waitsAs("bot"), QString("Renewal, not checked"));
        UPDRAFT_COMPARE(approvals.approvers()->about(), QString("Renewal, not checked"));
        REQUIRE(approvals.approvers()->advice().contains("The server says so"));
        test::ThisComputer::know(approvals.fleet);
        approvals.approvers()->setSearch({});
        REQUIRE((approvals.waitsAs("bot") == "Renewal of automation" &&
                 approvals.approvers()->advice().contains("still needed")));
        approvals.approvers()->setChosen("ask:" + QString::fromStdString(asked.fingerprint()));
        approvals.look("accounts-26-automation-renewal");
        approvals.click("grant");
        UPDRAFT_TRY(QuickLook::item(approvals.w(), "rootSummary"), 5000);
        REQUIRE(approvals.approvers()->root()->warning().isEmpty());
        REQUIRE_MESSAGE(QuickLook::text(approvals.w(), "rootSummary").contains("30 more days"),
                        qPrintable(QuickLook::text(approvals.w(), "rootSummary")));
        approvals.approvedNow();
        UPDRAFT_TRY(approvals.known().holder(asked.fingerprint()), 10000);

        const TrustFile after = approvals.known();
        const auto& certificate = after.find("bot")->certificates.back();

        REQUIRE((certificate.until - certificate.from <= Account::kLongestAutomation &&
                 certificate.until - certificate.from >= Account::lasts(Account::Kind::Automation)));
    }

    // One root key at a time, checked before anything is signed, and kept only when a person says so.
    void theRootsKeyIsAskedForEachTime()
    {
        TrustFolder folder(60);
        const auto store = std::make_shared<AccountsQuickLasting>();

        KeyRing::use(std::make_unique<KeyRing>(store, folder.at("keys.json")));

        RootKeyForm form;
        int approves = 0;
        std::string given;

        const auto answer = [&](const std::string& root)
        {
            ++approves;
            given = root;
        };

        form.ask({ "Renew certificates", "90 more days for: alex.", {}, "Renew", {}, {} }, answer);
        REQUIRE((!form.whyNot().isEmpty() && !form.keep() && form.mayKeep()));
        form.approve();
        form.use(QString::fromStdString(folder.at("nothing")));
        form.approve();
        REQUIRE(!form.problem().isEmpty());
        form.use(QString::fromStdString(folder.at("other.key")));
        form.setKeep(true);
        form.approve();
        REQUIRE_MESSAGE(form.problem().contains("not the key of Test fleet"), qPrintable(form.problem()));
        REQUIRE((approves == 0 && !KeyRing::shared().hasRootKey(folder.fleet.rootPair.publicKey)));
        form.use(QString::fromStdString(folder.at("root.key")));
        form.approve();
        UPDRAFT_COMPARE(approves, 1);
        UPDRAFT_COMPARE(given, folder.fleet.rootPair.secretKey);
        form.approve();
        UPDRAFT_COMPARE(approves, 1); // once
        REQUIRE(KeyRing::shared().hasRootKey(folder.fleet.rootPair.publicKey));
        REQUIRE(KeyRing::shared().all().empty()); // it is not one of the keys that sign commands
        REQUIRE(!base::Text::contains(*Fs::readFile(folder.at("keys.json"), 1 << 16),
                                      Crypto::toBase64(folder.fleet.rootPair.secretKey)));
        form.ask({ "Again", {}, {}, "Renew", {}, {} }, answer);
        REQUIRE((form.saved() && form.whyNot().isEmpty() && !form.mayKeep()));
        form.forget();
        REQUIRE((!form.saved() && !form.whyNot().isEmpty()));
        form.close();
        form.approve();
        UPDRAFT_COMPARE(approves, 1);
        KeyRing::use(std::make_unique<KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));
    }

    void onlyAnAdminWhoIsAPersonGetsThere()
    {
        AccountsQuickWorld world;

        world.enter("oscar");
        world.desk()->setPlace(ConsoleDesk::Accounts);
        REQUIRE((world.desk()->place() != ConsoleDesk::Accounts && !QuickLook::item(world.w(), "place8")));
        world.client.setServer(world.url(), "shared");
        world.core.session()->useSharedToken(world.url(), "shared");
        UPDRAFT_TRY(world.core.session()->session() && world.core.session()->session()->shared, 5000);
        world.desk()->setPlace(ConsoleDesk::Accounts);
        REQUIRE(world.desk()->place() != ConsoleDesk::Accounts);
        world.enter("alice");
        world.click("place8");
        UPDRAFT_COMPARE(world.desk()->place(), int(ConsoleDesk::Accounts));
        UPDRAFT_TRY(QuickLook::item(world.w(), "accounts") && !QuickLook::item(world.w(), "elsewhere"), 5000);
        UPDRAFT_TRY(QuickLook::enabled(world.w(), "addAccount"), 5000);
        world.click("addAccount");
        UPDRAFT_TRY(QuickLook::item(world.w(), "newUser"), 5000);
        world.desk()->signOut();
        UPDRAFT_TRY(world.desk()->place() != ConsoleDesk::Accounts && !QuickLook::item(world.w(), "newUser"), 5000);
        UPDRAFT_COMPARE(world.accounts()->list()->count(), 0); // nothing of it stays
    }

    void anAccountIsMadeAndHandedOver()
    {
        AccountsQuickWorld world;

        world.enter("alice");
        world.open();
        world.look("accounts-1-signing-in");
        world.click("addAccount");
        UPDRAFT_TRY(QuickLook::item(world.w(), "newUser"), 5000);
        REQUIRE(!QuickLook::enabled(world.w(), "yes"));
        world.type("newUser", "vera");
        UPDRAFT_COMPARE(QuickLook::text(world.w(), "problem"), QString("That name is taken."));
        world.type("newUser", "nora");
        world.type("newDisplayName", "Nora N");
        world.type("firstPassword", "short");
        REQUIRE(!QuickLook::enabled(world.w(), "yes"));
        world.look("accounts-2-new");
        world.type("firstPassword", "handed over in person");
        world.accounts()->form()->setRole(1);
        UPDRAFT_COMPARE(QuickLook::item(world.w(), "firstPassword")->property("echoMode").toInt(),
                        2); // masked until somebody asks
        world.click("yes");
        UPDRAFT_TRY(QuickLook::item(world.w(), "handedOver"), 10000);
        world.press(Qt::Key_Escape); // shown once, so it is not put away by accident
        REQUIRE(QuickLook::item(world.w(), "handedOver"));
        UPDRAFT_COMPARE(QuickLook::item(world.w(), "firstPassword")->property("echoMode").toInt(), 2);
        world.look("accounts-3-hand-over");
        world.click("revealPassword");
        UPDRAFT_COMPARE(QuickLook::item(world.w(), "firstPassword")->property("echoMode").toInt(), 0);
        world.click("copyPassword");
        UPDRAFT_COMPARE(QGuiApplication::clipboard()->text(), QString("handed over in person"));
        world.click("handedOver");
        UPDRAFT_TRY(!QuickLook::item(world.w(), "firstPassword"), 5000);
        UPDRAFT_COMPARE(world.accounts()->form()->password(), QString());
        UPDRAFT_TRY_COMPARE(world.accounts()->name(), QString("nora"), 5000); // and it is the one that is shown
        UPDRAFT_COMPARE(AccountsQuickWorld::line(world.accounts()->list(), "nora"),
                        QString("Nora N · operator · waiting for first sign-in"));
        UPDRAFT_COMPARE(world.s.signIn("nora", "handed over in person").status, 200);
        REQUIRE(!world.told("handed over"));
    }

    // A click only marks; "Apply…" says what ends.
    void aRoleIsAppliedOnlyAfterItIsSaidWhatEnds()
    {
        AccountsQuickWorld world;
        const std::string vera = world.s.token("vera");

        world.s.signIn("vera");
        world.enter("alice");
        world.open();
        world.choose("vera");
        UPDRAFT_COMPARE(AccountsQuickWorld::fact(world.accounts()->facts(), "Signs in with"), QString("password"));
        UPDRAFT_COMPARE(world.accounts()->sessions()->count(), 2);
        REQUIRE(!QuickLook::enabled(world.w(), "applyAccount"));
        world.look("accounts-4-person");
        world.accounts()->setRole(1);
        world.click("accountDisabled");
        UPDRAFT_COMPARE(world.s.call("GET", "/admin/session", vera).body["role"].asString(),
                        std::string("viewer")); // nothing happened yet
        world.click("applyAccount");
        UPDRAFT_TRY(world.sure().contains("This ends vera's 2 sessions."), 5000);
        REQUIRE(
            (world.sure().contains("Operator: also scripts") && world.sure().contains("vera can't sign in any more.")));
        world.look("accounts-5-apply");
        world.say("no");
        UPDRAFT_COMPARE(world.s.call("GET", "/admin/session", vera).status, 200);
        world.click("putBackAccount");
        UPDRAFT_COMPARE(world.accounts()->role(), 0);
        REQUIRE(!world.accounts()->disabled());
        world.accounts()->setRole(1);
        world.accounts()->setDisabled(true);
        world.click("applyAccount");
        world.say("yes");
        UPDRAFT_TRY_COMPARE(AccountsQuickWorld::line(world.accounts()->list(), "vera"), QString("operator · disabled"),
                            10000);
        UPDRAFT_COMPARE(world.s.call("GET", "/admin/session", vera).status, 401);
        REQUIRE((world.told("Role changed.") && world.told("Disabled.")));
        UPDRAFT_TRY(world.accounts()->disabled(), 5000);
        world.accounts()->setDisabled(false);
        world.click("applyAccount");
        UPDRAFT_TRY(world.sure().contains("vera can sign in again."), 5000);
        world.say("yes");
        UPDRAFT_TRY_COMPARE(AccountsQuickWorld::line(world.accounts()->list(), "vera"), QString("operator"), 10000);
    }

    void theLastAdminStays()
    {
        AccountsQuickWorld world;

        world.enter("alice");
        world.open();
        world.choose("alice");
        REQUIRE(world.accounts()->about().contains("you"));
        REQUIRE((!QuickLook::enabled(world.w(), "resetPassword") &&
                 world.accounts()->whyNotReset().contains("My account")));
        world.click("accountDisabled");
        world.click("applyAccount");
        UPDRAFT_TRY(world.sure().contains("you are signed out"), 5000);
        world.say("yes");
        UPDRAFT_TRY(world.told("last enabled admin"), 5000);
        UPDRAFT_TRY(!world.accounts()->disabled(), 5000); // a refused change does not stay on screen
    }

    void aPasswordAndASecondFactorAreReset()
    {
        AccountsQuickWorld world;

        world.s.enrol(world.s.token("vera"));
        world.enter("alice");
        world.open();
        world.choose("oscar");
        REQUIRE((!QuickLook::enabled(world.w(), "resetFactor") &&
                 QuickLook::text(world.w(), "resetFactorWhy") == "There is no second factor."));
        world.choose("vera");
        world.click("resetFactor");
        UPDRAFT_TRY(world.sure().contains("Check that they asked for this"), 5000);
        world.say("yes");
        UPDRAFT_TRY(world.told("The second factor is off."), 5000);
        UPDRAFT_TRY_COMPARE(AccountsQuickWorld::fact(world.accounts()->facts(), "Signs in with"), QString("password"),
                            5000);

        const std::string vera = world.s.token("vera");

        world.accounts()->sessions()->load();
        UPDRAFT_TRY(world.accounts()->sessions()->count() == 1, 5000);
        world.click("resetPassword");
        UPDRAFT_TRY(QuickLook::item(world.w(), "firstPassword"), 5000);
        UPDRAFT_COMPARE(world.accounts()->form()->words(),
                        QString("This ends vera's session. Its access keys and connected programs end too."));

        const QString fresh = world.accounts()->form()->password();

        world.click("yes");
        UPDRAFT_TRY(QuickLook::item(world.w(), "handedOver"), 10000);
        world.click("handedOver");
        UPDRAFT_COMPARE(world.s.call("GET", "/admin/session", vera).status, 401);
        UPDRAFT_COMPARE(world.s.signIn("vera", fresh.toStdString()).body["owes"].asString(), std::string("password"));
    }

    void aSessionIsEndedOrSaysWhyNot()
    {
        AccountsQuickWorld world;

        world.s.token("vera");
        world.enter("alice");
        world.open();
        world.choose("vera");

        const QString id = world.accounts()->sessions()->rows()->rows().first().value("key").toString();

        world.s.token("vera");

        const auto method = [&](accounts::AccountAdmin&)
        {
            return world.s.server().accounts().store().endSession(world.accounts()->chosen().toStdString(),
                                                                  id.toStdString())
                       ? std::string()
                       : std::string("not there");
        };

        REQUIRE(world.s.admin(method).empty());
        world.click("end-" + id); // it is gone already
        UPDRAFT_TRY(world.accounts()->sessions()->problem().contains("The session was not ended."), 5000);
        UPDRAFT_TRY(QuickLook::item(world.w(), "sessionProblem"), 5000);
        UPDRAFT_TRY(world.accounts()->sessions()->count() == 1 &&
                        world.accounts()->sessions()->rows()->rows().first().value("key").toString() != id,
                    5000);
        world.click("end-" + world.accounts()->sessions()->rows()->rows().first().value("key").toString());
        UPDRAFT_TRY(world.accounts()->sessions()->state() == SessionsList::Empty &&
                        world.accounts()->sessions()->problem().isEmpty(),
                    5000);
        world.choose("alice");
        UPDRAFT_TRY(world.accounts()->sessions()->count() == 1, 5000);
        REQUIRE(!QuickLook::enabled(world.w(), "end-" + world.accounts()
                                                            ->sessions()
                                                            ->rows()
                                                            ->rows()
                                                            .first()
                                                            .value("key")
                                                            .toString())); // one's own: sign out instead
    }

    void theRulesForSigningInAreAppliedTogether()
    {
        AccountsQuickWorld world;

        world.enter("alice");
        world.open();
        REQUIRE(!QuickLook::enabled(world.w(), "rule-sso_only")); // no company: it says so
        UPDRAFT_COMPARE(world.accounts()->company(), QString("Company sign-in is not set up."));
        REQUIRE(!QuickLook::enabled(world.w(), "applyPolicy"));
        world.click("rule-shared_token");
        world.click("rule-require_2fa_operator");
        UPDRAFT_COMPARE(world.s.call("GET", "/admin/machines", "shared").status, 200);
        world.look("accounts-6-rules");
        world.click("applyPolicy");
        UPDRAFT_TRY(world.sure().contains("shared token is refused"), 5000);
        REQUIRE_MESSAGE(world.sure().contains("1 operator has none and must set one up"), qPrintable(world.sure()));
        world.say("no");
        world.click("applyPolicy");
        world.say("yes");
        UPDRAFT_TRY(world.s.call("GET", "/admin/machines", "shared").status == 401, 5000);
        UPDRAFT_TRY(world.told("Saved."), 5000);
        UPDRAFT_COMPARE(world.s.signIn("oscar").body["owes"].asString(), std::string("two-factor"));
        UPDRAFT_TRY(!world.accounts()->whyNotPolicy().isEmpty(), 5000);
    }

    void aCompanySignInIsLinked()
    {
        std::unique_ptr<Company> company;

        const auto setUp = [&](AccountsServer& server)
        {
            company = std::make_unique<Company>(server);
            server.options().accounts.sso = company->config();
        };

        AccountsQuickWorld world(setUp);

        world.enter("alice");
        world.open();
        REQUIRE(world.accounts()->company().contains("Example Corp"));
        UPDRAFT_TRY(QuickLook::item(world.w(), "fact-Redirect address"), 5000);
        world.look("accounts-7-company");
        world.click("rule-sso_only");
        world.click("applyPolicy");
        world.say("yes");
        UPDRAFT_TRY(world.told("Saved."), 5000);
        UPDRAFT_TRY(world.accounts()->policy()->rows()[1].value("ticked").toBool(),
                    5000); // alice is the way in when the provider is down
        world.choose("vera");
        REQUIRE((!QuickLook::enabled(world.w(), "linkAccount") &&
                 world.accounts()->whyNotLink().contains("Nobody has signed in through the company")));

        accounts::Account outside; // who came in through the company
        outside.id = accounts::AccountStore::newId();
        outside.name = "vera.company";
        outside.displayName = "Vera V";
        outside.issuer = company->idp.issuer();
        outside.subject = "sub-1";
        bool added = false;

        const auto addOutsider = [&]
        {
            added = world.s.server().accounts().store().add(outside);
        };

        world.s.server().exclusively(addOutsider);
        REQUIRE(added);
        world.accounts()->load();
        UPDRAFT_TRY(world.accounts()->whyNotLink().isEmpty(), 5000);
        world.click("linkAccount");
        UPDRAFT_TRY(QuickLook::item(world.w(), "companyAccount"), 5000);
        REQUIRE(!QuickLook::enabled(world.w(), "yes")); // nobody is chosen for them
        world.look("accounts-8-link");
        QuickLook::item(world.w(), "companyAccount")->setProperty("currentIndex", 0);
        world.click("yes");
        UPDRAFT_TRY(world.told("Linked."), 5000);
        UPDRAFT_TRY_COMPARE(AccountsQuickWorld::fact(world.accounts()->facts(), "Signs in with"),
                            QString("password, company"), 5000);
        REQUIRE(world.accounts()->whyNotLink().contains("already"));
    }

    void whatIsNotThereSaysSo()
    {
        AccountsQuickWorld world;

        world.enter("alice");
        world.open();
        world.type("accountSearch", "nobody at all");
        UPDRAFT_TRY_COMPARE(world.accounts()->state(), int(AccountsDesk::NoMatch), 5000);
        world.look("accounts-9-no-match");
        world.click("emptyAction");
        UPDRAFT_COMPARE(world.accounts()->state(), int(AccountsDesk::Shown));
        world.type("accountSearch", "oper");
        UPDRAFT_COMPARE(world.accounts()->list()->count(), 1);
        world.type("accountSearch", "");
        UPDRAFT_COMPARE(world.accounts()->approvers()->state(),
                        int(ApproversDesk::Failed)); // this server hands out no updates
        world.click("choice1");
        REQUIRE(world.accounts()->approvers()->problem().contains("no updates"));
        world.look("accounts-10-no-trust-file");
        world.click("choice0");
        world.s.stop();
        world.accounts()->load();
        UPDRAFT_TRY_COMPARE(world.accounts()->state(), int(AccountsDesk::Failed), 10000);
        UPDRAFT_COMPARE(world.accounts()->problem(), QString("Can't reach the fleet server."));
        REQUIRE(!QuickLook::enabled(world.w(), "addAccount"));
    }

    void withoutAMouse()
    {
        AccountsQuickWorld world;

        world.enter("alice");
        QTest::keyClick(world.w(), Qt::Key_9, Qt::ControlModifier);
        UPDRAFT_TRY_COMPARE(world.accounts()->state(), int(AccountsDesk::Shown), 10000);
        world.tabTo("accountSearch");
        world.press(Qt::Key_Down);
        UPDRAFT_TRY(world.focused().startsWith("row-"), 5000); // the list has the focus until its rows are laid out

        while (world.accounts()->name() != "vera")
        {
            const QString before = world.accounts()->chosen();

            world.press(Qt::Key_Down);
            REQUIRE(world.accounts()->chosen() != before);
        }

        UPDRAFT_TRY(world.accounts()->sessions()->state() != SessionsList::Loading, 5000);
        world.tabTo("accountRole");
        world.press(Qt::Key_Down);
        UPDRAFT_COMPARE(world.accounts()->role(), 1);
        world.tabTo("accountDisabled");
        world.press(Qt::Key_Space);
        REQUIRE(world.accounts()->disabled());
        world.press(Qt::Key_Space);
        world.tabTo("applyAccount");
        world.press(Qt::Key_Return);
        UPDRAFT_TRY_COMPARE(world.focused(), QString("no"), 5000); // Cancel has the keyboard
        world.tabTo("yes");
        world.press(Qt::Key_Return);
        UPDRAFT_TRY_COMPARE(AccountsQuickWorld::line(world.accounts()->list(), "vera"), QString("operator"), 10000);
        world.tabTo("addAccount");
        world.press(Qt::Key_Return);
        UPDRAFT_TRY_COMPARE(world.focused(), QString("newUser"), 5000);

        for (const char c : { 'n', 'o', 'r', 'a' })
        {
            QTest::keyClick(world.w(), c);
        }

        world.press(Qt::Key_Return);
        UPDRAFT_TRY(QuickLook::item(world.w(), "handedOver"), 10000);
        world.tabTo("handedOver");
        world.press(Qt::Key_Return);
        UPDRAFT_TRY_COMPARE(world.accounts()->name(), QString("nora"), 5000);
    }

    void atTheSmallestSize()
    {
        Approvals approvals(20);

        approvals.ask(Renewal::make("alex", approvals.alexNext.secretKey, approvals.alex.secretKey));
        approvals.enterTwice("alice");
        approvals.open();
        approvals.w()->resize(approvals.w()->minimumSize());
        approvals.look("accounts-20-small-rules");
        approvals.choose("vera");
        approvals.look("accounts-21-small-person");
        approvals.click("choice1");
        approvals.look("accounts-22-small-signing");
        approvals.pick("server-berlin");
        approvals.look("accounts-23-small-request");
        approvals.click("grant");
        UPDRAFT_TRY(QuickLook::item(approvals.w(), "grantFor"), 5000);
        approvals.look("accounts-24-small-grant");

        for (const char* name : { "yes", "no" })
        {
            REQUIRE(onScreen(approvals.w(), name));
        }

        QJsonArray machines;

        for (int i = 0; i < 12; ++i)
        {
            machines << QJsonObject
            {
                {
                    "id",
                    QStringLiteral("00112233445566%1").arg(i + 10)
                },
                {
                    "label",
                    QStringLiteral("Lab %1").arg(i)
                },
                {
                    "host_groups",
                    QJsonArray{ "lab" }
                }
            };
        }

        RightsForm* form = approvals.approvers()->rights();
        const Renewal wants = approvals.approvers()->work()->round()->requests.back();

        const auto body = [](const QString&)
        {
            return QStringLiteral("Nobody has vouched that this is Lab: the fleet server says so.");
        };

        form->offer(machines, body);
        form->begin(wants, *approvals.approvers()->work()->file());
        form->setKind(2);

        for (int i = 0; i < 3; ++i)
        {
            form->machines()->toggle(machines[i][u"id"].toString());
        }

        approvals.look("accounts-27-small-automation");

        for (const char* name : { "yes", "no" })
        {
            REQUIRE(onScreen(approvals.w(), name));
        }

        approvals.w()->resize(1180, 720);
        approvals.look("accounts-28-automation-machines");

        for (const char* name : { "yes", "no", "machineTicks", "automationDoubt" })
        {
            REQUIRE_MESSAGE(onScreen(approvals.w(), name), name);
        }

        approvals.w()->resize(approvals.w()->minimumSize());
        approvals.click("no");
        approvals.desk()->showAccount();
        UPDRAFT_TRY(QuickLook::item(approvals.w(), "putAway") && approvals.me()->sessions()->count() > 0, 5000);
        approvals.look("accounts-25-small-my-account");
        REQUIRE((onScreen(approvals.w(), "putAway") && onScreen(approvals.w(), "whoIAm")));
        approvals.click("changePassword");
        UPDRAFT_TRY(QuickLook::item(approvals.w(), "newPasswordAgain"), 5000);
        approvals.look("accounts-26-small-password");

        for (const char* name : { "yes", "no" })
        {
            REQUIRE(onScreen(approvals.w(), name));
        }
    }

    static bool onScreen(QQuickWindow* w, const QString& name)
    {
        const QQuickItem* item = QuickLook::item(w, name);

        return item && QRectF(QPointF(), QSizeF(w->size()))
                           .contains(item->mapRectToScene(QRectF(0, 0, item->width(), item->height())));
    }

    void provenRenewalsAreGrantedAtOnce()
    {
        Approvals approvals(20);

        approvals.ask(Renewal::make("alex", approvals.alexNext.secretKey, approvals.alex.secretKey));
        approvals.openApprovals();
        UPDRAFT_TRY(approvals.waitsAs("alex") == "Renewal, proven" &&
                        approvals.waitsAs("server-berlin") == "New account",
                    10000);
        UPDRAFT_COMPARE(approvals.approvers()->doubt(), QString());
        UPDRAFT_COMPARE(QuickLook::text(approvals.w(), "renewAll"), QString("Renew all (1)…"));
        UPDRAFT_COMPARE(AccountsQuickWorld::line(approvals.approvers()->list(), "Alex from IT"),
                        QString("Ends in 20 days"));
        approvals.look("accounts-11-signing");
        approvals.click("renewAll");
        UPDRAFT_TRY(QuickLook::item(approvals.w(), "rootSummary"), 5000);
        UPDRAFT_COMPARE(approvals.approvers()->root()->summary(), QString("New certificates for: alex."));
        approvals.look("accounts-12-root-key");
        approvals.approvedNow();
        UPDRAFT_TRY(approvals.known().find("alex")->certificates.size() == 2, 10000);
        UPDRAFT_COMPARE(approvals.known().find("alex")->may, approvals.rights);
        REQUIRE(!approvals.known().find("server-berlin")); // a new account is never among them
        UPDRAFT_TRY(approvals.told("Renewed: alex.") && approvals.waitsAs("alex").isEmpty() &&
                        !QuickLook::enabled(approvals.w(), "renewAll"),
                    10000);
        UPDRAFT_COMPARE(AccountsQuickWorld::line(approvals.approvers()->list(), "Alex from IT"),
                        QString("Old and new both count"));

        approvals.pick("olga");
        REQUIRE((!QuickLook::enabled(approvals.w(), "dropOld") &&
                 approvals.approvers()->whyNotDrop().contains("one certificate")));
        approvals.pick("Alex from IT");
        approvals.look("accounts-13-signer");
        approvals.click("dropOld");
        UPDRAFT_TRY(approvals.approvers()->root()->warning().contains("Has Alex from IT switched"), 5000);
        approvals.approvedNow();
        UPDRAFT_TRY(approvals.known().find("alex")->certificates.size() == 1, 10000);
        UPDRAFT_COMPARE(approvals.known().find("alex")->certificates.front().key, approvals.alexNext.publicKey);
    }

    // Which machines have the trust file, and until when the others trust a key that was revoked.
    void whoIsBehindIsShown()
    {
        Approvals approvals;
        const std::string root = KeyFingerprint::of(approvals.fleet.rootPair.publicKey);

        const auto says = [&](const std::string& id, const std::string& label, std::int64_t serial, const char* problem)
        {
            Json trust = Json().set("type", "trust").set("machine", id).set("root", root).set("serial", serial);

            if (*problem)
            {
                trust.set("problem", problem);
            }

            const Json seen = Json()
                                  .set("type", "telemetry")
                                  .set("machine", id)
                                  .set("platform", "macos-arm64")
                                  .set("agent", "1.2.0")
                                  .set("label", label)
                                  .set("facts", Json().set("disk.free_gb", 5.0));
            const auto answer =
                approvals.s.call("POST", "/v1/report", "", Json().set("reports", Json::Array{ seen, trust }));

            REQUIRE_MESSAGE((answer.status == 200 && answer.body["accepted"].asInt() == 2), answer.text);
        };

        const std::string behind(32, '1');
        const std::string refuses(32, '2');
        const std::string has(32, '3');
        const std::int64_t serial = approvals.fleet.file.serial;

        says(behind, "Lobby", serial - 1, "");
        says(refuses, "Workshop", serial - 1, "refused");
        says(has, "Office", serial, "");
        approvals.openApprovals();
        UPDRAFT_TRY(AccountsQuickWorld::line(approvals.approvers()->list(), "Trust file") ==
                        "2 of 3 machines are behind",
                    10000);
        approvals.approvers()->setChosen("trust");
        UPDRAFT_COMPARE(QuickLook::text(approvals.w(), "approverName"), QString("Trust file"));
        REQUIRE(QuickLook::text(approvals.w(), "approverAdvice").contains("still trust keys"));
        REQUIRE(approvals.approvers()->late()->rows().at(0).value("line").toString().startsWith("refuses a newer one"));
        REQUIRE((QuickLook::item(approvals.w(), "late-" + QString::fromStdString(behind)) &&
                 !QuickLook::item(approvals.w(), "late-" + QString::fromStdString(has))));
        approvals.look("accounts-28-trust-behind");
        approvals.click("late-" + QString::fromStdString(behind));
        UPDRAFT_TRY(approvals.desk()->place() == ConsoleDesk::Machines, 5000);
        approvals.desk()->setPlace(ConsoleDesk::Accounts);
        approvals.pick("Alex from IT");
        approvals.click("revoke");
        UPDRAFT_TRY(QuickLook::item(approvals.w(), "rootWarning"), 5000);
        REQUIRE_MESSAGE(approvals.approvers()->root()->warning().contains(
                            "the key ends on " + ApproverChange::day(approvals.known().find("alex")->until())),
                        qPrintable(approvals.approvers()->root()->warning()));
    }

    // A person who runs code may get 30 days, and keeps them at the next renewal.
    void aShortCertificateStaysShort()
    {
        Approvals approvals(20);

        const auto length = [&]
        {
            const TrustFile file = approvals.known();
            const auto& certificate = file.find("alex")->certificates.back();

            return certificate.until - certificate.from;
        };

        approvals.ask(Renewal::make("alex", approvals.alexNext.secretKey, approvals.alex.secretKey));
        approvals.openApprovals();
        UPDRAFT_TRY(approvals.waitsAs("alex") == "Renewal, proven", 10000);
        approvals.approvers()->setChosen("ask:" +
                                         QString::fromStdString(KeyFingerprint::of(approvals.alexNext.publicKey)));
        approvals.click("grant");
        UPDRAFT_TRY(QuickLook::item(approvals.w(), "rootLasts"), 5000);
        REQUIRE((approvals.approvers()->root()->lasting() && !approvals.approvers()->root()->shorter()));
        approvals.approvers()->root()->setShorter(true);
        approvals.look("accounts-29-lasts");
        approvals.approvedNow();
        UPDRAFT_TRY(approvals.known().find("alex")->certificates.size() == 2, 10000);
        REQUIRE(length() == Account::kShort);

        const auto third = Crypto::generateKeyPair();

        approvals.ask(Renewal::make("alex", third.secretKey, approvals.alexNext.secretKey));
        approvals.approvers()->load();
        UPDRAFT_TRY(approvals.waitsAs("alex") == "Renewal, proven", 10000);
        approvals.click("renewAll");
        UPDRAFT_TRY(QuickLook::item(approvals.w(), "rootSummary"), 5000);
        approvals.approvedNow();
        UPDRAFT_TRY(approvals.known().find("alex")->certificates.back().key == third.publicKey, 10000);
        REQUIRE(length() == Account::kShort);
    }

    void aNewAccountIsGrantedOnlyAfterComparing()
    {
        Approvals approvals;

        approvals.openApprovals();
        UPDRAFT_TRY_COMPARE(approvals.waitsAs("server-berlin"), QString("New account"), 10000);
        approvals.pick("server-berlin");
        REQUIRE(approvals.approvers()->advice().contains("Nothing proves who asked."));
        approvals.look("accounts-14-request");
        approvals.click("grant");
        UPDRAFT_TRY(QuickLook::item(approvals.w(), "grantFor"), 5000);
        approvals.approvers()->rights()->setKind(1);
        approvals.look("accounts-15-grant");
        approvals.approvers()->rights()->setKind(2);
        QuickLook::settle();
        REQUIRE((QuickLook::item(approvals.w(), "machineTicks") &&
                 !QuickLook::item(approvals.w(), "targetKind"))); // never every machine
        approvals.look("accounts-15b-automation");
        approvals.approvers()->rights()->setKind(1);

        // nothing on the screen says what has to be read out, and what doesn't fit grants nothing
        const std::string whole = approvals.printOf("server-berlin");
        const auto before = approvals.known().serial;

        const auto hidden = [&]
        {
            return !approvals.allText().contains(QString::fromStdString(whole.substr(0, 8)));
        };

        REQUIRE((hidden() && approvals.allText().contains("server-berlin")));
        approvals.click("yes");
        UPDRAFT_TRY(QuickLook::item(approvals.w(), "rootSummary"), 5000);
        approvals.approvers()->root()->use(QString::fromStdString(approvals.at("root.key")));
        REQUIRE((hidden() && !QuickLook::enabled(approvals.w(), "yes")));
        approvals.look("accounts-15c-read-out");

        const auto other = [](char c)
        {
            return c == '0' ? '1' : '0';
        };

        std::string wrong = whole.substr(0, 9);
        std::string late = wrong;
        wrong[0] = other(wrong[0]);
        late[8] = other(late[8]);

        for (const std::string& text : { wrong, late, whole.substr(0, 7), whole + "0", std::string("not hex") })
        {
            approvals.type("readOut", QString::fromStdString(text));
            REQUIRE_MESSAGE(
                (!QuickLook::enabled(approvals.w(), "yes") && approvals.approvers()->root()->wholePrint().isEmpty()),
                text);
            approvals.approvers()->root()->approve();
        }

        approvals.type("readOut", QString::fromStdString(wrong));
        REQUIRE((hidden() && approvals.approvers()->root()->printProblem().contains("not the key that waits")));
        approvals.look("accounts-15d-another-key");
        UPDRAFT_COMPARE(approvals.known().serial, before);
        approvals.type("readOut", QString::fromStdString(whole.substr(0, 4)).toUpper() + u' ' +
                                      QString::fromStdString(whole.substr(4, 4)));

        QString shown = QuickLook::text(approvals.w(), "wholePrint");

        UPDRAFT_COMPARE(shown.remove(u' ').remove(u'\n'), QString::fromStdString(whole)); // the rest, to compare
        REQUIRE(QuickLook::enabled(approvals.w(), "yes"));
        approvals.look("accounts-15e-it-fits");
        approvals.click("no");
        UPDRAFT_TRY(!QuickLook::item(approvals.w(), "rootSummary"), 5000);
        approvals.admitServer();
        UPDRAFT_COMPARE(approvals.known().find("server-berlin")->may,
                        (std::vector<std::string>{ "policy", "settings", "software" }));
        approvals.pick("Everyday work");
        UPDRAFT_TRY_COMPARE(approvals.approvers()->serverText(), QString("This server approves as server-berlin."),
                            5000);
        UPDRAFT_TRY_COMPARE(approvals.approvers()->mode(), 0, 5000);
        UPDRAFT_TRY(approvals.core.serverAccount()->approves(), 5000); // the rest of the console knows at once
        approvals.look("accounts-16-modes");

        // a click only marks another mode; what it costs is said where the key is asked for
        REQUIRE(!QuickLook::enabled(approvals.w(), "changeMode"));
        approvals.click("mode1");
        REQUIRE(!approvals.known().needsTwo("run-script"));
        approvals.click("changeMode");
        UPDRAFT_TRY(approvals.approvers()->root()->warning().contains("taken away from everybody"), 5000);
        approvals.approvedNow();
        UPDRAFT_TRY(approvals.known().needsTwo("run-script"), 10000);
        REQUIRE(!approvals.known().find("alex")->allows("command:terminal"));
        UPDRAFT_TRY(approvals.approvers()->mode() == 1 && !approvals.approvers()->whyNotMode().isEmpty(), 5000);

        Publishing publishing;

        approvals.core.follow(&publishing);
        REQUIRE((publishing.on() && publishing.byServer())); // nobody had to choose it
        approvals.click("mode2");
        approvals.click("changeMode");
        approvals.approvedNow();
        UPDRAFT_TRY(approvals.known().find("server-berlin")->may.empty(), 10000);
        UPDRAFT_TRY(!publishing.on(), 5000); // it signs nothing, so policies don't go there

        // called off, or with another key: nothing happens
        const auto serial = approvals.known().serial;

        approvals.pick("olga");
        approvals.click("revoke");
        UPDRAFT_TRY(QuickLook::item(approvals.w(), "rootSummary"), 5000);
        approvals.click("no");
        UPDRAFT_TRY(!QuickLook::item(approvals.w(), "rootSummary"), 5000);
        approvals.click("revoke");
        approvals.approve("other.key");
        UPDRAFT_TRY(approvals.approvers()->root()->problem().contains("not the key of Test fleet"), 5000);
        approvals.click("no");
        UPDRAFT_COMPARE(approvals.known().serial, serial);
        UPDRAFT_COMPARE(approvals.s.call("GET", "/admin/trust", approvals.s.token("vera")).status, 200);
    }

    void automationIsGrantedStoppedAndTurnedOnAgain()
    {
        Approvals approvals(60, true);

        approvals.openApprovals();
        approvals.pick("bot-berlin");
        approvals.click("grant");
        UPDRAFT_TRY(QuickLook::item(approvals.w(), "grantFor"), 5000);
        UPDRAFT_COMPARE(approvals.approvers()->rights()->kind(), 2); // whose key it is, is known
        approvals.click("no");
        approvals.pick("Everyday work");
        UPDRAFT_TRY(approvals.approvers()->automates() &&
                        approvals.approvers()->automationText().contains("approves nothing"),
                    5000);
        approvals.look("accounts-29-automation");
        approvals.click("stopAutomation");
        UPDRAFT_TRY_COMPARE(approvals.approvers()->automationText(), QString("Stopped by alice."), 5000);
        approvals.look("accounts-30-automation-stopped");
        approvals.click("resumeAutomation");
        UPDRAFT_TRY(!approvals.approvers()->automationStopped(), 5000);
        approvals.click("replaceAutomation");
        UPDRAFT_TRY(QuickLook::item(approvals.w(), "serverName"), 5000);
        UPDRAFT_COMPARE(approvals.approvers()->newName(), QString("bot-berlin-2"));
        UPDRAFT_COMPARE(approvals.approvers()->newNameTitle(), QString("Replace automation's key"));
        approvals.click("yes");
        UPDRAFT_TRY_COMPARE(approvals.waitsAs("bot-berlin-2"), QString("New account"), 10000);
        UPDRAFT_COMPARE(approvals.waitsAs("server-berlin"), QString("New account")); // the other key is as it was
        approvals.pick("bot-berlin-2");
        approvals.click("grant");
        UPDRAFT_TRY(QuickLook::item(approvals.w(), "grantFor"), 5000);
        UPDRAFT_COMPARE(approvals.approvers()->rights()->kind(), 2);
    }

    void aStolenKeyIsReplaced()
    {
        Approvals approvals;

        approvals.openApprovals();
        approvals.admitServer();
        approvals.pick("Everyday work");
        UPDRAFT_TRY(QuickLook::item(approvals.w(), "replaceServer"), 5000);
        approvals.click("replaceServer");
        UPDRAFT_TRY(QuickLook::item(approvals.w(), "serverName"), 5000);
        UPDRAFT_COMPARE(approvals.approvers()->newName(), QString("server-berlin-2"));
        approvals.type("serverName", "olga");
        REQUIRE(!QuickLook::enabled(approvals.w(), "yes"));
        approvals.type("serverName", "server-berlin-2");
        approvals.click("yes");
        UPDRAFT_TRY_COMPARE(approvals.waitsAs("server-berlin-2"), QString("New account"), 10000);
        approvals.pick("server-berlin-2");
        approvals.click("grant");
        UPDRAFT_TRY(QuickLook::item(approvals.w(), "grantFor"), 5000);

        const auto& all = approvals.approvers()->work()->file()->accounts;

        const auto hasId = [](const Account& a)
        {
            return a.id == "server-berlin";
        };

        const auto old = std::ranges::find_if(all, hasId);

        approvals.approvers()->rights()->setPlace(int(old - all.begin()) + 1);
        QuickLook::settle();
        REQUIRE((!QuickLook::item(approvals.w(), "rights") &&
                 !QuickLook::item(approvals.w(), "grantKind"))); // it gets those of the other
        approvals.look("accounts-17-replace");
        approvals.click("yes");
        UPDRAFT_TRY(approvals.approvers()->root()->warning().contains("counts no longer"), 5000);
        approvals.readOut(approvals.printOf("server-berlin-2"));
        approvals.look("accounts-18-root-warning");
        approvals.approvedNow();
        UPDRAFT_TRY(approvals.known().find("server-berlin-2") && !approvals.known().find("server-berlin"), 10000);
        UPDRAFT_COMPARE(approvals.known().revoked, std::vector<std::string>{ "server-berlin" });
        approvals.pick("Everyday work");
        UPDRAFT_TRY_COMPARE(approvals.approvers()->serverText(), QString("This server approves as server-berlin-2."),
                            10000);
        approvals.pick("olga");
        approvals.click("changeRights");
        UPDRAFT_TRY(QuickLook::item(approvals.w(), "rights"), 5000);
        REQUIRE(!QuickLook::item(approvals.w(), "grantFor"));
        approvals.approvers()->rights()->toggle("release");
        approvals.click("yes");
        approvals.approvedNow();
        UPDRAFT_TRY(approvals.known().find("olga")->allows("release"), 10000);
        approvals.click("revoke");
        approvals.approvedNow();
        UPDRAFT_TRY(!approvals.known().find("olga"), 10000);
        UPDRAFT_TRY(AccountsQuickWorld::key(approvals.approvers()->list(), "olga").isEmpty() &&
                        approvals.approvers()->kind() == ApproversDesk::Fleet,
                    5000);
    }

    // Without a click: named on the overview, told once, and asked for again.
    void whatEndsIsShownAndToldOnce()
    {
        Approvals approvals(20);

        KeyRing::use(std::make_unique<KeyRing>(std::make_shared<AccountsQuickLasting>(), approvals.at("keys.json")));

        std::string why;

        REQUIRE_MESSAGE(KeyRing::shared().add(approvals.alex.secretKey, &why), why);

        QStringList notices;

        const auto onNotificationRaised = [&](const notify::Notification& n)
        {
            if (n.category == FleetEvents::kCertificates)
            {
                notices << n.title;
            }
        };

        QObject::connect(&approvals.core, &ConsoleCore::notificationRaised, &approvals.core, onNotificationRaised);
        REQUIRE(!QuickLook::item(approvals.w(), "certificatesEnding")); // nobody is signed in
        approvals.enterTwice("alice");
        UPDRAFT_TRY(QuickLook::item(approvals.w(), "certificatesEnding"), 10000);
        UPDRAFT_COMPARE(approvals.desk()->overview()->warnings(),
                        QString("The certificate of Alex from IT ends in 20 days."));
        UPDRAFT_COMPARE(approvals.desk()->overview()->warningTone(), int(ui_style::Tone::Warning));
        approvals.look("overview-certificates");
        UPDRAFT_TRY(approvals.approvers()->work()->ready() == 1,
                    10000); // the next one is asked for, and an admin sees it wait
        UPDRAFT_TRY(approvals.core.serverAccount()->approves(), 5000);

        const auto serial = approvals.known().serial;

        approvals.desk()->certificates()->look(base::Time::now());
        approvals.client.refresh();
        test::Wait::wait(300);
        UPDRAFT_COMPARE(notices, QStringList{ "The certificate of Alex from IT ends in 20 days." });
        UPDRAFT_COMPARE(approvals.known().serial, serial); // nothing is signed: the root's key is not kept here
        approvals.desk()->certificates()->look(base::Time::now() + std::chrono::hours(24) * 15);
        UPDRAFT_COMPARE(int(notices.size()), 2); // once more a week before
        approvals.desk()->signOut();
        UPDRAFT_TRY(!approvals.core.session()->session() && approvals.desk()->overview()->warnings().isEmpty(), 5000);
        REQUIRE(!approvals.approvers()->work()->round());
        approvals.desk()->certificates()->look(base::Time::now());
        REQUIRE(approvals.desk()->overview()->warnings().isEmpty());
        KeyRing::use(std::make_unique<KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));
    }

    void whatEndsWithinAWeekIsUrgent()
    {
        Approvals approvals(5);

        approvals.enter("vera");
        UPDRAFT_TRY(QuickLook::item(approvals.w(), "certificatesEnding"), 10000);
        UPDRAFT_COMPARE(approvals.desk()->overview()->warningTone(), int(ui_style::Tone::Danger));
        approvals.w()->resize(approvals.w()->minimumSize());
        approvals.look("overview-certificates-urgent");
    }

    // Even with the root's key kept here, which renews by itself for an admin.
    void aRootKeptHereRenewsByItself()
    {
        Approvals approvals(20);

        KeyRing::use(std::make_unique<KeyRing>(std::make_shared<AccountsQuickLasting>(), approvals.at("keys.json")));

        std::string why;

        REQUIRE_MESSAGE((KeyRing::shared().add(approvals.alex.secretKey, &why) &&
                         KeyRing::shared().saveRootKey(approvals.fleet.rootPair.secretKey, true, &why)),
                        why);

        const auto before = KeyRing::shared().approver()->publicKey;

        approvals.enterTwice("alice");
        UPDRAFT_TRY(KeyRing::shared().next().has_value(), 10000);
        UPDRAFT_TRY((approvals.desk()->certificates()->look(base::Time::now()),
                     KeyRing::shared().approver()->publicKey != before),
                    15000);
        REQUIRE(!QuickLook::item(approvals.w(), "rootSummary")); // nobody was asked
        REQUIRE(!approvals.known().find("server-berlin"));       // a new account still takes a person
        KeyRing::use(std::make_unique<KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));
    }

    void whatEndsIsNamedInTime()
    {
        const auto now = std::chrono::floor<std::chrono::seconds>(base::Time::now());
        const std::chrono::hours day{ 24 };
        TestFleet fleet(now);
        const std::string alex = fleet.person("alex", { "policy" }, "Alex");
        const std::string server = fleet.service("server", { "policy" }, "Berlin");
        const auto rootEnds = now + 3650 * day;

        UPDRAFT_COMPARE(CertificateKeeper::find(fleet.trust(), rootEnds, {}, {}, now).size(), 0);

        const std::string json = R"({"serial":1})";
        const std::string sig = Signatures::file(DocumentKind::Policy, json, alex);
        const auto later = now + 85 * day;
        const auto due = CertificateKeeper::find(fleet.trust(), rootEnds, json, sig, later);

        UPDRAFT_COMPARE(due.size(), 3); // two accounts and the policy

        QStringList texts;

        for (const auto& d : due)
        {
            texts << d.text(later);
        }

        REQUIRE_MESSAGE(texts.contains("The certificate of Berlin ends in 5 days."), qPrintable(texts.join('|')));
        REQUIRE_MESSAGE(
            texts.contains(
                "The policy ends in 5 days, with the certificate of Alex. Approve it again: updraftctl policy approve-again."),
            qPrintable(texts.join('|')));
        REQUIRE(due.first().urgent(later));
        REQUIRE(due.first().text(now + 100 * day).contains("has ended"));

        // renewed: only the policy is left, which was signed with the old key
        fleet.file.serial = 2;
        fleet.certify("alex", 200 * day);
        fleet.certify("server", 200 * day);

        const auto after = CertificateKeeper::find(fleet.trust(), rootEnds, json, sig, later);

        UPDRAFT_COMPARE(after.size(), 1);
        UPDRAFT_COMPARE(int(after.first().kind), int(CertificateKeeper::Due::Kind::Policy));
        UPDRAFT_COMPARE(int(CertificateKeeper::find(fleet.trust(), now + 100 * day, {}, {}, now).first().kind),
                        int(CertificateKeeper::Due::Kind::Root));

        // a policy ends by its own date as well, unless the server signs it again by itself
        const auto ending = [&](const std::string& key, int days, base::TimePoint at)
        {
            const std::string text = "{\"serial\":1,\"valid_days\":" + std::to_string(days) + ",\"expires\":\"" +
                                     base::Time::toIso(now + days * day) + "\"}";
            QStringList said;

            for (const auto& d : CertificateKeeper::find(fleet.trust(), rootEnds, text,
                                                         Signatures::file(DocumentKind::Policy, text, key), at))
            {
                said << d.text(at);
            }

            return said;
        };

        UPDRAFT_COMPARE(ending(alex, 90, now).size(), 0);
        REQUIRE_MESSAGE(
            ending(alex, 90, now + 70 * day)
                .contains(
                    "The policy ends in 20 days. Machines then install nothing new. Approve it again: updraftctl policy approve-again."),
            qPrintable(ending(alex, 90, now + 70 * day).join('|')));
        UPDRAFT_COMPARE(ending(alex, 9, now + 5 * day).size(), 0); // valid for a short time on purpose
        UPDRAFT_COMPARE(ending(alex, 9, now + 7 * day).size(), 1);
        UPDRAFT_COMPARE(ending(server, 9, now + 7 * day).size(), 0);
    }

    // Nobody's key is needed for it, and this computer's copy is what the server published.
    void theServerApprovesARolloutAndItsRecall()
    {
        Approvals approvals;

        approvals.openApprovals();
        approvals.admitServer();

        Publishing publishing;

        publishing.setCopies(approvals.files.filePath("policies"));

        RolloutPlans plans(&approvals.client, approvals.files.filePath("plans"));

        plans.setPublishing(&publishing);
        approvals.core.follow(&publishing);
        approvals.core.follow(&plans);
        approvals.desk()->setPublishing(&publishing);
        approvals.desk()->setRolloutPlans(&plans);
        UPDRAFT_TRY(publishing.byServer(), 10000);

        for (int i = 0; i < 4; ++i)
        {
            approvals.report(
                R"({"type":"state","machine":")" + std::string(15, 'a') + std::to_string(i) +
                R"(","products":[{"product":"app","installed":"1.0.0","channel":"stable","install_mode":"auto"}]})");
        }

        const Json first = Json(Json::Array
        {
            Json().set("do", "promote").set("product", "app").set("channel", "stable").set("version", "1.0.0")
        });
        bool started = false;

        const auto done = [&](int status, const QJsonObject&)
        {
            started = status == 200;
        };

        approvals.client.request("POST", "/admin/policy",
                                 QByteArray::fromStdString(Json().set("base", "").set("changes", first).dump()), done);
        UPDRAFT_TRY(started, 5000);
        approvals.client.refresh();
        UPDRAFT_TRY(approvals.client.machines().size() == 4, 10000);

        QString copied = "?";

        const auto file = [&](const QString& why)
        {
            copied = why;
        };

        publishing.bringUpToDate(file);
        UPDRAFT_TRY(copied != "?", 10000);
        UPDRAFT_COMPARE(copied, QString());

        rollout::Plan plan = plans.fresh();
        plan.name = "App 1.1";
        plan.rings = { *rollout::PlanCodec::ringFromText("everyone,soak=0m,max-failures=20%,min-results=3") };

        REQUIRE(plan.version);
        plan.version->product = "app";
        plan.version->version = "1.1.0";
        REQUIRE(plans.save(plan));

        const QString id = QString::fromStdString(plan.id);

        UPDRAFT_TRY(plans.view(id) && plans.view(id)->seen, 10000);

        const auto policy = [&]
        {
            return publish::PolicyFile::read(approvals.updates() + "/channels.json", nullptr)
                .value_or(publish::PolicyFile{});
        };

        const auto agree = [&]
        {
            UPDRAFT_TRY(QuickLook::item(approvals.w(), "byServer"), 10000);
            REQUIRE(!QuickLook::item(approvals.w(), "keyFile"));
            approvals.click("yes");
        };

        plans.askApprove(id);
        agree();
        UPDRAFT_TRY(approvals.told("is approved by the fleet server and published"), 10000);
        UPDRAFT_COMPARE(Policy::fromJson(policy().json)->products.at("app").channels.at("stable").version.toString(),
                        std::string("1.1.0"));
        UPDRAFT_COMPARE(plans.view(id)->plan.approvedRings.back().policySerial,
                        std::int64_t(publish::PolicyPublisher::serial(policy())));
        UPDRAFT_COMPARE(publish::PolicyFile::read(publishing.workingCopy().toStdString(), nullptr)->json,
                        policy().json);
        UPDRAFT_TRY(!QuickLook::item(approvals.w(), "byServer"), 5000);

        // The server recalls it at one click, but machines go back only with a person's key.
        plans.askRecall(id);
        UPDRAFT_TRY(QuickLook::item(approvals.w(), "withoutKey"), 10000);
        REQUIRE(QuickLook::item(approvals.w(), "keyFile"));
        QuickLook::snapBoth(approvals.w(), "recall_without_key");
        approvals.click("yes");
        UPDRAFT_TRY(approvals.told("Machines on it keep it until a person approves"), 10000);
        REQUIRE(Policy::fromJson(policy().json)->products.at("app").recalled.count("1.1.0") == 1);
        REQUIRE(Policy::fromJson(policy().json)->stepBacks.empty());
        UPDRAFT_TRY(!QuickLook::item(approvals.w(), "withoutKey"), 5000);

        std::string why;

        REQUIRE_MESSAGE(KeyRing::shared().add(approvals.alex.secretKey, &why), why);
        plans.askRecall(id); // once more, now with the saved key
        UPDRAFT_TRY(QuickLook::enabled(approvals.w(), "yes"), 10000);
        REQUIRE(!QuickLook::item(approvals.w(), "withoutKey"));
        approvals.click("yes");
        UPDRAFT_TRY(approvals.told("Machines on it go back at their next check"), 10000);

        const auto after = Policy::fromJson(policy().json);

        REQUIRE(after->stepBacks.size() == 1);

        const Trust trust = approvals.known().accounts.empty() ? Trust() : keys::KnownFleet::shared().trust();

        UPDRAFT_COMPARE(GoingBack(trust, *after, "server-berlin", std::string(32, 'a'), base::Time::now())
                            .allowed(ResolveContext{ "app" }, "1.1.0", "1.0.0", {}),
                        true);
        KeyRing::use(std::make_unique<KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));
        plans.setAsk({}); // it asked with the window's sheets
    }

    // The code is asked for where the server wants it, and what was asked goes on by itself.
    void theServerAsksForACode()
    {
        Approvals approvals;

        approvals.openApprovals();
        approvals.admitServer();

        const Json one = Json(Json::Array
        {
            Json().set("do", "promote").set("product", "app").set("channel", "stable").set("version", "1.0.0")
        });
        std::vector<int> answers;

        const auto ask = [&]
        {
            const auto done = [&](int status, const QJsonObject&)
            {
                answers.push_back(status);
            };

            approvals.client.request("POST", "/admin/policy",
                                     QByteArray::fromStdString(Json().set("base", "").set("changes", one).dump()),
                                     done);
        };

        approvals.s.clock += 3600;
        ask();
        UPDRAFT_TRY(QuickLook::item(approvals.w(), "confirmCode"), 5000);
        approvals.type("confirmCode", "000000");
        approvals.click("yes");
        UPDRAFT_TRY(QuickLook::text(approvals.w(), "confirmProblem").contains("wrong"), 5000);
        covered(approvals, "confirmCode", "123 456");
        QuickLook::snapBoth(approvals.w(), "confirm-code");
        approvals.click("no"); // then it was refused, and nothing happened
        UPDRAFT_TRY_COMPARE(answers, std::vector<int>{ 403 }, 5000);
        ask();
        UPDRAFT_TRY(QuickLook::item(approvals.w(), "confirmCode"), 5000);
        ask(); // the second waits for the same code
        test::Wait::wait(300);
        approvals.type("confirmCode", QString::fromStdString(approvals.s.freshCode("alice")));
        approvals.click("yes");
        UPDRAFT_TRY(answers.size() == 3, 10000);
        UPDRAFT_COMPARE(
            answers,
            (std::vector<int>{ 403, 200, 409 })); // both were sent again; the policy was another one for the second
        UPDRAFT_TRY(!QuickLook::item(approvals.w(), "confirmCode"), 5000);

        // Signed out meanwhile: it isn't sent for whoever comes next.
        approvals.s.clock += 3600;
        ask();
        UPDRAFT_TRY(QuickLook::item(approvals.w(), "confirmCode"), 5000);
        approvals.core.session()->signOut();
        UPDRAFT_TRY(answers.size() == 4, 5000);
        UPDRAFT_COMPARE(answers.back(), 403);
    }

    void onlyAnAdminLoadsAndRenews()
    {
        for (const bool admin : { false, true })
        {
            Approvals approvals(20);

            KeyRing::use(
                std::make_unique<KeyRing>(std::make_shared<AccountsQuickLasting>(), approvals.at("keys.json")));

            std::string why;

            REQUIRE_MESSAGE(KeyRing::shared().saveRootKey(approvals.fleet.rootPair.secretKey, true, &why), why);
            approvals.ask(Renewal::make("alex", approvals.alexNext.secretKey, approvals.alex.secretKey));

            int loads = 0;

            const auto onChanged = [&]
            {
                ++loads;
            };

            QObject::connect(approvals.approvers()->work(), &ApprovalsDesk::changed, &approvals.core, onChanged);

            if (admin)
            {
                approvals.enterTwice("alice");
            }
            else
            {
                approvals.enter("vera");
            }

            UPDRAFT_TRY(!approvals.desk()->overview()->warnings().isEmpty(), 10000);
            approvals.desk()->certificates()->look(base::Time::now());

            if (admin)
            {
                UPDRAFT_TRY(approvals.known().find("alex")->certificates.size() == 2, 15000);
            }
            else
            {
                test::Wait::wait(500);
            }

            if (!admin)
            {
                REQUIRE((loads == 0 && !approvals.approvers()->work()->round() &&
                         approvals.known().find("alex")->certificates.size() == 1));
            }

            REQUIRE(!approvals.known().find("server-berlin")); // a new account still takes a person
            KeyRing::use(std::make_unique<KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));
        }
    }

    // The server only passes requests on: one that proves nothing says so, and one can be turned down.
    void whatIsNotProvenIsSaidToBeSo()
    {
        Approvals approvals;

        approvals.ask(Renewal::make("alex", Crypto::generateKeyPair().secretKey, {}));
        approvals.openApprovals();
        UPDRAFT_TRY_COMPARE(approvals.waitsAs("alex"), QString("Not proven"), 10000);
        REQUIRE(!QuickLook::enabled(approvals.w(), "renewAll"));
        approvals.pick("alex");
        approvals.click("grant");
        UPDRAFT_TRY(approvals.approvers()->root()->warning().contains("does not prove that it comes from alex"), 5000);

        const auto& waiting = approvals.approvers()->work()->round()->requests;

        const auto hasAccount = [](const Renewal& r)
        {
            return r.account() == "alex";
        };

        const auto one = std::ranges::find_if(waiting, hasAccount);

        REQUIRE(one != waiting.end());

        const QString shown = approvals.approvers()->root()->summary();

        REQUIRE_MESSAGE((shown.contains(QString::fromStdString(one->fingerprint().substr(58))) &&
                         !shown.contains(QString::fromStdString(one->fingerprint().substr(0, 8)))),
                        qPrintable(shown));
        REQUIRE(approvals.approvers()->root()->asksPrint());
        approvals.click("no");
        UPDRAFT_TRY(!QuickLook::item(approvals.w(), "rootSummary"), 5000);
        approvals.click("turnDown");
        UPDRAFT_TRY(approvals.waitsAs("alex").isEmpty() && approvals.told("The request is gone."), 10000);
    }

    // Somebody has the key Alex uses now, and asks with it: a proof decides nothing between two.
    void aProvenRivalIsReadOutToo()
    {
        Approvals approvals(20);
        const std::string mine = Renewal::make("alex", approvals.alexNext.secretKey, approvals.alex.secretKey);
        const std::string theirs = Renewal::make("alex", Crypto::generateKeyPair().secretKey, approvals.alex.secretKey);

        approvals.ask(mine);
        approvals.ask(theirs);
        approvals.openApprovals();
        UPDRAFT_TRY_COMPARE(approvals.waitsAs("alex"), QString("Another key waits under this name"), 10000);
        approvals.approvers()->setChosen("ask:" +
                                         QString::fromStdString(Renewal::parse(theirs, nullptr)->fingerprint()));
        approvals.click("grant");
        UPDRAFT_TRY(QuickLook::item(approvals.w(), "readOut"), 5000);
        REQUIRE(approvals.approvers()->root()->warning().contains("may be a thief's"));
        approvals.type("readOut",
                       QString::fromStdString(KeyFingerprint::of(approvals.alexNext.publicKey))); // what Alex reads out
        REQUIRE((!QuickLook::enabled(approvals.w(), "yes") &&
                 approvals.approvers()->root()->printProblem().contains("not the key that waits")));
        approvals.click("no");
        UPDRAFT_COMPARE(approvals.known().find("alex")->certificates.size(), std::size_t(1));
    }

    // It proved itself when the question came up, and the list is read again before it is granted.
    void aRivalThatComesInBetweenStopsIt()
    {
        TrustFolder folder(20);
        std::string why;
        certs::RenewalRound round;
        round.json = folder.fleet.json();
        round.signature = folder.fleet.sig();

        const auto add = [&](const std::string& secret)
        {
            round.requests.push_back(*Renewal::parse(Renewal::make("alex", secret, folder.alex.secretKey), &why));
        };

        add(folder.alexNext.secretKey);

        const TrustFile file = *folder.fleet.trust().file();
        const auto change = ApproverChange::renew(round.requests[0], *file.find("alex"),
                                                  Renewal::states(round.requests, file)[0], true);

        REQUIRE(change.readOut.empty());

        const auto edited = [&]
        {
            auto currentEdited =
                round.edit(*certs::Issuer::with(folder.fleet.root.front(), folder.fleet.rootPair.secretKey, &why),
                           folder.fleet.trust(), &why);

            REQUIRE_MESSAGE(currentEdited, why);
            return change.edit(*currentEdited, round);
        };

        UPDRAFT_COMPARE(edited(), std::string());
        add(Crypto::generateKeyPair().secretKey);
        REQUIRE(base::Text::contains(edited(), "another key waits"));
    }

    // A key made on this computer: whoever sits here is its owner.
    void anOwnKeyNeedsNoReadingOut()
    {
        const auto mine = Crypto::generateKeyPair();
        std::string why;

        KeyRing::use(std::make_unique<KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));

        RootKeyForm form;

        ApproverChange change
        {
            "Grant alex",
            {},
            {},
            "Grant",
            {},
            {}
        };

        change.readOut = KeyFingerprint::of(mine.publicKey);

        const auto peer = [](const std::string&) {};

        form.ask(change, peer);
        REQUIRE(form.asksPrint());
        form.close();
        REQUIRE_MESSAGE(KeyRing::shared().add(mine.secretKey, &why), why);

        const auto ignoreAnswer = [](const std::string&) {};

        form.ask(change, ignoreAnswer);
        REQUIRE(!form.asksPrint());
        KeyRing::use(std::make_unique<KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));
    }

    // While it is here the overview says so; the only copy can be copied, and nothing else.
    void theOverviewSaysThatTheRootIsHere()
    {
        Approvals approvals;

        KeyRing::use(std::make_unique<KeyRing>(std::make_shared<AccountsQuickLasting>(), approvals.at("keys.json")));

        std::string why;
        auto now = base::Time::now();

        const auto clock = [&now]
        {
            return now;
        };

        KeyRing::shared().setClock(clock);
        approvals.enterTwice("alice");
        approvals.desk()->setPlace(ConsoleDesk::Overview);

        SavedRoot* root = approvals.desk()->savedRoot();

        root->look();
        QuickLook::settle();
        REQUIRE((root->text().isEmpty() && !QuickLook::item(approvals.w(), "rootKeptAct")));
        REQUIRE_MESSAGE(KeyRing::shared().saveRootKey(approvals.fleet.rootPair.secretKey, false, &why), why);
        now += std::chrono::hours(24) * 40;
        root->look();
        UPDRAFT_TRY(QuickLook::item(approvals.w(), "rootKeptAct"), 5000);
        REQUIRE((!root->copied() && root->text().contains("only known copy") &&
                 KeyRing::shared().hasRootKey(approvals.fleet.rootPair.publicKey)));
        approvals.look("overview-root-only-copy");
        REQUIRE(!KeyRing::shared().removeRootKey(&why));

        const QString copy = QString::fromStdString(approvals.at("copy.key"));

        const auto pick = [&]
        {
            return copy;
        };

        root->setPick(pick);
        approvals.click("rootKeptAct");
        REQUIRE((root->copied() && root->problem().isEmpty() && root->text().contains("30 more days")));
        approvals.look("overview-root-saved");
        approvals.click("rootKeptAct");
        REQUIRE(approvals.sure().contains("copy"));
        approvals.say("no");
        REQUIRE(KeyRing::shared().savedRoot());
        now += std::chrono::hours(24) * 31;
        approvals.desk()->certificates()->look(base::Time::now());
        REQUIRE((root->text().isEmpty() && !KeyRing::shared().savedRoot()));
        KeyRing::use(std::make_unique<KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));
    }

    // On a computer that follows another root, nothing the server says about anybody counts as checked.
    void aListThisComputerCannotCheckSaysSo()
    {
        Approvals approvals(20);

        approvals.ask(Renewal::make("alex", approvals.alexNext.secretKey, approvals.alex.secretKey));
        test::ThisComputer::forget();
        approvals.openApprovals();
        UPDRAFT_TRY_COMPARE(approvals.waitsAs("alex"), QString("Renewal, not checked"), 10000);
        REQUIRE(approvals.approvers()->doubt().contains("no root certificate"));
        REQUIRE((!QuickLook::enabled(approvals.w(), "renewAll") &&
                 approvals.approvers()->whyNotRenew().contains("Choose the root certificate in Settings first.")));
        approvals.look("accounts-19-not-checked");

        const TestFleet other;

        test::ThisComputer::know(other);
        approvals.accounts()->load();
        UPDRAFT_TRY(approvals.approvers()->doubt().contains("did not vouch"), 10000);
        approvals.pick("alex");
        approvals.click("grant");
        UPDRAFT_TRY(approvals.approvers()->root()->warning().contains("did not vouch") &&
                        approvals.approvers()->root()->warning().contains("does not prove"),
                    5000);
        approvals.click("no");
        UPDRAFT_COMPARE(approvals.waitsAs("alex"), QString("Renewal, not checked"));
    }

    void theRootCanStayOnAnotherComputer()
    {
        Approvals approvals(20);

        approvals.ask(Renewal::make("alex", approvals.alexNext.secretKey, approvals.alex.secretKey));
        approvals.openApprovals();
        UPDRAFT_TRY_COMPARE(approvals.waitsAs("alex"), QString("Renewal, proven"), 10000);

        const QString out = QString::fromStdString(approvals.at("requests.json"));
        const QString back = QString::fromStdString(approvals.at("answer.json"));

        const auto pick = [&](bool save)
        {
            return save ? out : back;
        };

        approvals.approvers()->setPick(pick);
        approvals.click("saveRequests");
        REQUIRE(approvals.told("updraftctl cert renew"));

        const std::string carried = *Fs::readFile(out.toStdString(), certs::RenewalRound::kMaxBytes);

        REQUIRE(!base::Text::contains(carried, Crypto::toBase64(approvals.alex.secretKey)));

        std::string why;
        const auto round = certs::RenewalRound::parse(*Json::parse(carried), &why);

        REQUIRE_MESSAGE(round, why);

        auto edited =
            round->edit(*certs::Issuer::with(approvals.fleet.root.front(), approvals.fleet.rootPair.secretKey, &why),
                        certs::Certificate::trustIn(approvals.fleet.root.front()), &why);

        UPDRAFT_COMPARE(round->renewAll(&*edited, ApprovalsDesk::validity()).renewed,
                        std::vector<std::string>{ "alex" });
        REQUIRE(Fs::writeFileAtomic(back.toStdString(), "{}"));
        approvals.click("openAnswer");
        REQUIRE(approvals.told("not the answer"));
        REQUIRE(Fs::writeFileAtomic(back.toStdString(),
                                    round->answer(*edited->finish(base::Time::now(), &why), round->roots).dump()));
        approvals.click("openAnswer");
        UPDRAFT_TRY(approvals.known().find("alex")->certificates.size() == 2, 10000);
    }

    void whatIsOwedIsSettledRightAfterSigningIn()
    {
        AccountsQuickWorld world;

        world.s.add("ruth", Role::Admin, true);

        const auto method = [](accounts::AccountAdmin& a)
        {
            return a.setSettings({ { "require_2fa_admin", true } }, {});
        };

        REQUIRE(world.s.admin(method).empty());
        world.core.session()->askToSignIn(world.url());
        UPDRAFT_TRY(QuickLook::item(world.w(), "password"), 5000);
        test::Wait::wait(60);
        world.type("user", "ruth");
        world.type("password", AccountsServer::kPassword);
        world.click("yes");
        UPDRAFT_TRY(QuickLook::item(world.w(), "currentPassword") && !QuickLook::item(world.w(), "password"), 10000);
        UPDRAFT_TRY_COMPARE(world.focused(), QString("currentPassword"), 5000);
        world.type("currentPassword", AccountsServer::kPassword);
        world.type("newPassword", "words of my own");
        world.type("newPasswordAgain", "words of my own!");
        REQUIRE(!QuickLook::enabled(world.w(), "goOn"));
        world.look("my-account-1-choose-password");
        world.type("newPasswordAgain", "words of my own");
        world.click("goOn");
        UPDRAFT_TRY_COMPARE(world.me()->step(), int(MyAccountDesk::Factor), 10000); // the next thing, in the same sheet
        world.type("myPassword", "words of my own");
        world.press(Qt::Key_Return);
        UPDRAFT_TRY_COMPARE(world.me()->step(), int(MyAccountDesk::FactorKey), 10000);

        const std::string secret = base::Base32::decode(world.me()->key().toStdString()).value();

        world.click("copyLink");
        REQUIRE(QGuiApplication::clipboard()->text().startsWith("otpauth:"));
        world.type("myCode", "123123");
        world.click("goOn");
        UPDRAFT_TRY(QuickLook::item(world.w(), "myProblem"), 5000);
        covered(world, "factorKey", "AAAA BBBB CCCC DDDD EEEE FFFF GGGG HHHH");
        world.look("my-account-2-second-factor");
        world.type("myCode", QString::fromStdString(world.s.code(secret)));
        world.click("goOn");
        UPDRAFT_TRY(QuickLook::item(world.w(), "recoveryCodes"), 10000);
        UPDRAFT_COMPARE(int(world.me()->codes().split('\n').size()), 10);
        REQUIRE(!QuickLook::enabled(world.w(), "goOn")); // not before they say the codes are kept
        world.press(Qt::Key_Escape);
        REQUIRE(QuickLook::item(world.w(), "recoveryCodes"));
        covered(world, "recoveryCodes", QStringList(10, "xxxx-xxxx-xxxx-xxxx").join('\n'));
        world.look("my-account-3-recovery-codes");
        world.click("keptCodes");
        world.click("goOn");
        UPDRAFT_TRY(!QuickLook::item(world.w(), "recoveryCodes"), 5000);
        UPDRAFT_COMPARE(world.me()->codes() + world.me()->key(), QString());
        UPDRAFT_TRY(world.client.connected() && world.core.session()->session()->owes.empty() && world.desk()->admin(),
                    10000);

        for (const QString& t : world.said)
        {
            REQUIRE(!t.contains(QString::fromStdString(secret)));
        }
    }

    // No key or code gets into a picture, not even one of a test.
    static void covered(const AccountsQuickWorld& world, const QString& name, const QString& with)
    {
        QuickLook::item(world.w(), name)->setProperty("text", with);
    }

    void notNowIsAnAnswer()
    {
        AccountsQuickWorld world;

        world.s.add("ruth", Role::Viewer, true);
        world.core.session()->askToSignIn(world.url());
        UPDRAFT_TRY(QuickLook::item(world.w(), "password"), 5000);
        test::Wait::wait(60);
        world.type("user", "ruth");
        world.type("password", AccountsServer::kPassword);
        world.click("yes");
        UPDRAFT_TRY(QuickLook::item(world.w(), "putAway") && !QuickLook::item(world.w(), "password"), 10000);
        world.click("putAway");
        UPDRAFT_TRY(!QuickLook::item(world.w(), "currentPassword"), 5000);
        world.core.session()->identify();
        test::Wait::wait(300);
        REQUIRE(!QuickLook::item(world.w(), "currentPassword")); // asked once
    }

    void myAccount()
    {
        AccountsQuickWorld world;

        world.s.signIn("vera");
        world.enter("vera");
        world.click("account");
        world.click("myAccount");
        UPDRAFT_TRY(QuickLook::item(world.w(), "whoIAm") && world.me()->sessions()->count() == 2, 5000);
        REQUIRE(world.me()->how().contains("recommended"));

        for (const QVariantMap& row : world.me()->sessions()->rows()->rows())
        {
            const QString name = "end-" + row.value("key").toString();

            UPDRAFT_COMPARE(QuickLook::enabled(world.w(), name), !row.value("text").toString().contains("(this one)"));

            if (QuickLook::enabled(world.w(), name))
            {
                world.click(name);
                break;
            }
        }

        UPDRAFT_TRY(world.me()->sessions()->count() == 1, 5000);
        world.look("my-account-4");

        const std::string before = world.client.token();

        world.click("changePassword");
        UPDRAFT_TRY_COMPARE(world.focused(), QString("currentPassword"), 5000);
        world.type("currentPassword", "not my password");
        world.type("newPassword", "words of my own");
        world.type("newPasswordAgain", "words of my own");
        world.click("yes");
        UPDRAFT_TRY(QuickLook::text(world.w(), "myProblem").contains("wrong"), 5000);
        world.type("currentPassword", AccountsServer::kPassword);
        world.click("yes");
        UPDRAFT_TRY(world.client.token() != before && QuickLook::item(world.w(), "whoIAm"), 10000);
        UPDRAFT_COMPARE(fleet_client::SavedSession::token(world.store, world.s.base()).value(), world.client.token());
        REQUIRE(world.told("Password changed."));

        // which key is one's own: checked as it is typed, or worked out from the file
        UPDRAFT_TRY_COMPARE(world.focused(), QString("changePassword"), 5000);
        world.type("myFingerprint", "abc");
        REQUIRE((!world.me()->fingerprintProblem().isEmpty() && !QuickLook::enabled(world.w(), "saveFingerprint")));

        const auto pair = Crypto::generateKeyPair();
        const QString file = world.dir.filePath("mine.key");

        REQUIRE(Fs::writeFileAtomic(file.toStdString(), Crypto::toBase64(pair.secretKey)));

        auto pick = [file]
        {
            return file;
        };

        world.me()->setPick(std::move(pick));
        world.click("fromKeyFile");
        UPDRAFT_COMPARE(world.me()->fingerprint(), QString::fromStdString(KeyFingerprint::of(pair.publicKey)));
        world.click("saveFingerprint");
        UPDRAFT_TRY(world.core.session()->session()->operatorKey == KeyFingerprint::of(pair.publicKey), 5000);
        world.click("putAway");
        UPDRAFT_TRY(!QuickLook::item(world.w(), "whoIAm"), 5000);
        REQUIRE(!world.core.session()->ended());
    }

    void aSecondFactorComesAndGoes()
    {
        AccountsQuickWorld world;

        world.enter("vera");
        world.desk()->showAccount();
        UPDRAFT_TRY(QuickLook::item(world.w(), "changeFactor"), 5000);
        world.click("changeFactor");
        UPDRAFT_TRY(QuickLook::item(world.w(), "myPassword"), 5000);
        world.click("no"); // back, not away
        UPDRAFT_TRY(QuickLook::item(world.w(), "whoIAm"), 5000);
        world.click("changeFactor");
        world.type("myPassword", AccountsServer::kPassword);
        world.click("yes");
        UPDRAFT_TRY(QuickLook::item(world.w(), "factorKey"), 5000);

        const std::string secret = base::Base32::decode(world.me()->key().toStdString()).value();

        world.type("myCode", QString::fromStdString(world.s.code(secret)));
        world.click("yes");
        UPDRAFT_TRY(QuickLook::item(world.w(), "recoveryCodes"), 5000);

        const QString first = world.me()->codes();

        world.click("keptCodes");
        world.click("goOn");
        UPDRAFT_TRY(QuickLook::item(world.w(), "newCodes") && world.me()->how().contains("10 recovery codes left."),
                    5000);
        world.click("newCodes");
        world.type("myPassword", AccountsServer::kPassword);
        world.click("yes");
        UPDRAFT_TRY(QuickLook::item(world.w(), "recoveryCodes"), 5000);
        REQUIRE(world.me()->codes() != first);

        const QString code = world.me()->codes().split('\n').first();

        world.click("keptCodes");
        world.click("goOn");
        UPDRAFT_TRY(QuickLook::item(world.w(), "changeFactor"), 5000);
        world.click("changeFactor");
        UPDRAFT_TRY(QuickLook::item(world.w(), "myCode"), 5000);
        world.look("my-account-5-turn-off");
        world.type("myPassword", AccountsServer::kPassword);
        world.type("myCode", code);
        world.click("yes");
        UPDRAFT_TRY(QuickLook::item(world.w(), "whoIAm") && !world.me()->secondFactor(), 10000);
        REQUIRE((world.told("The second factor is off.") && world.client.connected()));
    }

    // Somebody signs out, or is signed out, while it is open.

    void anAccessKeyIsMadeShownOnceAndEnded()
    {
        const auto setUp = [](AccountsServer& server)
        {
            server.options().mcp = true;
        };

        AccountsQuickWorld world(setUp);

        world.enter("vera");
        world.desk()->showAccount();
        world.click("accessKeys");

        AccessKeysDesk* keys = world.desk()->accessKeys();

        UPDRAFT_TRY_COMPARE(keys->state(), int(AccessKeysDesk::Empty), 5000);
        UPDRAFT_COMPARE(keys->note(), QString());
        world.look("access-keys-1-none");

        world.click("newAccessKey");
        UPDRAFT_TRY_COMPARE(world.focused(), QString("keyName"), 5000);
        REQUIRE((!QuickLook::enabled(world.w(), "yes") && !QuickLook::enabled(world.w(), "scope-read") &&
                 !QuickLook::enabled(world.w(), "scope-approve"))); // a viewer's key never signs
        UPDRAFT_COMPARE(keys->scopes()->rows()[keys->scopes()->rowOf("approve")].value("hint").toString(),
                        QString("Your role can't do this."));
        world.type("keyName", QString(41, 'x'));
        REQUIRE(!keys->nameProblem().isEmpty());
        world.type("keyName", "Claude on my laptop");
        world.type("keyPassword", "not my password");
        world.look("access-keys-2-new");
        world.click("yes");
        UPDRAFT_TRY(!keys->refused().isEmpty(), 10000);
        UPDRAFT_COMPARE(keys->step(), int(AccessKeysDesk::New));
        world.type("keyPassword", AccountsServer::kPassword);
        world.click("yes");
        UPDRAFT_TRY_COMPARE(keys->step(), int(AccessKeysDesk::Made), 10000);

        const QString secret = keys->secret();

        REQUIRE(secret.startsWith("updraft_key_"));
        REQUIRE(!QuickLook::enabled(world.w(), "leaveKeys")); // not before it is kept
        world.press(Qt::Key_Escape);
        REQUIRE(QuickLook::item(world.w(), "keySecret"));
        world.look("access-keys-3-made");
        keys->empty(); // as after signing out: the only copy stays
        UPDRAFT_COMPARE(keys->secret(), secret);
        world.click("copyCommand");

        const QString command = QGuiApplication::clipboard()->text();

        REQUIRE((command.contains(secret) && command.contains(QString::fromStdString(world.s.base()) + "/mcp")));
        world.click("keptKey");
        world.click("leaveKeys");
        UPDRAFT_TRY(keys->rows()->count() == 1, 5000);
        UPDRAFT_COMPARE(keys->secret(), QString());

        const QVariantMap row = keys->rows()->rows().first();
        const QString line = row.value("line").toString();
        const QString end = "endKey-" + row.value("key").toString();

        REQUIRE((line.contains("read") && line.contains("never used") && !line.contains("vera")));
        world.look("access-keys-4-list");

        const auto answers = [&]
        {
            return test::Fetch::
                run("POST", world.s.base() + "/mcp", secret.toStdString(),
                    R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-06-18","capabilities":{},"clientInfo":{"name":"t","version":"1"}}})")
                    .status;
        };

        UPDRAFT_COMPARE(answers(), 200);
        world.click(end);
        REQUIRE(world.sure().contains("refused from then on"));
        world.say("no");
        UPDRAFT_COMPARE(answers(), 200);
        world.click(end);
        world.say("yes");
        UPDRAFT_TRY_COMPARE(keys->state(), int(AccessKeysDesk::Empty), 5000);
        UPDRAFT_COMPARE(answers(), 401);
    }

    void aConnectedProgramIsListedAndDisconnected()
    {
        const auto setUp = [](AccountsServer& server)
        {
            server.options().mcp = true;
            server.options().mcpSignIn = "http://127.0.0.1:9";
        };

        AccountsQuickWorld world(setUp);

        const auto addGrant = [&]
        {
            accounts::ClientGrant grant;
            grant.account = world.s.server().accounts().store().byName("vera")->id;
            grant.client = "https://client.example/c.json";
            grant.name = "Helper (client.example)";
            grant.backTo = "127.0.0.1";
            grant.method = "password";
            grant.scopes = { accounts::KeyScope::Read };
            grant.created = grant.lastUsed = world.s.clock;
            grant.expires = grant.created + accounts::ClientGrant::kLongest;

            REQUIRE(world.s.server().accounts().clients().store().add(grant) != "");
        };

        world.s.server().exclusively(addGrant);
        world.enter("vera");
        world.desk()->showAccount();
        world.click("accessKeys");

        AccessKeysDesk* keys = world.desk()->accessKeys();

        UPDRAFT_TRY(keys->rows()->count() == 1, 5000);

        const QVariantMap row = keys->rows()->rows().first();

        REQUIRE((row.value("text").toString() == "Helper (client.example)" &&
                 row.value("line").toString().startsWith("signed in, back to 127.0.0.1")));
        world.look("access-keys-6-connected");
        world.click("copySignIn");
        UPDRAFT_COMPARE(QGuiApplication::clipboard()->text(),
                        QString("claude mcp add --transport http updraft \"http://127.0.0.1:9/mcp\""));

        // a server that writes a command of its own into the one people paste
        const auto reader = [](const std::string& path, base::Json a)
        {
            return path == "/admin/access-keys" ? a.set("sign_in_at", "https://h/mcp\"; echo x; \"") : a;
        };

        world.desk()->core()->client()->setReader(reader);
        keys->load();
        UPDRAFT_TRY(keys->signInAt().isEmpty(), 5000);
        world.desk()->core()->client()->setReader({});
        world.click("endKey-" + row.value("key").toString());
        REQUIRE(world.sure().contains("signs in for it again"));
        world.say("yes");
        UPDRAFT_TRY_COMPARE(keys->state(), int(AccessKeysDesk::Empty), 5000);

        const auto checkNoClients = [&]
        {
            REQUIRE(world.s.server().accounts().clients().store().of("").empty());
        };

        world.s.server().exclusively(checkNoClients);
    }

    void anAdminSeesAllAccessKeysAndSwitchesThemOff()
    {
        AccountsQuickWorld world;
        const auto made = world.s.call("POST", "/admin/access-keys", world.s.token("vera"),
                                       Json()
                                           .set("password", AccountsServer::kPassword)
                                           .set("name", "Vera's helper")
                                           .set("scopes", Json(Json::Array{ Json("read") }))
                                           .set("days", 30));

        REQUIRE_MESSAGE(made.status == 200, made.text);
        world.enter("alice");
        world.open();
        world.click("allAccessKeys");

        AccessKeysDesk* keys = world.desk()->accessKeys();

        UPDRAFT_TRY(keys->rows()->count() == 1, 5000);
        REQUIRE(keys->rows()->rows().first().value("line").toString().startsWith("vera"));
        REQUIRE(keys->note().contains("--mcp")); // the server was not started with it
        world.look("access-keys-5-admin");
        world.click("newAccessKey");

        const auto ticked = [&](const char* scope)
        {
            return keys->scopes()->rows()[keys->scopes()->rowOf(scope)].value("ticked").toBool();
        };

        for (const char* scope : { "private", "change", "approve" })
        {
            REQUIRE(
                (QuickLook::enabled(world.w(), QString("scope-") + scope) && !ticked(scope))); // nothing more by itself
        }

        world.click("scope-approve");
        REQUIRE(ticked("approve"));
        world.click("no");
        world.click("leaveKeys");
        UPDRAFT_TRY(!QuickLook::item(world.w(), "newAccessKey"), 5000);
        world.click("rule-access_keys");
        world.click("applyPolicy");
        REQUIRE(world.sure().contains("No access key and no connected program works"));
        world.say("yes");
        UPDRAFT_TRY(!world.accounts()->policy()->rows().last().value("ticked").toBool() && world.told("Saved."), 5000);
    }

    void itGoesAwayWithTheSession()
    {
        AccountsQuickWorld world;

        world.enter("vera");
        world.desk()->showAccount();
        UPDRAFT_TRY(QuickLook::item(world.w(), "whoIAm"), 5000);
        world.desk()->signOut();
        UPDRAFT_TRY(!QuickLook::item(world.w(), "whoIAm"), 5000);
    }
};

UPDRAFT_CASE(TstAccountsQuick, aFormChecksAsTheServerDoes)
UPDRAFT_CASE(TstAccountsQuick, rightsFollowTheKind)
UPDRAFT_CASE(TstAccountsQuick, automationNeedsItsMachines)
UPDRAFT_CASE(TstAccountsQuick, automationSaysHowFarItReaches)
UPDRAFT_CASE(TstAccountsQuick, otherRightsLeaveTheMachinesAlone)
UPDRAFT_CASE(TstAccountsQuick, automationIsRenewedOneByOne)
UPDRAFT_CASE(TstAccountsQuick, theRootsKeyIsAskedForEachTime)
UPDRAFT_CASE(TstAccountsQuick, onlyAnAdminWhoIsAPersonGetsThere)
UPDRAFT_CASE(TstAccountsQuick, anAccountIsMadeAndHandedOver)
UPDRAFT_CASE(TstAccountsQuick, aRoleIsAppliedOnlyAfterItIsSaidWhatEnds)
UPDRAFT_CASE(TstAccountsQuick, theLastAdminStays)
UPDRAFT_CASE(TstAccountsQuick, aPasswordAndASecondFactorAreReset)
UPDRAFT_CASE(TstAccountsQuick, aSessionIsEndedOrSaysWhyNot)
UPDRAFT_CASE(TstAccountsQuick, theRulesForSigningInAreAppliedTogether)
UPDRAFT_CASE(TstAccountsQuick, aCompanySignInIsLinked)
UPDRAFT_CASE(TstAccountsQuick, whatIsNotThereSaysSo)
UPDRAFT_CASE(TstAccountsQuick, withoutAMouse)
UPDRAFT_CASE(TstAccountsQuick, atTheSmallestSize)
UPDRAFT_CASE(TstAccountsQuick, provenRenewalsAreGrantedAtOnce)
UPDRAFT_CASE(TstAccountsQuick, whoIsBehindIsShown)
UPDRAFT_CASE(TstAccountsQuick, aShortCertificateStaysShort)
UPDRAFT_CASE(TstAccountsQuick, aNewAccountIsGrantedOnlyAfterComparing)
UPDRAFT_CASE(TstAccountsQuick, automationIsGrantedStoppedAndTurnedOnAgain)
UPDRAFT_CASE(TstAccountsQuick, aStolenKeyIsReplaced)
UPDRAFT_CASE(TstAccountsQuick, whatEndsIsShownAndToldOnce)
UPDRAFT_CASE(TstAccountsQuick, aRootKeptHereRenewsByItself)
UPDRAFT_CASE(TstAccountsQuick, whatEndsIsNamedInTime)
UPDRAFT_CASE(TstAccountsQuick, theServerApprovesARolloutAndItsRecall)
UPDRAFT_CASE(TstAccountsQuick, theServerAsksForACode)
UPDRAFT_CASE(TstAccountsQuick, onlyAnAdminLoadsAndRenews)
UPDRAFT_CASE(TstAccountsQuick, whatEndsWithinAWeekIsUrgent)
UPDRAFT_CASE(TstAccountsQuick, whatIsNotProvenIsSaidToBeSo)
UPDRAFT_CASE(TstAccountsQuick, aListThisComputerCannotCheckSaysSo)
UPDRAFT_CASE(TstAccountsQuick, aProvenRivalIsReadOutToo)
UPDRAFT_CASE(TstAccountsQuick, aRivalThatComesInBetweenStopsIt)
UPDRAFT_CASE(TstAccountsQuick, anOwnKeyNeedsNoReadingOut)
UPDRAFT_CASE(TstAccountsQuick, theOverviewSaysThatTheRootIsHere)
UPDRAFT_CASE(TstAccountsQuick, theRootCanStayOnAnotherComputer)
UPDRAFT_CASE(TstAccountsQuick, whatIsOwedIsSettledRightAfterSigningIn)
UPDRAFT_CASE(TstAccountsQuick, notNowIsAnAnswer)
UPDRAFT_CASE(TstAccountsQuick, myAccount)
UPDRAFT_CASE(TstAccountsQuick, aSecondFactorComesAndGoes)
UPDRAFT_CASE(TstAccountsQuick, anAccessKeyIsMadeShownOnceAndEnded)
UPDRAFT_CASE(TstAccountsQuick, aConnectedProgramIsListedAndDisconnected)
UPDRAFT_CASE(TstAccountsQuick, anAdminSeesAllAccessKeysAndSwitchesThemOff)
UPDRAFT_CASE(TstAccountsQuick, itGoesAwayWithTheSession)
