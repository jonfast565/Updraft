// The Qt Quick console's terminal, end to end with real parts: the fleet server with its relay, an agent whose owner
// allowed it, and a shell with a home folder of its own. UPDRAFT_SCREENSHOTS=<dir> saves the window in light and dark mode.
#include "../../terminal/TerminalRig.h"
#include "../support/GuiTestNetwork.h"
#include "../support/SessionConsole.h"

#include "Fetch.h"
#include "FleetServer.h"
#include "TestMachines.h"
#include "updraft/agent/AgentService.h"
#include "updraft/base/Crypto.h"
#include "updraft/fleet_ui/TerminalDesk.h"
#include "updraft/fleet_ui/TerminalItem.h"
#include "updraft/ui/QtAgentClient.h"

#include "Test.h"
#include "TestUtil.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QSignalSpy>
#include <QTimer>

using namespace updraft;
using fleet_ui::TerminalDesk;
using termtest::Shells;
using test::QuickLook;

namespace
{

#ifdef Q_OS_MACOS
constexpr Qt::KeyboardModifier kCtrl = Qt::MetaModifier;
constexpr Qt::KeyboardModifiers kClipboard = Qt::ControlModifier;
#else
constexpr Qt::KeyboardModifier kCtrl = Qt::ControlModifier;
constexpr Qt::KeyboardModifiers kClipboard = Qt::ControlModifier | Qt::ShiftModifier;
#endif

class Rig
{
public:
    test::TempDir dir, home;
    test::Me me;
    std::unique_ptr<FleetServer> server;
    std::unique_ptr<test::TestNetwork> net;
    std::unique_ptr<agent::AgentService> agent;
    std::unique_ptr<test::SessionConsole> c;
    QTimer poll;

    explicit Rig(bool allowed = true, bool vouched = true, bool savedKey = true)
    {
        if (savedKey)
        {
            me.saveKey();
        }
        else
        {
            test::SessionConsole::noSavedKey();
        }

        FleetServer::Options o;
        o.adminToken = "admin-token";
        o.desk.on = true;
        me.serve(dir.filePath("updates"), &o);
        server = std::make_unique<FleetServer>(o);
        std::string err;
        REQUIRE_MESSAGE(server->start(&err), err);
        test::TestMachines::of(*server);
        const std::string url = "http://127.0.0.1:" + std::to_string(server->port());
        base::Json config;
        config.set("scope", "user")
            .set("policy_repo", "a/b")
            .set("github_api", "http://127.0.0.1:1")
            .set("machine_id", "m1")
            .set("platform", "macos-arm64");
        config.set("root_certificate", me.rootText())
            .set("state_dir", dir.filePath("state"))
            .set("ipc_name", dir.filePath("a"));
        config.set("report", base::Json().set("url", url + "/v1/report").set("commands", true));
        config.set("terminal", base::Json().set("enabled", allowed).set("shell", Shells::forAgent(home.path())));
        auto a = agent::AgentConfig::fromJson(config.dump(), &err);
        REQUIRE_MESSAGE(a, err);
        a->startupDelayMs = 1000000;
        test::TestMachines::letIn(*server, a->stateDir);
        a->allowForeignTarget = true;
        net = std::make_unique<test::TestNetwork>(*a);
        agent = std::make_unique<agent::AgentService>(
            *a, agent::ServiceIo
            {
                net->reactor(),
                net->http(),
                {},
                [](const std::string& relay, const std::string& session, const std::string& ticket)
                {
                    using desk_net::RelayLink;
                    return std::make_unique<RelayLink>(
                        RelayLink::Options
                        {
                            relay,
                            session,
                            RelayLink::Role::Agent,
                            ticket,
                            {}
                        });
                }
            });
        REQUIRE_MESSAGE(agent->start(&err), err);
        c = std::make_unique<test::SessionConsole>(
            fleet::CommandAction::Terminal, url, QString::fromStdString(dir.filePath("console.ini")),
            QString::fromStdString(agent->engine().machineId()), QStringLiteral("build-04"));
        QObject::connect(&poll, &QTimer::timeout,
                         [this]
                         {
                             agent->engine().checkNow();
                         });
        poll.start(300);

        if (vouched)
        {
            test::Vouching::by(me.fleet, me.who, *server, agent->engine().machineId(), "build-04");
        }
        else
        {
            UPDRAFT_TRY(!key().empty(), 20000);
        }

        c->open();
    }

