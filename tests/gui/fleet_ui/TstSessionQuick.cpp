// Signing in to the console, and how a session ends, against a real in-process server and the stand-in provider: what
// is kept and where, what is not repeated by itself, and that nobody using a console is nobody. No browser, no
// keychain. UPDRAFT_SCREENSHOTS=<dir> saves the views in light and dark mode.
#include "../../accounts/FakeProvider.h"
#include "SessionQuickLasting.h"
#include "SessionQuickWorld.h"
#include "updraft/fleet_client/SavedSession.h"
#include "updraft/ui_style/Working.h"

#include <QSettings>

using namespace updraft;
using namespace updraft::fleet_ui;
using accounts::Role;
using base::Json;
using fleet_client::SavedSession;
using test::AccountsServer;
using test::Fetch;
using test::QuickLook;

class TstSessionQuick : public QObject
{
public:
    void aPasswordAndACode()
    {
        SessionQuickWorld world;
        const std::string secret = world.s.enrol(world.s.token("oscar"));
        world.s.clock += 30;

        world.ask(QUrl("http://fleet.example.com"));
        world.type("user", "oscar");
        world.type("password", "whatever it may be");
        world.click("yes");
        UPDRAFT_TRY(world.problem().contains("https"), 5000); // refused before anything is sent
        world.click("no");
        UPDRAFT_TRY(!QuickLook::item(world.w(), "password"), 5000);
        world.ask(world.url());
        world.type("user", "oscar");
        world.type("password", "wrong");
        world.click("yes");
        UPDRAFT_TRY_COMPARE(world.problem(), QString("The user name or password is wrong."), 10000);
        world.type("password", AccountsServer::kPassword);
        QTest::keyClick(world.w(), Qt::Key_Return);
        UPDRAFT_TRY(QuickLook::item(world.w(), "code"), 10000);
        test::Wait::wait(60);
        world.type("code", "000000");
        world.click("yes");
        UPDRAFT_TRY(!world.approving()->problem().isEmpty(), 5000);
        REQUIRE(!world.client.connected());
        world.type("code", QString::fromStdString(world.s.code(secret)));
        QTest::keyClick(world.w(), Qt::Key_Return);
        UPDRAFT_TRY(world.client.connected() && world.desk()->account().startsWith("oscar"), 10000);

        // kept for next time, and signing out forgets it
        const std::string token = SavedSession::token(world.kept, world.s.base()).value();

        UPDRAFT_COMPARE(token, world.client.token());

        {
            QtFleetClient client;
            ConsoleCore later(&client);

            later.session()->setStore(&world.kept);
            REQUIRE(later.session()->resume(world.url()));
            UPDRAFT_TRY(later.session()->session().has_value(), 5000);
            UPDRAFT_COMPARE(later.session()->label(), QString::fromUtf8("oscar · operator"));
        }

        world.desk()->signOut();
        UPDRAFT_TRY(QuickLook::item(world.w(), "password"), 5000);
        REQUIRE(!SavedSession::token(world.kept, world.s.base()));
        UPDRAFT_COMPARE(world.s.call("GET", "/admin/session", token).status, 401);
        UPDRAFT_COMPARE(QuickLook::text(world.w(), "user"), QString("oscar"));
        UPDRAFT_COMPARE(QuickLook::text(world.w(), "password"), QString());
    }

