// The Qt Quick console's screen sharing, end to end with real parts and a made-up screen: the fleet server with its relay,
// an agent with its owner's settings, and the tray app's consent and banner. No real screen, mouse or keyboard is touched.
// UPDRAFT_SCREENSHOTS=<dir> saves the window in light and dark mode.
#include "../support/GuiTestNetwork.h"
#include "../support/SessionConsole.h"

#include "FleetServer.h"
#include "updraft/agent/AgentService.h"
#include "updraft/base/Crypto.h"
#include "updraft/desk/TestDesktop.h"
#include "updraft/fleet_ui/DesktopDesk.h"
#include "updraft/fleet_ui/DeskItem.h"
#include "updraft/fleet_ui/DesktopWindow.h"
#include "updraft/ui/DeskController.h"
#include "updraft/ui/QuitSignals.h"
#include "updraft/ui/TrayController.h"

#include "Test.h"
#include "TestUtil.h"

#include <QTimer>

#ifndef _WIN32
#include <csignal>
#endif

using namespace updraft;
using desk::TestDesktop;
using fleet_ui::DesktopDesk;
using fleet_ui::DesktopWindow;
using fleet_ui::MacroForm;
using test::QuickLook;

namespace {

class Sink final : public notify::NotificationSink {
public:
    void show(const notify::Notification &n) override { bodies << n.body; }
    QStringList bodies;
};

// The controller owns its desktop; this one only passes everything on to the rig's.
class Borrowed final : public desk::Desktop {
public:
    explicit Borrowed(TestDesktop &d) : m_d(d) {}
    std::string backend() const override { return m_d.backend(); }
    desk::Permissions permissions() override { return m_d.permissions(); }
    desk::SessionState sessionState() override { return m_d.sessionState(); }
    bool open(desk::Scope s, std::string *err) override { return m_d.open(s, err); }
    void interrupt() override { m_d.interrupt(); }
    void close() override { m_d.close(); }
    std::vector<desk::Display> displays() override { return m_d.displays(); }
    bool startCapture(int display, int fps, FrameSink sink, std::string *err) override { return m_d.startCapture(display, fps, std::move(sink), err); }
    void stopCapture() override { m_d.stopCapture(); }
    bool inject(const desk::InputEvent &e, std::string *err) override { return m_d.inject(e, err); }
    void releaseAll() override { m_d.releaseAll(); }
    desk::Clock::time_point lastLocalInput() override { return m_d.lastLocalInput(); }
    void onEnded(EndedFn f) override { m_d.onEnded(std::move(f)); }

private:
    TestDesktop &m_d;
};

// Everything between the operator and the person at the machine.
class Rig {
public:
    test::TempDir dir;
    base::Crypto::KeyPair publisher = base::Crypto::generateKeyPair();
    QSettings traySettings{QString::fromStdString(dir.filePath("tray.ini")), QSettings::IniFormat};
    Sink sink;
    notify::Notifier notifier{&sink, &traySettings};
    std::unique_ptr<FleetServer> server;
    std::unique_ptr<test::TestNetwork> net;
    std::unique_ptr<agent::AgentService> agent;
    std::unique_ptr<ui::DeskController> tray;
    std::unique_ptr<test::SessionConsole> c;
    TestDesktop screen{TestDesktop::Options{960, 540, 2, 60, true}};   // outlives the controller, to be looked at afterwards
    std::atomic<TestDesktop *> desktop{nullptr};                         // set once the controller has it
    QTimer poll;

    // `system`: the tray app is told that the system serves the agent's socket, as it does a machine-wide agent's.
    explicit Rig(const std::string &desktopSettings, bool relay = true, bool system = true)
    {
        for (const auto &category : ui::TrayController::notificationCategories()) notifier.addCategory(category);
        test::SessionConsole::ring(publisher.secretKey);
        FleetServer::Options o;
        o.reportToken = "report-token";
        o.adminToken = "admin-token";
        if (relay) o.desk.port = 0;
        server = std::make_unique<FleetServer>(o);
        std::string err;
        REQUIRE_MESSAGE(server->start(&err), err);
        const std::string url = "http://127.0.0.1:" + std::to_string(server->port());

        const std::string config = R"({"scope":"user","policy_repo":"a/b","github_api":"http://127.0.0.1:1","machine_id":"m1","platform":"macos-arm64","public_key":")" +
            base::Crypto::toBase64(publisher.publicKey) + R"(","state_dir":")" + dir.filePath("state") + R"(","ipc_name":")" + dir.filePath("a") +
            R"(","report":{"url":")" + url + R"(/v1/report","token":"report-token","commands":true},"desktop":)" + desktopSettings + "}";
        auto a = agent::AgentConfig::fromJson(config, &err);
        REQUIRE_MESSAGE(a, err);
        a->startupDelayMs = 1000000;
        a->allowForeignTarget = true;
        net = std::make_unique<test::TestNetwork>(*a);
        agent = std::make_unique<agent::AgentService>(*a, agent::ServiceIo{net->reactor(), net->http(), {}});
        REQUIRE_MESSAGE(agent->start(&err), err);