    ~Rig()
    {
        poll.stop();
        c.reset();
    }

    TerminalDesk* desk() const { return static_cast<TerminalDesk*>(c->desk()); }

    fleet_ui::TerminalPane* pane() const { return desk()->pane(); }

    QQuickItem* item() const { return QuickLook::item(c->w(), "terminal"); }

    std::string key() const { return test::TestMachines::keyOf(*server, agent->engine().machineId()); }

    bool shows(const QString& text, int ms = 10000) const
    {
        return test::Wait::waitFor(
            [&]
            {
                return pane()->screenText().contains(text);
            },
            ms);
    }

    void start() const
    {
        REQUIRE_MESSAGE(c->click("start"), qPrintable(desk()->whyNot()));
        UPDRAFT_TRY(desk()->live() || !c->problem().isEmpty(), 15000);
        REQUIRE_MESSAGE(desk()->live(), qPrintable(c->problem()));
        UPDRAFT_TRY(item() && item()->hasActiveFocus(), 3000); // it has the keyboard at once
    }

    void press(int k, Qt::KeyboardModifiers m = {}) const { QTest::keyClick(c->w(), Qt::Key(k), m); }

    void type(const QString& line) const
    {
        c->type(line);
        press(Qt::Key_Return);
    }

    std::string history() const
    {
        std::string all;

        const base::Json events = agent->engine().history(1000);
        for (const base::Json& e : events.array())
        {
            all += e["message"].asString() + "\n";
        }

        return all;
    }
};

struct Typed
{
    QByteArray bytes;

    explicit Typed(const Rig& r)
    {
        QObject::connect(r.pane(), &fleet_ui::TerminalPane::typed, r.pane(),
                         [this](const QByteArray& b)
                         {
                             bytes += b;
                         });
    }
};

} // namespace

class TstTerminalQuick
{
public:
    void cleanup() { keys::KeyRing::use(nullptr); }

    void fromAskingToTheShellsEnd()
    {
        Rig r;
        ui::QtAgentClient tray(
            { QString::fromStdString(r.dir.filePath("a")) }); // what the tray app at the machine hears
        QSignalSpy told(&tray, &ui::QtAgentClient::sessionNotice);
        tray.start();
        UPDRAFT_TRY(tray.connected(), 5000);
        UPDRAFT_COMPARE(QuickLook::unnamed(r.c->w()), QString());
        QuickLook::snapBoth(r.c->w(), "session-1-terminal-ask");
        r.start();
        REQUIRE((!r.desk()->verifying() && !r.c->shown("verify") && r.c->text("who").contains("build-04")));
        UPDRAFT_COMPARE(QuickLook::unnamed(r.c->w()), QString());
        r.type(Shells::kWindows ? "echo rea^dy" : "echo rea''dy");
        REQUIRE_MESSAGE(r.shows("ready"), qPrintable(r.pane()->screenText()));
        UPDRAFT_TRY(r.c->text("stats").contains("minutes left"), 5000);
        QuickLook::snapBoth(r.c->w(), "session-2-terminal-live");
        r.type("exit 3");
        UPDRAFT_TRY(!r.desk()->live(), 10000);
        UPDRAFT_COMPARE(r.c->text("note"), QString("The shell ended with code 3."));
        REQUIRE((r.c->shown("again") && !r.c->shown("end") && !r.c->shown("paste") && r.c->shown("copy")));
        REQUIRE(r.pane()->screenText().contains("exit 3")); // what it showed is still there
        QuickLook::snapBoth(r.c->w(), "session-3-terminal-ended");
        UPDRAFT_TRY(r.history().find("the shell ended with code 3") != std::string::npos, 5000);
        REQUIRE_MESSAGE(r.history().find("Alex from IT opened one") != std::string::npos, r.history());
        UPDRAFT_TRY_COMPARE(told.size(), 2, 5000);
        UPDRAFT_COMPARE(told[0][1].toString(), QString("Alex from IT opened a terminal on this computer"));
        UPDRAFT_COMPARE(told[1][1].toString(), QString("The terminal of Alex from IT has ended"));
        REQUIRE(r.c->click("again"));
        REQUIRE((!r.c->shown("again") && QuickLook::enabled(r.c->w(), "start")));
        r.start(); // and once more
        REQUIRE(r.c->click("end"));
        r.c->answer(false);
        REQUIRE(r.desk()->live());
        REQUIRE(r.c->click("end"));
        r.c->answer(true);
        UPDRAFT_TRY(!r.desk()->live(), 5000);
        UPDRAFT_COMPARE(r.c->text("note"), TerminalDesk::reasonText("ended-by-viewer"));
    }

