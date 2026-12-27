// The Qt Quick console's screen sharing, end to end with real parts and a made-up screen: the fleet server with its relay,
// an agent with its owner's settings, and the tray app's consent and banner. No real screen, mouse or keyboard is touched.
// UPDRAFT_SCREENSHOTS=<dir> saves the windows in light and dark mode.
#include "../support/GuiTestNetwork.h"
#include "../support/SessionConsole.h"

#include "FleetServer.h"
#include "TestMachines.h"
#include "updraft/agent/AgentService.h"
#include "updraft/base/Crypto.h"
#include "updraft/desk/TestDesktop.h"
#include "updraft/desk_relay/RelayServer.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet_ui/DesktopDesk.h"
#include "updraft/fleet_ui/DeskItem.h"
#include "updraft/model/Signatures.h"
#include "updraft/ui/DeskController.h"
#include "updraft/ui/QuitSignals.h"
#include "updraft/ui/TrayController.h"
#include "updraft/ui/WindowPlatform.h"

#include "Operators.h"
#include "Test.h"
#include "TestUtil.h"

#include <QTimer>

#ifndef _WIN32
#include <csignal>
#endif

using namespace updraft;
using desk::TestDesktop;
using fleet_ui::DesktopDesk;
using fleet_ui::MacroForm;
using test::QuickLook;

namespace
{

class Sink final : public notify::NotificationSink
{
public:
    void show(const notify::Notification& n) override { bodies << n.body; }

    QStringList bodies;
};

// The controller owns its desktop; this one only passes everything on to the rig's.
class Borrowed final : public desk::Desktop
{
public:
    explicit Borrowed(TestDesktop& d)
        : m_d(d)
    {}

    std::string backend() const override { return called.empty() ? m_d.backend() : called; }

    static inline std::string called; // another name for a test that needs one

    desk::Permissions permissions() override { return m_d.permissions(); }

    desk::SessionState sessionState() override { return m_d.sessionState(); }

    bool open(desk::Scope s, std::string* err) override { return m_d.open(s, err); }

    void interrupt() override { m_d.interrupt(); }

    void close() override { m_d.close(); }

    std::vector<desk::Display> displays() override { return m_d.displays(); }

    bool startCapture(int display, int fps, FrameSink sink, std::string* err) override
    {
        return m_d.startCapture(display, fps, std::move(sink), err);
    }

    void stopCapture() override { m_d.stopCapture(); }

    bool inject(const desk::InputEvent& e, std::string* err) override { return m_d.inject(e, err); }

    void releaseAll() override { m_d.releaseAll(); }

    desk::Clock::time_point lastLocalInput() override { return m_d.lastLocalInput(); }

    desk::LocalInput holdLocal(bool on) override { return m_d.holdLocal(on); }

    void onEnded(EndedFn f) override { m_d.onEnded(std::move(f)); }

private:
    TestDesktop& m_d;
};

// Everything between the operator and the person at the machine.
class Rig
{
public:
    test::TempDir dir;
    test::Me me;
    QSettings traySettings{ QString::fromStdString(dir.filePath("tray.ini")), QSettings::IniFormat };
    Sink sink;
    notify::Notifier notifier{ &sink, &traySettings };
    std::unique_ptr<FleetServer> server;
    std::unique_ptr<test::TestNetwork> net;
    std::unique_ptr<agent::AgentService> agent;
    std::unique_ptr<ui::DeskController> tray;
    std::unique_ptr<test::SessionConsole> c;
    TestDesktop screen
    {
        TestDesktop::Options
        {
            960,
            540,
            2,
            60,
            true
        }
    }; // outlives the controller, to be looked at afterwards
    std::atomic<bool> prepared{ true };           // false: the desktop lacks what screen sharing needs
    std::atomic<TestDesktop*> desktop{ nullptr }; // set once the controller has it
    QTimer poll;