        ui::DeskController::Options t;
        t.helloMs = 200;
        t.serverLookup = [system](std::intptr_t h) {
            ipc::Peer p = ipc::Peer::server(h);
            p.admin = system;
            return p;
        };
        if (system) t.systemCheck = [](const std::string &, const ipc::Peer &p) { return p.admin; };   // as if it had the machine-wide name
        t.desktop = [this] {
            desktop = &screen;
            return std::make_unique<Borrowed>(screen);
        };
        tray = std::make_unique<ui::DeskController>(QStringList{QString::fromStdString(dir.filePath("a"))}, &notifier, t);
        tray->start();

        c = std::make_unique<test::SessionConsole>(fleet::CommandAction::Desktop, url, QString::fromStdString(dir.filePath("console.ini")), QString::fromStdString(agent->engine().machineId()),
                                                   QStringLiteral("Studio Mac"), key(), true);
        c->open();
        // a report every now and then, as the agent's own timer would
        QObject::connect(&poll, &QTimer::timeout, [this] { agent->engine().checkNow(); });
        poll.start(300);
        UPDRAFT_TRY(desktop.load() != nullptr, 5000);
        test::Wait::wait(500);   // one hello with the desktop in it
    }
    ~Rig()
    {
        poll.stop();
        c.reset();
        tray.reset();
    }
    DesktopDesk *desk() const { return static_cast<DesktopDesk *>(c->desk()); }
    fleet_ui::DeskPane *pane() const { return desk()->pane(); }
    QQuickItem *item() const { return QuickLook::item(c->w(), "desk"); }
    QPoint middle() const { return item()->mapToScene({item()->width() / 2, item()->height() / 2}).toPoint(); }
    std::string key() const
    {
        std::string why;
        fleet::MachineKey k;
        REQUIRE_MESSAGE(k.load(dir.filePath("state") + "/desk.key", &why), why);
        return k.publicKey();
    }
    void ask(bool control) const
    {
        REQUIRE(c->click(control ? "choice1" : "choice0"));
        REQUIRE_MESSAGE(c->click("start"), qPrintable(desk()->whyNot()));
    }
    void live(bool control)
    {
        ask(control);
        consent(true);
        UPDRAFT_TRY(desk()->live() && pane()->hasPicture(), 10000);
        if (desk()->acts()) UPDRAFT_TRY(item()->hasActiveFocus(), 3000);
    }
    void clickScreen() const { QTest::mouseClick(c->w(), Qt::LeftButton, {}, middle()); }
    void key(int k) const { QTest::keyClick(c->w(), Qt::Key(k)); }
    void consent(bool allow)
    {
        UPDRAFT_TRY(tray->consent() != nullptr, 10000);
        test::Wait::wait(50);
        REQUIRE(QuickLook::click(tray->consent()->window(), allow ? "allow" : "deny"));
        c->w()->requestActivate();                             // both people are at the same screen here
    }
    std::string history() const
    {
        std::string all;
        const base::Json events = agent->engine().history(1000);
        for (const base::Json &e : events.array()) all += e["message"].asString() + "\n";
        return all;
    }
};

const char *const kAll = R"({"enabled":true,"control":true,"macros":true})";

fleet::Macro macro(const std::string &json)
{
    std::string why;
    const auto m = fleet::Macro::parse(json, &why);
    REQUIRE_MESSAGE(m, why);
    return *m;
}

} // namespace

class TstDeskQuick {
public:
    void cleanup() { keys::KeyRing::use(nullptr); }

