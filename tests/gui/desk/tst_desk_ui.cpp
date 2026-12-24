// Screen sharing end to end with real parts and a made-up screen: the console's Desktop window, the fleet server with
// its relay, an agent with its owner's settings, and the tray app's consent and banner. The screen is the test
// desktop's moving pattern and its input only a list: no real screen, mouse or keyboard is touched.
// UPDRAFT_SCREENSHOTS=<dir> saves the windows in light and dark mode.
#include "../support/GuiTestNetwork.h"
#include "../support/Snap.h"
#include "../support/QuickLook.h"

#include "FleetServer.h"
#include "TestMachines.h"
#include "updraft/agent/AgentService.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/desk/TestDesktop.h"
#include "updraft/fleet_ui/DesktopWindow.h"
#include "updraft/fleet_ui/DesktopDesk.h"
#include "updraft/fleet_ui/MachinesPage.h"
#include "updraft/desk_relay/RelayServer.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/keys/KnownFleet.h"
#include "updraft/keys/MachineDesk.h"
#include "updraft/model/Signatures.h"
#include "updraft/ui/DeskController.h"
#include "updraft/ui/QuitSignals.h"
#include "updraft/ui/TrayController.h"

#include "Test.h"
#include "TestUtil.h"
#include "Me.h"
#include "Vouching.h"

#include <QAbstractButton>
#include <QApplication>
#include <QElapsedTimer>
#include <QTest>

#ifndef _WIN32
#include <csignal>
#endif

using namespace updraft;
using desk::TestDesktop;
using fleet_ui::DesktopDesk;
using fleet_ui::DesktopWindow;
using updraft::test::QuickLook;
using fleet_ui::DeskView;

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
    test::Me me;
    QSettings settings{QString::fromStdString(dir.filePath("console.ini")), QSettings::IniFormat};
    QSettings traySettings{QString::fromStdString(dir.filePath("tray.ini")), QSettings::IniFormat};
    Sink sink;
    notify::Notifier notifier{&sink, &traySettings};
    std::unique_ptr<FleetServer> server;
    std::unique_ptr<test::TestNetwork> net;
    std::unique_ptr<agent::AgentService> agent;
    std::unique_ptr<ui::DeskController> tray;
    std::unique_ptr<fleet_ui::QtFleetClient> client;
    std::unique_ptr<DesktopWindow> window;
    TestDesktop screen{TestDesktop::Options{960, 540, 2, 60, true}};   // outlives the controller, to be looked at afterwards
    std::atomic<TestDesktop *> desktop{nullptr};                         // set once the controller has it
    QString keyFile;
    QTimer poll;

    // `vouched`: somebody of the fleet has said that this key is the machine's. `system`: the tray app is told that the system serves the agent's socket, as it does a machine-wide agent's.
    explicit Rig(const std::string &desktopSettings, bool relay = true, bool system = true, bool vouched = true)
    {
        for (const auto &c : ui::TrayController::notificationCategories()) notifier.addCategory(c);
        keyFile = QString::fromStdString(dir.filePath("publisher.key"));
        REQUIRE(base::Fs::writeFileAtomic(keyFile.toStdString(), base::Crypto::toBase64(me.who.pair.secretKey), base::Fs::Access::Private));
        FleetServer::Options o;
        o.adminToken = "admin-token";
        if (relay) o.desk.port = 0;
        me.serve(dir.filePath("updates"), &o);
        server = std::make_unique<FleetServer>(o);
        std::string err;
        REQUIRE_MESSAGE(server->start(&err), err); updraft::test::TestMachines::of(*server);
        const std::string url = "http://127.0.0.1:" + std::to_string(server->port());

        const std::string config = R"({"scope":"user","policy_repo":"a/b","github_api":"http://127.0.0.1:1","machine_id":"m1","platform":"macos-arm64","root_certificate":")" +
            me.rootText() + R"(","state_dir":")" + dir.filePath("state") + R"(","ipc_name":")" + dir.filePath("a") +
            R"(","report":{"url":")" + url + R"(/v1/report","commands":true},"desktop":)" + desktopSettings + "}";
        auto c = agent::AgentConfig::fromJson(config, &err);
        REQUIRE_MESSAGE(c, err);
        c->startupDelayMs = 1000000;
        updraft::test::TestMachines::letIn(*server, c->stateDir);
        c->allowForeignTarget = true;
        net = std::make_unique<test::TestNetwork>(*c);
        agent = std::make_unique<agent::AgentService>(*c, agent::ServiceIo{net->reactor(), net->http(), {}});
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

        client = std::make_unique<fleet_ui::QtFleetClient>();
        UPDRAFT_COMPARE(client->setServer(QUrl(QString::fromStdString(url)), "admin-token"), QString());
        machine = QString::fromStdString(agent->engine().machineId());
        window = std::make_unique<DesktopWindow>(client.get(), machine, QStringLiteral("Studio Mac"), &settings);
        window->keyEdit()->setText(keyFile);
        window->show();
        me.saveKey();
        // a report every now and then, as the agent's own timer would
        QObject::connect(&poll, &QTimer::timeout, [this] { agent->engine().checkNow(); });
        poll.start(300);
        UPDRAFT_TRY(desktop.load() != nullptr, 5000);
        if (vouched) vouch();
        test::Wait::wait(500);   // one hello with the desktop in it
    }
    ~Rig()
    {
        poll.stop();
        window.reset();
        tray.reset();
    }
    std::string vouch(const std::string &name = "Studio Mac") { return test::Vouching::by(me.fleet, me.who, *server, machine.toStdString(), name); }
    // What a console that checks for itself makes of the machine now.
    certs::EnrolledMachine::Standing standing()
    {
        const auto r = test::Fetch::run("GET", "http://127.0.0.1:" + std::to_string(server->port()) + "/admin/enrolment", "admin-token", {});
        const auto all = keys::MachineDesk(keys::KeyRing::shared(), keys::KnownFleet::shared()).read(base::Json::parse(r.body).value_or(base::Json()));
        REQUIRE_MESSAGE(all.size() == 1, r.body);
        return all[0].standing;
    }
    void ask(bool control)
    {
        window->scopeBox()->setCurrentIndex(control ? 1 : 0);
        window->startButton()->click();
    }
    void consent(bool allow)
    {
        UPDRAFT_TRY(tray->consent() != nullptr, 10000);
        test::Wait::wait(50);
        REQUIRE(QuickLook::click(tray->consent()->window(), allow ? "allow" : "deny"));
    }
    std::string history() const
    {
        std::string all;
        const base::Json events = agent->engine().history(1000);
        for (const base::Json &e : events.array()) all += e["message"].asString() + "\n";
        return all;
    }
    QString machine;
};

