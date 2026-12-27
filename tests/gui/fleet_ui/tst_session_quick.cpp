// Signing in to the console, and how a session ends, against a real in-process server and the stand-in provider: what is
// kept and where, what is not repeated by itself, and that nobody using a console is nobody. No browser, no keychain.
// UPDRAFT_SCREENSHOTS=<dir> saves the views in light and dark mode.
#include "../../accounts/FakeProvider.h"
#include "../support/FleetPeople.h"

#include <QSettings>
#include <thread>

using namespace updraft;
using namespace updraft::fleet_ui;
using accounts::Role;
using base::Json;
using fleet_client::SavedSession;
using test::AccountsServer;
using test::Fetch;
using test::FleetPeople;
using test::QuickLook;

namespace
{

// A store that says it lasts, still only in memory.
struct Lasting final : secret_store::MemoryStore
{
    bool persistent() const override { return true; }

    std::string describe() const override { return "the test store"; }
};

struct World : FleetPeople
{
    Lasting kept;
    QStringList said;
    std::vector<QUrl> opened;
    std::thread browser;

    explicit World(const std::function<void(AccountsServer&)>& setUp = {})
        : FleetPeople(setUp)
    {
        core.session()->setStore(&kept);
        QObject::connect(&core, &ConsoleCore::notice, &core,
                         [this](const QString& text)
                         {
                             said << text;
                         });
    }

    ~World()
    {
        if (browser.joinable())
        {
            browser.join();
        }
    }

    // `follow`: somebody signs in there.
    void useBrowser(bool follow)
    {
        core.session()->setBrowser(
            [this, follow](const QUrl& u)
            {
                opened.push_back(u);

                if (follow && u.path() == u"/authorize")
                {
                    browser = std::thread(
                        [url = u.toEncoded().toStdString()]
                        {
                            browse(url);
                        });
                }

                return true;
            });
    }

    static void browse(const std::string& url) // two steps: the provider's page, then back to the listener
    {
        std::string to;
        io::EventLoop loop;
        io::CurlHttpClient http(loop);
        io::HttpClient::Handlers h;
        h.onResponse = [&](const io::HttpResponse& r)
        {
            to = r.header("Location");
            return true;
        };

        h.onDone = [&](const base::Error*)
        {
            loop.stop();
        };

        io::HttpRequest r;
        r.url = url;
        const auto call = http.send(r, std::move(h));
        loop.run();
        Fetch::run("GET", to, "");
    }

    SignInModel* approving() const { return desk()->signIn(); }

    void ask(const QUrl& server) const
    {
        core.session()->askToSignIn(server);
        UPDRAFT_TRY(QuickLook::item(w(), "password"), 5000);
        test::Wait::wait(60);
    }

    void again(const QString& user) const // in the sheet that is open
    {
        test::Wait::wait(60);
        type("user", user);
        type("password", AccountsServer::kPassword);
        click("yes");
        UPDRAFT_TRY(client.connected() && desk()->account().startsWith(user), 10000);
        UPDRAFT_TRY(!QuickLook::item(w(), "password"), 5000);
    }

    void end(const std::string& user) // as an admin would, or the clock
    {
        s.server().exclusively(
            [&]
            {
                auto& store = s.server().accounts().store();
                store.endSessions(store.byName(user)->id);
            });
    }

    std::size_t rules() { return s.call("GET", "/admin/rules", "shared").body["rules"].size(); }

    static QJsonArray rule()
    {
        return
        {
            QJsonObject
            {
                { "id", "disk" },
                { "title", "Disk" },
                { "fact", "disk.free_gb" },
                { "op", "present" }
            }
        };
    }

    bool told(const QString& part) const
    {
        return std::any_of(said.begin(), said.end(),
                           [&](const QString& t)
                           {
                               return t.contains(part);
                           });
    }

    QString problem() const { return QuickLook::text(w(), "signInProblem"); }
};

} // namespace