    void aControlSessionFromAskingToEnd()
    {
        Rig r(kAll);
        QQuickWindow *w = r.c->w();
        UPDRAFT_COMPARE(QuickLook::unnamed(w), QString());
        QuickLook::snapBoth(w, "session-20-desktop-ask");
        r.ask(true);
        UPDRAFT_TRY(r.tray->consent() != nullptr, 10000);
        UPDRAFT_COMPARE(r.tray->consent()->question(), QString("Let someone see and control this screen?"));
        REQUIRE(!r.screen.capturing());                       // nothing before the person said yes
        UPDRAFT_TRY(r.pane()->text().contains("Waiting for"), 5000);   // the machine may ask before this console has joined
        r.consent(true);
        UPDRAFT_TRY(r.desk()->live() && r.pane()->hasPicture(), 10000);
        UPDRAFT_TRY(r.tray->banner() && r.tray->banner()->text() == "“Alex from IT” (name not verified) sees and controls this screen", 5000);
        UPDRAFT_COMPARE(r.c->text("code"), r.tray->banner()->code());
        UPDRAFT_COMPARE(r.desk()->displays().size(), 2);
        UPDRAFT_TRY(r.item()->hasActiveFocus() && r.desk()->capturing(), 3000);
        REQUIRE(r.c->text("hint").startsWith("Your keyboard goes to Studio Mac"));

        r.clickScreen();
        r.key(Qt::Key_A);
        const auto has = [&](const std::function<bool(const desk::InputEvent &)> &f) {
            for (const auto &i : r.screen.injected()) if (f(i.event)) return true;
            return false;
        };
        UPDRAFT_TRY(has([](const auto &e) { return e.kind == desk::InputEvent::Kind::Key && e.usage == 0x04 && !e.down; }), 5000);
        REQUIRE(has([](const auto &e) { return e.kind == desk::InputEvent::Kind::Move && std::abs(e.x - 0.5) < 0.01 && std::abs(e.y - 0.5) < 0.01; }));
        REQUIRE(has([](const auto &e) { return e.kind == desk::InputEvent::Kind::Button && e.down; }));
        UPDRAFT_TRY(r.c->text("stats").contains("fps"), 5000);
        r.desk()->macro()->load(macro(R"({"name":"Save","steps":[{"key":"ctrl+s"},{"wait":300},{"text":"licence"}]})"));
        REQUIRE(r.c->click("macros"));
        REQUIRE(r.c->text("macroLength").startsWith("3 steps"));
        r.desk()->macro()->setChosen(r.desk()->macro()->steps()->rows()[0].value("key").toString());
        UPDRAFT_COMPARE(QuickLook::unnamed(w), QString());
        test::Wait::wait(1200);
        QuickLook::snapBoth(w, "session-21-desktop-live");

        r.item()->forceActiveFocus();
        QTest::keyPress(w, Qt::Key_Shift);
        UPDRAFT_TRY(!r.screen.holdsNothing(), 3000);
        REQUIRE(QuickLook::click(r.tray->banner()->window(), "end"));                 // the person has the last word
        UPDRAFT_TRY(!r.desk()->live(), 5000);
        REQUIRE((r.screen.holdsNothing() && !r.screen.capturing()));
        UPDRAFT_TRY(r.tray->banner() == nullptr, 5000);
        UPDRAFT_COMPARE(r.c->text("problemText"), DesktopWindow::reasonText("ended-here"));
        UPDRAFT_TRY(r.history().find("someone at this machine ended it") != std::string::npos, 5000);
        const std::string h = r.history();
        REQUIRE_MESSAGE(h.find("\"Alex from IT\" (name not verified): started (see and control this screen), allowed at this machine") != std::string::npos, h);
        UPDRAFT_TRY(r.sink.bodies.filter("ended").size() == 1, 5000);
    }