const char *const kAll = R"({"enabled":true,"control":true,"macros":true})";

QPalette darkPalette()
{
    QPalette p;
    p.setColor(QPalette::Window, QColor(0x1e, 0x1e, 0x1e));
    p.setColor(QPalette::WindowText, QColor(0xef, 0xef, 0xef));
    p.setColor(QPalette::Base, QColor(0x19, 0x19, 0x19));
    p.setColor(QPalette::Text, QColor(0xef, 0xef, 0xef));
    p.setColor(QPalette::Button, QColor(0x2a, 0x2a, 0x2a));
    p.setColor(QPalette::ButtonText, QColor(0xef, 0xef, 0xef));
    p.setColor(QPalette::Highlight, QColor(0x33, 0x8c, 0xed));
    p.setColor(QPalette::PlaceholderText, QColor(0x9c, 0x9c, 0x9c));
    return p;
}

void snapBoth(QWidget *w, const QString &name)
{
    const QPalette before = qApp->palette();
    test::Wait::wait(200);
    test::snap(w, name + "-light", false);
    qApp->setPalette(darkPalette());
    test::Wait::wait(60);
    test::snap(w, name + "-dark", false);
    qApp->setPalette(before);
    test::Wait::wait(30);
}

void everythingIsNamed(QWidget *w)
{
    for (auto *b : w->findChildren<QAbstractButton *>()) REQUIRE_MESSAGE(!(b->accessibleName() + b->text()).trimmed().isEmpty(), qPrintable(b->metaObject()->className()));
    for (auto *c : w->findChildren<QComboBox *>()) REQUIRE(!c->accessibleName().isEmpty());
    for (auto *s : w->findChildren<QAbstractSpinBox *>()) REQUIRE(!s->accessibleName().isEmpty());
    for (auto *t : w->findChildren<QPlainTextEdit *>()) REQUIRE(!t->accessibleName().isEmpty());
    for (auto *v : w->findChildren<DeskView *>()) REQUIRE(!v->accessibleName().isEmpty());
}

} // namespace

class TstDeskUi {
public:
    void cleanup() { qApp->setPalette(QPalette()); }