    void throughTheCompanyWithAWaitingStateAndCancel()
    {
        std::unique_ptr<test::FakeProvider> idp;

        const auto setUp = [&](AccountsServer& s)
        {
            const auto clockNow = [&s]
            {
                return s.clock.load();
            };

            idp = std::make_unique<test::FakeProvider>(clockNow);

            accounts::SsoConfig config;
            config.name = "Example Corp";
            config.issuer = idp->issuer();
            config.clientId = "updraft";
            config.allowLoopbackHttp = true;

            config.groupRoles =
            {
                {
                    "staff",
                    Role::Viewer
                }
            };

            s.options().accounts.sso = config;
        };

        SessionQuickWorld world(setUp);

        world.useBrowser(false); // it opens, and nobody comes back
        world.ask(world.url());
        UPDRAFT_TRY_COMPARE(QuickLook::text(world.w(), "company"), QString("Sign in with Example Corp"), 5000);
        world.look("session-1-company");
        world.click("company");
        UPDRAFT_TRY(world.opened.size() == 1, 5000);
        UPDRAFT_COMPARE(world.approving()->step(), int(SignInModel::Browser));
        world.look("session-2-waiting");

        const std::string listener =
            http::Query::parse(world.opened[0].query(QUrl::FullyEncoded).toStdString()).value("redirect_uri");

        UPDRAFT_COMPARE(Fetch::run("GET", listener, "").status, 404);
        world.click("no");
        UPDRAFT_COMPARE(world.approving()->step(), int(SignInModel::Form));
        UPDRAFT_COMPARE(Fetch::run("GET", listener, "").status, 0); // it stopped listening
        world.click("no");
        UPDRAFT_TRY(!QuickLook::item(world.w(), "password"), 5000);

        world.opened.clear();
        world.useBrowser(true);
        world.ask(world.url());
        UPDRAFT_TRY(QuickLook::item(world.w(), "company"), 5000);
        world.click("company");
        UPDRAFT_TRY(world.client.connected(), 10000);
        UPDRAFT_COMPARE(world.core.session()->label(), QString::fromUtf8("pat@example.com · viewer"));
        world.desk()->signOut();
        UPDRAFT_TRY(world.opened.size() == 2, 5000);
        UPDRAFT_COMPARE(world.opened[1].path(), QString("/logout")); // the company's own sign-out page
    }

    // What the window switches off is refused behind it as well.
    void aRoleHoldsWhateverAsks()
    {
        SessionQuickWorld world;

        UPDRAFT_COMPARE(
            world.s
                .call("PUT", "/admin/rules", "shared",
                      *Json::parse(R"({"rules":[{"id":"disk","title":"Disk","fact":"disk.free_gb","op":"present"}]})"))
                .status,
            200);
        world.enter("vera");
        world.said.clear();
        world.core.openPush(fleet::CommandAction::Install, "acme-app");
        REQUIRE(world.told("Needs the operator role. You are signed in as viewer."));
        REQUIRE(!QuickLook::item(world.w(), "steps"));

        int asked = 0;

        const auto ask = [&](const ApprovalQuestion&, ApprovalQuestion::Answer)
        {
            ++asked;
        };

        world.core.setAskToApprove(ask);
        world.core.requestControl(
            ConsoleCore::jobCommand(fleet::JobControl::Op::Stop, "cmd-1", { "0123456789abcdef" }, 0), "Stop it.");
        world.core.openTerminal("0123456789abcdef", "Lobby");
        world.core.openDesktop("0123456789abcdef", "Lobby");
        UPDRAFT_COMPARE(asked, 0);
        UPDRAFT_COMPARE(world.said.size(), 4);
        world.core.saveRules({}); // and the server refuses it regardless
        UPDRAFT_TRY(world.told("needs the operator role"), 5000);
        UPDRAFT_COMPARE(world.rules(), std::size_t(1));
    }

    void whatASessionRefusedIsOfferedNotRepeated()
    {
        SessionQuickWorld world;

        world.enter("oscar");
        world.end("oscar");
        world.core.saveRules(SessionQuickWorld::rule()); // someone was in the middle of this
        UPDRAFT_TRY(QuickLook::item(world.w(), "password"), 5000);
        world.again("oscar");
        UPDRAFT_TRY(QuickLook::item(world.w(), "sureSheet") || QuickLook::item(world.w(), "yes"), 5000);
        UPDRAFT_COMPARE(world.desk()->sure()->words(),
                        QString("Your change to the rules was not sent, because your session had ended. Send it now?"));
        world.look("session-3-not-done");
        UPDRAFT_COMPARE(world.rules(), std::size_t(0)); // not by itself
        world.click("no");
        UPDRAFT_TRY(!QuickLook::item(world.w(), "yes"), 5000);
        UPDRAFT_COMPARE(world.rules(), std::size_t(0));

        world.end("oscar");
        world.core.saveRules(SessionQuickWorld::rule());
        UPDRAFT_TRY(QuickLook::item(world.w(), "password"), 5000);
        world.again("alice"); // somebody else: it was not theirs
        test::Wait::wait(300);
        REQUIRE(!QuickLook::item(world.w(), "yes"));
        UPDRAFT_COMPARE(world.rules(), std::size_t(0));

        world.end("alice");
        world.core.saveRules(SessionQuickWorld::rule());
        UPDRAFT_TRY(QuickLook::item(world.w(), "password"), 5000);
        world.again("alice");
        world.click("yes");
        UPDRAFT_TRY_COMPARE(world.rules(), std::size_t(1), 5000);
    }