    void viewOnlyDeniedAndOwnersRefusal()
    {
        Rig r(R"({"enabled":true})");
        r.ask(true);
        UPDRAFT_TRY(r.c->problem() == DesktopWindow::reasonText("control-off"), 15000);
        REQUIRE(r.tray->consent() == nullptr);
        r.ask(false);
        r.consent(false);
        UPDRAFT_TRY(r.c->problem() == DesktopWindow::reasonText("denied"), 15000);
        REQUIRE(r.tray->banner() == nullptr);
        r.live(false);
        r.clickScreen();
        r.key(Qt::Key_A);
        test::Wait::wait(200);
        REQUIRE(r.screen.injected().empty());
        REQUIRE(r.c->text("hint").startsWith("You see the screen."));
        REQUIRE(r.c->click("macros"));
        REQUIRE((!QuickLook::enabled(r.c->w(), "play") && !QuickLook::enabled(r.c->w(), "record")));
        UPDRAFT_COMPARE(r.c->text("recordWhy"), QString("This session does not control the screen."));
        REQUIRE(r.c->click("end"));
        UPDRAFT_COMPARE(r.desk()->sure()->title(), QString("End the session?"));
        r.c->answer(true);
        UPDRAFT_TRY(r.c->problem() == DesktopWindow::reasonText("ended-by-viewer"), 5000);
        UPDRAFT_TRY(r.tray->banner() == nullptr, 5000);
        const std::string h = r.history();
        REQUIRE_MESSAGE(h.find("refused (control-off)") != std::string::npos, h);
        REQUIRE_MESSAGE(h.find("it was refused at this machine") != std::string::npos, h);
    }

    void aChangedMachineKeyIsRefusedUntilAccepted()
    {
        Rig r(R"({"enabled":true,"ask":false})");
        const std::string before = base::Crypto::generateKeyPair().publicKey;
        fleet_ui::DeskPins(&r.c->settings).set(r.c->machine, before, QStringLiteral("Studio Mac"));
        r.ask(false);
        UPDRAFT_TRY(r.c->shown("compareNew"), 15000);
        REQUIRE(r.tray->consent() == nullptr);                  // the owner said not to ask
        REQUIRE((r.c->problem().contains("another key than before") && !r.pane()->hasPicture()));
        UPDRAFT_TRY(r.tray->banner() == nullptr, 10000);
        REQUIRE(r.c->click("compareNew"));                      // connects, to compare: it is not the machine's key yet
        UPDRAFT_TRY(r.desk()->live(), 15000);
        REQUIRE((r.c->shown("verify") && !r.desk()->verified()));
        REQUIRE(r.c->text("verifyText").startsWith("Changed key: not verified."));
        UPDRAFT_COMPARE(fleet_ui::DeskPins(&r.c->settings).key(r.c->machine), before);
        REQUIRE(r.c->click("match"));
        UPDRAFT_COMPARE(fleet_ui::DeskPins(&r.c->settings).key(r.c->machine), r.key());
        UPDRAFT_TRY(r.tray->banner() && r.tray->banner()->isVisible(), 3000);   // up even without asking
        UPDRAFT_TRY(r.history().find("without asking") != std::string::npos, 5000);
    }

    // Without a session: reviewed and signed in this window, then asked about at the machine.
    void aSentMacroAsksPausesAndEnds()
    {
        Rig r(kAll);
        REQUIRE(r.c->click("macros"));
        REQUIRE((!QuickLook::enabled(r.c->w(), "sendMacro") && r.c->text("sendMacroWhy").startsWith("Add a step")));
        r.desk()->macro()->load(macro(R"({"name":"Fill in the form","steps":[{"press":"shift"},{"wait":1500},{"release":"shift"},{"text":"hunter2"}]})"));
        REQUIRE(r.c->click("sendMacro"));
        test::Wait::wait(250);
        REQUIRE_MESSAGE(r.c->text("signSummary").startsWith("Plays “Fill in the form” on Studio Mac"), qPrintable(r.c->text("signSummary")));
        REQUIRE(!QuickLook::item(r.c->console->window(), "signSummary"));   // here, and not in the console's own window
        QuickLook::snapBoth(r.c->w(), "session-22-macro-send");
        REQUIRE(r.c->click("yes"));
        UPDRAFT_TRY(r.tray->consent() != nullptr, 10000);
        UPDRAFT_COMPARE(r.tray->consent()->question(), QString("Let the macro “Fill in the form” run on this computer?"));
        REQUIRE(r.screen.injected().empty());
        r.consent(true);
        UPDRAFT_TRY(!r.screen.injected().empty(), 5000);
        REQUIRE(r.tray->banner()->isVisible());
        test::Wait::wait(400);
        r.screen.useLocally();
        UPDRAFT_TRY(r.tray->banner()->paused(), 3000);
        REQUIRE(r.screen.holdsNothing());
        test::Wait::wait(1000);                                    // a button that has just appeared takes no click yet
        r.tray->banner()->window()->setProperty("still", 0);
        REQUIRE(QuickLook::click(r.tray->banner()->window(), "continue"));
        UPDRAFT_TRY(r.tray->banner() == nullptr, 10000);
        UPDRAFT_TRY(r.history().find("4 of 4 steps") != std::string::npos, 5000);
        const std::string h = r.history();
        REQUIRE_MESSAGE(h.find("typed 7 characters") != std::string::npos, h);
        REQUIRE((h.find("hunter2") == std::string::npos && r.screen.holdsNothing()));
    }