    void aControlSessionFromAskingToEnd()
    {
        Rig r(kAll);
        everythingIsNamed(r.window.get());
        snapBoth(r.window.get(), "fleet-20-desktop-ask");
        r.ask(true);
        UPDRAFT_TRY(r.tray->consent() != nullptr, 10000);
        ui::DeskConsent *c = r.tray->consent();
        UPDRAFT_COMPARE(c->question(), QString("Let someone see and control this screen?"));
        REQUIRE_MESSAGE(c->details().startsWith("Asked by Alex from IT. This computer checked their signature."), qPrintable(c->details()));
        test::Wait::wait(50);
        REQUIRE(QuickLook::item(c->window(), "deny")->hasActiveFocus());
        UPDRAFT_COMPARE(QuickLook::unnamed(c->window()), QString());
        REQUIRE(!r.screen.capturing());                       // nothing before the person said yes
        QuickLook::snapBoth(c->window(), "desk-1-consent");
        REQUIRE(QuickLook::click(c->window(), "allow"));
        UPDRAFT_TRY(r.tray->banner() != nullptr && r.tray->banner()->isVisible(), 2000);
        UPDRAFT_TRY(r.window->live() && r.window->view()->hasPicture(), 10000);
        UPDRAFT_TRY(r.tray->banner()->text() == "Alex from IT sees and controls this screen", 5000);

        UPDRAFT_COMPARE(r.window->codeLabel()->text(), r.tray->banner()->code());
        REQUIRE(r.window->codeLabel()->text().startsWith("Code "));
        UPDRAFT_COMPARE(r.window->displayBox()->count(), 2);
        UPDRAFT_COMPARE(QuickLook::unnamed(r.tray->banner()->window()), QString());
        r.tray->banner()->window()->hide();                               // whatever hides it, it comes back
        UPDRAFT_TRY(r.tray->banner()->isVisible(), 3000);
        QuickLook::snapBoth(r.tray->banner()->window(), "desk-2-banner");

        DeskView *v = r.window->view();
        QTest::mouseMove(v, v->rect().center());
        QTest::mouseClick(v, Qt::LeftButton, {}, v->rect().center());
        QTest::keyClick(v, Qt::Key_A);
        const auto has = [&](const std::function<bool(const desk::InputEvent &)> &f) {
            for (const auto &i : r.screen.injected()) if (f(i.event)) return true;
            return false;
        };
        UPDRAFT_TRY(has([](const auto &e) { return e.kind == desk::InputEvent::Kind::Key && e.usage == 0x04 && !e.down; }), 5000);
        REQUIRE(has([](const auto &e) { return e.kind == desk::InputEvent::Kind::Move && std::abs(e.x - 0.5) < 0.01 && std::abs(e.y - 0.5) < 0.01; }));
        REQUIRE(has([](const auto &e) { return e.kind == desk::InputEvent::Kind::Button && e.down; }));
        UPDRAFT_TRY(r.window->statsLabel()->text().contains("fps"), 5000);
        test::Wait::wait(1200);
        r.window->macrosButton()->setChecked(true);
        r.window->macroText()->setPlainText(QStringLiteral("{\"name\": \"Save\", \"steps\": [\n  {\"key\": \"ctrl+s\"},\n  {\"wait\": 300},\n  {\"text\": \"licence\"}\n]}"));
        r.window->checkButton()->click();
        REQUIRE(r.window->macroNote()->text().startsWith("Valid: 3 steps"));
        everythingIsNamed(r.window.get());
        snapBoth(r.window.get(), "fleet-21-desktop-live");

        QTest::keyPress(v, Qt::Key_Shift);
        UPDRAFT_TRY(!r.screen.holdsNothing(), 3000);
        REQUIRE(QuickLook::click(r.tray->banner()->window(), "end"));                 // the person has the last word
        UPDRAFT_TRY(!r.window->live(), 5000);
        REQUIRE(r.screen.holdsNothing());
        REQUIRE(!r.screen.capturing());
        UPDRAFT_TRY(r.tray->banner() == nullptr, 5000);
        UPDRAFT_COMPARE(r.window->problem()->text(), DesktopDesk::reasonText("ended-here"));
        UPDRAFT_TRY(r.history().find("Alex from IT: ended") != std::string::npos, 5000);
        const std::string h = r.history();
        REQUIRE_MESSAGE(h.find("Alex from IT: started (see and control this screen), allowed at this machine") != std::string::npos, h);
        REQUIRE_MESSAGE(h.find("someone at this machine ended it") != std::string::npos, h);
        UPDRAFT_TRY(r.sink.bodies.filter("ended").size() == 1, 5000);
        REQUIRE(r.sink.bodies.filter("started").size() == 1);
    }