class TstSessionQuick : public QObject
{
public:
    void aPasswordAndACode()
    {
        World w;
        const std::string secret = w.s.enrol(w.s.token("oscar"));
        w.s.clock += 30;
        w.ask(QUrl("http://fleet.example.com"));
        w.type("user", "oscar");
        w.type("password", "whatever it may be");
        w.click("yes");
        UPDRAFT_TRY(w.problem().contains("https"), 5000); // refused before anything is sent
        w.click("no");
        UPDRAFT_TRY(!QuickLook::item(w.w(), "password"), 5000);
        w.ask(w.url());
        w.type("user", "oscar");
        w.type("password", "wrong");
        w.click("yes");
        UPDRAFT_TRY_COMPARE(w.problem(), QString("The user name or password is wrong."), 10000);
        w.type("password", AccountsServer::kPassword);
        QTest::keyClick(w.w(), Qt::Key_Return);
        UPDRAFT_TRY(QuickLook::item(w.w(), "code"), 10000);
        test::Wait::wait(60);
        w.type("code", "000000");
        w.click("yes");
        UPDRAFT_TRY(!w.approving()->problem().isEmpty(), 5000);
        REQUIRE(!w.client.connected());
        w.type("code", QString::fromStdString(w.s.code(secret)));
        QTest::keyClick(w.w(), Qt::Key_Return);
        UPDRAFT_TRY(w.client.connected() && w.desk()->account().startsWith("oscar"), 10000);

        // kept for next time, and signing out forgets it
        const std::string token = SavedSession::token(w.kept, w.s.base()).value();
        UPDRAFT_COMPARE(token, w.client.token());

        {
            QtFleetClient client;
            ConsoleCore later(&client);
            later.session()->setStore(&w.kept);
            REQUIRE(later.session()->resume(w.url()));
            UPDRAFT_TRY(later.session()->session().has_value(), 5000);
            UPDRAFT_COMPARE(later.session()->label(), QString::fromUtf8("oscar · operator"));
        }

        w.desk()->signOut();
        UPDRAFT_TRY(QuickLook::item(w.w(), "password"), 5000);
        REQUIRE(!SavedSession::token(w.kept, w.s.base()));
        UPDRAFT_COMPARE(w.s.call("GET", "/admin/session", token).status, 401);
        UPDRAFT_COMPARE(QuickLook::text(w.w(), "user"), QString("oscar"));
        UPDRAFT_COMPARE(QuickLook::text(w.w(), "password"), QString());
    }

    void throughTheCompanyWithAWaitingStateAndCancel()
    {
        std::unique_ptr<test::FakeProvider> idp;
        World w(
            [&](AccountsServer& s)
            {
                idp = std::make_unique<test::FakeProvider>(
                    [&s]
                    {
                        return s.clock.load();
                    });
                accounts::SsoConfig c;
                c.name = "Example Corp";
                c.issuer = idp->issuer();
                c.clientId = "updraft";
                c.allowLoopbackHttp = true;

                c.groupRoles =
                {
                    {
                        "staff",
                        Role::Viewer
                    }
                };

                s.options().accounts.sso = c;
            });
        w.useBrowser(false); // it opens, and nobody comes back
        w.ask(w.url());
        UPDRAFT_TRY_COMPARE(QuickLook::text(w.w(), "company"), QString("Sign in with Example Corp"), 5000);
        w.look("session-1-company");
        w.click("company");
        UPDRAFT_TRY(w.opened.size() == 1, 5000);
        UPDRAFT_COMPARE(w.approving()->step(), int(SignInModel::Browser));
        w.look("session-2-waiting");
        const std::string listener =
            http::Query::parse(w.opened[0].query(QUrl::FullyEncoded).toStdString()).value("redirect_uri");
        UPDRAFT_COMPARE(Fetch::run("GET", listener, "").status, 404);
        w.click("no");
        UPDRAFT_COMPARE(w.approving()->step(), int(SignInModel::Form));
        UPDRAFT_COMPARE(Fetch::run("GET", listener, "").status, 0); // it stopped listening
        w.click("no");
        UPDRAFT_TRY(!QuickLook::item(w.w(), "password"), 5000);

        w.opened.clear();
        w.useBrowser(true);
        w.ask(w.url());
        UPDRAFT_TRY(QuickLook::item(w.w(), "company"), 5000);
        w.click("company");
        UPDRAFT_TRY(w.client.connected(), 10000);
        UPDRAFT_COMPARE(w.core.session()->label(), QString::fromUtf8("pat@example.com · viewer"));
        w.desk()->signOut();
        UPDRAFT_TRY(w.opened.size() == 2, 5000);
        UPDRAFT_COMPARE(w.opened[1].path(), QString("/logout")); // the company's own sign-out page
    }