    // Step by step, with no file and no session, in the smallest window.
    void aMacroIsMadeByHand()
    {
        Rig r(kAll);
        QQuickWindow *w = r.c->w();
        w->resize(w->minimumSize());
        REQUIRE(r.c->click("macros"));
        const auto add = [&](int kind) {
            REQUIRE(r.c->click("stepAdd"));
            REQUIRE(QuickLook::click(w, "addKind" + QString::number(kind)));
            UPDRAFT_COMPARE(r.desk()->macro()->kind(), kind);
        };
        r.c->write("macroName", "By hand");
        add(MacroForm::Drag);
        r.c->write("number-toX", "101");
        REQUIRE(r.desk()->macro()->whyNot().startsWith("Step 1"));
        UPDRAFT_COMPARE(QuickLook::unnamed(w), QString());
        QuickLook::snapBoth(w, "session-25-macro-by-hand");
        r.c->write("number-toX", "62.5");
        UPDRAFT_COMPARE(QuickLook::item(w, "number-toX")->property("text").toString(), QString("62.5"));
        add(MacroForm::Key);
        REQUIRE(r.c->click("hearKey"));
        QTest::keyPress(w, Qt::Key_Shift, Qt::ShiftModifier);
        QTest::keyClick(w, Qt::Key_F5, Qt::ShiftModifier);
        QuickLook::settle();
        UPDRAFT_COMPARE(r.desk()->macro()->keyText(), QString("Shift+F5"));
        add(MacroForm::Text);
        r.c->write("stepText", "abc");
        REQUIRE(r.c->click("stepUp"));
        UPDRAFT_COMPARE(r.desk()->macro()->steps()->rows()[1].value("words").toString(), QString("abc"));
        const auto m = r.desk()->macro()->macro();
        REQUIRE((m && m->name == "By hand" && m->steps.size() == 3 && m->steps[0].toX == 0.625 && m->steps[1].text == "abc"));
        REQUIRE(QuickLook::enabled(w, "sendMacro"));
        QuickLook::snapBoth(w, "session-26-macro-text");
        REQUIRE(r.c->click("step1"));                          // a click on a row chooses it
        UPDRAFT_COMPARE(r.desk()->macro()->kind(), int(MacroForm::Drag));
    }

    void recordingFillsTheListAndPlays()
    {
        Rig r(kAll);
        r.live(true);
        REQUIRE(r.c->click("macros"));
        UPDRAFT_COMPARE(r.c->text("record"), QString("Record"));
        REQUIRE(r.c->click("record"));
        UPDRAFT_TRY(r.item()->hasActiveFocus(), 3000);
        REQUIRE(!QuickLook::enabled(r.c->w(), "play"));
        r.clickScreen();
        r.key(Qt::Key_B);
        REQUIRE(r.c->click("record"));
        MacroForm *form = r.desk()->macro();
        QStringList what;
        for (const auto &row : form->steps()->rows()) what << row.value("what").toString() + ' ' + row.value("words").toString();
        REQUIRE_MESSAGE((!what.filter("Click Left").isEmpty() && !what.filter("Key B").isEmpty()), qPrintable(what.join('|')));
        REQUIRE(r.c->text("macroNote").contains("do not keep passwords in a macro"));
        QuickLook::snapBoth(r.c->w(), "session-23-macro-recorded");
        const std::size_t before = r.screen.injected().size();
        REQUIRE(r.c->click("play"));
        UPDRAFT_TRY(r.desk()->note().contains("It finished"), 10000);
        REQUIRE((r.screen.injected().size() > before && r.desk()->live()));   // the session goes on
        const int steps = form->steps()->count();
        UPDRAFT_COMPARE(r.c->text("record"), QString("Record…"));              // it would replace that one now
        REQUIRE(r.c->click("record"));
        UPDRAFT_COMPARE(r.desk()->sure()->title(), QString("Replace the macro?"));
        r.c->answer(false);
        REQUIRE((!r.desk()->recording() && form->steps()->count() == steps));
    }