    // `system`: the tray app is told that the system serves the agent's socket, as it does a machine-wide agent's.
    explicit Rig(const std::string& desktopSettings, bool relay = true, bool system = true, bool vouched = true,
                 bool ready = true)
    {
        prepared = ready;

        for (const auto& category : ui::TrayController::notificationCategories())
        {
            notifier.addCategory(category);
        }

        me.saveKey();
        FleetServer::Options o;
        o.adminToken = "admin-token";

        if (relay)
        {
            o.desk.port = 0;
        }

        me.serve(dir.filePath("updates"), &o);
        server = std::make_unique<FleetServer>(o);
        std::string err;
        REQUIRE_MESSAGE(server->start(&err), err);
        test::TestMachines::of(*server);
        const std::string url = "http://127.0.0.1:" + std::to_string(server->port());

        const std::string config = R"({"scope":"user","policy_repo":"a/b","github_api":")" + url +
                                   R"(","machine_id":"m1","platform":"macos-arm64","root_certificate":")" +
                                   me.rootText() + R"(","state_dir":")" + dir.filePath("state") + R"(","ipc_name":")" +
                                   dir.filePath("a") + R"(","report":{"url":")" + url +
                                   R"(/v1/report","commands":true},"desktop":)" + desktopSettings + "}";
        auto a = agent::AgentConfig::fromJson(config, &err);
        REQUIRE_MESSAGE(a, err);
        a->startupDelayMs = 1000000;
        test::TestMachines::letIn(*server, a->stateDir);
        a->allowForeignTarget = true;
        net = std::make_unique<test::TestNetwork>(*a);
        agent = std::make_unique<agent::AgentService>(*a, agent::ServiceIo
        {
            net->reactor(),
            net->http(),
            {}
        });
        REQUIRE_MESSAGE(agent->start(&err), err);

        ui::DeskController::Options t;
        t.helloMs = 200;
        t.lookAgainMs = 100;
        t.serverLookup = [system](std::intptr_t h)
        {
            ipc::Peer p = ipc::Peer::server(h);
            p.sameUser = p.sameUser || p.admin; // what an administrator starts on Windows belongs to the group
            p.admin = system;
            return p;
        };

        if (system)
        {
            t.systemCheck = [](const std::string&, const ipc::Peer& p)
            {
                return p.admin;
            }; // as if it had the machine-wide name
        }

        t.desktop = [this]() -> std::unique_ptr<desk::Desktop>
        {
            desktop = &screen;

            if (!prepared)
            {
                return std::make_unique<desk::UnsupportedDesktop>("unsupported: no portal");
            }

            return std::make_unique<Borrowed>(screen);
        };

        tray = std::make_unique<ui::DeskController>(QStringList{ QString::fromStdString(dir.filePath("a")) }, &notifier,
                                                    t);
        tray->start();

        c = std::make_unique<test::SessionConsole>(
            fleet::CommandAction::Desktop, url, QString::fromStdString(dir.filePath("console.ini")),
            QString::fromStdString(agent->engine().machineId()), QStringLiteral("Studio Mac"));
        c->open();
        // a report every now and then, as the agent's own timer would
        QObject::connect(&poll, &QTimer::timeout,
                         [this]
                         {
                             agent->engine().checkNow();
                         });
        poll.start(300);
        UPDRAFT_TRY(desktop.load() != nullptr, 5000);

        if (vouched)
        {
            vouchAs("Studio Mac");
        }
        else
        {
            UPDRAFT_TRY(!key().empty(), 20000);
        }

        test::Wait::wait(500); // one hello with the desktop in it
    }

    void vouchAs(const std::string& name)
    {
        test::Vouching::by(me.fleet, me.who, *server, agent->engine().machineId(), name);
    }

    ~Rig()
    {
        poll.stop();
        c.reset();
        tray.reset();
    }

    DesktopDesk* desk() const { return static_cast<DesktopDesk*>(c->desk()); }

    fleet_ui::DeskPane* pane() const { return desk()->pane(); }

    QQuickItem* item() const { return QuickLook::item(c->w(), "desk"); }

    QPoint middle() const { return item()->mapToScene({ item()->width() / 2, item()->height() / 2 }).toPoint(); }

    std::string key() const { return test::TestMachines::keyOf(*server, agent->engine().machineId()); }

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

        if (desk()->acts())
        {
            UPDRAFT_TRY(item()->hasActiveFocus(), 3000);
        }
    }

    void clickScreen() const { QTest::mouseClick(c->w(), Qt::LeftButton, {}, middle()); }

    void key(int k) const { QTest::keyClick(c->w(), Qt::Key(k)); }

    void consent(bool allow)
    {
        UPDRAFT_TRY_MESSAGE(tray->consent() != nullptr,
                            qPrintable(desk()->problem() + "\n" + QString::fromStdString(history())), 10000);
        test::Wait::wait(50);
        REQUIRE(QuickLook::click(tray->consent()->window(), allow ? "allow" : "deny"));
        c->w()->requestActivate(); // both people are at the same screen here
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

const char* const kAll = R"({"enabled":true,"control":true,"macros":true})";

fleet::Macro macro(const std::string& json)
{
    std::string why;
    const auto m = fleet::Macro::parse(json, &why);
    REQUIRE_MESSAGE(m, why);
    return *m;
}

} // namespace

class TstDeskQuick
{
public:
    void cleanup() { keys::KeyRing::use(nullptr); }

    // What it lacks may be installed while the app runs, so the app looks again.
    void aDesktopThatIsPreparedLater()
    {
        Rig r(kAll, true, true, true, false);
        r.ask(true);
        const QString why = DesktopDesk::reasonText("view-unsupported");
        REQUIRE(why.contains("Prepare a Linux desktop for remote control"));
        UPDRAFT_TRY(r.desk()->problem() == why, 10000);
        REQUIRE(!r.tray->consent());
        r.prepared = true;
        test::Wait::wait(800);
        r.live(true);
    }

    // Windows takes Ctrl+Alt+Del from nobody but a service, so only where the agent's helper runs there is a button for it.
    void theKeysOnlyAServiceMayPress()
    {
        const auto shown = [](Rig& r)
        {
            return QuickLook::item(r.c->w(), "attention") && QuickLook::item(r.c->w(), "attention")->isVisible();
        };

        for (const bool helper : { false, true })
        {
            Borrowed::called = helper ? "windows-system" : "";
            Rig r(kAll);
            r.ask(true);
            r.consent(true);
            UPDRAFT_TRY(r.desk()->live() && r.pane()->hasPicture(), 10000);
            UPDRAFT_COMPARE(shown(r), helper);

            if (!helper)
            {
                continue;
            }

            UPDRAFT_COMPARE(QuickLook::unnamed(r.c->w()), QString());
            QuickLook::snapBoth(r.c->w(), "session-28-desktop-attention");
            REQUIRE(r.c->click("attention"));
            const auto pressed = [&](std::uint16_t usage)
            {
                const auto all = r.screen.injected();
                return std::any_of(all.begin(), all.end(),
                                   [&](const auto& i)
                                   {
                                       return i.event.kind == desk::InputEvent::Kind::Key && i.event.usage == usage &&
                                              i.event.down;
                                   });
            };

            UPDRAFT_TRY(pressed(0xE0) && pressed(0xE2) && pressed(0x4C), 5000);
        }

        Borrowed::called.clear();
    }

