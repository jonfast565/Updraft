// Signing with a key saved on this computer (offscreen), against a real in-process fleet server: what is sent on the
// click, what is still asked about, and what happens when the key can't be had. The store is in memory, and says it lasts.
#include "../support/FleetServerTest.h"
#include "../support/Snap.h"
#include "FleetServer.h"
#include "Fetch.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/db/Database.h"
#include "updraft/fleet/CommandKeys.h"
#include "updraft/fleet_ui/Choices.h"
#include "updraft/fleet_ui/ConsoleWindow.h"
#include "updraft/fleet_ui/PushPlanner.h"
#include "updraft/keys/SigningKey.h"

#include <QApplication>
#include <QDialog>
#include <QFile>
#include <QTemporaryDir>
#include <QTimer>
#include <QVBoxLayout>
#include "Test.h"
#include "QtTestUtil.h"

using namespace updraft;
using namespace updraft::fleet_ui;
using base::Crypto;
using keys::KeyRing;
using keys::Role;
using VmOp = fleet::VmEntry::Op;

namespace {

struct Store final : secret_store::MemoryStore {
    bool refuse = false;
    int reads = 0;
    Answer read(const std::string &name) override { ++reads; return refuse ? Answer{std::nullopt, true} : MemoryStore::read(name); }
    bool persistent() const override { return true; }
    std::string describe() const override { return "the test store"; }
};

// A key ring of its own for one test; the one in memory afterwards.
struct Ring {
    QTemporaryDir dir;
    std::shared_ptr<Store> store = std::make_shared<Store>();
    std::string key = Crypto::generateKeyPair().secretKey, why;
    Ring() { reopen(); }
    ~Ring() { KeyRing::use(std::make_unique<KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string())); }
    void reopen() { KeyRing::use(std::make_unique<KeyRing>(store, dir.filePath("keys.json").toStdString())); }
    void save() { REQUIRE_MESSAGE(KeyRing::shared().add(key, Role::Commands, &why), why); }
    QString file(const char *name, const std::string &k) const
    {
        QFile f(dir.filePath(name));
        REQUIRE(f.open(QIODevice::WriteOnly));
        f.write(QByteArray::fromStdString(Crypto::toBase64(k)));
        return f.fileName();
    }
};

const QString kId = "0123456789abcdef";

struct World {
    QTemporaryDir dir;
    std::unique_ptr<FleetServer> server;
    QtFleetClient client;
    std::unique_ptr<ConsoleWindow> w;
    QStringList asked;
    qint64 serial = 0;   // each command after the one before, as the console counts them
    qint64 next() { return serial = std::max<qint64>(serial, QDateTime::currentSecsSinceEpoch()) + 1; }

    World()
    {
        FleetServer::Options o;
        o.http.port = 0;
        o.adminToken = "admin";
        o.dataFile = file();
        server = std::make_unique<FleetServer>(o);
        QString err;
        REQUIRE_MESSAGE(FleetServerTest::start(*server, &err), qPrintable(err));
        const std::string report = R"({"reports":[{"type":"telemetry","machine":")" + kId.toStdString() + R"(","platform":"macos-arm64","agent":"1.2.0","label":"Lab host","facts":{"vm.lab01":"suspended","vm.lab02":"started"}}]})";
        UPDRAFT_COMPARE(call("POST", "/v1/report", report).status, 200);
        w = std::make_unique<ConsoleWindow>(&client);
        w->resize(1240, 860);
        w->show();
        w->setKeyPrompt([this](const QString &summary, const QString &) { asked << summary; return QString(); });   // Cancel
        REQUIRE(client.setServer(QUrl(QString::fromStdString(base())), "admin").isEmpty());
        client.refresh();
        UPDRAFT_TRY_COMPARE(w->machines()->model()->rowCount(), 1, 10000);
    }
    std::string file() const { return dir.filePath("fleet.sqlite").toStdString(); }
    void lastSeenAMonthAgo(const std::string &machine) const   // behind the server's back
    {
        std::string err;
        const auto db = db::Database::open("sqlite://" + file(), &err);
        REQUIRE_MESSAGE(db, err);
        REQUIRE(db->execute("UPDATE machine_telemetry SET received = ? WHERE machine = ?", {base::Time::toIso(base::Time::now() - std::chrono::days(30)), machine}));
    }
    std::string base() const { return "http://127.0.0.1:" + std::to_string(server->port()); }
    test::Fetch::Answer call(const std::string &method, const std::string &path, const std::string &body = {}) const { return test::Fetch::run(method, base() + path, "admin", body); }
    int sent() const { return int(base::Json::parse(call("GET", "/admin/commands").body)->operator[]("commands").array().size()); }
    void vm(VmOp op, const QString &name, const QString &snapshot = {})
    {
        fleet::VmEntry e;
        e.op = op;
        e.name = name.toStdString();
        e.snapshot = snapshot.toStdString();
        w->requestControl(ConsoleWindow::vmCommand(op, name, kId, next(), snapshot), ConsoleWindow::vmSummary(e, "Lab host"), QString::fromStdString(fleet::Vms::warning(e)));
    }
};

} // namespace