    // The server chooses the names it shows: the right key under another name is compared again.
    void aMachineUnderAnotherNameIsComparedAgain()
    {
        Rig r(kAll);
        fleet_ui::DeskPins pins(&r.c->settings);
        const std::string key = pins.key(r.c->machine);
        pins.set(r.c->machine, key, QStringLiteral("Lobby screen"));
        r.live(true);
        REQUIRE((r.c->shown("verify") && !r.desk()->verified()));
        REQUIRE_MESSAGE(r.c->text("verifyText").startsWith("This machine was called “Lobby screen”"), qPrintable(r.c->text("verifyText")));
        r.clickScreen();
        r.key(Qt::Key_A);
        test::Wait::wait(200);
        REQUIRE(r.screen.injected().empty());
        REQUIRE(r.c->click("match"));
        UPDRAFT_COMPARE(pins.name(r.c->machine), QString("Studio Mac"));
        UPDRAFT_COMPARE(pins.key(r.c->machine), key);
    }

    // The first time, nobody has checked who answers: the picture may show, but nothing goes there and nothing is kept.
    void aFirstConnectionIsComparedBeforeAnythingIsSent()
    {
        Rig r(kAll);
        r.c->settings.remove("desk/keys");
        r.c->settings.remove("desk/names");
        r.live(true);
        REQUIRE((r.c->shown("verify") && !r.desk()->verified()));
        const QString text = r.c->text("verifyText"), code = r.tray->banner()->code().mid(5);
        REQUIRE_MESSAGE((text.startsWith("First connection: not verified.") && text.contains(code) && text.contains(fleet_ui::DeskPins::fingerprint(r.key()))), qPrintable(text));
        REQUIRE(r.c->click("macros"));
        REQUIRE((!r.desk()->capturing() && !QuickLook::enabled(r.c->w(), "record") && r.c->text("recordWhy") == "Compare the codes first."));
        UPDRAFT_COMPARE(QuickLook::unnamed(r.c->w()), QString());
        QuickLook::snapBoth(r.c->w(), "session-24-desktop-first");
        r.clickScreen();
        r.key(Qt::Key_A);
        test::Wait::wait(300);
        REQUIRE(r.screen.injected().empty());
        REQUIRE(fleet_ui::DeskPins(&r.c->settings).key(r.c->machine).empty());
        REQUIRE(r.c->click("match"));
        REQUIRE((!r.c->shown("verify") && r.desk()->verified()));
        UPDRAFT_COMPARE(fleet_ui::DeskPins(&r.c->settings).key(r.c->machine), r.key());
        UPDRAFT_TRY(r.item()->hasActiveFocus(), 3000);
        r.key(Qt::Key_A);
        UPDRAFT_TRY(!r.screen.injected().empty(), 5000);

        r.c->settings.remove("desk/keys");                      // and when the codes differ
        r.desk()->end();
        UPDRAFT_TRY(r.tray->banner() == nullptr && !r.desk()->live(), 5000);
        r.ask(true);
        r.consent(true);
        UPDRAFT_TRY(r.c->shown("verify"), 10000);
        REQUIRE(r.c->click("differ"));
        UPDRAFT_COMPARE(r.c->problem(), DesktopWindow::reasonText("codes-differ"));
        REQUIRE(fleet_ui::DeskPins(&r.c->settings).key(r.c->machine).empty());
        UPDRAFT_TRY(r.tray->banner() == nullptr, 5000);
    }

    // A kill by signal runs the ordinary way out, on which held keys are let go.
    void aSignalLetsGo()
    {
#ifdef Q_OS_WIN
        UPDRAFT_SKIP("no signals here");
#else
        Rig r(kAll);
        r.live(true);
        QTest::keyPress(r.c->w(), Qt::Key_Shift);
        UPDRAFT_TRY(!r.screen.holdsNothing(), 3000);
        ui::QuitSignals quit;
        QObject::connect(&quit, &ui::QuitSignals::quitRequested, [&] { r.tray.reset(); });   // as leaving main() does
        ::raise(SIGTERM);
        UPDRAFT_TRY(r.tray == nullptr, 5000);
        REQUIRE((r.screen.holdsNothing() && !r.screen.capturing() && !r.screen.isOpen()));
#endif
    }

