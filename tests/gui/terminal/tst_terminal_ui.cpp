// A terminal end to end with real parts: the console's window, the fleet server with its relay, an agent whose owner
// allowed it, and a shell with a home folder of its own. UPDRAFT_SCREENSHOTS=<dir> saves the windows in light and dark mode.
#include "../../terminal/TerminalRig.h"
#include "../support/GuiTestNetwork.h"
#include "../support/Snap.h"

#include "FleetServer.h"
#include "TestMachines.h"
#include "updraft/agent/AgentService.h"
#include "updraft/base/Crypto.h"
#include "updraft/fleet_ui/ConsoleWindow.h"
#include "updraft/fleet_ui/DeskView.h"
#include "updraft/fleet_ui/TerminalWindow.h"
#include "updraft/ui/QtAgentClient.h"

#include "Test.h"
#include "TestUtil.h"
#include "Me.h"

#include <QAbstractButton>
#include <QAbstractSpinBox>
#include <QApplication>
#include <QClipboard>
#include <QScrollBar>
#include <QSignalSpy>
#include <QTest>

using namespace updraft;
using fleet_ui::TerminalView;
using fleet_ui::TerminalWindow;
using termtest::Shells;

namespace {

class Rig {
public:
    test::TempDir dir, home;
    const test::Me me;
    QSettings settings{QString::fromStdString(dir.filePath("console.ini")), QSettings::IniFormat};
    std::unique_ptr<FleetServer> server;
    std::unique_ptr<test::TestNetwork> net;
    std::unique_ptr<agent::AgentService> agent;
    std::unique_ptr<fleet_ui::QtFleetClient> client;
    std::unique_ptr<TerminalWindow> window;
    QTimer poll;
    QString machine;

    explicit Rig(bool allowed = true, bool known = true)
    {
        const std::string keyFile = dir.filePath("publisher.key");
        REQUIRE(base::Fs::writeFileAtomic(keyFile, base::Crypto::toBase64(me.who.pair.secretKey), base::Fs::Access::Private));
        FleetServer::Options o;
        o.adminToken = "admin-token";
        o.desk.on = true;
        me.serve(dir.filePath("updates"), &o);
        server = std::make_unique<FleetServer>(o);
        std::string err;
        REQUIRE_MESSAGE(server->start(&err), err); updraft::test::TestMachines::of(*server);
        const std::string url = "http://127.0.0.1:" + std::to_string(server->port());
        base::Json config;
        config.set("scope", "user").set("policy_repo", "a/b").set("github_api", "http://127.0.0.1:1").set("machine_id", "m1").set("platform", "macos-arm64");
        config.set("root_certificate", me.rootText()).set("state_dir", dir.filePath("state")).set("ipc_name", dir.filePath("a"));
        config.set("report", base::Json().set("url", url + "/v1/report").set("commands", true));
        config.set("terminal", base::Json().set("enabled", allowed).set("shell", Shells::forAgent(home.path())));
        auto c = agent::AgentConfig::fromJson(config.dump(), &err);
        REQUIRE_MESSAGE(c, err);
        c->startupDelayMs = 1000000;
        updraft::test::TestMachines::letIn(*server, c->stateDir);
        c->allowForeignTarget = true;
        net = std::make_unique<test::TestNetwork>(*c);
        agent = std::make_unique<agent::AgentService>(*c, agent::ServiceIo{net->reactor(), net->http(), {}, [](const std::string &relay, const std::string &session, const std::string &ticket) {
            using desk_net::RelayLink;
            return std::make_unique<RelayLink>(RelayLink::Options{relay, session, RelayLink::Role::Agent, ticket, {}});
        }});
        REQUIRE_MESSAGE(agent->start(&err), err);
        client = std::make_unique<fleet_ui::QtFleetClient>();
        UPDRAFT_COMPARE(client->setServer(QUrl(QString::fromStdString(url)), "admin-token"), QString());
        machine = QString::fromStdString(agent->engine().machineId());
        window = std::make_unique<TerminalWindow>(client.get(), machine, QStringLiteral("build-04"), &settings);
        window->operatorEdit()->setText(QStringLiteral("Typed Name"));   // what counts is whose signature it is
        window->keyEdit()->setText(QString::fromStdString(keyFile));
        window->show();
        window->activateWindow();
        if (known) fleet_ui::DeskPins(&settings).set(machine, key(), QStringLiteral("build-04"));
        QObject::connect(&poll, &QTimer::timeout, [this] { agent->engine().checkNow(); });
        poll.start(300);
    }
    ~Rig()
    {
        poll.stop();
        window.reset();
    }
    std::string key() const
    {
        std::string why;
        fleet::MachineKey k;
        REQUIRE_MESSAGE(k.load(dir.filePath("state") + "/desk.key", &why), why);
        return k.publicKey();
    }
    bool shows(const QString &text, int ms = 10000) const
    {
        return test::Wait::waitFor([&] { return window->view()->screenText().contains(text); }, ms);
    }
    void open()
    {
        window->startButton()->click();
        UPDRAFT_TRY(window->live() || window->problem()->isVisible(), 15000);
        REQUIRE_MESSAGE(window->live(), qPrintable(window->problem()->text()));
        window->view()->setFocus();
    }
    void type(const QString &line)
    {
        QTest::keyClicks(window->view(), line);
        QTest::keyClick(window->view(), Qt::Key_Return);
    }
    std::string history() const
    {
        std::string all;
        const base::Json events = agent->engine().history(1000);
        for (const base::Json &e : events.array()) all += e["message"].asString() + "\n";
        return all;
    }
};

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

void snapBoth(TerminalWindow *w, const QString &name)
{
    // the pictures are for the docs: not the name of whoever runs the tests
    if (w->live() || w->againButton()->isVisible()) w->who()->setText(QStringLiteral("root on build-04 · bash"));
    const QPalette before = qApp->palette();
    test::Wait::wait(100);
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
    for (auto *s : w->findChildren<QAbstractSpinBox *>()) REQUIRE(!s->accessibleName().isEmpty());
    for (auto *t : w->findChildren<QLineEdit *>()) REQUIRE((!t->accessibleName().isEmpty() || qobject_cast<QAbstractSpinBox *>(t->parent())));
    for (auto *v : w->findChildren<TerminalView *>()) REQUIRE(!v->accessibleName().isEmpty());
}

#ifdef Q_OS_MACOS
constexpr Qt::KeyboardModifier kCtrl = Qt::MetaModifier;
constexpr Qt::KeyboardModifiers kClipboard = Qt::ControlModifier;
#else
constexpr Qt::KeyboardModifier kCtrl = Qt::ControlModifier;
constexpr Qt::KeyboardModifiers kClipboard = Qt::ControlModifier | Qt::ShiftModifier;
#endif

} // namespace

