// Encrypted scripts in the console (offscreen): who can be sent one, who is left out, and a whole run through a real
// fleet server and a real agent, read by the console that signed it and by one that did not.
#include "../support/GuiTestNetwork.h"
#include "../../agent/AgentFixture.h"
#include "FleetServer.h"
#include "../support/FleetServerTest.h"
#include "../support/Snap.h"
#include "../../support/Fetch.h"
#include "updraft/fleet_ui/ConsoleWindow.h"
#include "updraft/fleet_ui/PushDialog.h"
#include "updraft/fleet_ui/SignedScripts.h"
#include "updraft/qt_convert/QtJson.h"

#include <QApplication>
#include <QTemporaryDir>
#include "Test.h"
#include <QSignalSpy>
#include <QTest>
#include "QtTestUtil.h"
#include "Me.h"
#include "Vouching.h"

using namespace updraft;
using namespace updraft::fleet_ui;
using base::Json;
using certs::EnrolledMachine;
using Standing = EnrolledMachine::Standing;
using Answer = ScriptDesk::Confirmation::Answer;

namespace {

QPalette darkPalette()
{
    QPalette p;
    p.setColor(QPalette::Window, QColor(0x1e, 0x1e, 0x1e));
    p.setColor(QPalette::WindowText, QColor(0xef, 0xef, 0xef));
    p.setColor(QPalette::Base, QColor(0x19, 0x19, 0x19));
    p.setColor(QPalette::AlternateBase, QColor(0x22, 0x22, 0x22));
    p.setColor(QPalette::Text, QColor(0xef, 0xef, 0xef));
    p.setColor(QPalette::Button, QColor(0x2a, 0x2a, 0x2a));
    p.setColor(QPalette::ButtonText, QColor(0xef, 0xef, 0xef));
    p.setColor(QPalette::Highlight, QColor(0x33, 0x8c, 0xed));
    p.setColor(QPalette::PlaceholderText, QColor(0x9c, 0x9c, 0x9c));
    return p;
}

const std::string kA = "aaaa000011112222", kB = "bbbb000011112222";

EnrolledMachine joined(const std::string &id, Standing s, const std::string &key = base::Crypto::generateKeyPair().publicKey)
{
    EnrolledMachine m;
    m.machine = id;
    m.key = key;
    m.access = "open";
    m.standing = s;
    if (m.believed()) m.keys = {key};
    return m;
}

} // namespace