    void viewOnlyDeniedAndOwnersRefusal()
    {
        Rig r(R"({"enabled":true})");
        r.ask(true);
        UPDRAFT_TRY(r.window->problem()->text() == DesktopDesk::reasonText("control-off"), 15000);
        REQUIRE(r.tray->consent() == nullptr);
        r.ask(false);
        r.consent(false);
        UPDRAFT_TRY(r.window->problem()->text() == DesktopDesk::reasonText("denied"), 15000);
        REQUIRE(r.tray->banner() == nullptr);
        r.ask(false);
        r.consent(true);
        UPDRAFT_TRY(r.window->view()->hasPicture(), 10000);
        QTest::mouseClick(r.window->view(), Qt::LeftButton);
        QTest::keyClick(r.window->view(), Qt::Key_A);
        test::Wait::wait(200);
        REQUIRE(r.screen.injected().empty());
        REQUIRE(!r.window->playButton()->isEnabled());
        r.window->endButton()->click();
        UPDRAFT_TRY(r.window->problem()->text() == DesktopDesk::reasonText("ended-by-viewer"), 5000);
        UPDRAFT_TRY(r.tray->banner() == nullptr, 5000);
        const std::string h = r.history();
        REQUIRE_MESSAGE(h.find("refused (control-off)") != std::string::npos, h);
        REQUIRE_MESSAGE(h.find("it was refused at this machine") != std::string::npos, h);
    }

    // The server names another key than the one somebody vouched for: no session is asked for, and there is nothing to click past it.
    void aMachineWithAnotherKeyIsNotAsked()
    {
        Rig r(R"({"enabled":true,"ask":false})");
        r.poll.stop();
        test::TestMachines::swapKey(*r.server, r.machine.toStdString(), base::Crypto::generateKeyPair().publicKey);
        r.ask(false);
        UPDRAFT_TRY(r.window->problem()->isVisible(), 15000);
        REQUIRE_MESSAGE(r.window->problem()->text().contains("does not follow from the one"), qPrintable(r.window->problem()->text()));
        REQUIRE((!r.window->verifyBar()->isVisible() && !r.window->view()->hasPicture()));
        snapBoth(r.window.get(), "fleet-22-desktop-changed-key");
        UPDRAFT_COMPARE(r.client->commands().size(), qsizetype(0));
        REQUIRE((r.tray->consent() == nullptr && r.tray->banner() == nullptr));
    }

    // Not to ask is the owner's choice; it is written down.
    void withoutAskingIsWrittenDown()
    {
        Rig r(R"({"enabled":true,"ask":false})");
        r.ask(false);
        UPDRAFT_TRY(r.window->live(), 15000);
        REQUIRE(r.tray->consent() == nullptr);
        UPDRAFT_TRY(r.tray->banner() && r.tray->banner()->isVisible(), 3000);   // up even without asking
        UPDRAFT_TRY(r.history().find("without asking") != std::string::npos, 5000);
    }

    void aPushedMacroAsksPausesAndEnds()
    {
        Rig r(kAll);
        r.window->macroText()->setPlainText(R"({"name":"Fill in the form","steps":[{"press":"shift"},{"wait":1500},{"release":"shift"},{"text":"hunter2"}]})");
        r.window->pushButton()->click();
        UPDRAFT_TRY(r.tray->consent() != nullptr, 10000);
        UPDRAFT_COMPARE(r.tray->consent()->question(), QString("Let the macro “Fill in the form” run on this computer?"));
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
        r.tray->banner()->window()->setProperty("still", 1e9);   // a click meant for End, where Continue has just appeared
        REQUIRE(QuickLook::click(r.tray->banner()->window(), "continue"));
        test::Wait::wait(300);
        REQUIRE((r.tray->banner() && r.tray->banner()->paused()));
        r.tray->banner()->window()->setProperty("still", 0);
        REQUIRE(QuickLook::click(r.tray->banner()->window(), "continue"));
        UPDRAFT_TRY(r.tray->banner() == nullptr, 10000);
        UPDRAFT_TRY(r.history().find("4 of 4 steps") != std::string::npos, 5000);
        const std::string h = r.history();
        REQUIRE_MESSAGE(h.find("typed 7 characters") != std::string::npos, h);
        REQUIRE(h.find("hunter2") == std::string::npos);
        REQUIRE(r.sink.bodies.filter("hunter2").isEmpty());
        REQUIRE(r.screen.holdsNothing());
    }