    // It does not jump in front of something half filled in: the banner says so.
    void anEndedSessionWaitsForAnOpenSheet()
    {
        SessionQuickWorld world;

        world.enter("oscar");
        world.desk()->send();
        UPDRAFT_TRY(QuickLook::item(world.w(), "steps"), 5000);
        world.end("oscar");
        world.client.refresh();
        UPDRAFT_TRY_MESSAGE(world.desk()->messageAction() == "Sign in", qPrintable(world.desk()->message()), 5000);
        emit world.core.notice("Sign in first.", ui_style::Tone::Danger); // what was still on its way
        UPDRAFT_COMPARE(world.desk()->messageAction(), QString("Sign in"));
        test::Wait::wait(300);
        REQUIRE((QuickLook::item(world.w(), "steps") && !QuickLook::item(world.w(), "password")));
        world.click("no");
        UPDRAFT_TRY(!QuickLook::item(world.w(), "steps"), 5000);
        world.click("bannerAction");
        UPDRAFT_TRY(QuickLook::item(world.w(), "password"), 5000);
        world.again("oscar");
        UPDRAFT_COMPARE(world.desk()->message(), QString());
    }

    // A console left open is nobody using it: its timers must not keep the session alive, on any page.
    void anUnattendedConsoleSignsOut()
    {
        using D = ConsoleDesk;

        for (const auto& [place, view] :
        {
            std::pair(D::Overview, 0),
            { D::Machines, 0 },
            { D::Machines, int(D::JoiningMachines) },
            { D::Machines, int(D::SettingsOfMachines) },
            { D::Software, 0 },
            { D::Rollouts, 0 },
            { D::Scripts, 0 },
            { D::Activity, 0 },
            { D::Accounts, 0 }
        })
        {
            const auto setUp = [](AccountsServer& s)
            {
                s.options().live.offers.clear();
            };

            SessionQuickWorld world(setUp); // the timers do all the asking (tst_fleet_live has the other way)

            world.report(
                R"({"type":"install_log","machine":"0123456789abcdef","log":"log-1","product":"acme-app","version":"2.0.0","kind":"install","state":"running"},
                {"type":"telemetry","machine":"0123456789abcdef","platform":"macos-arm64","agent":"1.2.0","facts":{"disk.free_gb":40}})");
            world.ask(world.url());
            world.approving()->withPassword(world.url().toString(), "alice",
                                            AccountsServer::kPassword); // no key pressed: that would count for a minute
            UPDRAFT_TRY_COMPARE(world.desk()->machines()->total(), 1, 10000);
            world.desk()->setPlace(place);
            world.desk()->setMachinesView(view);

            if (place == D::Machines)
            {
                world.desk()->machines()->open("0123456789abcdef");
            }

            test::Wait::wait(300); // what opening the page asks for
            world.client.startPolling(100);
            world.s.clock += 11 * 3600;
            test::Wait::wait(3300); // the pages' own timers run every three seconds
            REQUIRE_MESSAGE(!world.core.session()->ended(), int(place) << " " << view);
            world.s.clock += 2 * 3600; // had one of them counted, this would be the second hour
            UPDRAFT_TRY_MESSAGE(world.core.session()->ended(), int(place) << " " << view, 5000);
        }
    }

    void someoneWhoUsesItStays()
    {
        SessionQuickWorld world;

        world.enter("oscar");

        for (int i = 0; i < 4; ++i)
        {
            world.s.clock += 6 * 3600;
            QTest::keyClick(world.w(), Qt::Key_Down);
            world.client.refresh();
            test::Wait::wait(250);
        }

        REQUIRE(!world.core.session()->ended());
    }

    // Whatever somebody asked the server for shows until its answer came; what a timer asks for does not.
    void aRequestShowsWhileItRuns()
    {
        SessionQuickWorld world;
        const auto* working = ui_style::Working::instance();

        const auto line = [&world]
        {
            const QQuickItem* item = QuickLook::item(world.w(), "working");

            return item && item->property("shown").toBool();
        };

        world.enter("alice");
        UPDRAFT_TRY(!working->on() && !line(), 10000);
        world.click("refresh");
        REQUIRE(line());
        QuickLook::snapBoth(world.w(), "session-6-working");
        UPDRAFT_TRY(!working->on() && !line(), 10000);

        {
            const ui_style::Working::Quiet quiet;

            world.client.request("GET", QStringLiteral("/admin/session"), {}, {});
            REQUIRE(!working->on());
        }

        world.client.request("GET", QStringLiteral("/admin/session"), {}, {});
        REQUIRE(working->on());
        UPDRAFT_TRY(!working->on(), 10000);
    }