class TstSavedKeysUi : public QObject {
public:
    void harmlessWorkGoesOnTheClick()
    {
        Ring ring;
        ring.save();
        World d;
        int n = 0;
        const auto goes = [&](const std::function<void()> &f) {
            d.w->showNotice({}, ui_style::Tone::Neutral);
            f();
            test::Wait::waitFor([&] { return !d.w->banner()->text().isEmpty(); }, 10000);
            REQUIRE_MESSAGE(d.w->banner()->text().contains("Sent"), qPrintable(d.w->banner()->text()));
            UPDRAFT_COMPARE(d.sent(), ++n);
            REQUIRE_MESSAGE(d.asked.isEmpty(), qPrintable(d.asked.join('|')));
        };
        goes([&] { d.vm(VmOp::Resume, "lab01"); });
        goes([&] { d.vm(VmOp::Start, "lab01"); });
        goes([&] { d.vm(VmOp::Suspend, "lab02"); });
        goes([&] { d.vm(VmOp::Snapshot, "lab02", "before-3"); });
        for (const auto op : {fleet::JobControl::Op::Pause, fleet::JobControl::Op::Resume})
            goes([&] { d.w->requestControl(ConsoleWindow::jobCommand(op, "cmd-1a2b3c4d5e6f7a8b", kId, d.next()), "Pause it."); });
        goes([&] { d.w->requestPicture(kId, "lab02"); });   // last: it counts its own serial
        UPDRAFT_COMPARE(ring.store->reads, 0);   // held since it was saved
    }

    void theRestIsStillAskedAbout()
    {
        Ring ring;
        ring.save();
        World d;
        d.vm(VmOp::Stop, "lab02");
        d.vm(VmOp::Delete, "lab02");
        d.vm(VmOp::Revert, "lab02", "x1");
        d.vm(VmOp::DeleteSnapshot, "lab02", "x1");
        d.w->requestControl(ConsoleWindow::jobCommand(fleet::JobControl::Op::Stop, "cmd-1a2b3c4d5e6f7a8b", kId, 0), "Stop it.");
        UPDRAFT_COMPARE(int(d.asked.size()), 5);
        d.w->requestControl(ConsoleWindow::vmCommand(VmOp::Start, "lab01", kId, 0), "Start it.", "Something to know.");   // a warning
        UPDRAFT_COMPARE(int(d.asked.size()), 6);

        // more than one machine, everyone, and a script are never harmless
        fleet::Command c = *ConsoleWindow::vmCommand(VmOp::Start, "lab01", kId, 0).command;
        REQUIRE(ConsoleWindow::harmless(c));
        auto two = c;
        two.machines.push_back("fedcba9876543210");
        auto group = c;
        group.hostGroups = {"lab"};
        auto all = c;
        all.allMachines = true;
        auto script = c;
        script.action = fleet::CommandAction::RunScript;
        for (const auto &x : {two, group, all, script}) REQUIRE(!ConsoleWindow::harmless(x));

        // two signatures needed: a person has to see that
        const auto other = Crypto::generateKeyPair();
        QFile f(ring.dir.filePath("operators.json"));
        REQUIRE(f.open(QIODevice::WriteOnly));
        const auto entry = [](const std::string &pub, const char *label) { return base::Json().set("key", Crypto::toBase64(pub)).set("label", label).set("actions", base::Json::Array{"vm"}); };
        f.write(QByteArray::fromStdString(base::Json().set("command_keys", base::Json::Array{entry(keys::SigningKey::publicKeyOf(ring.key), "Alex"), entry(other.publicKey, "Sam")}).set("require_cosign", base::Json::Array{"vm"}).dump()));
        f.close();
        d.w->setKeysFile(f.fileName());
        REQUIRE_MESSAGE(d.w->keysFile()->keys().needsCosign(fleet::CommandAction::Vm), "the keys file was not read");
        d.vm(VmOp::Start, "lab01");
        UPDRAFT_COMPARE(int(d.asked.size()), 7);
        REQUIRE(d.asked.last().contains("two signatures"));
        test::Wait::wait(200);
        UPDRAFT_COMPARE(d.sent(), 0);
    }