class TstTerminalUi {
public:
    void cleanup() { qApp->setPalette(QPalette()); }

    void fromAskingToTheShellsEnd()
    {
        Rig r;
        ui::QtAgentClient tray({QString::fromStdString(r.dir.filePath("a"))});   // what the tray app at the machine hears
        QSignalSpy told(&tray, &ui::QtAgentClient::terminalNotice);
        tray.start();
        UPDRAFT_TRY(tray.connected(), 5000);
        everythingIsNamed(r.window.get());
        const QString keyFile = r.window->keyEdit()->text();
        r.window->keyEdit()->setText(QStringLiteral("/home/alex/keys/alex.key"));
        snapBoth(r.window.get(), "fleet-50-terminal-ask");
        r.window->keyEdit()->setText(keyFile);
        r.open();
        REQUIRE(!r.window->verifyBar()->isVisible());
        REQUIRE(r.window->who()->text().contains("build-04"));
        everythingIsNamed(r.window.get());
        r.type(Shells::kWindows ? "echo rea^dy" : "echo rea''dy");
        REQUIRE_MESSAGE(r.shows("ready"), qPrintable(r.window->view()->screenText()));
        if (!Shells::kWindows) aLook(r);
        r.type("exit 3");
        UPDRAFT_TRY(!r.window->live(), 10000);
        UPDRAFT_COMPARE(r.window->note()->text(), QString("The shell ended with code 3."));
        REQUIRE((r.window->note()->isVisible() && r.window->againButton()->isVisible() && !r.window->endButton()->isVisible()));
        REQUIRE(r.window->view()->screenText().contains("exit 3"));       // what it showed is still there
        snapBoth(r.window.get(), "fleet-52-terminal-ended");
        UPDRAFT_TRY(r.history().find("the shell ended with code 3") != std::string::npos, 5000);
        REQUIRE_MESSAGE(r.history().find("Alex from IT opened one") != std::string::npos, r.history());
        UPDRAFT_TRY_COMPARE(told.size(), 2, 5000);
        UPDRAFT_COMPARE(told[0][0].toString(), QString("Alex from IT opened a terminal on this computer"));
        UPDRAFT_COMPARE(told[1][0].toString(), QString("The terminal of Alex from IT has ended"));
        r.window->againButton()->click();
        REQUIRE((!r.window->againButton()->isVisible() && r.window->startButton()->isVisible() && r.window->startButton()->isEnabled()));
        r.open();                                                          // and once more
        r.window->endButton()->click();
        UPDRAFT_TRY(!r.window->live(), 5000);
        UPDRAFT_COMPARE(r.window->note()->text(), TerminalWindow::reasonText("ended-by-viewer"));
    }

