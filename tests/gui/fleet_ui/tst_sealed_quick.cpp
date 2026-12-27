// An encrypted script and its output in the Qt Quick console, as others see it: a colleague without the key, with a wrong
// one and with the right one, and a computer that has the key saved. A real fleet server and a real agent.
// UPDRAFT_SCREENSHOTS=<dir> saves the views in light and dark mode.
#include "../support/GuiTestNetwork.h"
#include "../../agent/AgentFixture.h"
#include "MarkedCommand.h"
#include "ScriptWorld.h"

using namespace updraft;
using namespace updraft::fleet_ui;
using test::QuickLook;
using test::ScriptWorld;

namespace
{

const QString kSecret = "the-secret-word";

struct Lasting final : secret_store::MemoryStore
{
    bool persistent() const override { return true; }
};

// The keys saved on the computer a console runs on.
void saved(const std::vector<std::string>& keys)
{
    keys::KeyRing::use(std::make_unique<keys::KeyRing>(std::make_shared<Lasting>(), std::string()));

    std::string why;
    for (const std::string& key : keys)
    {
        REQUIRE_MESSAGE(keys::KeyRing::shared().add(key, &why), why);
    }
}

// A script that ran encrypted on a real agent, signed by a console that is gone.
struct Ran
{
    static FleetServer::Options options()
    {
        FleetServer::Options o = ScriptWorld::options();
        o.http.maxRequest = 4 * 1024 * 1024;
        o.keepBodies = true;
        return o;
    }

    ScriptWorld w
    {
        options(),
        false
    };
    Fixture f;
    std::unique_ptr<TestEngine> agent;
    QTimer asks;
    QString command, me;

    Ran()
    {
        std::string why;
        f.publisher = w.me.who;
        f.fleet = w.me.fleet;
        REQUIRE(f.init());
        f.publish("1.0.0", f.makePackage("1.0.0", { { "app.txt", "one" } }, &why));
        f.setPolicy(1, "1.0.0");
        const bool windows = base::Platform::osName(base::Platform::currentOs()) == "windows";
        AgentConfig cfg = f.config();
        cfg.report.url = w.base().toStdString() + "/v1/report";
        cfg.report.telemetry = true;
        cfg.report.commands = true;
        cfg.scripts.enabled = true;
        test::TestMachines::letIn(w.server, cfg.stateDir);
        cfg.scripts.interpreters = { windows ? "cmd" : "sh" };
        agent = std::make_unique<TestEngine>(cfg);
        REQUIRE_MESSAGE(agent->start(&why), why);
        REQUIRE(runUntilIdle(*agent));
        QObject::connect(&asks, &QTimer::timeout, &asks,
                         [this]
                         {
                             agent->checkNow();
                         });
        asks.start(250);
        UPDRAFT_TRY((w.client.refresh(),
                     [&]
                     {
                         for (const QJsonValue& m : w.client.machines())
                         {
                             if (m["id"].toString() != ScriptWorld::kMac && m["id"].toString() != ScriptWorld::kPc)
                             {
                                 me = m["id"].toString();
                             }
                         }

                         return !me.isEmpty();
                     }()),
                    20000);
        test::Vouching::by(w.me.fleet, w.me.who, w.server, me.toStdString());
        w.core.privateScripts()->refresh();
        UPDRAFT_TRY(w.core.privateScripts()->offer({ false, {}, { me.toStdString() } }, false).problem.isEmpty(),
                    20000);
        REQUIRE(base::Fs::writeFileAtomic(w.path("signing.key"), base::Crypto::toBase64(f.keys.secretKey)));
        REQUIRE(base::Fs::writeFileAtomic(w.path("other.key"), base::Crypto::toBase64(w.stranger.secretKey)));
        REQUIRE(base::Fs::writeFileAtomic(w.path("no.key"), std::string("not a key\n")));
        const fleet::Command c =
            w.script(cfg.scripts.interpreters.front(), "echo " + kSecret.toStdString() + "\n", me.toStdString());
        bool sent = false;
        w.core.sendCommand(c, keys::KeyRef::file(w.path("signing.key")),
                           [&sent](bool ok, const QString& why)
                           {
                               REQUIRE_MESSAGE(ok, qPrintable(why));
                               sent = true;
                           },
                           { true, {} });
        UPDRAFT_TRY(sent, 10000);
        command = QString::fromStdString(c.id);
        w.desk()->setPlace(ConsoleDesk::Scripts);
        ScriptsDesk* d = w.desk()->scripts();
        UPDRAFT_TRY(d->feed()->over() && d->feed()->text().contains(kSecret), 60000);
        REQUIRE(!FleetServerTest::bodies(w.server).contains(kSecret.toUtf8())); // the server never saw it
    }
};

// Another console on the same server, with the Scripts page open on that run and its results in their window.
struct Colleague
{
    QtFleetClient client;
    ConsoleCore core{ &client };
    std::unique_ptr<FleetWindow> made = std::make_unique<FleetWindow>(&core);
    QStringList said;