    void recordingBecomesText()
    {
        Rig r(kAll);
        r.ask(true);
        r.consent(true);
        UPDRAFT_TRY(r.window->live() && r.window->view()->hasPicture(), 10000);
        r.window->recordButton()->click();
        QTest::mouseMove(r.window->view(), r.window->view()->rect().center());
        QTest::mouseClick(r.window->view(), Qt::LeftButton, {}, r.window->view()->rect().center());
        QTest::keyClick(r.window->view(), Qt::Key_B);
        r.window->recordButton()->click();
        const QString text = r.window->macroText()->toPlainText();
        REQUIRE_MESSAGE((text.contains("\"click\":\"left\"") && text.contains("\"key\":\"b\"")), qPrintable(text));
        const std::size_t before = r.screen.injected().size();
        r.window->playButton()->click();
        UPDRAFT_TRY(r.window->macroNote()->text().contains("It finished"), 10000);
        REQUIRE(r.screen.injected().size() > before);
        REQUIRE(r.window->live());                              // the session goes on
    }

    // The server chooses the names it shows: the right key under another name is compared again.
    void aMachineUnderAnotherNameIsComparedAgain()
    {
        Rig r(kAll);
        r.vouch({});                                                 // before it had a name
        r.ask(true);
        r.consent(true);
        UPDRAFT_TRY(r.window->live(), 15000);
        REQUIRE((r.window->verifyBar()->isVisible() && !r.window->verified()));
        REQUIRE_MESSAGE(r.window->verifyText()->text().startsWith("Nobody has vouched for the name of this machine."), qPrintable(r.window->verifyText()->text()));
        QTest::keyClick(r.window->view(), Qt::Key_A);
        test::Wait::wait(200);
        REQUIRE(r.screen.injected().empty());
        r.window->matchButton()->click();
        r.window->endButton()->click();
        UPDRAFT_TRY(r.tray->banner() == nullptr && !r.window->live(), 5000);
        r.ask(true);
        r.consent(true);
        UPDRAFT_TRY(r.window->live(), 15000);
        REQUIRE((!r.window->verifyBar()->isVisible() && r.window->verified()));
    }

    void aCheckedNameIsShownAsOne()
    {
        const ui::DeskConsent c({QStringLiteral("Alex from IT"), true, true, 5, {}, 0, 0, true, false});
        REQUIRE(c.details().startsWith("Asked by Alex from IT. This computer checked their signature."));
        const ui::DeskConsent own({QStringLiteral("Alex from IT"), false, true, 5, {}, 0, 0, true, false});
        REQUIRE(own.details().startsWith("Asked by a program running under your account, which gives the name “Alex from IT”."));
    }

    void noAnswerIsNo()
    {
        ui::DeskConsent c({QStringLiteral("A <b>name</b>"), true, true, 5, {}, 0, 0, true, false}, 1);
        c.show();
        REQUIRE(QuickLook::text(c.window(), "details").contains("<b>name</b>"));   // as text
        UPDRAFT_TRY(!c.isVisible(), 5000);
        REQUIRE(c.unanswered());
        REQUIRE(!c.allowed());
        ui::DeskConsent esc({QStringLiteral("A"), true, false, 5, {}, 0, 0, true, false});
        esc.show();
        test::Wait::wait(100);
        QuickLook::item(esc.window(), "allow")->forceActiveFocus();
        QTest::keyClick(esc.window(), Qt::Key_Return);          // Return means no, wherever the keyboard is
        REQUIRE(!esc.isVisible());
        REQUIRE(!esc.allowed());
        REQUIRE(!esc.unanswered());
    }

    // Nobody has vouched for the machine: the picture may show, but nothing goes there until the operator has compared, and that vouches for it.
    void aMachineNobodyVouchedForIsComparedBeforeAnythingIsSent()
    {
        using Standing = certs::EnrolledMachine::Standing;
        Rig r(kAll, true, true, false);
        std::string key;
        UPDRAFT_TRY(!(key = test::TestMachines::keyOf(*r.server, r.machine.toStdString())).empty(), 20000);
        r.ask(true);
        r.consent(true);
        UPDRAFT_TRY(r.window->verifyBar()->isVisible(), 10000);  // when the codes differ
        r.window->differButton()->click();
        UPDRAFT_COMPARE(r.window->problem()->text(), DesktopDesk::reasonText("codes-differ"));
        UPDRAFT_TRY(r.tray->banner() == nullptr && !r.window->live(), 5000);
        REQUIRE(r.standing() == Standing::Open);

        r.ask(true);
        r.consent(true);
        UPDRAFT_TRY(r.window->live() && r.window->view()->hasPicture(), 10000);
        REQUIRE((r.window->verifyBar()->isVisible() && !r.window->verified()));
        const QString text = r.window->verifyText()->text(), code = r.tray->banner()->code().mid(5);
        REQUIRE_MESSAGE((text.startsWith("Nobody has vouched for this machine.") && text.contains(code) && text.contains(QString::fromStdString(KeyFingerprint::of(key)))), qPrintable(text));
        everythingIsNamed(r.window.get());
        snapBoth(r.window.get(), "fleet-23-desktop-first");
        REQUIRE(!r.window->view()->capturing());
        REQUIRE((!r.window->playButton()->isEnabled() && !r.window->recordButton()->isEnabled()));
        QTest::mouseClick(r.window->view(), Qt::LeftButton);
        QTest::keyClick(r.window->view(), Qt::Key_A);
        test::Wait::wait(300);
        REQUIRE(r.screen.injected().empty());
        r.window->matchButton()->click();
        REQUIRE((!r.window->verifyBar()->isVisible() && r.window->verified()));
        QTest::keyClick(r.window->view(), Qt::Key_A);
        UPDRAFT_TRY(!r.screen.injected().empty(), 5000);
        UPDRAFT_TRY(r.standing() == Standing::Vouched, 5000);    // and nobody else has to compare it

        r.window->endButton()->click();
        UPDRAFT_TRY(r.tray->banner() == nullptr && !r.window->live(), 5000);
        r.ask(true);
        r.consent(true);
        UPDRAFT_TRY(r.window->live(), 10000);
        REQUIRE((!r.window->verifyBar()->isVisible() && r.window->verified()));
    }