class TstPrivateScripts {
public:
    void theDialogSaysWhoGetsIt()
    {
        test::Me me;
        QTemporaryDir dir;
        FleetServer::Options o;
        o.adminToken = "admin";
        FleetServer server(o);
        QString err;
        REQUIRE_MESSAGE(FleetServerTest::start(server, &err), qPrintable(err));
        const QString url = QStringLiteral("http://127.0.0.1:%1").arg(server.port());
        for (const std::string &id : {kA, kB}) {
            Json list = Json::Array{};
            list.push(Json().set("type", "telemetry").set("machine", id).set("facts", Json().set("os.name", "Linux")));
            const auto r = test::Fetch::run("POST", url.toStdString() + "/v1/report", "", Json().set("reports", list).dump());
            REQUIRE_MESSAGE(r.status == 200, r.body);
        }
        QtFleetClient client;
        REQUIRE(client.setServer(QUrl(url), "admin").isEmpty());
        UPDRAFT_TRY((client.refresh(), client.machines().size() == 2), 10000);
        PrivateScripts scripts(&client);
        const base::Crypto::KeyPair a1 = base::Crypto::generateKeyPair();
        PushTarget a, both;
        a.machines = {kA};
        both.all = true;

        ScriptReaders c;
        QSignalSpy asked(&scripts, &PrivateScripts::listWanted);
        c.setPrivate(&scripts);
        UPDRAFT_COMPARE(asked.size(), qsizetype(1));             // who vouched for what is asked again before somebody decides by it
        c.setTarget(a);
        REQUIRE((c.blocked() && c.note()->text().contains("Not in the fleet")));   // the list is not here yet
        scripts.setMachines({joined(kA, Standing::Vouched, a1.publicKey), joined(kB, Standing::Open)});
        REQUIRE(!c.blocked());
        UPDRAFT_COMPARE(c.note()->text(), QString("Only the machine and whoever signs can read it."));
        REQUIRE(c.box()->isHidden());
        c.setTarget(both);
        REQUIRE((c.blocked() && !c.leaveOut() && !c.box()->isHidden()));
        REQUIRE_MESSAGE(c.note()->text().contains("Nobody has vouched for"), qPrintable(c.note()->text()));
        UPDRAFT_COMPARE(c.box()->text(), QString("Leave out 1"));
        c.box()->click();
        REQUIRE((!c.blocked() && c.leaveOut()));
        scripts.setMachines({joined(kA, Standing::Vouched, a1.publicKey), joined(kB, Standing::Vouched)});   // somebody just did
        REQUIRE((!c.blocked() && c.box()->isHidden()));
        UPDRAFT_COMPARE(c.note()->text(), QString("Only these machines and whoever signs can read it."));
        scripts.setMachines({joined(kA, Standing::Broken), joined(kB, Standing::Open)});
        c.setTarget(a);
        REQUIRE((c.blocked() && c.box()->isHidden()));             // leaving it out would leave nobody

        // what is sealed is sealed to the vouched key, and to a second person who may sign it
        const QString keyFile = dir.filePath("signing.key");
        REQUIRE(test::writeFile(keyFile.toStdString(), base::Crypto::toBase64(me.who.pair.secretKey)));
        const keys::KeyRef mine = keys::KeyRef::file(keyFile.toStdString());
        fleet::Script s;
        s.interpreter = "sh";
        s.body = "echo";
        fleet::Command command = *PushPlanner::buildScript(s, both, QDateTime::currentDateTimeUtc(), 0).command;
        command.account = me.who.id();   // PushController::stamp does that before anything is sealed
        REQUIRE(!scripts.seal(command, mine, true).command);
        scripts.setMachines({joined(kA, Standing::Vouched, a1.publicKey), joined(kB, Standing::Open)});
        REQUIRE(!scripts.seal(command, mine, false).command);
        auto sealed = scripts.seal(command, mine, true);
        REQUIRE_MESSAGE(sealed.command, sealed.error);
        REQUIRE((sealed.command->machines == std::vector<std::string>{kA} && !sealed.command->allMachines));
        REQUIRE(sealed_script::ScriptSealer::open(*sealed.command, a1.secretKey, nullptr));
        UPDRAFT_COMPARE(SealedLetter::readers(sealed.command->sealedScript), std::size_t(2));
        const test::Operator sam("Sam", {"run-script"});
        scripts.setTrust(test::Operators::trust({&me.who, &sam}, {"run-script"}));
        command.cosign = true;
        sealed = scripts.seal(command, mine, true);
        REQUIRE_MESSAGE(sealed.command, sealed.error);
        REQUIRE(sealed_script::ScriptSealer::open(*sealed.command, sam.pair.secretKey, nullptr));

        // the push wizard says the same
        PushDialog dlg(client.machines(), 3);
        dlg.setPrivate(&scripts);
        dlg.preset(fleet::CommandAction::RunScript, {});
        dlg.presetMachines({QString::fromStdString(kA)});
        REQUIRE(!dlg.readers()->blocked());
        dlg.presetMachines({QString::fromStdString(kB)});
        REQUIRE(dlg.readers()->blocked());

        const QPalette light = qApp->palette();
        const auto dialog = [&](const PushTarget &t, const QString &name) {
            ScriptRunRequest r;
            r.script.interpreter = "sh";
            r.script.body = "echo hello\n";
            r.name = "hello.sh";
            r.target = t;
            ScriptRunDialog d(r, ScriptReach::of(client.machines(), t, "sh"), {}, "/Users/me/keys/publisher.key", true);
            d.setPrivate(&scripts);
            d.setStyleSheet(ui_style::styleSheet(d.palette()));
            d.show();
            updraft::test::snap(&d, name);
            if (d.numberEdit()->isVisible()) d.numberEdit()->setText("2");
            const bool before = d.runButton()->isEnabled();
            if (!d.readers()->box()->isHidden()) d.readers()->box()->click();
            REQUIRE(d.runButton()->isEnabled());
            return before;
        };
        REQUIRE(dialog(a, "fleet-61-encrypt-light"));
        REQUIRE(!dialog(both, "fleet-60-encrypt-left-out-light"));
        qApp->setPalette(darkPalette());
        REQUIRE(dialog(a, "fleet-61-encrypt-dark"));
        REQUIRE(!dialog(both, "fleet-60-encrypt-left-out-dark"));
        qApp->setPalette(light);
    }