    // What the window switches off is refused behind it as well.
    void aRoleHoldsWhateverAsks()
    {
        World w;
        UPDRAFT_COMPARE(
            w.s.call("PUT", "/admin/rules", "shared",
                     *Json::parse(R"({"rules":[{"id":"disk","title":"Disk","fact":"disk.free_gb","op":"present"}]})"))
                .status,
            200);
        w.enter("vera");
        w.said.clear();
        w.core.openPush(fleet::CommandAction::Install, "acme-app");
        REQUIRE(w.told("Needs the operator role. You are signed in as viewer."));
        REQUIRE(!QuickLook::item(w.w(), "steps"));
        int asked = 0;
        w.core.setAskToApprove(
            [&](const ApprovalQuestion&, ApprovalQuestion::Answer)
            {
                ++asked;
            });
        w.core.requestControl(ConsoleCore::jobCommand(fleet::JobControl::Op::Stop, "cmd-1", { "0123456789abcdef" }, 0),
                              "Stop it.");
        w.core.openTerminal("0123456789abcdef", "Lobby");
        w.core.openDesktop("0123456789abcdef", "Lobby");
        UPDRAFT_COMPARE(asked, 0);
        UPDRAFT_COMPARE(w.said.size(), 4);
        w.core.saveRules({}); // and the server refuses it regardless
        UPDRAFT_TRY(w.told("needs the operator role"), 5000);
        UPDRAFT_COMPARE(w.rules(), std::size_t(1));
    }

    void whatASessionRefusedIsOfferedNotRepeated()
    {
        World w;
        w.enter("oscar");
        w.end("oscar");
        w.core.saveRules(World::rule()); // someone was in the middle of this
        UPDRAFT_TRY(QuickLook::item(w.w(), "password"), 5000);
        w.again("oscar");
        UPDRAFT_TRY(QuickLook::item(w.w(), "sureSheet") || QuickLook::item(w.w(), "yes"), 5000);
        UPDRAFT_COMPARE(w.desk()->sure()->words(),
                        QString("Your change to the rules was not sent, because your session had ended. Send it now?"));
        w.look("session-3-not-done");
        UPDRAFT_COMPARE(w.rules(), std::size_t(0)); // not by itself
        w.click("no");
        UPDRAFT_TRY(!QuickLook::item(w.w(), "yes"), 5000);
        UPDRAFT_COMPARE(w.rules(), std::size_t(0));

        w.end("oscar");
        w.core.saveRules(World::rule());
        UPDRAFT_TRY(QuickLook::item(w.w(), "password"), 5000);
        w.again("alice"); // somebody else: it was not theirs
        test::Wait::wait(300);
        REQUIRE(!QuickLook::item(w.w(), "yes"));
        UPDRAFT_COMPARE(w.rules(), std::size_t(0));

        w.end("alice");
        w.core.saveRules(World::rule());
        UPDRAFT_TRY(QuickLook::item(w.w(), "password"), 5000);
        w.again("alice");
        w.click("yes");
        UPDRAFT_TRY_COMPARE(w.rules(), std::size_t(1), 5000);
    }