    void aMachineNobodyVouchedForIsComparedBeforeTheShellStarts()
    {
        Rig r(true, false);
        REQUIRE(r.c->click("start"));
        UPDRAFT_TRY(r.c->shown("verify"), 15000);
        const QString print = QString::fromStdString(KeyFingerprint::of(r.key()));
        REQUIRE_MESSAGE(r.c->text("verifyText").contains(print), qPrintable(r.c->text("verifyText")));
        REQUIRE(r.c->text("verifyText").startsWith("Nobody has vouched for this machine."));
        test::Wait::wait(2500); // the machine's answer to the command is in by now
        REQUIRE((!r.desk()->live() && r.c->shown("verify")));
        UPDRAFT_COMPARE(QuickLook::unnamed(r.c->w()), QString());
        QuickLook::snapBoth(r.c->w(), "session-4-terminal-compare");
        REQUIRE(r.c->click("differ"));
        UPDRAFT_COMPARE(r.c->text("problemText"), TerminalDesk::reasonText("codes-differ"));
        REQUIRE(!r.c->vouched());
        UPDRAFT_TRY(r.history().find("did not start") != std::string::npos, 10000);
        REQUIRE(r.c->click("start"));
        UPDRAFT_TRY(r.c->shown("verify"), 15000);
        REQUIRE(r.c->click("match"));
        UPDRAFT_TRY(r.desk()->live(), 10000);
        REQUIRE(!r.c->shown("verify"));
        UPDRAFT_TRY(r.c->vouched(), 5000); // and nobody else has to compare it
    }

    // Another key than the one somebody vouched for: nothing is asked of it, and there is no way around that here.
    void aMachineWithAnotherKeyIsNotAsked()
    {
        Rig r;
        r.poll.stop();
        test::TestMachines::swapKey(*r.server, r.c->machine.toStdString(), base::Crypto::generateKeyPair().publicKey);
        REQUIRE(r.c->click("start"));
        UPDRAFT_TRY(r.c->shown("problemText"), 15000);
        REQUIRE_MESSAGE(r.c->problem().contains("does not follow from the one"), qPrintable(r.c->problem()));
        QuickLook::snapBoth(r.c->w(), "session-5-terminal-changed-key");
        REQUIRE((!r.desk()->asking() && !r.desk()->inSession() && !r.c->shown("verify")));
        r.c->client.refresh();
        test::Wait::wait(300);
        UPDRAFT_COMPARE(r.c->client.commands().size(), qsizetype(0));
    }

    void theOwnersNoIsShown()
    {
        Rig r(false);
        REQUIRE(r.c->click("start"));
        UPDRAFT_TRY(r.c->problem() == TerminalDesk::reasonText("terminal-off"), 15000);
        REQUIRE(QuickLook::enabled(r.c->w(), "start"));
    }