    void oneMachineIsWokenAtOnceAndTwoAreAskedAbout()
    {
        Ring ring;
        ring.save();
        World d;
        const std::string sleepers[] = {"fedcba9876543210", "1234123412341234"};
        const auto wakeable = [&](const std::string &id, const char *mac, const char *send) {
            const std::string macs = *mac ? "[\"" + std::string(mac) + "\"]" : "[]";
            UPDRAFT_COMPARE(d.call("POST", "/v1/report", R"({"reports":[{"type":"telemetry","machine":")" + id + R"(","platform":"macos-arm64","agent":"1.2.0","facts":{"cpu.percent":3}}]})").status, 200);
            UPDRAFT_COMPARE(d.call("POST", "/v1/report", R"({"reports":[{"type":"machine_wake","machine":")" + id + R"(","network":"office","macs":)" + macs + R"(,"send":)" + send + "}]}").status, 200);
        };
        wakeable(kId.toStdString(), "", "true");
        wakeable(sleepers[0], "a4:83:e7:01:02:03", "false");
        wakeable(sleepers[1], "a4:83:e7:01:02:04", "false");
        for (const std::string &id : sleepers) d.lastSeenAMonthAgo(id);
        emit d.w->machines()->wakeRequested({QString::fromStdString(sleepers[0]), QString::fromStdString(sleepers[1])});
        test::Wait::waitFor([&] { return !d.asked.isEmpty() || !d.w->banner()->text().isEmpty(); }, 10000);
        REQUIRE_MESSAGE(!d.asked.isEmpty(), qPrintable(d.w->banner()->text()));
        test::Wait::wait(200);
        UPDRAFT_COMPARE(d.sent(), 0);
        d.asked.clear();
        emit d.w->machines()->wakeRequested({QString::fromStdString(sleepers[0])});
        UPDRAFT_TRY(d.sent() == 1, 10000);
        REQUIRE(d.asked.isEmpty());
    }

    void aSecondClickIsNotASecondCommand()
    {
        Ring ring;
        ring.save();
        World d;
        d.w->showPage(ConsoleWindow::MachinesIdx);
        d.w->machines()->selectMachine(kId);
        VmPanel *vms = d.w->machines()->vms();
        UPDRAFT_TRY(vms->isVisibleTo(d.w.get()), 10000);
        vms->table()->selectRow(0);
        vms->resumeButton()->click();
        vms->resumeButton()->click();
        vms->table()->selectRow(1);
        vms->suspendButton()->click();   // something else goes, with a higher serial than the one still on its way
        UPDRAFT_TRY(d.sent() == 2, 10000);
        test::Wait::wait(200);
        UPDRAFT_COMPARE(d.sent(), 2);
    }

    void withoutAKeyOrWhenItIsRefusedThereIsADialog()
    {
        Ring ring;
        World d;
        d.vm(VmOp::Start, "lab01");
        UPDRAFT_COMPARE(int(d.asked.size()), 1);   // none saved
        ring.save();
        ring.reopen();
        ring.store->refuse = true;
        ring.store->reads = 0;
        d.vm(VmOp::Start, "lab01");
        d.vm(VmOp::Start, "lab01");
        UPDRAFT_COMPARE(int(d.asked.size()), 3);
        UPDRAFT_COMPARE(ring.store->reads, 1);     // the system asked the person once
        UPDRAFT_COMPARE(d.sent(), 0);

        SignDialog dlg("Start the VM “lab01”.", {}, d.w.get());
        dlg.show();
        packager_ui::KeyField *k = dlg.keyField();
        REQUIRE((k->note()->isVisible() && k->note()->text().contains("refused by the test store")));
        REQUIRE((k->key().none() && !dlg.signButton()->isEnabled() && !k->rememberBox()->isVisible()));
        snapBoth(&dlg, "saved-keys-refused");
        ring.store->refuse = false;
        k->otherButton()->click();                 // "Use the saved key": asks again
        REQUIRE((k->key().isSaved() && dlg.signButton()->isEnabled() && !k->note()->isVisible()));
    }

