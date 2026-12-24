// Encrypted scripts in the console (offscreen): when it offers to encrypt, when it refuses, and a whole run through a real
// fleet server and a real agent, read by the console that signed it and by one that did not.
#include "../support/GuiTestNetwork.h"
#include "../../agent/AgentFixture.h"
#include "FleetServer.h"
#include "../support/FleetServerTest.h"
#include "../support/Snap.h"
#include "../../support/Fetch.h"
#include "updraft/fleet_ui/ConsoleWindow.h"
#include "updraft/fleet_ui/PushDialog.h"
#include "updraft/qt_convert/QtJson.h"

#include <QApplication>
#include <QTemporaryDir>
#include "Test.h"
#include <QTest>
#include "QtTestUtil.h"
#include "ThisComputer.h"

using namespace updraft;
using namespace updraft::fleet_ui;
using base::Json;
using sealed_script::MachineCard;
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

struct Keys {
    QTemporaryDir dir;
    fleet::MachineKey a, b, other;
    Keys()
    {
        std::string why;
        REQUIRE(a.load(path("a"), &why));
        REQUIRE(b.load(path("b"), &why));
        REQUIRE(other.load(path("other"), &why));
    }
    std::string path(const char *name) const { return dir.filePath(name).toStdString(); }
};

} // namespace