    // Each field says what is wrong with it as it is edited, and the button says why it is off.
    void theFormIsCheckedAsItIsEdited()
    {
        Rig r(true, true, false);
        QQuickWindow* w = r.c->w();
        REQUIRE((!QuickLook::enabled(w, "start") && r.c->text("whyNotStart") == "Choose the approval key."));
        const QString file = QString::fromStdString(r.dir.filePath("publisher.key"));
        REQUIRE(base::Fs::writeFileAtomic(file.toStdString(), base::Crypto::toBase64(r.me.who.pair.secretKey),
                                          base::Fs::Access::Private));
        r.desk()->key()->use(file);
        REQUIRE(QuickLook::enabled(w, "start"));

        for (const char* bad : { "0", "x", "99999999" })
        {
            r.c->write("minutes", bad);
            REQUIRE_MESSAGE((!r.desk()->minutesProblem().isEmpty() && !QuickLook::enabled(w, "start")), bad);
        }

        QuickLook::snapBoth(w, "session-6-terminal-problem");
        r.c->write("minutes", "100000"); // no limit for who has the right; the field says that it takes one
        REQUIRE((r.desk()->minutesProblem().isEmpty() && r.desk()->minutesHint().contains("unlimited-time")));
        r.c->write("minutes", "20");
        r.c->write("wait", "1441");
        UPDRAFT_COMPARE(r.desk()->waitProblem(), QString("1 to 1440 minutes."));
        r.c->write("wait", "10");
        REQUIRE((r.desk()->whyNot().isEmpty() && QuickLook::enabled(w, "start")));
        r.start();
        UPDRAFT_COMPARE(r.c->settings.value("desk/minutes").toInt(), 20);
        UPDRAFT_COMPARE(r.c->settings.value("desk/keyfile").toString(), file);
    }

    // Saved in Settings while this window was open: it is used as soon as the window is looked at again.
    void aKeySavedMeanwhileIsUsed()
    {
        Rig r(true, true, false);
        REQUIRE((!QuickLook::enabled(r.c->w(), "start") && r.c->shown("keyName")));
        std::string why;
        REQUIRE_MESSAGE(keys::KeyRing::shared().add(r.me.who.pair.secretKey, &why), why);
        r.c->console->show();
        UPDRAFT_TRY(!r.c->w()->isActive(), 5000);
        r.c->w()->requestActivate();
        UPDRAFT_TRY(r.desk()->key()->saved(), 5000);
        UPDRAFT_COMPARE(r.desk()->whyNot(), QString());
        REQUIRE((QuickLook::enabled(r.c->w(), "start") && !r.c->shown("keyName"))); // and nobody is asked about it
    }

    void aRoleThatMayNotIsHeldBack()
    {
        Rig r;
        fleet_client::Session viewer;
        viewer.user = "vic";
        viewer.role = "viewer";
        fleet_ui::RoleGate* gate = r.c->core.session()->gate();
        gate->setSession(viewer);
        UPDRAFT_COMPARE(r.desk()->whyNot(), gate->why("operator"));
        r.desk()->start();
        REQUIRE((!r.desk()->asking() && !r.desk()->inSession()));
        r.c->core.openDesktop(r.c->machine, r.c->name);
        REQUIRE(!r.c->sessions()->window(fleet::CommandAction::Desktop, r.c->machine));
        viewer.role = "operator";
        gate->setSession(viewer);
        UPDRAFT_COMPARE(r.desk()->whyNot(), QString());
    }