    void aFirstConnectionIsComparedBeforeTheShellStarts()
    {
        Rig r(true, false);
        r.window->startButton()->click();
        UPDRAFT_TRY(r.window->verifyBar()->isVisible(), 15000);
        const QString print = fleet_ui::DeskPins::fingerprint(r.key());
        REQUIRE_MESSAGE(r.window->verifyText()->text().contains(print), qPrintable(r.window->verifyText()->text()));
        test::Wait::wait(2500);                                             // the machine's answer to the command is in by now
        REQUIRE((!r.window->live() && r.window->verifyBar()->isVisible()));
        snapBoth(r.window.get(), "fleet-53-terminal-compare");
        r.window->differButton()->click();
        UPDRAFT_COMPARE(r.window->problem()->text(), TerminalWindow::reasonText("codes-differ"));
        REQUIRE(fleet_ui::DeskPins(&r.settings).key(r.machine).empty());
        UPDRAFT_TRY(r.history().find("did not start") != std::string::npos, 10000);
        r.window->startButton()->click();
        UPDRAFT_TRY(r.window->verifyBar()->isVisible(), 15000);
        r.window->matchButton()->click();
        UPDRAFT_TRY(r.window->live(), 10000);
        REQUIRE((!r.window->verifyBar()->isVisible() && fleet_ui::DeskPins(&r.settings).key(r.machine) == r.key()));
    }

    void theOwnersNoIsShown()
    {
        Rig r(false);
        r.window->startButton()->click();
        UPDRAFT_TRY(r.window->problem()->text() == TerminalWindow::reasonText("terminal-off"), 15000);
        REQUIRE(r.window->startButton()->isEnabled());
        r.window->operatorEdit()->clear();
        r.window->startButton()->click();
        REQUIRE(r.window->problem()->text().startsWith("Give your name"));
    }

    // The first output after a pause is drawn at once; a stream of it, one picture at a time.
    void outputIsDrawnAtOnceAndAStreamOfItInPictures()
    {
        struct Paints : QObject {
            int n = 0;
            bool eventFilter(QObject *, QEvent *e) override { n += e->type() == QEvent::Paint; return false; }
        } paints;
        TerminalView v;
        v.resize(600, 300);
        v.show();
        test::Wait::wait(100);
        v.viewport()->installEventFilter(&paints);
        v.write("a");
        QCoreApplication::sendPostedEvents();
        QCoreApplication::processEvents();
        UPDRAFT_COMPARE(paints.n, 1);                  // no timer had to end first
        paints.n = 0;
        QElapsedTimer t;
        t.start();
        while (t.elapsed() < 320) {
            v.write("b");
            QCoreApplication::processEvents();
        }
        REQUIRE_MESSAGE((paints.n >= 3 && paints.n <= int(t.elapsed() / 16) + 2), paints.n);
        v.write("z");
        test::Wait::wait(60);
        paints.n = 0;
        test::Wait::wait(60);
        UPDRAFT_COMPARE(paints.n, 0);                  // nothing new, nothing drawn
    }

    void keysReachTheMachineAndComeBack()
    {
        Rig r;
        r.open();
        TerminalView *v = r.window->view();
        QList<QByteArray> typed;
        connectTyped(v, &typed);
        QTest::keyClick(v, Qt::Key_Tab);
        QTest::keyClick(v, Qt::Key_Escape);
        QTest::keyClick(v, Qt::Key_C, kCtrl);
        QTest::keyClick(v, Qt::Key_Up);
        UPDRAFT_COMPARE(typed.join(), QByteArray("\t\x1b\x03\x1b[A"));
        REQUIRE(v->hasFocus());
        QTest::keyClick(v, Qt::Key_Escape, kCtrl | Qt::AltModifier | Qt::ShiftModifier);
        REQUIRE(!v->hasFocus());
        UPDRAFT_COMPARE(typed.size(), 4);
        REQUIRE(r.window->hint()->text().startsWith("Click the terminal"));
    }