    // It does not jump in front of something half filled in: the banner says so.
    void anEndedSessionWaitsForAnOpenSheet()
    {
        World w;
        w.enter("oscar");
        w.desk()->send();
        UPDRAFT_TRY(QuickLook::item(w.w(), "steps"), 5000);
        w.end("oscar");
        w.client.refresh();
        UPDRAFT_TRY_MESSAGE(w.desk()->messageAction() == "Sign in", qPrintable(w.desk()->message()), 5000);
        emit w.core.notice("Sign in first.", ui_style::Tone::Danger); // what was still on its way
        UPDRAFT_COMPARE(w.desk()->messageAction(), QString("Sign in"));
        test::Wait::wait(300);
        REQUIRE((QuickLook::item(w.w(), "steps") && !QuickLook::item(w.w(), "password")));
        w.click("no");
        UPDRAFT_TRY(!QuickLook::item(w.w(), "steps"), 5000);
        w.click("bannerAction");
        UPDRAFT_TRY(QuickLook::item(w.w(), "password"), 5000);
        w.again("oscar");
        UPDRAFT_COMPARE(w.desk()->message(), QString());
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
            World w(
                [](AccountsServer& s)
                {
                    s.options().live.offers.clear();
                }); // the timers do all the asking (tst_fleet_live has the other way)
            w.report(
                R"({"type":"install_log","machine":"0123456789abcdef","log":"log-1","product":"acme-app","version":"2.0.0","kind":"install","state":"running"},
                {"type":"telemetry","machine":"0123456789abcdef","platform":"macos-arm64","agent":"1.2.0","facts":{"disk.free_gb":40}})");
            w.ask(w.url());
            w.approving()->withPassword(w.url().toString(), "alice",
                                        AccountsServer::kPassword); // no key pressed: that would count for a minute
            UPDRAFT_TRY_COMPARE(w.desk()->machines()->total(), 1, 10000);
            w.desk()->setPlace(place);
            w.desk()->setMachinesView(view);

            if (place == D::Machines)
            {
                w.desk()->machines()->open("0123456789abcdef");
            }

            test::Wait::wait(300); // what opening the page asks for
            w.client.startPolling(100);
            w.s.clock += 11 * 3600;
            test::Wait::wait(3300); // the pages' own timers run every three seconds
            REQUIRE_MESSAGE(!w.core.session()->ended(), int(place) << " " << view);
            w.s.clock += 2 * 3600; // had one of them counted, this would be the second hour
            UPDRAFT_TRY_MESSAGE(w.core.session()->ended(), int(place) << " " << view, 5000);
        }
    }

    void someoneWhoUsesItStays()
    {
        World w;
        w.enter("oscar");

        for (int i = 0; i < 4; ++i)
        {
            w.s.clock += 6 * 3600;
            QTest::keyClick(w.w(), Qt::Key_Down);
            w.client.refresh();
            test::Wait::wait(250);
        }

        REQUIRE(!w.core.session()->ended());
    }

    // Without a keyring the old shared token stays in the settings file, for its own server and nobody else.
    void aTokenLeftInTheSettingsStaysWithItsServer()
    {
        QTemporaryDir dir;
        QSettings s(dir.filePath("console.ini"), QSettings::IniFormat);
        const auto fill = [&]
        {
            s.setValue("server", "https://a.example.com");
            s.setValue("token", "made-up");
        };

        fill();
        UPDRAFT_COMPARE(SessionController::leftInSettings(s, QUrl("https://a.example.com:443/")), QString("made-up"));
        UPDRAFT_COMPARE(SessionController::leftInSettings(s, QUrl("https://b.example.com")), QString());
        UPDRAFT_COMPARE(SessionController::leftInSettings(s, QUrl("http://a.example.com")), QString());
        SessionController::rememberServer(s, QUrl("https://a.example.com"), "made-up"); // still the one in use
        REQUIRE(s.contains("token"));
        SessionController::rememberServer(s, QUrl("https://a.example.com"), "a session"); // a person signed in instead
        REQUIRE(!s.contains("token"));
        fill();
        SessionController::rememberServer(s, QUrl("https://b.example.com"), "made-up");
        REQUIRE(!s.contains("token"));
        UPDRAFT_COMPARE(s.value("server").toString(), QString("https://b.example.com"));
    }

    void noTokenIsEverInTheSettingsFile()
    {
        QTemporaryDir dir;
        const QString file = dir.filePath("console.ini");
        const auto text = [&](QSettings& s)
        {
            s.sync();
            QFile f(file);
            REQUIRE(f.open(QIODevice::ReadOnly));
            return f.readAll();
        };

        Lasting keyring;
        secret_store::MemoryStore none;
        QSettings s(file, QSettings::IniFormat);
        s.setValue("server", "https://fleet.example.com");
        s.setValue("token", "made-up-shared-token");
        SessionController::moveOutOfSettings(s, none); // nowhere lasting to put it: left alone
        REQUIRE(text(s).contains("made-up-shared-token"));
        SessionController::moveOutOfSettings(s, keyring);
        REQUIRE(!text(s).contains("made-up-shared-token"));
        UPDRAFT_COMPARE(SavedSession::token(keyring, "https://fleet.example.com").value(),
                        std::string("made-up-shared-token"));

        World w;
        const auto keep = [&]
        {
            w.made->saveView(s);
            return text(s);
        };

        QObject::connect(&w.core, &ConsoleCore::serverChosen, &w.core,
                         [&](const QUrl& u)
                         {
                             SessionController::rememberServer(s, u, w.client.token());
                         });
        w.enter("vera");
        REQUIRE(!keep().contains(QByteArray::fromStdString(w.client.token())));
        REQUIRE(text(s).contains("127.0.0.1"));
        // the shared token, in the same sheet; a wrong one is said there
        const auto withToken = [&](const QString& token)
        {
            w.ask(w.url());
            w.click("link");
            UPDRAFT_COMPARE(w.approving()->step(), int(SignInModel::Token));
            w.type("token", token);
            w.click("yes");
        };

        withToken("wrong");
        UPDRAFT_TRY_COMPARE(w.problem(), QString("The server refused the admin token."), 5000);
        w.look("session-4-token");
        UPDRAFT_COMPARE(w.core.session()->label(), QString::fromUtf8("vera · viewer")); // nothing changed yet
        w.approving()->back();
        w.click("no");
        UPDRAFT_TRY(!QuickLook::item(w.w(), "token") && !QuickLook::item(w.w(), "password"), 5000);
        withToken("shared");
        UPDRAFT_TRY(w.core.session()->session() && w.core.session()->session()->shared, 5000);
        UPDRAFT_COMPARE(w.core.session()->label(), QString("Shared admin token"));
        REQUIRE(!QuickLook::item(w.w(), "place8")); // Accounts are for a person
        REQUIRE(!keep().contains("shared"));
        UPDRAFT_TRY(!QuickLook::item(w.w(), "token"), 5000);
        withToken({}); // the one last used with this server
        UPDRAFT_TRY(!QuickLook::item(w.w(), "token"), 5000);
        REQUIRE(w.core.session()->session()->shared);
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
UPDRAFT_CASE(TstSessionQuick, aPasswordAndACode)
UPDRAFT_CASE(TstSessionQuick, throughTheCompanyWithAWaitingStateAndCancel)
UPDRAFT_CASE(TstSessionQuick, aRoleHoldsWhateverAsks)
UPDRAFT_CASE(TstSessionQuick, whatASessionRefusedIsOfferedNotRepeated)
UPDRAFT_CASE(TstSessionQuick, anEndedSessionWaitsForAnOpenSheet)
UPDRAFT_CASE(TstSessionQuick, anUnattendedConsoleSignsOut)
UPDRAFT_CASE(TstSessionQuick, someoneWhoUsesItStays)
UPDRAFT_CASE(TstSessionQuick, aTokenLeftInTheSettingsStaysWithItsServer)
UPDRAFT_CASE(TstSessionQuick, noTokenIsEverInTheSettingsFile)