    void keysReachTheMachineAndComeBack()
    {
        Rig r;
        r.start();
        r.type(Shells::kWindows ? "echo rea^dy" : "echo rea''dy");
        REQUIRE(r.shows("ready")); // a shell that is still starting ends at Ctrl+C
        Typed typed(r);
        r.press(Qt::Key_Tab);
        r.press(Qt::Key_Escape);
        r.press(Qt::Key_C, kCtrl);
        r.press(Qt::Key_Up);
        UPDRAFT_COMPARE(typed.bytes, QByteArray("\t\x1b\x03\x1b[A"));
        REQUIRE((r.item()->hasActiveFocus() && r.c->text("hint").startsWith("Your keyboard goes to build-04")));
        r.press(Qt::Key_Escape, kCtrl | Qt::AltModifier | Qt::ShiftModifier);
        REQUIRE(!r.item()->hasActiveFocus());
        UPDRAFT_COMPARE(typed.bytes.size(), 6);
        REQUIRE(r.c->text("hint").startsWith("Click the terminal"));
        REQUIRE(r.c->click("terminal"));
        REQUIRE(r.item()->hasActiveFocus());
    }

    // Only this program's own clipboard is touched: the suite runs without a real one.
    void copyAndPaste()
    {
        if (QGuiApplication::platformName() != u"offscreen")
        {
            UPDRAFT_SKIP("would use the real clipboard");
        }

        Rig r;
        r.start();
        r.type("echo one two");
        REQUIRE(r.shows("one two"));
        r.pane()->selectAll();
        r.press(Qt::Key_C, kClipboard);
        REQUIRE(QGuiApplication::clipboard()->text().contains("echo one two"));
        Typed typed(r);
        QGuiApplication::clipboard()->setText("harmless");
        r.press(Qt::Key_V, kClipboard);
        UPDRAFT_COMPARE(typed.bytes, QByteArray("harmless"));
        typed.bytes.clear();
        QGuiApplication::clipboard()->setText("echo a\nrm nothing\n");
        REQUIRE(r.c->click("paste")); // the button takes no keyboard away
        REQUIRE((r.c->shown("pasteBar") && typed.bytes.isEmpty()));
        REQUIRE(QuickLook::item(r.c->w(), "pasteCancel")->hasActiveFocus());
        UPDRAFT_COMPARE(QuickLook::unnamed(r.c->w()), QString());
        QuickLook::snapBoth(r.c->w(), "session-7-terminal-paste");
        r.press(Qt::Key_Return); // Cancel has the keyboard
        REQUIRE((!r.c->shown("pasteBar") && typed.bytes.isEmpty() && r.item()->hasActiveFocus()));
        r.press(Qt::Key_V, kClipboard);
        REQUIRE(r.c->click("pasteAnyway"));
        REQUIRE_MESSAGE(typed.bytes.contains("echo a\rrm nothing\r"), typed.bytes.constData());
        // a program that asks for the clipboard, or to set it, gets nowhere
        QGuiApplication::clipboard()->setText("mine");
        r.pane()->write("\x1b]52;c;ZXZpbA==\x07\x1b]52;c;?\x07");
        UPDRAFT_COMPARE(QGuiApplication::clipboard()->text(), QString("mine"));
    }

    // The machine's name stays first, and what a program sends is text, with what can't be seen made visible.
    void aProgramsTitleIsOnlyText()
    {
        Rig r;
        r.start();
        r.pane()->write("\x1b]0;<b>other</b> \xE2\x80\xAEgnp\x07");
        UPDRAFT_TRY(r.c->w()->title().contains("other"), 3000);
        REQUIRE_MESSAGE(r.c->w()->title().startsWith("build-04 - Terminal - <b>other</b>"),
                        qPrintable(r.c->w()->title()));
        REQUIRE(!r.c->w()->title().contains(QChar(0x202E)));
    }

    void aFloodLeavesTheWindowUsable()
    {
        if (Shells::kWindows)
        {
            UPDRAFT_SKIP("no program there that only floods");
        }

        Rig r;
        r.start();
        r.type("yes flood");
        UPDRAFT_TRY(r.pane()->screen().firstLine() > 20000, 20000);
        r.press(Qt::Key_C, kCtrl);
        r.type("echo ca''lm");
        REQUIRE(r.shows("calm", 5000));
        r.pane()->setTop(r.pane()->maxTop() - 100); // reading back stays where it is while more comes
        const auto line = r.pane()->screen().firstLine() + r.pane()->top();
        r.pane()->write("more\r\nmore\r\nmore\r\n");
        UPDRAFT_COMPARE(r.pane()->screen().firstLine() + r.pane()->top(), line);
    }