    // Without a keyring the old shared token stays in the settings file, for its own server and nobody else.
    void aTokenLeftInTheSettingsStaysWithItsServer()
    {
        QTemporaryDir dir;
        QSettings settings(dir.filePath("console.ini"), QSettings::IniFormat);

        const auto fill = [&]
        {
            settings.setValue("server", "https://a.example.com");
            settings.setValue("token", "made-up");
        };

        fill();
        UPDRAFT_COMPARE(SessionController::leftInSettings(settings, QUrl("https://a.example.com:443/")),
                        QString("made-up"));
        UPDRAFT_COMPARE(SessionController::leftInSettings(settings, QUrl("https://b.example.com")), QString());
        UPDRAFT_COMPARE(SessionController::leftInSettings(settings, QUrl("http://a.example.com")), QString());
        SessionController::rememberServer(settings, QUrl("https://a.example.com"), "made-up"); // still the one in use
        REQUIRE(settings.contains("token"));
        SessionController::rememberServer(settings, QUrl("https://a.example.com"),
                                          "a session"); // a person signed in instead
        REQUIRE(!settings.contains("token"));
        fill();
        SessionController::rememberServer(settings, QUrl("https://b.example.com"), "made-up");
        REQUIRE(!settings.contains("token"));
        UPDRAFT_COMPARE(settings.value("server").toString(), QString("https://b.example.com"));
    }

    void noTokenIsEverInTheSettingsFile()
    {
        QTemporaryDir dir;
        const QString file = dir.filePath("console.ini");

        const auto text = [&](QSettings& s)
        {
            s.sync();

            QFile otherFile(file);

            REQUIRE(otherFile.open(QIODevice::ReadOnly));
            return otherFile.readAll();
        };

        SessionQuickLasting keyring;
        secret_store::MemoryStore none;
        QSettings settings(file, QSettings::IniFormat);

        settings.setValue("server", "https://fleet.example.com");
        settings.setValue("token", "made-up-shared-token");
        SessionController::moveOutOfSettings(settings, none); // nowhere lasting to put it: left alone
        REQUIRE(text(settings).contains("made-up-shared-token"));
        SessionController::moveOutOfSettings(settings, keyring);
        REQUIRE(!text(settings).contains("made-up-shared-token"));
        UPDRAFT_COMPARE(SavedSession::token(keyring, "https://fleet.example.com").value(),
                        std::string("made-up-shared-token"));

        SessionQuickWorld world;

        const auto keep = [&]
        {
            world.made->saveView(settings);
            return text(settings);
        };

        const auto onServerChosen = [&](const QUrl& u)
        {
            SessionController::rememberServer(settings, u, world.client.token());
        };

        QObject::connect(&world.core, &ConsoleCore::serverChosen, &world.core, onServerChosen);
        world.enter("vera");
        REQUIRE(!keep().contains(QByteArray::fromStdString(world.client.token())));
        REQUIRE(text(settings).contains("127.0.0.1"));

        // the shared token, in the same sheet; a wrong one is said there
        const auto withToken = [&](const QString& token)
        {
            world.ask(world.url());
            world.click("link");
            UPDRAFT_COMPARE(world.approving()->step(), int(SignInModel::Token));
            world.type("token", token);
            world.click("yes");
        };

        withToken("wrong");
        UPDRAFT_TRY_COMPARE(world.problem(), QString("The server refused the admin token."), 5000);
        world.look("session-4-token");
        UPDRAFT_COMPARE(world.core.session()->label(), QString::fromUtf8("vera · viewer")); // nothing changed yet
        world.approving()->back();
        world.click("no");
        UPDRAFT_TRY(!QuickLook::item(world.w(), "token") && !QuickLook::item(world.w(), "password"), 5000);
        withToken("shared");
        UPDRAFT_TRY(world.core.session()->session() && world.core.session()->session()->shared, 5000);
        UPDRAFT_COMPARE(world.core.session()->label(), QString("Shared admin token"));
        REQUIRE(!QuickLook::item(world.w(), "place8")); // Accounts are for a person
        REQUIRE(!keep().contains("shared"));
        UPDRAFT_TRY(!QuickLook::item(world.w(), "token"), 5000);
        withToken({}); // the one last used with this server
        UPDRAFT_TRY(!QuickLook::item(world.w(), "token"), 5000);
        REQUIRE(world.core.session()->session()->shared);
    }