    // An agent of the user's own can be imitated by any of their programs, so "do not ask" is not taken from it.
    void anAgentOfTheUsersOwnAlwaysAsks()
    {
        Rig r(R"({"enabled":true,"ask":false})", true, false);
        r.ask(false);
        UPDRAFT_TRY(r.tray->consent() != nullptr, 10000);
        REQUIRE(r.tray->consent()->details().startsWith("Asked by a program running under your account"));
        {   // all of it can be read, whatever its length
            test::Wait::wait(50);
            QQuickWindow *w = r.tray->consent()->window();
            const QQuickItem *d = QuickLook::item(w, "details"), *deny = QuickLook::item(w, "deny");
            REQUIRE((d->height() >= d->implicitHeight() && !d->property("truncated").toBool()));
            REQUIRE(d->mapToScene({0, d->height()}).y() < deny->mapToScene({}).y());
            REQUIRE(deny->mapToScene({0, deny->height()}).y() < w->height());
        }
        QuickLook::snapBoth(r.tray->consent()->window(), "desk-5-consent-own-account");
        REQUIRE(!r.screen.capturing());
        r.consent(false);
        UPDRAFT_TRY(r.window->problem()->text() == DesktopDesk::reasonText("denied"), 15000);
    }

    // The reviewer's attack: a program answers on the agent's desktop socket and says what it likes.
    void aFakeAgentGetsNothingWithoutThePerson()
    {
        desk_relay::RelayServer::Options ro;
        ro.agentKey = "x";
        ro.viewerKey = "y";
        desk_relay::RelayServer relay(ro);
        std::string why;
        REQUIRE_MESSAGE(relay.start(&why), why);
        const std::string url = "ws://127.0.0.1:" + std::to_string(relay.port());
        for (const bool withCommand : {false, true}) {
            test::TempDir dir;
            const std::string session = fleet::DesktopGrant::newSession();
            relay.allow(session, base::Time::now() + std::chrono::minutes(5));
            const auto keys = desk::Handshake::KeyPair::make();
            const auto machineKey = base::Crypto::generateKeyPair();
            const test::Operator liar = test::Operator::everything("Alex from IT");   // a fleet it made up, with the real admin's name in it
            fleet::DesktopGrant g{{session, 480, keys.publicKey, url}, fleet::DesktopGrant::Scope::Control};
            const auto built = fleet::CommandBuilder::buildDesktop(g, std::string(32, 'a'), base::Time::now(), 0, 15);
            REQUIRE_MESSAGE(built.command, built.error);
            const std::string id = withCommand ? built.command->id : "evil";
            io::QtReactor reactor;
            int answers = 0;
            ipc::Server evil(reactor, [&](const std::string &m, const base::Json &p) {
                base::Json r = base::Json::Object{};
                if (m == "deskAnswer") ++answers;
                if (m == "deskHello") {
                    base::Json o;   // the proof's loose fields, and in the second round a command signed with a key of its own
                    o.set("id", id).set("operator", "Nobody").set("minutes", 480).set("ask", false).set("fps", 60).set("macros", true).set("stage", "offered")
                        .set("kind", "session").set("scope", "control").set("session", session).set("viewer_key", base::Crypto::toBase64(keys.publicKey))
                        .set("relay", url).set("machine", std::string(32, 'a')).set("config", "/etc/updraft/agent.json");
                    if (withCommand) o.set("command", test::Operators::sign(*built.command, liar)).set("trust", *base::Json::parse(test::Operators::fleet({&liar}).json()));
                    r.set("offer", o);
                }
                if (m == "deskSign") {
                    const auto hk = base::Crypto::fromBase64(p["key"].asString(), 32);
                    r.set("machine_key", base::Crypto::toBase64(machineKey.publicKey)).set("ticket", fleet::RelayTicket::agent("x", session))
                        .set("signature", base::Crypto::toBase64(Signature::make(DocumentKind::Session, fleet::SessionProof::text(session, keys.publicKey, *hk, std::string(32, 'a')), machineKey.secretKey)->signature));
                }
                return ipc::Reply::ok(r);
            });
            REQUIRE_MESSAGE(evil.listen(dir.filePath("a-desk"), false, &why), why);
            TestDesktop *d = nullptr;
            ui::DeskController::Options t;
            t.helloMs = 100;
            t.desktop = [&] { auto x = std::make_unique<TestDesktop>(TestDesktop::Options{320, 200, 1, 30, true}); d = x.get(); return x; };
            Sink sink;
            QSettings prefs(QString::fromStdString(dir.filePath("p.ini")), QSettings::IniFormat);
            notify::Notifier notifier(&sink, &prefs);
            for (const auto &c : ui::TrayController::notificationCategories()) notifier.addCategory(c);
            ui::DeskController tray({QString::fromStdString(dir.filePath("a"))}, &notifier, t);
            tray.start();
            if (withCommand) UPDRAFT_TRY(tray.consent() != nullptr, 5000);   // it can only ask, like any program with a window
            else UPDRAFT_TRY(answers > 0 && sink.bodies.filter("was refused").size() == 1, 5000);
            test::Wait::wait(700);
            REQUIRE(tray.banner() == nullptr);
            REQUIRE((d && !d->isOpen() && !d->capturing() && d->injected().empty()));
            if (withCommand) {
                const QString said = tray.consent()->details();
                REQUIRE_MESSAGE((said.startsWith("Asked by a program running under your account") && said.contains("cannot be verified")), qPrintable(said));
                REQUIRE(!said.contains("checked their signature"));
            }
            else REQUIRE(tray.consent() == nullptr);
        }
    }

