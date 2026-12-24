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
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet_ui/Choices.h"
#include "updraft/fleet_ui/ConsoleWindow.h"
#include "updraft/fleet_ui/PushPlanner.h"
#include "updraft/keys/SigningKey.h"
#include "updraft/model/SignedDocument.h"

#include <QApplication>
#include <QDialog>
#include <QDir>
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
        w->requestControl(ConsoleWindow::vmCommand(op, {name}, kId, next(), snapshot), ConsoleWindow::vmSummary(e, "Lab host"), QString::fromStdString(fleet::Vms::warning(e)));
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
            goes([&] { d.w->requestControl(ConsoleWindow::jobCommand(op, "cmd-1a2b3c4d5e6f7a8b", {kId}, d.next()), "Pause it."); });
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
        d.w->requestControl(ConsoleWindow::jobCommand(fleet::JobControl::Op::Stop, "cmd-1a2b3c4d5e6f7a8b", {kId}, 0), "Stop it.");
        UPDRAFT_COMPARE(int(d.asked.size()), 5);
        d.w->requestControl(ConsoleWindow::vmCommand(VmOp::Start, {"lab01"}, kId, 0), "Start it.", "Something to know.");   // a warning
        UPDRAFT_COMPARE(int(d.asked.size()), 6);

        // more than one machine, everyone, and a script are never harmless
        fleet::Command c = *ConsoleWindow::vmCommand(VmOp::Start, {"lab01"}, kId, 0).command;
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

    // From Settings, with a machine that says which keys it knows: set up, started, held up, gone on with, finished, restored.
    void changingTheKey()
    {
        Ring ring;
        ring.save();
        World d;
        const QString site = ring.dir.filePath("site"), safe = ring.dir.filePath("safe");
        REQUIRE((QDir().mkpath(site) && QDir().mkpath(safe)));
        const std::string policy = R"({"serial":1,"products":{}})";
        REQUIRE((publish::PolicyFile{policy, SignedDocument::sign(policy, ring.key)}.write((site + "/channels.json").toStdString(), nullptr)));
        RotationPanel *p = d.w->rotationPanel();
        RotationController *r = d.w->rotation();
        r->setRecord(ring.dir.filePath("rotation.json"));
        d.w->showPage(ConsoleWindow::SettingsIdx);
        REQUIRE((!p->setupButton()->isEnabled() && p->status()->text().startsWith("Off.")));   // nowhere to publish yet
        publish::Destination to;
        to.kind = publish::Destination::Kind::Folder;
        to.folder = site.toStdString();
        d.w->publishing()->setDestination(to);
        REQUIRE(p->setupButton()->isEnabled());

        RotationSetupDialog s(r->record(), d.client.server().toString(), to, d.w.get());
        s.show();
        const auto refused = [&](const char *why) { s.okButton()->click(); return s.isVisible() && s.problem()->text().contains(why); };
        REQUIRE(refused("not the code"));
        const QString code = s.codeShown()->text();
        s.codeTyped()->setText(code.toLower());
        REQUIRE(refused("folder"));
        s.backupEdit()->setPath(safe);
        s.reposEdit()->setText("acme");
        REQUIRE(refused("owner/name"));
        s.reposEdit()->clear();
        REQUIRE(refused("never report"));
        REQUIRE(!s.setup());
        snapBoth(&s, "key-change-setup");
        s.silentBox()->setCurrentIndex(1);
        s.okButton()->click();
        REQUIRE(s.setup());
        QString why = "?";
        r->setUp(*s.setup(), [&](const QString &w) { why = w; });
        UPDRAFT_TRY(r->status().stage == rotation::Stage::Idle, 10000);
        UPDRAFT_COMPARE(why, QString());
        REQUIRE((p->table()->isHidden() && p->status()->text().contains("90 days")));

        QStringList asked;
        p->confirm = [&](const QString &title, const QString &question, const QString &) { asked << title + question; return true; };
        p->startButton()->click();
        UPDRAFT_TRY(r->status().stage == rotation::Stage::Introducing && !r->status().holdups.empty(), 10000);
        UPDRAFT_COMPARE(p->table()->rowCount(), 1);
        UPDRAFT_COMPARE(p->table()->item(0, 0)->text(), QString("Lab host"));
        UPDRAFT_COMPARE(d.w->savedKeys()->table()->rowCount(), 2);
        UPDRAFT_COMPARE(d.w->savedKeys()->table()->item(1, 2)->text(), QString("Next"));
        REQUIRE(!d.w->savedKeys()->addButton()->isEnabled());
        REQUIRE((p->startButton()->isHidden() && !p->forgetButton()->isEnabled()));
        p->table()->selectRow(0);
        REQUIRE(p->forgetButton()->isEnabled());
        QStringList forgotten;
        QObject::connect(p, &RotationPanel::forgetRequested, p, [&](const QStringList &ids) { forgotten = ids; });
        d.w->showNotice({}, ui_style::Tone::Neutral);
        p->forgetButton()->click();
        UPDRAFT_COMPARE(forgotten, QStringList{kId});
        REQUIRE(d.w->banner()->text().contains("Sign in as an admin"));
        snapBoth(p->parentWidget(), "key-change-waits");
        snapBoth(d.w.get(), "key-change-settings");

        // the machine learns it: then the new key signs, without anybody asked
        const std::string next = KeyRing::shared().next()->publicKey;
        const auto says = [&](int policySerial) {
            const std::string f = "[\"" + fleet::KeyFingerprint::of(next) + "\"]";
            UPDRAFT_COMPARE(d.call("POST", "/v1/report", R"({"reports":[{"type":"trusted_keys","machine":")" + kId.toStdString() + R"(","sequence":1,"publisher":)" + f + R"(,"commands":)" + f + R"(,"policy":)" + std::to_string(policySerial) + "}]}").status, 200);
            const auto before = d.client.machines();
            d.client.refresh();
            UPDRAFT_TRY(d.client.machines() != before, 10000);
            r->advance();
        };
        says(1);
        UPDRAFT_TRY(r->status().stage == rotation::Stage::Confirming, 10000);
        UPDRAFT_COMPARE(KeyRing::shared().signer(Role::Commands)->publicKey, next);
        REQUIRE(p->table()->item(0, 1)->text().contains("policy"));
        p->table()->clearSelection();
        p->goOnButton()->click();   // a person decides the rest
        UPDRAFT_TRY(r->status().stage == rotation::Stage::Idle, 10000);
        REQUIRE((asked.size() == 2 && asked[1].contains("Lab host") && asked[1].contains("can't be undone")));
        REQUIRE((p->table()->isHidden() && !p->copyButton()->isHidden() && p->status()->text().contains("New installers")));
        REQUIRE(d.w->activity()->count() >= 4);
        snapBoth(p->parentWidget(), "key-change-done");

        // another computer, with the backup and the paper
        KeyRing::use(std::make_unique<KeyRing>(std::make_shared<Store>(), ring.dir.filePath("other.json").toStdString()));
        p->chooseBackup = [&] { return safe + "/updraft-signing-keys.backup"; };
        p->askCode = [] { return QString("1234"); };
        p->restoreButton()->click();
        REQUIRE(KeyRing::shared().all().empty());
        p->askCode = [&] { return code; };
        p->restoreButton()->click();
        UPDRAFT_COMPARE(KeyRing::shared().all().size(), std::size_t(2));
        UPDRAFT_COMPARE(KeyRing::shared().signer(Role::Commands)->publicKey, next);
    }

    // The same command once more, or only where it failed: from the signed bytes, asked about, and signed anew.
    void aPushGoesOutAgain()
    {
        Ring ring;
        ring.save();
        World d;
        const QString other = "fedcba9876543210";
        UPDRAFT_COMPARE(d.call("POST", "/v1/report", R"({"reports":[{"type":"telemetry","machine":"fedcba9876543210","platform":"macos-arm64","agent":"1.2.0","label":"Front desk","facts":{}}]})").status, 200);
        const auto send = [&](const std::string &key) {
            PushTarget t;
            t.machines = {kId.toStdString(), other.toStdString()};
            const auto built = PushPlanner::build(fleet::CommandAction::Install, "acme-app", "2.1.0", t, false, QDateTime::currentDateTimeUtc(), d.next());
            REQUIRE_MESSAGE(built.command, built.error);
            UPDRAFT_COMPARE(d.call("POST", "/admin/commands", fleet::CommandSigner::sign(*built.command, key)).status, 200);
            return *built.command;
        };
        const auto first = send(ring.key);
        const std::string result = R"({"reports":[{"type":"command_result","machine":")" + kId.toStdString() + R"(","command":")" + first.id + R"(","outcome":"failed","code":"download","final":true}]})";
        UPDRAFT_COMPARE(d.call("POST", "/v1/report", result).status, 200);
        d.client.refresh();
        d.w->showPage(ConsoleWindow::RolloutsIdx);
        RolloutsPage *page = d.w->rollouts();
        REQUIRE((!page->againButton()->isEnabled() && !page->retryButton()->isEnabled()));   // nothing chosen
        UPDRAFT_TRY(page->table()->rowCount() == 1 && d.client.machines().size() == 2, 10000);
        page->table()->selectRow(0);
        UPDRAFT_TRY(page->againButton()->isEnabled() && page->retryButton()->isEnabled(), 10000);
        snapBoth(d.w.get(), "keys-20-push-again");

        page->againButton()->click();   // the prompt says no
        UPDRAFT_TRY(d.asked.size() == 1, 10000);
        REQUIRE_MESSAGE((d.asked[0].contains("acme-app 2.1.0") && d.asked[0].contains("Lab host") && d.asked[0].contains("Front desk")), qPrintable(d.asked[0]));
        UPDRAFT_COMPARE(d.sent(), 1);
        const QString keyFile = ring.file("signing.key", ring.key);
        d.w->setKeyPrompt([&](const QString &summary, const QString &) { d.asked << summary; return keyFile; });
        page->retryButton()->click();
        UPDRAFT_TRY(d.sent() == 2, 10000);
        REQUIRE_MESSAGE((d.asked[1].contains("Lab host") && !d.asked[1].contains("Front desk")), qPrintable(d.asked[1]));
        const auto newest = base::Json::parse(d.call("GET", "/admin/commands").body).value()["commands"][0];
        UPDRAFT_COMPARE(newest["targets"]["machines"].size(), std::size_t(1));
        REQUIRE((newest["id"].asString() != first.id && newest["serial"].asInt() > first.serial));

        // signed by nobody this computer knows: not offered for signing
        d.serial = newest["serial"].asInt();
        send(Crypto::generateKeyPair().secretKey);
        d.client.refresh();
        UPDRAFT_TRY_COMPARE(page->table()->rowCount(), 3, 10000);
        page->table()->selectRow(0);
        d.w->showNotice({}, ui_style::Tone::Neutral);
        page->againButton()->click();
        UPDRAFT_TRY(d.w->banner()->text().contains("key this computer knows"), 10000);
        UPDRAFT_COMPARE(d.sent(), 3);
        UPDRAFT_COMPARE(d.asked.size(), 2);
    }

    // A script sent again goes through the scripts' own confirmation, with its typed count.
    void aScriptGoesOutAgainThroughItsOwnQuestion()
    {
        Ring ring;
        ring.save();
        World d;
        PushTarget t;
        t.machines = {kId.toStdString()};
        fleet::Script s;
        s.interpreter = "bash";
        s.body = "echo again\n";
        const auto built = PushPlanner::buildScript(s, t, QDateTime::currentDateTimeUtc(), d.next());
        REQUIRE(built.command);
        UPDRAFT_COMPARE(d.call("POST", "/admin/commands", fleet::CommandSigner::sign(*built.command, ring.key)).status, 200);
        d.client.refresh();
        d.w->showPage(ConsoleWindow::RolloutsIdx);
        UPDRAFT_TRY_COMPARE(d.w->rollouts()->table()->rowCount(), 1, 10000);
        d.w->rollouts()->table()->selectRow(0);
        QString seen;
        d.w->scriptDesk()->setConfirm([&](const ScriptRunRequest &r, auto &&...) { seen = QString::fromStdString(r.script.body); return ScriptDesk::Confirmation{}; });
        d.w->rollouts()->againButton()->click();
        UPDRAFT_TRY(!seen.isEmpty(), 10000);
        UPDRAFT_COMPARE(seen, QString("echo again\n"));
        UPDRAFT_COMPARE(d.sent(), 1);
        REQUIRE(d.asked.isEmpty());
    }

    // Several VMs or jobs: one question that names them all, and only what the button can apply to.
    void severalVmsAndJobsAtOnce()
    {
        Ring ring;
        ring.save();
        World d;
        const QString keyFile = ring.file("signing.key", ring.key);
        d.w->showPage(ConsoleWindow::MachinesIdx);
        d.w->machines()->selectMachine(kId);
        VmPanel *vms = d.w->machines()->vms();
        UPDRAFT_TRY(vms->table()->rowCount() == 2, 10000);
        vms->table()->selectAll();
        UPDRAFT_COMPARE(vms->selectedVms().size(), 2);
        REQUIRE((vms->selectedVm().isEmpty() && !vms->pictureButton()->isEnabled() && vms->stopButton()->isEnabled()));
        vms->stopButton()->click();
        UPDRAFT_COMPARE(d.asked.size(), 1);
        UPDRAFT_COMPARE(d.asked[0], QString("Stop the VM “lab02” on Lab host."));   // the other is suspended
        UPDRAFT_COMPARE(d.call("POST", "/v1/report", R"({"reports":[{"type":"telemetry","machine":")" + kId.toStdString() + R"(","platform":"macos-arm64","agent":"1.2.0","label":"Lab host","facts":{"vm.lab01":"started","vm.lab02":"started"}}]})").status, 200);
        d.client.refresh();
        UPDRAFT_TRY(vms->table()->item(0, 1)->text() == vms->table()->item(1, 1)->text(), 10000);
        UPDRAFT_COMPARE(vms->selectedVms().size(), 2);
        vms->stopButton()->click();
        UPDRAFT_COMPARE(d.asked.size(), 2);
        REQUIRE_MESSAGE(d.asked[1].contains("the VMs “lab01”, “lab02” on Lab host"), qPrintable(d.asked[1]));

        // two jobs from two commands
        const auto start = [&] {
            PushTarget t;
            t.machines = {kId.toStdString()};
            fleet::Script s;
            s.interpreter = "bash";
            s.body = "sleep 600\n";
            const auto built = PushPlanner::buildScript(s, t, QDateTime::currentDateTimeUtc(), d.next());
            REQUIRE(built.command);
            UPDRAFT_COMPARE(d.call("POST", "/admin/commands", fleet::CommandSigner::sign(*built.command, ring.key)).status, 200);
            const std::string r = R"({"reports":[{"type":"command_result","machine":")" + kId.toStdString() + R"(","command":")" + built.command->id + R"(","outcome":"applied","code":"started"}]})";
            UPDRAFT_COMPARE(d.call("POST", "/v1/report", r).status, 200);
            return QString::fromStdString(built.command->id);
        };
        const QString one = start(), two = start();
        d.client.refresh();
        d.w->showPage(ConsoleWindow::ScriptsIdx);
        JobsView *jobs = d.w->scripts()->view();
        UPDRAFT_TRY_COMPARE(jobs->table()->rowCount(), 2, 10000);
        jobs->table()->selectAll();
        UPDRAFT_COMPARE(jobs->selectedJobs().size(), 2);
        REQUIRE((jobs->selectedJob().isEmpty() && jobs->stopButton()->isEnabled() && !jobs->resumeButton()->isEnabled() && !jobs->resultsButton()->isEnabled()));
        snapBoth(d.w.get(), "keys-21-several-jobs");
        d.client.refresh();
        test::Wait::wait(400);
        UPDRAFT_COMPARE(jobs->selectedJobs().size(), 2);   // a refresh keeps them
        d.asked.clear();
        d.w->setKeyPrompt([&](const QString &summary, const QString &) { d.asked << summary; return keyFile; });
        jobs->stopButton()->click();
        UPDRAFT_TRY(d.sent() == 4, 10000);
        UPDRAFT_COMPARE(d.asked.size(), 1);
        REQUIRE_MESSAGE((d.asked[0].startsWith("Stop 2 jobs") && d.asked[0].contains(one) && d.asked[0].contains(two) && d.asked[0].contains("Lab host")), qPrintable(d.asked[0]));
    }

    // Machines chosen beforehand are not asked for again, but named, and can be changed.
    void theWizardSkipsWhatIsKnown()
    {
        QJsonArray machines;
        for (const auto &[id, label] : {std::pair{"0123456789abcdef", "Lab host"}, std::pair{"fedcba9876543210", "Front desk"}})
            machines.append(QJsonObject{{"id", id}, {"label", label}, {"platform", "macos-arm64"}, {"presence", "Online"}});
        PushDialog dlg(machines, 3);
        dlg.preset(fleet::CommandAction::CheckNow, {});
        dlg.presetMachines({kId});
        dlg.show();
        REQUIRE((dlg.chosenFor()->isVisible() && dlg.chosenFor()->text() == "For: Lab host"));
        snapBoth(&dlg, "keys-22-push-known");
        dlg.next();
        UPDRAFT_COMPARE(dlg.currentId(), dlg.pageIds().last());
        REQUIRE_MESSAGE(dlg.review()->text().contains("Lab host"), qPrintable(dlg.review()->text()));
        dlg.back();
        dlg.otherMachines()->click();
        REQUIRE(!dlg.chosenFor()->isVisible());
        dlg.next();
        REQUIRE(dlg.currentId() != dlg.pageIds().last());
        dlg.machinePicker()->search()->setText("front");
        REQUIRE((dlg.machinePicker()->list()->item(0)->isHidden() && !dlg.machinePicker()->list()->item(1)->isHidden()));
        UPDRAFT_COMPARE(dlg.machinePicker()->chosen(), QStringList{kId});   // hidden is not unticked
        snapBoth(&dlg, "keys-23-push-search");

        PushDialog unknown(machines, 3);
        unknown.preset(fleet::CommandAction::CheckNow, {});
        unknown.presetMachines({"00000000000000aa"});   // forgotten meanwhile: who gets it has to be asked
        unknown.show();
        REQUIRE(!unknown.chosenFor()->isVisible());
        unknown.next();
        REQUIRE(unknown.currentId() != unknown.pageIds().last());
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
UPDRAFT_CASE(TstSavedKeysUi, changingTheKey)
UPDRAFT_CASE(TstSavedKeysUi, aPushGoesOutAgain)
UPDRAFT_CASE(TstSavedKeysUi, aScriptGoesOutAgainThroughItsOwnQuestion)
UPDRAFT_CASE(TstSavedKeysUi, severalVmsAndJobsAtOnce)
UPDRAFT_CASE(TstSavedKeysUi, theWizardSkipsWhatIsKnown)