    // Only this program's own clipboard is touched: the suite runs without a real one.
    void copyAndPaste()
    {
        if (QGuiApplication::platformName() != u"offscreen") UPDRAFT_SKIP("would use the real clipboard");
        Rig r;
        r.open();
        TerminalView *v = r.window->view();
        r.type("echo one two");
        REQUIRE(r.shows("one two"));
        v->selectAll();
        QTest::keyClick(v, Qt::Key_C, kClipboard);
        REQUIRE(QGuiApplication::clipboard()->text().contains("echo one two"));
        QList<QByteArray> typed;
        connectTyped(v, &typed);
        QGuiApplication::clipboard()->setText("harmless");
        QTest::keyClick(v, Qt::Key_V, kClipboard);
        UPDRAFT_COMPARE(typed.join(), QByteArray("harmless"));
        typed.clear();
        QGuiApplication::clipboard()->setText("echo a\nrm nothing\n");
        QTest::keyClick(v, Qt::Key_V, kClipboard);
        REQUIRE((r.window->pasteBar()->isVisible() && typed.isEmpty()));
        snapBoth(r.window.get(), "fleet-54-terminal-paste");
        r.window->pasteCancel()->click();
        REQUIRE((!r.window->pasteBar()->isVisible() && typed.isEmpty() && v->hasFocus()));
        QTest::keyClick(v, Qt::Key_V, kClipboard);
        r.window->pasteAnyway()->click();
        REQUIRE_MESSAGE(typed.join().contains("echo a\rrm nothing\r"), typed.join().constData());
        // a program that asks for the clipboard, or to set it, gets nowhere
        QGuiApplication::clipboard()->setText("mine");
        v->write("\x1b]52;c;ZXZpbA==\x07\x1b]52;c;?\x07");
        UPDRAFT_COMPARE(QGuiApplication::clipboard()->text(), QString("mine"));
    }

    void aFloodLeavesTheWindowUsable()
    {
        if (Shells::kWindows) UPDRAFT_SKIP("no program there that only floods");
        Rig r;
        r.open();
        r.type("yes flood");
        UPDRAFT_TRY(r.window->view()->screen().firstLine() > 20000, 20000);
        QTest::keyClick(r.window->view(), Qt::Key_C, kCtrl);
        r.type("echo ca''lm");
        REQUIRE(r.shows("calm", 5000));
        // reading back stays where it is while more comes
        QScrollBar *bar = r.window->view()->verticalScrollBar();
        bar->setValue(bar->maximum() - 100);
        const auto line = r.window->view()->screen().firstLine() + bar->value();
        r.window->view()->write("more\r\nmore\r\nmore\r\n");
        UPDRAFT_COMPARE(r.window->view()->screen().firstLine() + bar->value(), line);
    }

private:
    static void connectTyped(TerminalView *v, QList<QByteArray> *into)
    {
        QObject::connect(v, &TerminalView::typed, v, [into](const QByteArray &b) { *into << b; });
    }
    static void aLook(Rig &r)
    {
        const std::string script = "printf '\\033[1;32mbuild-04\\033[0m  Debian 13   up 12 days\\n\\n';"
                                   "printf '%-14s %6s %5s\\n' SERVICE STATE CPU;"
                                   "printf '%-14s \\033[32m%6s\\033[0m %5s\\n' nginx ok 0.4 postgres ok 2.1;"
                                   "printf '%-14s \\033[1;37;41m%6s\\033[0m %5s\\n' backup failed 0.0;"
                                   "printf '\\n\\033[33mwarning:\\033[0m \\033[3mdisk\\033[0m \\033[4m/srv\\033[0m at 91%%  \\342\\224\\202\\342\\226\\210\\342\\226\\210\\342\\226\\210\\342\\226\\221\\342\\224\\202 \\344\\270\\255\\346\\226\\207\\n'\n";
        REQUIRE(base::Fs::writeFileAtomic(r.home.filePath("status"), script));
        r.type("clear 2>/dev/null; sh status");
        REQUIRE(r.shows("warning: disk"));
        test::Wait::wait(300);
        snapBoth(r.window.get(), "fleet-51-terminal-live");
    }
};

UPDRAFT_CASE(TstTerminalUi, fromAskingToTheShellsEnd)
UPDRAFT_CASE(TstTerminalUi, aFirstConnectionIsComparedBeforeTheShellStarts)
UPDRAFT_CASE(TstTerminalUi, theOwnersNoIsShown)
UPDRAFT_CASE(TstTerminalUi, outputIsDrawnAtOnceAndAStreamOfItInPictures)
UPDRAFT_CASE(TstTerminalUi, keysReachTheMachineAndComeBack)
UPDRAFT_CASE(TstTerminalUi, copyAndPaste)
UPDRAFT_CASE(TstTerminalUi, aFloodLeavesTheWindowUsable)