    // Closing the window ends the session, and lets go of what was held.
    void closingAsksAndLetsGo()
    {
        Rig r(kAll);
        r.live(true);
        QTest::keyPress(r.c->w(), Qt::Key_Shift);
        UPDRAFT_TRY(!r.screen.holdsNothing(), 3000);
        REQUIRE(!r.c->w()->close());
        UPDRAFT_TRY(r.screen.holdsNothing(), 3000);              // the question has the keyboard now
        r.c->answer(true);
        UPDRAFT_TRY(r.c->w() == nullptr, 3000);
        UPDRAFT_TRY(r.tray->banner() == nullptr, 5000);
    }

    void withoutARelayItSaysSo()
    {
        Rig r(kAll, false);
        r.ask(false);
        UPDRAFT_TRY(r.c->problem().contains("--desk"), 10000);
    }

    // The picture in a window of its own: keys, the way back, the mouse, and its actual size.
    void keysAndTheWayBack()
    {
        fleet_ui::DeskPane pane;
        pane.setControl(true);
        pane.setPicture(TestDesktop::pattern(400, 300, 0, 0));
        const auto w = QuickLook::stage("Updraft.Fleet", "DeskPad", {400, 300}, {{"pane", QVariant::fromValue(&pane)}});
        QQuickItem *v = QuickLook::item(w.get(), "desk");
        REQUIRE(v);
        v->forceActiveFocus();
        std::vector<desk::InputEvent> sent;
        QObject::connect(&pane, &fleet_ui::DeskPane::input, [&](const desk::InputEvent &e) { sent.push_back(e); });
        QTest::keyClick(w.get(), Qt::Key_Tab);                  // stays here, and goes there
        REQUIRE(v->hasActiveFocus());
        UPDRAFT_COMPARE(int(sent.at(0).usage), 0x2B);
        sent.clear();
        QTest::keyPress(w.get(), Qt::Key_Shift, Qt::ShiftModifier);
#ifdef Q_OS_MACOS
        const auto ctrl = Qt::MetaModifier;
#else
        const auto ctrl = Qt::ControlModifier;
#endif
        QTest::keyPress(w.get(), Qt::Key_Escape, ctrl | Qt::AltModifier | Qt::ShiftModifier);
        REQUIRE(!v->hasActiveFocus());
        desk::HeldInput held;                                     // everything let go with the focus, and Esc not sent
        for (const auto &e : sent) {
            held.note(e);
            REQUIRE(e.usage != 0x29);
        }
        REQUIRE((sent.size() >= 2 && held.empty()));

        sent.clear();
        QTest::mouseDClick(w.get(), Qt::LeftButton, {}, {200, 150});   // two presses and two releases, not three
        const auto count = [&](bool down) { return std::count_if(sent.begin(), sent.end(), [&](const auto &e) { return e.kind == desk::InputEvent::Kind::Button && e.down == down; }); };
        REQUIRE(v->hasActiveFocus());
        UPDRAFT_COMPARE(int(count(true)), 2);
        UPDRAFT_COMPARE(int(count(false)), 2);

        pane.setPicture(TestDesktop::pattern(1600, 1200, 0, 0));
        UPDRAFT_COMPARE(v->width(), 400.0);
        pane.setFit(false);
        UPDRAFT_COMPARE(v->width(), 1600 / w->effectiveDevicePixelRatio());
    }
};

UPDRAFT_CASE(TstDeskQuick, aControlSessionFromAskingToEnd)
UPDRAFT_CASE(TstDeskQuick, viewOnlyDeniedAndOwnersRefusal)
UPDRAFT_CASE(TstDeskQuick, aChangedMachineKeyIsRefusedUntilAccepted)
UPDRAFT_CASE(TstDeskQuick, aSentMacroAsksPausesAndEnds)
UPDRAFT_CASE(TstDeskQuick, aMacroIsMadeByHand)
UPDRAFT_CASE(TstDeskQuick, recordingFillsTheListAndPlays)
UPDRAFT_CASE(TstDeskQuick, aMachineUnderAnotherNameIsComparedAgain)
UPDRAFT_CASE(TstDeskQuick, aFirstConnectionIsComparedBeforeAnythingIsSent)
UPDRAFT_CASE(TstDeskQuick, aSignalLetsGo)
UPDRAFT_CASE(TstDeskQuick, closingAsksAndLetsGo)
UPDRAFT_CASE(TstDeskQuick, withoutARelayItSaysSo)
UPDRAFT_CASE(TstDeskQuick, keysAndTheWayBack)