    explicit Colleague(const Ran& r)
    {
        core.scriptDesk()->setDraftsDir(r.w.dir.filePath("colleague"));
        QObject::connect(&core, &ConsoleCore::notice, &core,
                         [this](const QString& text)
                         {
                             if (!text.isEmpty())
                             {
                                 said << text;
                             }
                         });
        REQUIRE(client.setServer(QUrl(r.w.base()), "admin").isEmpty());
        made->show();
        client.refresh();
        made->desk()->setPlace(ConsoleDesk::Scripts);
        UPDRAFT_TRY(page()->feed()->command() == r.command, 20000);
        core.resultsDesk()->open({ r.command });
        UPDRAFT_TRY(made->results()->count() == 1, 5000);
    }

    ScriptsDesk* page() const { return made->desk()->scripts(); }

    ResultsBoard* board() const { return made->results()->board(); }

    QQuickWindow* results() const { return made->results()->window(); }

    bool settled() const
    {
        return page()->feed()->over() && page()->locked() && board()->report().rows.size() == 1 && board()->locked() &&
               !board()->working();
    }

    bool open() const
    {
        return page()->script().contains(kSecret) && page()->feed()->text().contains(kSecret) && !board()->working() &&
               board()->text().contains(kSecret);
    }

    // Nothing of it on any page, and each offers to open it.
    void closed() const
    {
        UPDRAFT_TRY(settled(), 20000);
        REQUIRE(page()->script().isEmpty());
        UPDRAFT_COMPARE(page()->source(), QString());
        UPDRAFT_COMPARE(page()->feed()->text(), QString());
        REQUIRE(!board()->text().contains(kSecret));
        page()->setTab(ScriptsDesk::Script);
        UPDRAFT_TRY(QuickLook::item(made->window(), "openScriptKey"), 5000);
        REQUIRE(!QuickLook::enabled(made->window(), "editScript"));
        page()->setTab(ScriptsDesk::Output);
        UPDRAFT_TRY(QuickLook::item(made->window(), "openKey"), 5000);
        UPDRAFT_TRY(QuickLook::item(results(), "resultsOpenKey"), 5000);
    }

    void opened() const
    {
        UPDRAFT_TRY(open(), 20000);

        for (const int tab : { int(ScriptsDesk::Script), int(ScriptsDesk::Output) })
        {
            page()->setTab(tab);
            QuickLook::settle();

            for (const char* button : { "openScriptKey", "openKey" })
            {
                REQUIRE(!QuickLook::item(made->window(), button));
            }
        }

        REQUIRE(!QuickLook::item(results(), "resultsOpenKey"));
        REQUIRE(page()->source().contains("server")); // its copy, not what this console signed
    }

    // Presses the button and chooses that file: what is wrong with it, "" for nothing. The console's own file dialog is left
    // out: Qt's writes to the settings of whoever runs this.
    QString give(QQuickWindow* in, const char* button, const QString& file)
    {
        QString why = "(not asked)";
        QObject::disconnect(&client, &QtFleetClient::keyWanted, &core, nullptr);
        const auto asked =
            QObject::connect(&client, &QtFleetClient::keyWanted, &core,
                             [&]
                             {
                                 why = core.privateScripts()->openWith(keys::KeyRef::file(file.toStdString()));
                             });
        REQUIRE(QuickLook::click(in, button));
        QObject::disconnect(asked);
        return why;
    }
};

} // namespace