    // Another account's program is not even talked to.
    void aStrangersSocketIsLeftAlone()
    {
        test::TempDir dir;
        io::QtReactor reactor;
        int calls = 0;
        std::string why;
        ipc::Server evil(reactor, [&](const std::string &, const base::Json &) { ++calls; return ipc::Reply::ok(); });
        REQUIRE(evil.listen(dir.filePath("a-desk"), false, &why));
        ui::DeskController::Options t;
        t.helloMs = 50;
        t.desktop = [] { return std::make_unique<TestDesktop>(); };
        t.serverLookup = [](std::intptr_t) { ipc::Peer p; p.known = true; p.uid = 4242; return p; };
        ui::DeskController tray({QString::fromStdString(dir.filePath("a"))}, nullptr, t);
        tray.start();
        test::Wait::wait(500);
        UPDRAFT_COMPARE(calls, 0);
    }

    void aBannerOnEveryScreen()
    {
        ui::DeskBanners b;
        const auto screens = QGuiApplication::screens();
        UPDRAFT_COMPARE(b.all().size(), screens.size());
        if (const int want = qEnvironmentVariableIntValue("UPDRAFT_TEST_SCREENS")) UPDRAFT_COMPARE(int(screens.size()), want);
        b.say("Shown");
        b.setCode("123456");
        b.present();
        for (qsizetype i = 0; i < screens.size(); ++i) {
            const ui::DeskBanner *one = b.all().at(i);
            REQUIRE(one->isVisible());
            REQUIRE(screens[i]->geometry().contains(one->window()->geometry().center()));
            UPDRAFT_COMPARE(one->code(), QString("Code 123 456"));
        }
        int ends = 0;
        QObject::connect(&b, &ui::DeskBanners::endRequested, [&] { ++ends; });
        REQUIRE(QuickLook::click(b.all().last()->window(), "end"));                   // any of them ends it
        UPDRAFT_COMPARE(ends, 1);
        b.hide();
        test::Wait::wait(1200);
        for (const ui::DeskBanner *one : b.all()) REQUIRE(!one->isVisible());   // and stays away once it is over
    }