    void aLiveOneIsNotClosedWithoutAQuestion()
    {
        Rig r;
        UPDRAFT_COMPARE(r.c->sessions()->window(fleet::CommandAction::Desktop, r.c->machine), nullptr);
        r.start();
        QQuickWindow* w = r.c->w();
        r.c->open(); // asked for again: the same window
        REQUIRE(r.c->w() == w);
        REQUIRE(!w->close());
        UPDRAFT_COMPARE(r.desk()->sure()->title(), QString("End the session?"));
        QuickLook::snapBoth(w, "session-8-terminal-end");
        r.c->answer(false);
        REQUIRE((w->isVisible() && r.desk()->live()));
        REQUIRE(!w->close());
        r.c->answer(true);
        UPDRAFT_TRY(r.c->w() == nullptr, 3000);
        UPDRAFT_TRY(r.history().find("ended") != std::string::npos, 15000);
        r.c->open(); // one that is not live goes at once
        REQUIRE(r.c->w()->close());
        UPDRAFT_TRY(r.c->w() == nullptr, 3000);
    }

    // From the machine's page, as a person gets there.
    void theMachinesPageOpensIt()
    {
        Rig r;
        r.c->w()->close();
        UPDRAFT_TRY(r.c->w() == nullptr, 3000);
        const std::string report =
            R"({"reports":[{"type":"state","machine":")" + r.c->machine.toStdString() +
            R"(","platform":"macos-arm64","agent":"1.2.0","products":[{"product":"acme-app","installed":"1.0.0","channel":"stable","install_mode":"auto"}]}]})";
        test::TestMachines::report(*r.server, r.c->machine.toStdString(), *base::Json::parse(report));
        r.c->client.refresh();
        UPDRAFT_TRY(!r.c->client.machines().isEmpty(), 10000);
        UPDRAFT_COMPARE(int(r.c->client.machines().size()), 1);
        r.c->console->show();
        r.c->console->desk()->openMachine(r.c->machine);
        UPDRAFT_TRY(QuickLook::item(r.c->console->window(), "terminal") != nullptr, 5000);
        REQUIRE(QuickLook::click(r.c->console->window(), "terminal"));
        UPDRAFT_TRY(r.c->w() && r.c->w()->isVisible(), 3000);
        r.c->console->desk()->machines()->desktop();
        REQUIRE(r.c->sessions()->window(fleet::CommandAction::Desktop, r.c->machine));
    }
};

UPDRAFT_CASE(TstTerminalQuick, fromAskingToTheShellsEnd)
UPDRAFT_CASE(TstTerminalQuick, aMachineNobodyVouchedForIsComparedBeforeTheShellStarts)
UPDRAFT_CASE(TstTerminalQuick, aMachineWithAnotherKeyIsNotAsked)
UPDRAFT_CASE(TstTerminalQuick, theOwnersNoIsShown)
UPDRAFT_CASE(TstTerminalQuick, theFormIsCheckedAsItIsEdited)
UPDRAFT_CASE(TstTerminalQuick, aKeySavedMeanwhileIsUsed)
UPDRAFT_CASE(TstTerminalQuick, aRoleThatMayNotIsHeldBack)
UPDRAFT_CASE(TstTerminalQuick, keysReachTheMachineAndComeBack)
UPDRAFT_CASE(TstTerminalQuick, copyAndPaste)
UPDRAFT_CASE(TstTerminalQuick, aProgramsTitleIsOnlyText)
UPDRAFT_CASE(TstTerminalQuick, aFloodLeavesTheWindowUsable)
UPDRAFT_CASE(TstTerminalQuick, aLiveOneIsNotClosedWithoutAQuestion)
UPDRAFT_CASE(TstTerminalQuick, theMachinesPageOpensIt)