class TstSealedQuick
{
public:
    void whoCanReadIt()
    {
        Ran r;
        const QString right = r.w.dir.filePath("signing.key"), other = r.w.dir.filePath("other.key"),
                      none = r.w.dir.filePath("no.key");
        saved({});

        {
            Colleague c(r);
            c.closed();
            REQUIRE(c.page()->sealNote().contains("Only whoever approved the script"));
            ScriptWorld::look(c.made->window(), "sealed-0-output");
            // not a key at all: it says why
            REQUIRE(c.give(c.made->window(), "openKey", none).contains("isn't a base64 Ed25519 secret key"));
            c.closed();
            // someone else's key: every place says that it does not help
            UPDRAFT_COMPARE(c.give(c.made->window(), "openKey", other), QString());
            UPDRAFT_TRY(c.settled() && c.board()->sealNote().contains("no key given here opens it"), 20000);
            c.closed();
            REQUIRE(c.page()->sealNote().contains("No key given here opens it"));
            UPDRAFT_TRY(QuickLook::text(c.made->window(), "outputSeal").contains("No key given here opens it"), 5000);
            ScriptWorld::look(c.results(), "sealed-1-wrong-key");
            // the right one, from the results: all of it opens
            UPDRAFT_COMPARE(c.give(c.results(), "resultsOpenKey", right), QString());
            c.opened();
            UPDRAFT_TRY(c.page()->feed()->sealNote().contains("Opened with your key"),
                        10000); // the vouch counts here too: the machine wrote it
            ScriptWorld::look(c.made->window(), "sealed-2-opened");
        }

        { // and from the page
            Colleague c(r);
            c.closed();
            c.page()->setTab(ScriptsDesk::Script);
            UPDRAFT_TRY(QuickLook::item(c.made->window(), "openScriptKey"), 5000);
            UPDRAFT_COMPARE(c.give(c.made->window(), "openScriptKey", right), QString());
            c.opened();
        }

        saved({ r.f.keys.secretKey, base::Crypto::generateKeyPair().secretKey }); // retired: a newer one signs now

        {
            const Colleague c(r);
            c.opened();
            UPDRAFT_COMPARE(c.said, QStringList());
        }

        saved({ base::Crypto::generateKeyPair().secretKey }); // a saved key that is not the one

        {
            const Colleague c(r);
            c.closed();
        }

        keys::KeyRing::use(
            std::make_unique<keys::KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));
    }

    // The server says that a person's script was automatic, and what it printed: the console looks who signed it.
    void aMarkIsNotBelieved()
    {
        saved({});
        test::MarkedCommand server;
        QtFleetClient client;
        PrivateScripts scripts(&client);
        scripts.setTrust(server.fleet.trust());
        REQUIRE(client.setServer(QUrl(QString::fromStdString(server.serve())), "admin").isEmpty());
        const auto say = [&](const std::string& envelope, bool ordinary = false)
        {
            const std::lock_guard lock(server.mutex());
            server.envelope = envelope;
            server.ordinary = ordinary;
        };

        const auto shown = [&](OutputFeed& feed)
        {
            feed.show(server.kId, server.kMachine);
            UPDRAFT_TRY(feed.over(), 10000);
            return feed.text();
        };

        for (const bool ordinary : { false, true })
        {
            say(server.byPerson(), ordinary);
            OutputFeed feed(&client);
            UPDRAFT_COMPARE(shown(feed), QString());
            REQUIRE(!feed.sealNote().contains("Opened"));
        }

        // Without a mark: it calls the script a job for packages, whose output is clear text.
        {
            const std::lock_guard lock(server.mutex());
            server.marked = false;
            server.action = "packages";
        }

        PrivateScripts another(&client);
        another.setTrust(server.fleet.trust());
        OutputFeed feed(&client);
        UPDRAFT_COMPARE(shown(feed), QString());
    }

    // What automation signed is read as the server opened it, and says so; also when who signs is known only later.
    void whatTheServerOpenedSaysSo()
    {
        saved({});
        test::MarkedCommand server;
        server.envelope = server.byAutomation();
        QtFleetClient client;
        PrivateScripts scripts(&client);
        REQUIRE(client.setServer(QUrl(QString::fromStdString(server.serve())), "admin").isEmpty());
        OutputFeed feed(&client);
        ResultsDesk desk(&client);
        ResultsWindows windows(&client, &desk);
        feed.show(server.kId, server.kMachine);
        desk.open({ server.kId });
        const auto settled = [&]
        {
            return feed.over() && windows.count() == 1 && windows.board()->report().rows.size() == 1 &&
                   !windows.board()->working();
        };

        UPDRAFT_TRY(settled(), 20000);
        UPDRAFT_COMPARE(feed.text(), QString());
        REQUIRE(!windows.board()->text().contains(server.kInvented));
        scripts.setTrust(server.fleet.trust());
        UPDRAFT_TRY(settled() && feed.text().contains(server.kInvented) &&
                        windows.board()->text().contains(server.kInvented),
                    20000);
        REQUIRE(feed.sealNote().startsWith("Opened by the fleet server"));
        UPDRAFT_COMPARE(feed.sealTone(), int(ui_style::Tone::Neutral));
        REQUIRE(windows.board()->sealNote().contains("opened by the fleet server"));
        ScriptWorld::look(windows.window(), "sealed-3-opened-by-server");

        // Clear text of what may be a script, and nothing that shows it.
        {
            const std::lock_guard lock(server.mutex());
            server.marked = false;
            server.ordinary = true;
            server.action = "packages";
            server.envelope.clear();
        }

        QtFleetClient another;
        PrivateScripts others(&another);
        others.setTrust(server.fleet.trust());
        REQUIRE(another.setServer(client.server(), "admin").isEmpty());
        OutputFeed unproven(&another);
        unproven.show(server.kId, server.kMachine);
        UPDRAFT_TRY(unproven.over(), 10000);
        REQUIRE((unproven.text().contains(server.kInvented) && unproven.sealNote().contains("can't be checked")));
        UPDRAFT_COMPARE(unproven.sealTone(), int(ui_style::Tone::Warning));
        ResultsDesk doubt(&another);
        ResultsWindows doubts(&another, &doubt);
        doubt.open({ server.kId });
        UPDRAFT_TRY(doubts.count() == 1 && doubts.board()->text().contains(server.kInvented) &&
                        !doubts.board()->working(),
                    20000);
        REQUIRE(doubts.board()->sealNote().contains("can't be checked"));
        ScriptWorld::look(doubts.window(), "sealed-4-unproven");
    }
};

UPDRAFT_CASE(TstSealedQuick, whoCanReadIt)
UPDRAFT_CASE(TstSealedQuick, aMarkIsNotBelieved)
UPDRAFT_CASE(TstSealedQuick, whatTheServerOpenedSaysSo)