    void aControlSessionFromAskingToEnd()
    {
        Rig r(kAll);
        QQuickWindow* w = r.c->w();
        UPDRAFT_COMPARE(QuickLook::unnamed(w), QString());
        QuickLook::snapBoth(w, "session-20-desktop-ask");
        r.ask(true);
        UPDRAFT_TRY(r.tray->consent() != nullptr, 10000);
        UPDRAFT_COMPARE(r.tray->consent()->question(), QString("Let someone see and control this screen?"));
        REQUIRE_MESSAGE(
            r.tray->consent()->details().startsWith("Asked by Alex from IT. This computer checked their signature."),
            qPrintable(r.tray->consent()->details()));
        test::Wait::wait(50);
        REQUIRE(QuickLook::item(r.tray->consent()->window(), "deny")->hasActiveFocus());
        UPDRAFT_COMPARE(QuickLook::unnamed(r.tray->consent()->window()), QString());
        QuickLook::snapBoth(r.tray->consent()->window(), "desk-1-consent");
        REQUIRE(!r.screen.capturing()); // nothing before the person said yes
        UPDRAFT_TRY(r.pane()->text().contains("Waiting for"),
                    5000); // the machine may ask before this console has joined
        r.consent(true);
        UPDRAFT_TRY(r.desk()->live() && r.pane()->hasPicture(), 10000);
        UPDRAFT_TRY(r.tray->banner() && r.tray->banner()->text() == "Alex from IT sees and controls this screen", 5000);
        UPDRAFT_COMPARE(r.c->text("code"), r.tray->banner()->code());
        UPDRAFT_COMPARE(r.desk()->displays().size(), 2);
        UPDRAFT_COMPARE(QuickLook::unnamed(r.tray->banner()->window()), QString());
        r.tray->banner()->window()->hide(); // whatever hides it, it comes back
        UPDRAFT_TRY(r.tray->banner()->isVisible(), 3000);
        QuickLook::snapBoth(r.tray->banner()->window(), "desk-2-banner");
        w->requestActivate();
        UPDRAFT_TRY(r.item()->hasActiveFocus() && r.desk()->capturing(), 3000);
        REQUIRE(r.c->text("hint").startsWith("Your keyboard goes to Studio Mac"));

        r.clickScreen();
        r.key(Qt::Key_A);
        const auto has = [&](const std::function<bool(const desk::InputEvent&)>& f)
        {
            for (const auto& i : r.screen.injected())
            {
                if (f(i.event))
                {
                    return true;
                }
            }

            return false;
        };

        UPDRAFT_TRY(has(
                        [](const auto& e)
                        {
                            return e.kind == desk::InputEvent::Kind::Key && e.usage == 0x04 && !e.down;
                        }),
                    5000);
        REQUIRE(has(
            [](const auto& e)
            {
                return e.kind == desk::InputEvent::Kind::Move && std::abs(e.x - 0.5) < 0.01 &&
                       std::abs(e.y - 0.5) < 0.01;
            }));
        REQUIRE(has(
            [](const auto& e)
            {
                return e.kind == desk::InputEvent::Kind::Button && e.down;
            }));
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
        REQUIRE(QuickLook::click(r.tray->banner()->window(), "end")); // the person has the last word
        UPDRAFT_TRY(!r.desk()->live(), 5000);
        REQUIRE((r.screen.holdsNothing() && !r.screen.capturing()));
        UPDRAFT_TRY(r.tray->banner() == nullptr, 5000);
        UPDRAFT_COMPARE(r.c->text("problemText"), DesktopDesk::reasonText("ended-here"));
        UPDRAFT_TRY(r.history().find("someone at this machine ended it") != std::string::npos, 5000);
        const std::string h = r.history();
        REQUIRE_MESSAGE(h.find("Alex from IT: started (see and control this screen), allowed at this machine") !=
                            std::string::npos,
                        h);
        UPDRAFT_TRY(r.sink.bodies.filter("ended").size() == 1, 5000);
        UPDRAFT_COMPARE(r.sink.bodies.filter("started").size(), 1);
    }

    // While somebody controls it, the mouse and keyboard there wait; both sides see that, and each has a way to end it.
    void theirMouseAndKeyboardWait()
    {
        Rig r(kAll);
        QQuickWindow* w = r.c->w();
        r.ask(true);
        UPDRAFT_TRY(r.tray->consent() != nullptr, 10000);
        REQUIRE((r.tray->consent()->details().contains("Esc three times") &&
                 r.tray->consent()->details().contains("locked")));
        r.consent(true);
        UPDRAFT_TRY(r.desk()->live() && r.pane()->hasPicture(), 10000);
        REQUIRE((!r.c->shown("hold") && r.screen.useLocally())); // nothing was done yet
        r.clickScreen();
        UPDRAFT_TRY(r.c->shown("hold") && r.c->text("hold") == "Unlock their input", 10000);
        REQUIRE(!r.screen.useLocally());
        UPDRAFT_TRY(
            r.tray->banner() &&
                r.tray->banner()->text() ==
                    "Alex from IT controls this screen. Your mouse and keyboard are locked. Press Esc three times to end it.",
            5000);
        UPDRAFT_COMPARE(QuickLook::unnamed(w), QString());
        QuickLook::snapBoth(w, "session-29-desktop-hold");
        QuickLook::snapBoth(r.tray->banner()->window(), "desk-2-banner-hold");
        REQUIRE(r.c->click("hold"));
        UPDRAFT_TRY(r.c->text("hold") == "Lock their input" && r.screen.useLocally(), 5000);
        UPDRAFT_TRY(r.tray->banner()->text() == "Alex from IT sees and controls this screen", 5000);
        REQUIRE(r.c->click("hold"));
        UPDRAFT_TRY(!r.screen.useLocally(), 5000);

        for (int i = 0; i < 3; ++i)
        {
            for (const bool down : { true, false })
            {
                r.screen.pressLocally(0x29, down);
            }
        }

        REQUIRE(r.screen.useLocally());
        UPDRAFT_TRY(!r.desk()->live(), 5000);
        UPDRAFT_COMPARE(r.c->text("problemText"), DesktopDesk::reasonText("ended-here"));
        REQUIRE(r.screen.holdsNothing());

        Rig other(kAll); // a system that can't
        other.screen.cannotHold();
        other.ask(true);
        other.consent(true);
        UPDRAFT_TRY(other.desk()->live() && other.pane()->hasPicture(), 10000);
        other.clickScreen();
        UPDRAFT_TRY(other.c->shown("hold"), 10000);
        REQUIRE((!QuickLook::enabled(other.c->w(), "hold") && other.desk()->whyNotHold().contains("can't be locked")));
        UPDRAFT_COMPARE(other.tray->banner()->text(), QString("Alex from IT sees and controls this screen"));
    }