    void aPickedKeyIsRememberedOnlyWhenAccepted()
    {
        Ring ring;
        const QString file = ring.file("me.key", ring.key);
        {
            SignDialog dlg("Start it.", {});
            dlg.show();
            REQUIRE((dlg.keyField()->rememberBox()->isVisible() && dlg.keyField()->rememberBox()->isChecked() && !dlg.keyField()->otherButton()->isVisible()));
            dlg.keyEdit()->setText(file);
            snapBoth(&dlg, "saved-keys-first");
            dlg.reject();
        }
        REQUIRE(KeyRing::shared().all().empty());
        {
            SignDialog dlg("Start it.", file);
            dlg.show();
            dlg.keyField()->rememberBox()->setChecked(false);
            dlg.accept();
        }
        REQUIRE(KeyRing::shared().all().empty());
        {
            SignDialog dlg("Start it.", file);
            dlg.show();
            dlg.accept();
        }
        UPDRAFT_COMPARE(KeyRing::shared().signingKey(Role::Commands).key, ring.key);
        REQUIRE(QFile::exists(file));

        SignDialog dlg("Stop the VM “lab01” on Lab host.", file);
        dlg.show();
        packager_ui::KeyField *k = dlg.keyField();
        REQUIRE((k->key().isSaved() && !dlg.keyEdit()->isVisible() && dlg.signButton()->isEnabled()));
        snapBoth(&dlg, "saved-keys-then");
        k->otherButton()->click();                 // another key, for this once: never saved in passing
        REQUIRE((k->key().none() && dlg.keyEdit()->isVisible() && !dlg.signButton()->isEnabled() && !k->rememberBox()->isVisible()));
        dlg.keyEdit()->setText(ring.file("other.key", Crypto::generateKeyPair().secretKey));
        UPDRAFT_COMPARE(k->key().path(), ring.dir.filePath("other.key").toStdString());
        dlg.accept();
        UPDRAFT_COMPARE(KeyRing::shared().signingKey(Role::Commands).key, ring.key);
    }

    void settingsListAddAndRemove()
    {
        Ring ring;
        World d;
        d.w->showPage(ConsoleWindow::SettingsIdx);
        SavedKeysPanel *p = d.w->savedKeys();
        const std::string other = Crypto::generateKeyPair().secretKey;
        bool agree = false;
        QStringList questions;
        p->confirm = [&](const QString &title, const QString &, const QString &) { questions << title; return agree; };
        p->chooseFile = [&] { return ring.file("me.key", ring.key); };
        REQUIRE((p->table()->isHidden() && p->addButton()->isEnabled() && !p->removeButton()->isEnabled()));
        p->addButton()->click();
        UPDRAFT_COMPARE(p->table()->rowCount(), 1);
        REQUIRE(questions.isEmpty());
        p->chooseFile = [&] { return ring.file("other.key", other); };
        p->addButton()->click();
        UPDRAFT_COMPARE(questions, QStringList{"Replace the key?"});
        UPDRAFT_COMPARE(p->table()->rowCount(), 1);          // not agreed to
        agree = true;
        p->addButton()->click();
        UPDRAFT_COMPARE(p->table()->rowCount(), 2);
        UPDRAFT_COMPARE(p->table()->item(0, 2)->text(), QString("Retired"));
        UPDRAFT_COMPARE(p->table()->item(1, 2)->text(), QString("In use"));
        const QString print = QString::fromStdString(fleet::KeyFingerprint::of(keys::SigningKey::publicKeyOf(other)));
        REQUIRE(print.startsWith(p->table()->item(1, 1)->text()));
        snapBoth(d.w.get(), "saved-keys-settings");
        p->chooseFile = [&] { return ring.dir.filePath("nothing"); };
        p->addButton()->click();
        REQUIRE((!p->note()->isHidden() && p->note()->text().contains("Can't read")));
        p->table()->selectRow(1);
        agree = false;
        p->removeButton()->click();
        UPDRAFT_COMPARE(p->table()->rowCount(), 2);
        agree = true;
        p->removeButton()->click();
        UPDRAFT_COMPARE(p->table()->rowCount(), 1);
        REQUIRE(!KeyRing::shared().signer(Role::Commands));   // the retired one does not step in
    }

private:
    static void snapBoth(QWidget *w, const char *name)
    {
        test::snap(w, name);
        const QPalette light = qApp->palette();
        QPalette p;
        for (auto r : {QPalette::Window, QPalette::Base, QPalette::AlternateBase, QPalette::Button}) p.setColor(r, QColor(0x1e, 0x1e, 0x1e));
        for (auto r : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText}) p.setColor(r, QColor(0xef, 0xef, 0xef));
        qApp->setPalette(p);
        test::snap(w, (QByteArray(name) + "-dark").constData());
        qApp->setPalette(light);
    }
};

UPDRAFT_CASE(TstSavedKeysUi, harmlessWorkGoesOnTheClick)
UPDRAFT_CASE(TstSavedKeysUi, theRestIsStillAskedAbout)
UPDRAFT_CASE(TstSavedKeysUi, oneMachineIsWokenAtOnceAndTwoAreAskedAbout)
UPDRAFT_CASE(TstSavedKeysUi, aSecondClickIsNotASecondCommand)
UPDRAFT_CASE(TstSavedKeysUi, withoutAKeyOrWhenItIsRefusedThereIsADialog)
UPDRAFT_CASE(TstSavedKeysUi, aPickedKeyIsRememberedOnlyWhenAccepted)
UPDRAFT_CASE(TstSavedKeysUi, settingsListAddAndRemove)