class TstPrivateScripts {
public:
    void theDialogOffersItOnlyWhenItCan()
    {
        Keys k;
        const std::string known = k.path("known.json");
        FleetServer::Options o;
        o.adminToken = "admin";
        o.reportToken = "agents";
        o.http.maxRequest = 256 * 1024;
        FleetServer server(o);
        QString err;
        REQUIRE_MESSAGE(FleetServerTest::start(server, &err), qPrintable(err));
        const QString url = QStringLiteral("http://127.0.0.1:%1").arg(server.port());
        const auto report = [&](const std::string &id, const fleet::MachineKey *key) {
            Json list = Json::Array{};
            list.push(Json().set("type", "telemetry").set("machine", id).set("facts", Json().set("os.name", "Linux")));
            if (key) list.push(Json().set("type", "machine_key").set("machine", id).set("key", MachineCard::of(*key, id).toJson()));
            const auto r = test::Fetch::run("POST", url.toStdString() + "/v1/report", "agents", Json().set("reports", list).dump());
            REQUIRE_MESSAGE(r.status == 200, r.body);
        };
        report(kA, &k.a);
        report(kB, nullptr);
        QtFleetClient client;
        REQUIRE(client.setServer(QUrl(url), "admin").isEmpty());
        const auto load = [&](int withKeys) {
            UPDRAFT_TRY((client.refresh(), [&] {
                int n = 0;
                for (const QJsonValue &v : client.machines()) n += v.toObject().contains("key");
                return client.machines().size() == 2 && n == withKeys;
            }()), 10000);
        };
        load(1);
        PrivateScripts scripts(&client);
        scripts.setKnownFile(QString::fromStdString(known));
        PushTarget a, both;
        a.machines = {kA};
        both.all = true;

        EncryptChoice c;
        c.setTarget(a);
        REQUIRE((!c.on() && !c.box()->isEnabled() && !c.blocked()));   // the console has nothing to encrypt with yet
        REQUIRE(c.note()->text().contains("Not encrypted"));
        c.setPrivate(&scripts);
        REQUIRE((c.on() && !c.blocked()));
        REQUIRE(c.note()->text().contains("New keys"));
        c.setTarget(both);   // the other one never had a key
        REQUIRE((!c.on() && !c.blocked()));
        REQUIRE_MESSAGE(c.note()->text().contains("No key for encryption"), qPrintable(c.note()->text()));
        c.setTarget(a);
        REQUIRE(c.on());
        c.setCosigned(true);
        REQUIRE((!c.on() && c.note()->text().contains("second person")));
        c.setCosigned(false);
        c.box()->click();
        REQUIRE((!c.on() && c.note()->text().contains("Not encrypted")));
        c.setTarget(both);
        c.setTarget(a);
        REQUIRE(!c.on());    // what the person chose stays
        c.box()->click();
        REQUIRE(c.on());

        // another key for a machine that is known: blocked until it is accepted, or sent in clear on purpose
        const QString keyFile = k.dir.filePath("signing.key");
        const base::Crypto::KeyPair me = base::Crypto::generateKeyPair();
        REQUIRE(test::writeFile(keyFile.toStdString(), base::Crypto::toBase64(me.secretKey)));
        const auto command = [&] {
            fleet::Script s;
            s.interpreter = "sh";
            s.body = "echo";
            auto c = *PushPlanner::buildScript(s, a, QDateTime::currentDateTimeUtc(), 0).command;
            c.account = "alex";   // PushController::stamp does that before anything is sealed
            return c;
        }();
        REQUIRE(scripts.seal(command, keys::KeyRef::file(keyFile.toStdString())).command);
        UPDRAFT_COMPARE(scripts.sent(QString::fromStdString(command.id)), QString());
        report(kA, &k.other);
        UPDRAFT_TRY((client.refresh(), QtJson::fromQt(client.machines()).array()[0]["key"] == MachineCard::of(k.other, kA).toJson() || QtJson::fromQt(client.machines()).array()[1]["key"] == MachineCard::of(k.other, kA).toJson()), 10000);
        c.setPrivate(&scripts);
        REQUIRE((c.on() && c.blocked()));
        REQUIRE_MESSAGE(c.note()->text().contains("The key has changed"), qPrintable(c.note()->text()));
        REQUIRE(!scripts.seal(command, keys::KeyRef::file(keyFile.toStdString())).command);
        REQUIRE(!c.acceptButton()->isHidden());
        c.box()->click();
        REQUIRE(!c.blocked());
        c.box()->click();
        c.acceptButton()->click();
        REQUIRE((c.on() && !c.blocked()));
        REQUIRE(scripts.seal(command, keys::KeyRef::file(keyFile.toStdString())).command);

        // a list that can't be read is not an empty one
        REQUIRE(test::writeFile(known, "{"));
        c.setPrivate(&scripts);
        REQUIRE((c.blocked() && c.acceptButton()->isHidden()));
        REQUIRE(!scripts.seal(command, keys::KeyRef::file(keyFile.toStdString())).command);

        // the push wizard asks the same way
        REQUIRE(test::writeFile(known, "{\"machines\":{}}"));
        PushDialog dlg(client.machines(), 3);
        dlg.setPrivate(&scripts);
        dlg.preset(fleet::CommandAction::RunScript, {});
        dlg.presetMachines({QString::fromStdString(kA)});
        REQUIRE(dlg.encrypted());
        dlg.cosignBox()->setChecked(true);
        REQUIRE(!dlg.encrypted());
        dlg.cosignBox()->setChecked(false);
        dlg.actionBox()->setCurrentIndex(0);
        REQUIRE(!dlg.encrypted());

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
            REQUIRE(!d.summary()->text().contains("does not know yet"));
            return d.runButton()->isEnabled();
        };
        const auto lost = [&](const QString &mode) {
            std::string why;
            sealed_script::KnownMachines keys(known);
            REQUIRE(keys.remember({{kA, k.a.publicKey()}}, &why));   // now it has another
            REQUIRE(!dialog(a, "fleet-60-encrypt-changed-" + mode));
            REQUIRE(keys.forget(kA, &why));
        };
        REQUIRE(dialog(a, "fleet-61-encrypt-light"));
        lost("light");
        qApp->setPalette(darkPalette());
        REQUIRE(dialog(a, "fleet-61-encrypt-dark"));
        lost("dark");
        qApp->setPalette(light);
    }

    void aWholeRunAndWhoCanReadIt()
    {
        FleetServer::Options o;
        o.http.maxRequest = 4 * 1024 * 1024;
        o.reportToken = "agents";
        o.adminToken = "admin";
        o.keepBodies = true;
        FleetServer server(o);
        QString err;
        REQUIRE_MESSAGE(FleetServerTest::start(server, &err), qPrintable(err));
        const QString url = QStringLiteral("http://127.0.0.1:%1").arg(server.port());
        Fixture f;
        std::string why;
        REQUIRE(f.init());
        const test::ThisComputer here(f.fleet);
        f.publish("1.0.0", f.makePackage("1.0.0", {{"app.txt", "one"}}, &why));
        f.setPolicy(1, "1.0.0");
        AgentConfig cfg = f.config();
        cfg.report.url = url.toStdString() + "/v1/report";
        cfg.report.token = "agents";
        cfg.report.telemetry = true;
        cfg.report.commands = true;
        cfg.scripts.enabled = true;
        cfg.scripts.encryption = AgentConfig::Scripts::Encryption::Required;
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
        console.setMachineKeys(dir.filePath("known/machine-keys.json"));
        console.show();
        REQUIRE(client.setServer(QUrl(url), "admin").isEmpty());
        UPDRAFT_TRY((client.refresh(), client.machines().size() == 1 && client.machines().first().toObject().contains("key")), 20000);
        const QString me = client.machines().first().toObject().value("id").toString();
        ScriptDesk *desk = console.scriptDesk();
        desk->setConfirm([&](const ScriptRunRequest &r, const ScriptReach &reach, const std::vector<fleet::ScriptWarning> &) {
            ScriptRunDialog dlg(r, reach, {}, keyFile, true);
            dlg.setPrivate(console.privateScripts());
            REQUIRE(dlg.runButton()->isEnabled());
            return ScriptDesk::Confirmation{Answer::Run, keys::KeyRef::file(keyFile.toStdString()), dlg.encrypt()->on()};
        });
        desk->open({me});
        ScriptEditorWindow *w = desk->window();
        w->openText(shell, windows ? "@echo the-secret-word\r\n" : "echo the-secret-word\n", {});
        w->targets()->choose({me});
        w->runButton()->click();
        UPDRAFT_TRY(!desk->lastCommand().isEmpty(), 20000);
        UPDRAFT_TRY(w->live()->output()->toPlainText().contains("the-secret-word"), 60000);
        UPDRAFT_TRY(w->live()->note()->text().contains("opened with your key"), 60000);
        UPDRAFT_TRY(w->results()->report().complete() && !w->results()->working() && w->results()->report().rows.size() == 1 && w->results()->report().rows[0].text == results::Row::Text::Complete, 30000);
        REQUIRE(!FleetServerTest::bodies(server).contains("the-secret-word"));
        REQUIRE(QFile::exists(dir.filePath("known/machine-keys.json")));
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
        UPDRAFT_COMPARE(jobs->source(), JobsView::Source::None);
        UPDRAFT_COMPARE(jobs->table()->item(0, 0) != nullptr, true);
        updraft::test::snap(&colleague, "fleet-62-encrypted-history-light");
        colleague.resultsDesk()->open({command});
        UPDRAFT_COMPARE(colleague.privateScripts()->openWith(keys::KeyRef::file(dir.filePath("nothing").toStdString())).isEmpty(), false);
        UPDRAFT_COMPARE(colleague.privateScripts()->openWith(keys::KeyRef::file(keyFile.toStdString())), QString());
        UPDRAFT_TRY(jobs->output()->toPlainText().contains("the-secret-word"), 20000);
        UPDRAFT_TRY(QString::fromUtf8(jobs->shownBody()).contains("the-secret-word"), 20000);
        REQUIRE(jobs->openKeyButton()->isHidden());
        REQUIRE(jobs->note()->text().contains("can't tell yet whether the machine wrote it"));   // it has not met that machine
        UPDRAFT_COMPARE(jobs->source(), JobsView::Source::Server);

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

UPDRAFT_CASE(TstPrivateScripts, theDialogOffersItOnlyWhenItCan)
UPDRAFT_CASE(TstPrivateScripts, aWholeRunAndWhoCanReadIt)