    void viewOnlyDeniedAndOwnersRefusal()
    {
        Rig r(R"({"enabled":true})");
        r.ask(true);
        UPDRAFT_TRY(r.c->problem() == DesktopDesk::reasonText("control-off"), 15000);
        REQUIRE(r.tray->consent() == nullptr);
        r.ask(false);
        r.consent(false);
        UPDRAFT_TRY(r.c->problem() == DesktopDesk::reasonText("denied"), 15000);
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
        UPDRAFT_TRY(r.c->problem() == DesktopDesk::reasonText("ended-by-viewer"), 5000);
        UPDRAFT_TRY(r.tray->banner() == nullptr, 5000);
        const std::string h = r.history();
        REQUIRE_MESSAGE(h.find("refused (control-off)") != std::string::npos, h);
        REQUIRE_MESSAGE(h.find("it was refused at this machine") != std::string::npos, h);
    }

    void aMachineWithAnotherKeyIsNotAsked()
    {
        Rig r(R"({"enabled":true,"ask":false})");
        r.poll.stop();
        test::TestMachines::swapKey(*r.server, r.c->machine.toStdString(), base::Crypto::generateKeyPair().publicKey);
        r.ask(false);
        UPDRAFT_TRY(r.c->shown("problemText"), 15000);
        REQUIRE_MESSAGE(r.c->problem().contains("does not follow from the one"), qPrintable(r.c->problem()));
        REQUIRE((!r.c->shown("verify") && !r.pane()->hasPicture() && r.tray->consent() == nullptr &&
                 r.tray->banner() == nullptr));
    }

    // Not to ask is the owner's choice; it is written down.
    void withoutAskingIsWrittenDown()
    {
        Rig r(R"({"enabled":true,"ask":false})");
        r.ask(false);
        UPDRAFT_TRY(r.desk()->live(), 15000);
        REQUIRE((r.tray->consent() == nullptr && !r.c->shown("verify")));
        UPDRAFT_TRY(r.tray->banner() && r.tray->banner()->isVisible(), 3000); // up even without asking
        UPDRAFT_TRY(r.history().find("without asking") != std::string::npos, 5000);
    }

    // Without a session: reviewed and signed in this window, then asked about at the machine.
    void aSentMacroAsksPausesAndEnds()
    {
        Rig r(kAll);
        REQUIRE(r.c->click("macros"));
        REQUIRE((!QuickLook::enabled(r.c->w(), "sendMacro") && r.c->text("sendMacroWhy").startsWith("Add a step")));
        r.desk()->macro()->load(macro(
            R"({"name":"Fill in the form","steps":[{"press":"shift"},{"wait":1500},{"release":"shift"},{"text":"hunter2"}]})"));
        REQUIRE(r.c->click("sendMacro"));
        test::Wait::wait(250);
        REQUIRE_MESSAGE(r.c->text("approveSummary").startsWith("Plays “Fill in the form” on Studio Mac"),
                        qPrintable(r.c->text("approveSummary")));
        REQUIRE(
            !QuickLook::item(r.c->console->window(), "approveSummary")); // here, and not in the console's own window
        QuickLook::snapBoth(r.c->w(), "session-22-macro-send");
        REQUIRE(r.c->click("yes"));
        UPDRAFT_TRY(r.tray->consent() != nullptr, 10000);
        UPDRAFT_COMPARE(r.tray->consent()->question(),
                        QString("Let the macro “Fill in the form” run on this computer?"));
        QuickLook::snapBoth(r.tray->consent()->window(), "desk-3-consent-macro");
        REQUIRE(r.screen.injected().empty());
        r.consent(true);
        UPDRAFT_TRY(!r.screen.injected().empty(), 5000);
        REQUIRE(r.tray->banner()->isVisible());
        test::Wait::wait(400);
        r.screen.useLocally();
        UPDRAFT_TRY(r.tray->banner()->paused(), 3000);
        REQUIRE(r.screen.holdsNothing());
        QuickLook::snapBoth(r.tray->banner()->window(), "desk-4-banner-paused");
        r.tray->banner()->window()->setProperty("still",
                                                1e9); // a click meant for End, where Continue has just appeared
        REQUIRE(QuickLook::click(r.tray->banner()->window(), "continue"));
        test::Wait::wait(1000);
        REQUIRE((r.tray->banner() && r.tray->banner()->paused()));
        r.tray->banner()->window()->setProperty("still", 0);
        REQUIRE(QuickLook::click(r.tray->banner()->window(), "continue"));
        UPDRAFT_TRY(r.tray->banner() == nullptr, 10000);
        UPDRAFT_TRY(r.history().find("4 of 4 steps") != std::string::npos, 5000);
        const std::string h = r.history();
        REQUIRE_MESSAGE(h.find("typed 7 characters") != std::string::npos, h);
        REQUIRE((h.find("hunter2") == std::string::npos && r.screen.holdsNothing() &&
                 r.sink.bodies.filter("hunter2").isEmpty()));
    }