    void aWholeRunAndWhoCanReadIt()
    {
        FleetServer::Options o;
        o.http.maxRequest = 4 * 1024 * 1024;
        o.adminToken = "admin";
        o.keepBodies = true;
        FleetServer server(o);
        QString err;
        REQUIRE_MESSAGE(FleetServerTest::start(server, &err), qPrintable(err));
        const QString url = QStringLiteral("http://127.0.0.1:%1").arg(server.port());
        Fixture f;
        std::string why;
        f.fleet.account(f.publisher.id()).may.push_back(Right::kEnrol);
        REQUIRE(f.init());
        const test::ThisComputer here(f.fleet);
        f.publish("1.0.0", f.makePackage("1.0.0", {{"app.txt", "one"}}, &why));
        f.setPolicy(1, "1.0.0");
        AgentConfig cfg = f.config();
        cfg.report.url = url.toStdString() + "/v1/report";
        ::updraft::test::TestMachines::letIn(server, cfg.stateDir);
        cfg.report.telemetry = true;
        cfg.report.commands = true;
        cfg.scripts.enabled = true;
        const bool windows = base::Platform::osName(base::Platform::currentOs()) == "windows";
        const char *shell = windows ? "cmd" : "sh";
        cfg.scripts.interpreters = {shell};
        TestEngine agent(cfg);
        REQUIRE_MESSAGE(agent.start(&why), why);
        REQUIRE(runUntilIdle(agent));
        QTimer asks;
        QObject::connect(&asks, &QTimer::timeout, &asks, [&agent] { agent.checkNow(); });
        asks.start(250);
        QTemporaryDir dir;
        const QString keyFile = dir.filePath("signing.key");
        REQUIRE(test::writeFile(keyFile.toStdString(), base::Crypto::toBase64(f.keys.secretKey)));

        QtFleetClient client;
        ConsoleWindow console(&client);
        console.show();
        REQUIRE(client.setServer(QUrl(url), "admin").isEmpty());
        UPDRAFT_TRY((client.refresh(), client.machines().size() == 1), 20000);
        const QString me = client.machines().first().toObject().value("id").toString();
        test::Vouching::by(f.fleet, f.publisher, server, me.toStdString());
        ScriptDesk *desk = console.scriptDesk();
        desk->setConfirm([&](const ScriptRunRequest &r, const ScriptReach &reach, const std::vector<fleet::ScriptWarning> &) {
            ScriptRunDialog dlg(r, reach, {}, keyFile, true);
            dlg.setPrivate(console.privateScripts());
            UPDRAFT_TRY(dlg.runButton()->isEnabled(), 10000);   // once the list with the vouch is here
            return ScriptDesk::Confirmation{Answer::Run, keys::KeyRef::file(keyFile.toStdString()), dlg.readers()->leaveOut()};
        });
        desk->open({me});
        ScriptEditorWindow *w = desk->window();
        w->openText(shell, windows ? "@echo the-secret-word\r\n" : "echo the-secret-word\n", {});
        w->targets()->choose({me});
        w->runButton()->click();
        UPDRAFT_TRY(!desk->lastCommand().isEmpty(), 20000);
        UPDRAFT_TRY(w->live()->output()->toPlainText().contains("the-secret-word"), 60000);
        UPDRAFT_TRY(w->live()->note()->text().contains("Opened with your key"), 60000);
        UPDRAFT_TRY(w->results()->report().complete() && !w->results()->working() && w->results()->report().rows.size() == 1 && w->results()->report().rows[0].text == results::Row::Text::Complete, 30000);
        REQUIRE(!FleetServerTest::bodies(server).contains("the-secret-word"));
        const QString command = desk->lastCommand();

        // a colleague's console, without the key and then with it
        QtFleetClient second;
        ConsoleWindow colleague(&second);
        colleague.resize(1100, 720);
        colleague.show();
        REQUIRE(second.setServer(QUrl(url), "admin").isEmpty());
        second.refresh();
        colleague.showPage(ConsoleWindow::ScriptsIdx);
        JobsView *jobs = colleague.findChild<JobsView *>();
        REQUIRE(jobs);
        UPDRAFT_TRY(jobs->selectedCommand() == command, 20000);
        UPDRAFT_TRY(!jobs->openKeyButton()->isHidden(), 20000);
        REQUIRE(!jobs->output()->toPlainText().contains("the-secret-word"));
        UPDRAFT_COMPARE(jobs->source(), ScriptOrigin::Source::None);
        UPDRAFT_COMPARE(jobs->table()->item(0, 0) != nullptr, true);
        updraft::test::snap(&colleague, "fleet-62-encrypted-history-light");
        colleague.resultsDesk()->open({command});
        UPDRAFT_COMPARE(colleague.privateScripts()->openWith(keys::KeyRef::file(dir.filePath("nothing").toStdString())).isEmpty(), false);
        UPDRAFT_COMPARE(colleague.privateScripts()->openWith(keys::KeyRef::file(keyFile.toStdString())), QString());
        UPDRAFT_TRY(jobs->output()->toPlainText().contains("the-secret-word"), 20000);
        UPDRAFT_TRY(QString::fromUtf8(jobs->shownBody()).contains("the-secret-word"), 20000);
        REQUIRE(jobs->openKeyButton()->isHidden());
        UPDRAFT_TRY(jobs->note()->text().contains("Opened with your key"), 10000);   // the same vouch counts here
        UPDRAFT_COMPARE(jobs->source(), ScriptOrigin::Source::Server);

        // a third one, with the key saved on its computer: it opens by itself, also once the key is retired
        struct Lasting final : secret_store::MemoryStore { bool persistent() const override { return true; } };
        keys::KeyRing::use(std::make_unique<keys::KeyRing>(std::make_shared<Lasting>(), std::string()));
        for (const std::string &key : {f.keys.secretKey, base::Crypto::generateKeyPair().secretKey}) REQUIRE_MESSAGE(keys::KeyRing::shared().add(key, &why), why);
        {
            QtFleetClient client3;
            ConsoleWindow third(&client3);
            third.show();
            REQUIRE(client3.setServer(QUrl(url), "admin").isEmpty());
            client3.refresh();
            third.showPage(ConsoleWindow::ScriptsIdx);
            JobsView *view = third.findChild<JobsView *>();
            UPDRAFT_TRY(view->output()->toPlainText().contains("the-secret-word"), 20000);
            REQUIRE(view->openKeyButton()->isHidden());
        }
        keys::KeyRing::use(std::make_unique<keys::KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));
    }
};

UPDRAFT_CASE(TstPrivateScripts, theDialogSaysWhoGetsIt)
UPDRAFT_CASE(TstPrivateScripts, aWholeRunAndWhoCanReadIt)