    // With a fleet server on this computer nobody is asked for its address, nor offered to set one up.
    void aServerOnThisComputerIsUsed()
    {
        SessionQuickWorld world;
        const QString here = world.url().toString();

        const auto find = [&here]
        {
            return QStringList{ here };
        };

        const auto shows = [&world](const char* name)
        {
            return QuickLook::item(world.w(), name) != nullptr;
        };

        world.ask(QUrl("https://fleet.example.com"));
        REQUIRE(shows("server"));
        REQUIRE(shows("newFleet"));
        world.click("no");
        UPDRAFT_TRY(!shows("password"), 5000);

        SignInModel::setFind(find);
        world.ask({});
        UPDRAFT_COMPARE(world.approving()->server(), here);
        REQUIRE(!shows("server"));
        REQUIRE(!shows("newFleet"));
        world.look("session-5-here");
        world.click("another");
        UPDRAFT_TRY(shows("server"), 5000);
        REQUIRE(!shows("newFleet"));
        world.click("no");
        UPDRAFT_TRY(!shows("password"), 5000);

        world.ask(QUrl("https://fleet.example.com")); // chosen before: it stays
        REQUIRE(shows("server"));
        REQUIRE(world.approving()->servers().contains(here));
        world.click("no");
        UPDRAFT_TRY(!shows("password"), 5000);

        world.ask(QUrl("http://127.0.0.1:1")); // nothing there any more: the one that runs takes its place
        UPDRAFT_TRY(!shows("server"), 10000);
        UPDRAFT_COMPARE(world.approving()->server(), here);
        world.again("oscar");
        UPDRAFT_TRY(world.client.connected(), 10000);
        SignInModel::setFind({});
    }

    void aNoteOfAServerThatDoesNotAnswerIsDropped()
    {
        SessionQuickWorld world;

        const auto find = []
        {
            return QStringList{ "http://127.0.0.1:1" };
        };

        SignInModel::setFind(find);
        world.ask({});
        UPDRAFT_TRY(QuickLook::item(world.w(), "server") && QuickLook::item(world.w(), "newFleet"), 10000);
        SignInModel::setFind({});
    }

    void aNameIsEnoughForAServer()
    {
        const auto read = [](const char* typed)
        {
            return SignInModel::address(QString::fromLatin1(typed)).toString();
        };

        UPDRAFT_COMPARE(read(" fleet.example.com "), QString("https://fleet.example.com"));
        UPDRAFT_COMPARE(read("fleet.example.com:8444"), QString("https://fleet.example.com:8444"));
        UPDRAFT_COMPARE(read("localhost:8443"), QString("http://localhost:8443"));
        UPDRAFT_COMPARE(read("127.0.0.1:8443"), QString("http://127.0.0.1:8443"));
        UPDRAFT_COMPARE(read("http://fleet.example.com"), QString("http://fleet.example.com")); // as typed, and refused
    }
};

UPDRAFT_CASE(TstSessionQuick, aNameIsEnoughForAServer)
UPDRAFT_CASE(TstSessionQuick, aServerOnThisComputerIsUsed)
UPDRAFT_CASE(TstSessionQuick, aNoteOfAServerThatDoesNotAnswerIsDropped)
UPDRAFT_CASE(TstSessionQuick, aPasswordAndACode)
UPDRAFT_CASE(TstSessionQuick, throughTheCompanyWithAWaitingStateAndCancel)
UPDRAFT_CASE(TstSessionQuick, aRoleHoldsWhateverAsks)
UPDRAFT_CASE(TstSessionQuick, whatASessionRefusedIsOfferedNotRepeated)
UPDRAFT_CASE(TstSessionQuick, anEndedSessionWaitsForAnOpenSheet)
UPDRAFT_CASE(TstSessionQuick, anUnattendedConsoleSignsOut)
UPDRAFT_CASE(TstSessionQuick, someoneWhoUsesItStays)
UPDRAFT_CASE(TstSessionQuick, aRequestShowsWhileItRuns)
UPDRAFT_CASE(TstSessionQuick, aTokenLeftInTheSettingsStaysWithItsServer)
UPDRAFT_CASE(TstSessionQuick, noTokenIsEverInTheSettingsFile)