    // Step by step, with no file and no session, in the smallest window.
    void aMacroIsMadeByHand()
    {
        Rig r(kAll);
        QQuickWindow* w = r.c->w();
        w->resize(w->minimumSize());
        REQUIRE(r.c->click("macros"));
        const auto add = [&](int kind)
        {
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
        REQUIRE((m && m->name == "By hand" && m->steps.size() == 3 && m->steps[0].toX == 0.625 &&
                 m->steps[1].text == "abc"));
        REQUIRE(QuickLook::enabled(w, "sendMacro"));
        QuickLook::snapBoth(w, "session-26-macro-text");
        REQUIRE(r.c->click("step1")); // a click on a row chooses it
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
        MacroForm* form = r.desk()->macro();
        QStringList what;

        for (const auto& row : form->steps()->rows())
        {
            what << row.value("what").toString() + ' ' + row.value("words").toString();
        }

        REQUIRE_MESSAGE((!what.filter("Click Left").isEmpty() && !what.filter("Key B").isEmpty()),
                        qPrintable(what.join('|')));
        REQUIRE(r.c->text("macroNote").contains("do not keep passwords in a macro"));
        QuickLook::snapBoth(r.c->w(), "session-23-macro-recorded");
        const std::size_t before = r.screen.injected().size();
        REQUIRE(r.c->click("play"));
        UPDRAFT_TRY(r.desk()->note().contains("It finished"), 10000);
        REQUIRE((r.screen.injected().size() > before && r.desk()->live())); // the session goes on
        const int steps = form->steps()->count();
        UPDRAFT_COMPARE(r.c->text("record"), QString("Record…")); // it would replace that one now
        REQUIRE(r.c->click("record"));
        UPDRAFT_COMPARE(r.desk()->sure()->title(), QString("Replace the macro?"));
        r.c->answer(false);
        REQUIRE((!r.desk()->recording() && form->steps()->count() == steps));
    }

    // The server chooses the names it shows, so it could swap two of them: the right key under another name is compared, on a console's first session too.
    void aMachineUnderAnotherNameIsComparedAgain()
    {
        Rig r(kAll);
        r.vouchAs("Lobby screen");
        REQUIRE((r.c->vouched("Lobby screen") && !r.c->vouched("Studio Mac")));
        r.live(true);
        REQUIRE((r.c->shown("verify") && !r.desk()->verified()));
        REQUIRE_MESSAGE(r.c->text("verifyText").startsWith("This machine was vouched for as “Lobby screen”"),
                        qPrintable(r.c->text("verifyText")));
        QuickLook::snapBoth(r.c->w(), "session-26-desktop-name");
        r.clickScreen();
        r.key(Qt::Key_A);
        test::Wait::wait(200);
        REQUIRE(r.screen.injected().empty());
        REQUIRE(r.c->click("match"));
        UPDRAFT_TRY(r.c->vouched("Studio Mac"), 5000); // and nobody else has to compare it
    }

    void aMachineVouchedForBeforeItHadANameIsComparedOnce()
    {
        Rig r(kAll);
        r.vouchAs({});
        r.live(true);
        REQUIRE((r.c->shown("verify") && !r.desk()->verified()));
        REQUIRE_MESSAGE(r.c->text("verifyText").startsWith("Nobody has vouched for the name of this machine."),
                        qPrintable(r.c->text("verifyText")));
        r.clickScreen();
        r.key(Qt::Key_A);
        test::Wait::wait(200);
        REQUIRE(r.screen.injected().empty());
        REQUIRE(r.c->click("match"));
        UPDRAFT_TRY(r.c->vouched("Studio Mac"), 5000);
        REQUIRE(r.c->click("end"));
        r.c->answer(true);
        UPDRAFT_TRY(r.tray->banner() == nullptr && !r.desk()->live(), 5000);
        r.live(true);
        REQUIRE((!r.c->shown("verify") && r.desk()->verified()));
    }

    // The first time, nobody has checked who answers: the picture may show, but nothing goes there and nothing is kept.
    void aMachineNobodyVouchedForIsComparedBeforeAnythingIsSent()
    {
        Rig r(kAll, true, true, false);
        r.ask(true);
        r.consent(true);
        UPDRAFT_TRY(r.c->shown("verify"), 10000); // when the codes differ
        REQUIRE(r.c->click("differ"));
        UPDRAFT_COMPARE(r.c->problem(), DesktopDesk::reasonText("codes-differ"));
        UPDRAFT_TRY(r.tray->banner() == nullptr && !r.desk()->live(), 5000);
        REQUIRE(!r.c->vouched());

        r.live(true);
        REQUIRE((r.c->shown("verify") && !r.desk()->verified()));
        const QString text = r.c->text("verifyText"), code = r.tray->banner()->code().mid(5);
        REQUIRE_MESSAGE((text.startsWith("Nobody has vouched for this machine.") && text.contains(code) &&
                         text.contains(QString::fromStdString(KeyFingerprint::of(r.key())))),
                        qPrintable(text));
        REQUIRE(r.c->click("macros"));
        REQUIRE((!r.desk()->capturing() && !QuickLook::enabled(r.c->w(), "record") &&
                 r.c->text("recordWhy") == "Compare the codes first."));
        UPDRAFT_COMPARE(QuickLook::unnamed(r.c->w()), QString());
        QuickLook::snapBoth(r.c->w(), "session-24-desktop-first");
        r.clickScreen();
        r.key(Qt::Key_A);
        test::Wait::wait(300);
        REQUIRE((r.screen.injected().empty() && !r.c->vouched()));
        REQUIRE(r.c->click("match"));
        REQUIRE((!r.c->shown("verify") && r.desk()->verified()));
        UPDRAFT_TRY(r.c->vouched(), 5000); // and nobody else has to compare it
        UPDRAFT_TRY(r.item()->hasActiveFocus(), 3000);
        r.key(Qt::Key_A);
        UPDRAFT_TRY(!r.screen.injected().empty(), 5000);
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
        QObject::connect(&quit, &ui::QuitSignals::quitRequested,
                         [&]
                         {
                             r.tray.reset();
                         }); // as leaving main() does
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
        UPDRAFT_TRY(r.screen.holdsNothing(), 3000); // the question has the keyboard now
        r.c->answer(true);
        UPDRAFT_TRY(r.c->w() == nullptr, 3000);
        UPDRAFT_TRY(r.tray->banner() == nullptr, 5000);
    }

    void theQuestionGoesWithTheSession()
    {
        Rig r(kAll);
        r.live(true);
        REQUIRE(r.c->click("end"));
        UPDRAFT_TRY(r.c->shown("yes"), 3000);
        REQUIRE(QuickLook::click(r.tray->banner()->window(), "end")); // the person there was faster
        UPDRAFT_TRY(!r.desk()->live(), 5000);
        UPDRAFT_TRY(!r.c->shown("yes"), 3000);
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
        const auto w =
            QuickLook::stage("Updraft.Fleet", "DeskPad", { 400, 300 }, { { "pane", QVariant::fromValue(&pane) } });
        QQuickItem* v = QuickLook::item(w.get(), "desk");
        REQUIRE(v);
        v->forceActiveFocus();
        std::vector<desk::InputEvent> sent;
        QObject::connect(&pane, &fleet_ui::DeskPane::input,
                         [&](const desk::InputEvent& e)
                         {
                             sent.push_back(e);
                         });
        QTest::keyClick(w.get(), Qt::Key_Tab); // stays here, and goes there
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
        desk::HeldInput held; // everything let go with the focus, and Esc not sent

        for (const auto& e : sent)
        {
            held.note(e);
            REQUIRE(e.usage != 0x29);
        }

        REQUIRE((sent.size() >= 2 && held.empty()));

        sent.clear();
        QTest::mouseDClick(w.get(), Qt::LeftButton, {}, { 200, 150 }); // two presses and two releases, not three
        const auto count = [&](bool down)
        {
            return std::count_if(sent.begin(), sent.end(),
                                 [&](const auto& e)
                                 {
                                     return e.kind == desk::InputEvent::Kind::Button && e.down == down;
                                 });
        };

        REQUIRE(v->hasActiveFocus());
        UPDRAFT_COMPARE(int(count(true)), 2);
        UPDRAFT_COMPARE(int(count(false)), 2);

        // One pointer: the other machine's, for as long as pictures answer.
        const auto blank = [&]
        {
            return v->cursor().shape() == Qt::BlankCursor;
        };

        QTest::mouseMove(w.get(), { 100, 80 });
        UPDRAFT_TRY(blank(), 1000);
        pane.setPicture(TestDesktop::pattern(400, 300, 0, 9));
        pane.setControl(false); // only watching: this one points
        REQUIRE(!blank());
        pane.setControl(true);
        REQUIRE(blank());
        QTest::mouseMove(w.get(), { 101, 80 });
        UPDRAFT_TRY(!blank(), 3000); // nothing came back
        pane.setPicture(TestDesktop::pattern(400, 300, 0, 0));
        REQUIRE(blank());
        pane.setText("Gone");
        REQUIRE(!blank());
        pane.setPicture(TestDesktop::pattern(400, 300, 0, 0));

        // A lighter session: their pointer comes by itself, and this computer's takes its looks.
        const auto arrow = std::make_shared<desk::Picture>(16, 16);
        std::fill_n(arrow->data(), 16 * arrow->stride(), std::uint8_t(0xFF));
        pane.setPointerApart(true);
        pane.setPointerLook(std::make_shared<desk::Pointer::Look>(desk::Pointer::Look
        {
            arrow,
            4,
            6
        }));
        QTest::mouseMove(w.get(), { 110, 85 });
        UPDRAFT_TRY(v->cursor().shape() == Qt::BitmapCursor, 1000);
        test::Wait::wait(1000); // no picture has to answer a movement
        UPDRAFT_COMPARE(int(v->cursor().shape()), int(Qt::BitmapCursor));
        pane.setPointerAt(true, 110 / 400.0 + 0.0005, 85 / 300.0); // where this hand put it, but for rounding
        UPDRAFT_COMPARE(int(v->cursor().shape()), int(Qt::BitmapCursor));
        pane.setPointerAt(true, 0.75, 0.75); // the person there moved it: it is drawn where it is
        REQUIRE(blank());
        QTest::mouseMove(w.get(), { 112, 85 }); // and follows this hand again
        UPDRAFT_TRY(v->cursor().shape() == Qt::BitmapCursor, 1000);
        pane.setPointerAt(false, 0.75, 0.75); // hidden there, as while typing
        REQUIRE(v->cursor().shape() != Qt::BitmapCursor);
        pane.setPointerApart(false);

        // A mouse that rests here is not sent again with every picture: the person there needs theirs, to press End.
        QTest::mouseMove(w.get(), { 120, 90 });
        QuickLook::settle();
        sent.clear();

        for (int i = 1; i < 5; ++i)
        {
            pane.setPicture(TestDesktop::pattern(400, 300, 0, i));
            QuickLook::settle();
            pane.move(QPointF(120, 90));
        }

        REQUIRE(sent.empty());
        pane.move(QPointF(121, 90));
        REQUIRE((sent.size() == 1 && sent[0].kind == desk::InputEvent::Kind::Move));

        pane.setPicture(TestDesktop::pattern(1600, 1200, 0, 0));
        UPDRAFT_COMPARE(v->width(), 400.0);
        pane.setFit(false);
        UPDRAFT_COMPARE(v->width(), 1600 / w->effectiveDevicePixelRatio());
    }

    // ---- the person at the machine ----

    void aCheckedNameIsShownAsOne()
    {
        const ui::DeskConsent c({ QStringLiteral("Alex from IT"), true, true, 5, {}, 0, 0, true, false });
        REQUIRE(c.details().startsWith("Asked by Alex from IT. This computer checked their signature."));
        // Wayland: the desktop's own question has a switch of its own for control, which is off
        REQUIRE(ui::DeskConsent({ QStringLiteral("Alex"), true, true, 5, {}, 0, 0, true, true })
                    .details()
                    .contains("Allow Remote Interaction"));
        REQUIRE(!ui::DeskConsent({ QStringLiteral("Alex"), true, false, 5, {}, 0, 0, true, true })
                     .details()
                     .contains("Allow Remote Interaction"));
        using ui::WindowPlatform; // the banner stays in front only as an X11 window
        UPDRAFT_COMPARE(WindowPlatform::of("wayland-0", ":0", ""), QByteArray("xcb;wayland"));
        UPDRAFT_COMPARE(WindowPlatform::of("wayland-0", "", ""), QByteArray());
        UPDRAFT_COMPARE(WindowPlatform::of("wayland-0", ":0", "wayland"), QByteArray());
        UPDRAFT_COMPARE(WindowPlatform::of("", ":0", ""), QByteArray());
        const ui::DeskConsent own({ QStringLiteral("Alex from IT"), false, true, 5, {}, 0, 0, true, false });
        REQUIRE(own.details().startsWith(
            "Asked by a program running under your account, which gives the name “Alex from IT”."));
    }

    void noAnswerIsNo()
    {
        ui::DeskConsent c({ QStringLiteral("A <b>name</b>"), true, true, 5, {}, 0, 0, true, false }, 1);
        c.show();
        REQUIRE(QuickLook::text(c.window(), "details").contains("<b>name</b>")); // as text
        UPDRAFT_TRY(!c.isVisible(), 5000);
        REQUIRE(c.unanswered());
        REQUIRE(!c.allowed());
        ui::DeskConsent esc({ QStringLiteral("A"), true, false, 5, {}, 0, 0, true, false });
        esc.show();
        test::Wait::wait(100);
        QuickLook::item(esc.window(), "allow")->forceActiveFocus();
        QTest::keyClick(esc.window(), Qt::Key_Return); // Return means no, wherever the keyboard is
        REQUIRE(!esc.isVisible());
        REQUIRE(!esc.allowed());
        REQUIRE(!esc.unanswered());
    }

    void anAgentOfTheUsersOwnAlwaysAsks()
    {
        Rig r(R"({"enabled":true,"ask":false})", true, false);
        r.ask(false);
        UPDRAFT_TRY(r.tray->consent() != nullptr, 10000);
        REQUIRE(r.tray->consent()->details().startsWith("Asked by a program running under your account"));

        { // all of it can be read, whatever its length
            test::Wait::wait(50);
            QQuickWindow* w = r.tray->consent()->window();
            const QQuickItem *d = QuickLook::item(w, "details"), *deny = QuickLook::item(w, "deny");
            REQUIRE((d->height() >= d->implicitHeight() && !d->property("truncated").toBool()));
            REQUIRE(d->mapToScene({ 0, d->height() }).y() < deny->mapToScene({}).y());
            REQUIRE(deny->mapToScene({ 0, deny->height() }).y() < w->height());
        }

        QuickLook::snapBoth(r.tray->consent()->window(), "desk-5-consent-own-account");
        REQUIRE(!r.screen.capturing());
        r.consent(false);
        UPDRAFT_TRY(r.c->problem() == DesktopDesk::reasonText("denied"), 15000);
    }

    void aFakeAgentGetsNothingWithoutThePerson()
    {
        desk_relay::RelayServer::Options ro;
        ro.agentKey = "x";
        ro.viewerKey = "y";
        desk_relay::RelayServer relay(ro);
        std::string why;
        REQUIRE_MESSAGE(relay.start(&why), why);

        const std::string url = "ws://127.0.0.1:" + std::to_string(relay.port());
        for (const bool withCommand : { false, true })
        {
            test::TempDir dir;
            const std::string session = fleet::DesktopGrant::newSession();
            relay.allow(session, base::Time::now() + std::chrono::minutes(5));
            const auto keys = desk::Handshake::KeyPair::make();
            const auto machineKey = base::Crypto::generateKeyPair();
            const test::Operator liar =
                test::Operator::everything("Alex from IT"); // a fleet it made up, with the real admin's name in it

            fleet::DesktopGrant g
            {
                {
                    session,
                    480,
                    keys.publicKey,
                    url
                },
                fleet::DesktopGrant::Scope::Control
            };

            const auto built = fleet::CommandBuilder::buildDesktop(g, std::string(32, 'a'), base::Time::now(), 0, 15);
            REQUIRE_MESSAGE(built.command, built.error);
            const std::string id = withCommand ? built.command->id : "evil";
            io::QtReactor reactor;
            int answers = 0;
            ipc::Server evil(
                reactor,
                [&](const std::string& m, const base::Json& p)
                {
                    base::Json r = base::Json::Object{};

                    if (m == "deskAnswer")
                    {
                        ++answers;
                    }

                    if (m == "deskHello")
                    {
                        base::Json
                            o; // the proof's loose fields, and in the second round a command signed with a key of its own
                        o.set("id", id)
                            .set("operator", "Nobody")
                            .set("minutes", 480)
                            .set("ask", false)
                            .set("fps", 60)
                            .set("macros", true)
                            .set("stage", "offered")
                            .set("kind", "session")
                            .set("scope", "control")
                            .set("session", session)
                            .set("viewer_key", base::Crypto::toBase64(keys.publicKey))
                            .set("relay", url)
                            .set("machine", std::string(32, 'a'))
                            .set("config", "/etc/updraft/agent.json");

                        if (withCommand)
                        {
                            o.set("command", test::Operators::sign(*built.command, liar))
                                .set("trust", *base::Json::parse(test::Operators::fleet({ &liar }).json()));
                        }

                        r.set("offer", o);
                    }

                    if (m == "deskSign")
                    {
                        const auto hk = base::Crypto::fromBase64(p["key"].asString(), 32);
                        r.set("machine_key", base::Crypto::toBase64(machineKey.publicKey))
                            .set("ticket", fleet::RelayTicket::agent("x", session))
                            .set("signature", base::Crypto::toBase64(
                                                  Signature::make(DocumentKind::Session,
                                                                  fleet::SessionProof::text(session, keys.publicKey,
                                                                                            *hk, std::string(32, 'a')),
                                                                  machineKey.secretKey)
                                                      ->signature));
                    }

                    return ipc::Reply::ok(r);
                });
            REQUIRE_MESSAGE(evil.listen(dir.filePath("a-desk"), false, &why), why);
            TestDesktop* d = nullptr;
            ui::DeskController::Options t;
            t.helloMs = 100;
            t.desktop = [&]
            {
                auto x = std::make_unique<TestDesktop>(TestDesktop::Options
                {
                    320,
                    200,
                    1,
                    30,
                    true
                });
                d = x.get();
                return x;
            };

            Sink sink;
            QSettings prefs(QString::fromStdString(dir.filePath("p.ini")), QSettings::IniFormat);
            notify::Notifier notifier(&sink, &prefs);

            for (const auto& c : ui::TrayController::notificationCategories())
            {
                notifier.addCategory(c);
            }

            ui::DeskController tray({ QString::fromStdString(dir.filePath("a")) }, &notifier, t);
            tray.start();

            if (withCommand)
            {
                UPDRAFT_TRY(tray.consent() != nullptr, 5000); // it can only ask, like any program with a window
            }
            else
            {
                UPDRAFT_TRY(answers > 0 && sink.bodies.filter("was refused").size() == 1, 5000);
            }

            test::Wait::wait(700);
            REQUIRE(tray.banner() == nullptr);
            REQUIRE((d && !d->isOpen() && !d->capturing() && d->injected().empty()));

            if (withCommand)
            {
                const QString said = tray.consent()->details();
                REQUIRE_MESSAGE((said.startsWith("Asked by a program running under your account") &&
                                 said.contains("cannot be verified")),
                                qPrintable(said));
                REQUIRE(!said.contains("checked their signature"));
            }
            else
            {
                REQUIRE(tray.consent() == nullptr);
            }
        }
    }

    void aStrangersSocketIsLeftAlone()
    {
        test::TempDir dir;
        io::QtReactor reactor;
        int calls = 0;
        std::string why;
        ipc::Server evil(reactor,
                         [&](const std::string&, const base::Json&)
                         {
                             ++calls;
                             return ipc::Reply::ok();
                         });
        REQUIRE(evil.listen(dir.filePath("a-desk"), false, &why));
        ui::DeskController::Options t;
        t.helloMs = 50;
        t.desktop = []
        {
            return std::make_unique<TestDesktop>();
        };

        t.serverLookup = [](std::intptr_t)
        {
            ipc::Peer p;
            p.known = true;
            p.uid = 4242;
            return p;
        };

        ui::DeskController tray({ QString::fromStdString(dir.filePath("a")) }, nullptr, t);
        tray.start();
        test::Wait::wait(500);
        UPDRAFT_COMPARE(calls, 0);
    }

    void aBannerOnEveryScreen()
    {
        ui::DeskBanners b;
        const auto screens = QGuiApplication::screens();
        UPDRAFT_COMPARE(b.all().size(), screens.size());

        if (const int want = qEnvironmentVariableIntValue("UPDRAFT_TEST_SCREENS"))
        {
            UPDRAFT_COMPARE(int(screens.size()), want);
        }

        b.say("Shown");
        b.setCode("123456");
        b.present();

        for (qsizetype i = 0; i < screens.size(); ++i)
        {
            const ui::DeskBanner* one = b.all().at(i);
            REQUIRE(one->isVisible());
            REQUIRE(screens[i]->geometry().contains(one->window()->geometry().center()));
            UPDRAFT_COMPARE(one->code(), QString("Code 123 456"));
        }

        int ends = 0;
        QObject::connect(&b, &ui::DeskBanners::endRequested,
                         [&]
                         {
                             ++ends;
                         });
        REQUIRE(QuickLook::click(b.all().last()->window(), "end")); // any of them ends it
        UPDRAFT_COMPARE(ends, 1);
        b.hide();
        test::Wait::wait(1200);

        for (const ui::DeskBanner* one : b.all())
        {
            REQUIRE(!one->isVisible()); // and stays away once it is over
        }
    }
};

UPDRAFT_CASE(TstDeskQuick, aDesktopThatIsPreparedLater)
UPDRAFT_CASE(TstDeskQuick, theKeysOnlyAServiceMayPress)
UPDRAFT_CASE(TstDeskQuick, aControlSessionFromAskingToEnd)
UPDRAFT_CASE(TstDeskQuick, viewOnlyDeniedAndOwnersRefusal)
UPDRAFT_CASE(TstDeskQuick, aMachineWithAnotherKeyIsNotAsked)
UPDRAFT_CASE(TstDeskQuick, withoutAskingIsWrittenDown)
UPDRAFT_CASE(TstDeskQuick, aSentMacroAsksPausesAndEnds)
UPDRAFT_CASE(TstDeskQuick, aMacroIsMadeByHand)
UPDRAFT_CASE(TstDeskQuick, recordingFillsTheListAndPlays)
UPDRAFT_CASE(TstDeskQuick, aMachineUnderAnotherNameIsComparedAgain)
UPDRAFT_CASE(TstDeskQuick, aMachineVouchedForBeforeItHadANameIsComparedOnce)
UPDRAFT_CASE(TstDeskQuick, aMachineNobodyVouchedForIsComparedBeforeAnythingIsSent)
UPDRAFT_CASE(TstDeskQuick, aSignalLetsGo)
UPDRAFT_CASE(TstDeskQuick, closingAsksAndLetsGo)
UPDRAFT_CASE(TstDeskQuick, theQuestionGoesWithTheSession)
UPDRAFT_CASE(TstDeskQuick, withoutARelayItSaysSo)
UPDRAFT_CASE(TstDeskQuick, keysAndTheWayBack)
UPDRAFT_CASE(TstDeskQuick, aCheckedNameIsShownAsOne)
UPDRAFT_CASE(TstDeskQuick, noAnswerIsNo)
UPDRAFT_CASE(TstDeskQuick, anAgentOfTheUsersOwnAlwaysAsks)
UPDRAFT_CASE(TstDeskQuick, aFakeAgentGetsNothingWithoutThePerson)
UPDRAFT_CASE(TstDeskQuick, aStrangersSocketIsLeftAlone)
UPDRAFT_CASE(TstDeskQuick, aBannerOnEveryScreen)
UPDRAFT_CASE(TstDeskQuick, theirMouseAndKeyboardWait)