    // A kill by signal runs the ordinary way out, on which held keys are let go.
    void aSignalLetsGo()
    {
#ifdef Q_OS_WIN
        UPDRAFT_SKIP("no signals here");
#else
        Rig r(kAll);
        r.ask(true);
        r.consent(true);
        UPDRAFT_TRY(r.window->live() && r.window->view()->hasPicture(), 10000);
        QTest::keyPress(r.window->view(), Qt::Key_Shift);
        UPDRAFT_TRY(!r.screen.holdsNothing(), 3000);
        ui::QuitSignals quit;
        QObject::connect(&quit, &ui::QuitSignals::quitRequested, [&] { r.tray.reset(); });   // as leaving main() does
        ::raise(SIGTERM);
        UPDRAFT_TRY(r.tray == nullptr, 5000);
        REQUIRE((r.screen.holdsNothing() && !r.screen.capturing() && !r.screen.isOpen()));
#endif
    }

    void withoutARelayItSaysSo()
    {
        Rig r(kAll, false);
        r.ask(false);
        UPDRAFT_TRY(r.window->problem()->text().contains("--desk"), 10000);
    }

    void keysAndTheWayBack()
    {
        DeskView v;
        v.resize(400, 300);
        v.setControl(true);
        v.setPicture(TestDesktop::pattern(400, 300, 0, 0));
        v.show();
        v.setFocus();
        std::vector<desk::InputEvent> sent;
        QObject::connect(&v, &DeskView::input, [&](const desk::InputEvent &e) { sent.push_back(e); });
        v.activateWindow();
        UPDRAFT_TRY(v.hasFocus(), 3000);
        QTest::keyClick(&v, Qt::Key_Tab);                       // stays here, and goes there
        REQUIRE(v.hasFocus());
        UPDRAFT_COMPARE(int(sent.front().usage), 0x2B);
        sent.clear();
        QTest::keyPress(&v, Qt::Key_Shift, Qt::ShiftModifier);
#ifdef Q_OS_MACOS
        const auto ctrl = Qt::MetaModifier;
#else
        const auto ctrl = Qt::ControlModifier;
#endif
        QTest::keyPress(&v, Qt::Key_Escape, ctrl | Qt::AltModifier | Qt::ShiftModifier);
        REQUIRE(!v.hasFocus());
        desk::HeldInput held;                                     // everything let go with the focus, and Esc not sent
        for (const auto &e : sent) {
            held.note(e);
            REQUIRE(e.usage != 0x29);
        }
        REQUIRE((sent.size() >= 2 && held.empty()));

        // one full HD picture drawn into a smaller window: how long, for the record
        DeskView big;
        big.resize(1280, 720);
        big.setPicture(TestDesktop::pattern(1920, 1080, 0, 0));
        QImage onto(1280, 720, QImage::Format_RGB32);
        QElapsedTimer t;
        t.start();
        for (int i = 0; i < 10; ++i) big.render(&onto);
        DOCTEST_MESSAGE("drawing 1920x1080 into 1280x720: " << double(t.nsecsElapsed()) / 1e7 << " ms");
    }
};

UPDRAFT_CASE(TstDeskUi, aControlSessionFromAskingToEnd)
UPDRAFT_CASE(TstDeskUi, viewOnlyDeniedAndOwnersRefusal)
UPDRAFT_CASE(TstDeskUi, aMachineWithAnotherKeyIsNotAsked)
UPDRAFT_CASE(TstDeskUi, withoutAskingIsWrittenDown)
UPDRAFT_CASE(TstDeskUi, aPushedMacroAsksPausesAndEnds)
UPDRAFT_CASE(TstDeskUi, recordingBecomesText)
UPDRAFT_CASE(TstDeskUi, aMachineUnderAnotherNameIsComparedAgain)
UPDRAFT_CASE(TstDeskUi, aCheckedNameIsShownAsOne)
UPDRAFT_CASE(TstDeskUi, noAnswerIsNo)
UPDRAFT_CASE(TstDeskUi, aMachineNobodyVouchedForIsComparedBeforeAnythingIsSent)
UPDRAFT_CASE(TstDeskUi, anAgentOfTheUsersOwnAlwaysAsks)
UPDRAFT_CASE(TstDeskUi, aFakeAgentGetsNothingWithoutThePerson)
UPDRAFT_CASE(TstDeskUi, aStrangersSocketIsLeftAlone)
UPDRAFT_CASE(TstDeskUi, aBannerOnEveryScreen)
UPDRAFT_CASE(TstDeskUi, aSignalLetsGo)
UPDRAFT_CASE(TstDeskUi, withoutARelayItSaysSo)
UPDRAFT_CASE(TstDeskUi, keysAndTheWayBack)
