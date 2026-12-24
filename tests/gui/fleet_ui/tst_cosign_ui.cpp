// The console's side of commands two people sign (offscreen), against a real in-process fleet server: pushing one,
// the waiting list, the review, approving and declining, and whose names show where.
// UPDRAFT_SCREENSHOTS=<dir> also saves them in light and dark mode.
#include "../support/Snap.h"
#include "FleetServer.h"
#include "../support/FleetServerTest.h"
#include "Operators.h"
#include "SealedScripts.h"
#include "Vouching.h"
#include "ThisComputer.h"
#include "updraft/fleet_ui/ConsoleWindow.h"
#include "updraft/fleet_ui/PushDialog.h"
#include "updraft/fleet_ui/SecondSignature.h"
#include "updraft/ui_style/Theme.h"

#include <QApplication>
#include <QAbstractButton>
#include <QAbstractItemView>
#include <QDir>
#include <QFile>
#include <QHeaderView>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QTest>
#include "QtTestUtil.h"

using namespace updraft;
using namespace updraft::fleet_ui;
using test::Operator;
using test::Operators;
using test::TestFleet;
using test::ThisComputer;

namespace {

const std::string kMachine = "0123456789abcdef";

QPalette darkPalette()
{
    QPalette p;
    const std::pair<QPalette::ColorRole, int> colours[] = {{QPalette::Window, 0x1e1e1e}, {QPalette::WindowText, 0xefefef}, {QPalette::Base, 0x191919}, {QPalette::Text, 0xefefef},
                                                            {QPalette::Button, 0x2a2a2a}, {QPalette::ButtonText, 0xefefef}, {QPalette::Highlight, 0x338ced}, {QPalette::PlaceholderText, 0x9c9c9c}};
    for (const auto &[role, rgb] : colours) p.setColor(role, QColor::fromRgb(QRgb(rgb)));
    return p;
}

// Both looks of a widget, made afresh by `make` for each (a dialog takes its style when it is built).
template <typename Make> void snapBoth(const QString &name, Make make)
{
    const QPalette light = qApp->palette();
    for (const bool dark : {false, true}) {
        qApp->setPalette(dark ? darkPalette() : light);
        const auto w = make();
        w->show();
        test::snap(w.get(), name + (dark ? "-dark" : "-light"));
    }
    qApp->setPalette(light);
}

void everythingNamed(QWidget *w)
{
    for (auto *b : w->findChildren<QAbstractButton *>())
        if (b->isVisibleTo(w)) REQUIRE_MESSAGE(!(b->accessibleName() + b->text()).trimmed().isEmpty(), b->metaObject()->className());
    for (auto *t : w->findChildren<QAbstractItemView *>())
        if (!qobject_cast<QHeaderView *>(t) && t->isVisibleTo(w)) REQUIRE_MESSAGE(!t->accessibleName().isEmpty(), t->metaObject()->className());
    for (auto *e : w->findChildren<QLineEdit *>()) if (e->isVisibleTo(w)) REQUIRE(!e->accessibleName().isEmpty());
    for (auto *p : w->findChildren<QPlainTextEdit *>()) if (p->isVisibleTo(w)) REQUIRE(!p->accessibleName().isEmpty());
}

struct Desk {
    Operator alex{"Alex from IT", {"run-script", "install", "job"}}, sam{"Sam", {"run-script", "install"}}, stranger{"", {"run-script"}};
    TestFleet fleet = Operators::fleet({&alex, &sam}, {"run-script"});
    ThisComputer here;   // knows no fleet yet
    QTemporaryDir dir;
    FleetServer server{[this] {
        FleetServer::Options o;
        o.adminToken = "admin";
        o.rootFile = file("root.pem", fleet.root.front().pem()).toStdString();
        o.updates.folder = dir.filePath("updates").toStdString();
        QDir().mkpath(dir.filePath("updates"));
        return o;
    }()};
    QtFleetClient client;
    std::unique_ptr<ConsoleWindow> w;

    QString file(const QString &name, const std::string &text) const
    {
        QFile f(dir.filePath(name));
        if (f.open(QIODevice::WriteOnly)) f.write(QByteArray::fromStdString(text));
        return f.fileName();
    }
    QString key(const Operator &o) const { return file(QString::fromStdString(o.fingerprint().substr(0, 8)) + ".key", base::Crypto::toBase64(o.pair.secretKey)); }
    // The server has this trust file from now on.
    void publish(const TestFleet &f) const
    {
        file("updates/trust.json", f.json());
        file("updates/trust.json.sig", f.sig());
    }
    bool init(bool known = true)
    {
        QString err;
        fleet.account(alex.id()).may.emplace_back(Right::kEnrol);
        publish(fleet);
        if (known) ThisComputer::know(fleet);
        if (!FleetServerTest::start(server, &err)) return false;
        const std::string seen = R"({"reports":[{"type":"telemetry","machine":")" + kMachine + R"(","host_groups":["lab"],"facts":{"os.name":"Linux"}}]})";
        if (test::Fetch::run("POST", "http://127.0.0.1:" + std::to_string(server.port()) + "/v1/report", "", seen).status != 200) return false;
        test::Vouching::by(fleet, alex, server, kMachine);
        w = std::make_unique<ConsoleWindow>(&client);
        w->resize(1240, 760);
        w->show();
        w->showPage(ConsoleWindow::RolloutsIdx);
        return client.setServer(QUrl(QStringLiteral("http://127.0.0.1:%1").arg(server.port())), "admin").isEmpty();
    }
    // Any operator's first signature, sent the way their console does.
    bool pushFirst(fleet::Command c, const Operator &by)
    {
        c.account = by.id();
        const base::Json body = base::Json().set("envelope", *base::Json::parse(fleet::CommandSigner::signFirst(sealed(c, by), by.pair.secretKey)));
        return call("POST", "/admin/pending", QByteArray::fromStdString(body.dump())).first == 200;
    }
    // For kMachine, whose key nobody here has, and both people.
    fleet::Command sealed(fleet::Command c, const Operator &by) const
    {
        c.account = by.id();
        return test::SealedScripts::of(c, {{kMachine, base::Crypto::generateKeyPair().publicKey}}, by.pair.secretKey, {alex.pair.publicKey, sam.pair.publicKey});
    }
    std::pair<int, QJsonObject> call(const QByteArray &method, const QString &path, const QByteArray &body = {})
    {
        int status = -1;
        QJsonObject answer;
        client.request(method, path, body, [&](int s, const QJsonObject &o) { status = s; answer = o; });
        (void)test::Wait::waitFor([&] { return status >= 0; }, 10000);
        return {status, answer};
    }
    int waiting() { return int(call("GET", "/admin/pending").second.value(u"pending").toArray().size()); }
    static fleet::Command script(std::int64_t serial)
    {
        auto c = Operators::script(serial, kMachine, "#!/bin/sh\n# clean old caches\nfor d in /var/cache/acme /tmp/acme; do\n  rm -rf \"$d\"\ndone\necho done \u202e\n");
        c.script.args = {"--force"};
        c.hostGroups = {"lab"};
        return c;
    }
};

} // namespace

class TstCosignUi {
public:
    void thePushDialogAsksForASecondSignatureWhenTheTrustFileSaysSo()
    {
        Desk d;
        const Trust trust = d.fleet.trust();
        const auto dialog = [&] {
            auto dlg = std::make_unique<PushDialog>(QJsonArray{QJsonObject{{"id", QString::fromStdString(kMachine)}, {"presence", "Online"}}}, 0);
            dlg->setTrust(trust);
            dlg->preset(fleet::CommandAction::RunScript, {});
            dlg->scriptFileEdit()->setText(d.file("s.sh", "echo hi\n"));
            dlg->keyEdit()->setText(d.key(d.alex));
            return dlg;
        };
        auto dlg = dialog();
        REQUIRE(dlg->cosignBox()->isChecked());
        REQUIRE(dlg->cosignNote()->text().contains("Needs two signatures"));
        UPDRAFT_COMPARE(dlg->buttonText(QWizard::FinishButton), QString("Sign first"));
        dlg->cosignBox()->setChecked(false);
        REQUIRE(dlg->cosignNote()->text().contains("will refuse it"));
        dlg->preset(fleet::CommandAction::CheckNow, {});
        REQUIRE(!dlg->cosignBox()->isChecked());
        REQUIRE(dlg->cosignNote()->text().isEmpty());
        UPDRAFT_COMPARE(dlg->buttonText(QWizard::FinishButton), QString("Sign and send"));

        dlg = dialog();
        dlg->restart();
        dlg->next();
        dlg->next();
        dlg->keyEdit()->setText(d.key(d.stranger));
        REQUIRE(!dlg->currentPage()->validatePage());
        REQUIRE(dlg->problem()->text().contains("belongs to no account"));
        dlg->keyEdit()->setText(d.key(d.alex));
        REQUIRE(dlg->currentPage()->validatePage());
        REQUIRE((dlg->command() && dlg->command()->cosign));
        everythingNamed(dlg.get());
        snapBoth("cosign-1-push", [&] { auto x = dialog(); x->restart(); x->next(); x->next(); return x; });
    }

    void aWaitingCommandIsListedReviewedAndApproved()
    {
        Desk d;
        REQUIRE(d.init(false));
        PendingPanel *panel = d.w->rollouts()->pending();
        REQUIRE(!panel->isVisibleTo(d.w.get()));
        const auto send = [&] { d.w->sendCommand([] { auto c = Desk::script(100); c.cosign = true; return c; }(), keys::KeyRef::file(d.key(d.alex).toStdString())); };
        send();
        REQUIRE_MESSAGE(d.w->banner()->text().contains("Choose the root certificate"), qPrintable(d.w->banner()->text()));
        REQUIRE(d.pushFirst(Desk::script(99), d.sam));   // a colleague's: this console can't tell yet whose it is
        d.client.refresh();
        UPDRAFT_TRY_COMPARE(panel->table()->rowCount(), 1, 10000);
        REQUIRE(panel->table()->item(0, 2)->text().startsWith("unknown key"));
        REQUIRE(panel->note()->text().contains("root certificate"));

        // the root is chosen by a person; the accounts then come from the server
        TrustPanel *trust = d.w->trustPanel();
        trust->chooseFile = [&] { return d.dir.filePath("root.pem"); };
        trust->chooseButton()->click();
        UPDRAFT_TRY_COMPARE(panel->table()->item(0, 2)->text(), QString("Sam"), 10000);
        REQUIRE(!panel->note()->text().contains("root certificate"));
        UPDRAFT_COMPARE(d.call("POST", "/admin/pending/cmd-99/decline", "{}").first, 200);
        d.client.refresh();
        UPDRAFT_TRY(!panel->isVisibleTo(d.w.get()), 10000);
        PushTarget lab;
        lab.machines = {kMachine};
        UPDRAFT_TRY(d.w->privateScripts()->offer(lab, false).ready == 1, 10000);   // the vouch is here
        send();
        UPDRAFT_TRY(d.w->banner()->text().startsWith("Signed first"), 10000);
        UPDRAFT_TRY_COMPARE(panel->table()->rowCount(), 1, 10000);
        REQUIRE(panel->isVisibleTo(d.w.get()));
        UPDRAFT_COMPARE(panel->title()->text(), QString("Waiting for a second signature (1)"));
        UPDRAFT_COMPARE(panel->table()->item(0, 0)->text(), QString("Run a script"));
        UPDRAFT_COMPARE(panel->table()->item(0, 1)->text(), QString("Machine 0123456789abcdef"));   // it is encrypted for each one
        UPDRAFT_COMPARE(panel->table()->item(0, 2)->text(), QString("Alex from IT"));
        REQUIRE(d.w->rollouts()->table()->rowCount() == 0);   // not among the sent ones
        REQUIRE(!d.pushFirst([] { auto c = Desk::script(101); c.script.body = "id\n"; return c; }(), d.stranger));   // no account: the server keeps it out
        everythingNamed(d.w.get());
        const QPalette light = qApp->palette();
        test::snap(d.w.get(), "cosign-2-waiting-light");
        qApp->setPalette(darkPalette());
        test::snap(d.w.get(), "cosign-2-waiting-dark");
        qApp->setPalette(light);

        // the real dialog, answered as the second person
        int asked = 0;
        d.w->pendingWatcher()->setPrompt([&](const fleet::CommandReview &r, const std::vector<std::string> &older, const QString &) {
            ++asked;
            REQUIRE(older.empty());
            ReviewDialog dlg(r, older, d.key(d.sam));
            dlg.show();
            REQUIRE(dlg.approveButton()->isEnabled());
            dlg.approveButton()->click();
            return PendingWatcher::Outcome{dlg.decision(), dlg.approval(), QString::fromStdString(dlg.key().path())};
        });
        panel->table()->selectRow(0);
        panel->reviewButton()->click();
        UPDRAFT_COMPARE(asked, 1);
        UPDRAFT_TRY(d.w->banner()->text().startsWith("Signed by two people"), 10000);
        UPDRAFT_TRY_COMPARE(d.w->rollouts()->table()->rowCount(), 1, 10000);
        UPDRAFT_TRY(!panel->isVisibleTo(d.w.get()), 10000);

        REQUIRE(d.pushFirst([] { auto c = Desk::script(QDateTime::currentSecsSinceEpoch() + 100); c.script.body = "id\n"; return c; }(), d.alex));
        d.client.refresh();
        UPDRAFT_TRY(panel->isVisibleTo(d.w.get()), 10000);
        d.w->pendingWatcher()->setPrompt([&](const fleet::CommandReview &r, const std::vector<std::string> &older, const QString &) {
            ReviewDialog dlg(r, older, d.key(d.sam));
            dlg.declineButton()->click();
            return PendingWatcher::Outcome{dlg.decision(), {}, {}};
        });
        panel->table()->selectRow(0);
        panel->reviewButton()->click();
        UPDRAFT_TRY(d.w->banner()->text().startsWith("Declined"), 10000);
        UPDRAFT_TRY(!panel->isVisibleTo(d.w.get()), 10000);
        UPDRAFT_COMPARE(d.waiting(), 0);
    }

    void theReviewShowsAllOfItAndSignsOnlyWithAnotherKey()
    {
        const Desk d;
        const Trust trust = d.fleet.trust();
        const auto open = [&](const Operator &by) { return *fleet::CommandReview::open(Operators::envelope(Desk::script(100), {&by}), trust, base::Time::now(), nullptr); };
        ReviewDialog dlg(open(d.alex), {"cmd-50"}, {});
        dlg.show();
        everythingNamed(&dlg);
        UPDRAFT_COMPARE(dlg.first()->text(), QString("Signed first by Alex from IT. The signature is genuine."));
        QStringList seen;
        for (int r = 0; r < dlg.facts()->rowCount(); ++r) seen << dlg.facts()->item(r, 0)->text() + "=" + dlg.facts()->item(r, 1)->text();
        const QString all = seen.join('\n');
        for (const char *part : {"Action=run-script", "Targets=Group lab; Machine 0123456789abcdef", "script.args[0]=--force", "script.interpreter=sh", "Valid until="})
            REQUIRE_MESSAGE(all.contains(part), qPrintable(all));
        UPDRAFT_COMPARE(dlg.texts()->count(), 1);
        const QString body = qobject_cast<QPlainTextEdit *>(dlg.texts()->widget(0))->toPlainText();
        REQUIRE(body.contains("rm -rf \"$d\""));
        REQUIRE(body.contains("<U+202E>"));
        REQUIRE(!dlg.approveButton()->isEnabled());   // no key yet
        dlg.keyEdit()->setText(d.key(d.alex));
        dlg.approveButton()->click();
        REQUIRE(dlg.problem()->text().contains("signed it first"));
        REQUIRE((dlg.decision() == ReviewDialog::Decision::None && dlg.approval().isEmpty()));
        dlg.keyEdit()->setText(d.key(d.sam));
        dlg.approveButton()->click();
        REQUIRE((dlg.decision() == ReviewDialog::Decision::Approve && !dlg.approval().isEmpty()));

        snapBoth("cosign-3-review", [&] { return std::make_unique<ReviewDialog>(open(d.alex), std::vector<std::string>{"cmd-50"}, "/Users/sam/.updraft/signing.key"); });
        snapBoth("cosign-4-unknown", [&] { return std::make_unique<ReviewDialog>(open(d.stranger), std::vector<std::string>{}, "/Users/sam/.updraft/signing.key"); });
    }

    // Names come from the trust file, by the fingerprints the machine reported; without it, the fingerprint.
    void resultsSayWhoSigned()
    {
        Desk d;
        REQUIRE(d.init());
        const auto c = Desk::script(100);
        REQUIRE(d.call("POST", "/admin/commands", QByteArray::fromStdString(test::SealedScripts::sign(c, d.alex))).first == 200);
        const auto report = [&](const std::string &machine, const std::string &outcome, const std::string &code, const std::vector<std::string> &signers) {
            base::Json list = base::Json::Array{}, r, reports = base::Json::Array{};
            for (const std::string &s : signers) list.push(s);
            r.set("type", "command_result").set("machine", machine).set("command", c.id).set("outcome", outcome).set("code", code).set("final", true).set("signers", std::move(list));
            reports.push(std::move(r));
            return test::Fetch::run("POST", "http://127.0.0.1:" + std::to_string(d.server.port()) + "/v1/report", "", base::Json().set("reports", std::move(reports)).dump()).status == 200;
        };
        REQUIRE(report(kMachine, "applied", "", {d.alex.fingerprint(), d.sam.fingerprint()}));
        REQUIRE(report("aaaaaaaaaaaaaaaa", "refused", "cosign-missing", {d.alex.fingerprint()}));
        REQUIRE(report("bbbbbbbbbbbbbbbb", "refused", "unknown-key", {d.stranger.fingerprint(), "<b>Boss</b>"}));   // not a fingerprint: dropped
        d.w->showPage(ConsoleWindow::ScriptsIdx);
        JobsView *view = d.w->scripts()->view();
        UPDRAFT_TRY_COMPARE(view->table()->rowCount(), 3, 10000);
        QStringList seen;
        for (int r = 0; r < 3; ++r) {
            view->table()->selectRow(r);
            seen << view->table()->item(r, 3)->text() + " / " + view->signers()->text();
        }
        seen.sort();
        UPDRAFT_COMPARE(seen[0], QString("Applied / Signed by Alex from IT and Sam, as the machine reported"));
        UPDRAFT_COMPARE(seen[1], QString("Refused (second signature missing) / Refused. The command names: Alex from IT"));
        UPDRAFT_COMPARE(seen[2], "Refused (signed by a key the machine does not trust) / Refused. The command names: unknown key " + QString::fromStdString(d.stranger.fingerprint().substr(0, 16)));
        for (int r = 0; r < 3; ++r) if (view->table()->item(r, 3)->text() == "Applied") view->table()->selectRow(r);
        const QPalette light = qApp->palette();
        test::snap(d.w.get(), "cosign-5-signed-by-light");
        qApp->setPalette(darkPalette());
        test::snap(d.w.get(), "cosign-5-signed-by-dark");
        qApp->setPalette(light);
        d.w->showPage(ConsoleWindow::RolloutsIdx);
        d.client.refresh();
        UPDRAFT_TRY_COMPARE(d.w->rollouts()->table()->rowCount(), 1, 10000);
        d.w->rollouts()->table()->selectRow(0);
        UPDRAFT_TRY_COMPARE(d.w->rollouts()->scriptView()->results()->rowCount(), 3, 10000);
        UPDRAFT_COMPARE(d.w->rollouts()->scriptView()->results()->item(0, 5)->text(), QString("Alex from IT and Sam"));
        d.w->showPage(ConsoleWindow::SettingsIdx);
        test::snap(d.w.get(), "cosign-6-settings-light");
        qApp->setPalette(darkPalette());
        test::snap(d.w.get(), "cosign-6-settings-dark");
        qApp->setPalette(light);
    }

    // Stop, pause and the like go through the same list when the trust file says they need two.
    void controlsWaitTooWhenTheyNeedTwo()
    {
        Desk d;
        d.sam.actions = {"job", "run-script"};
        for (Account &a : d.fleet.file.accounts) if (a.id == d.sam.id()) a.may = d.sam.rights();
        d.fleet.file.cosign = {"job"};
        REQUIRE(d.init());
        QString asked;
        d.w->setKeyPrompt([&](const QString &summary, const QString &) { asked = summary; return d.key(d.alex); });
        d.w->requestControl(ConsoleWindow::jobCommand(fleet::JobControl::Op::Stop, "cmd-1", {QString::fromStdString(kMachine)}, 0), "Stop it.");
        REQUIRE(asked.contains("Needs two signatures"));
        UPDRAFT_TRY_COMPARE(d.w->rollouts()->pending()->table()->rowCount(), 1, 10000);
        UPDRAFT_COMPARE(d.w->rollouts()->pending()->table()->item(0, 0)->text(), QString("Job control: stop cmd-1"));
    }
};

UPDRAFT_CASE(TstCosignUi, thePushDialogAsksForASecondSignatureWhenTheTrustFileSaysSo)
UPDRAFT_CASE(TstCosignUi, aWaitingCommandIsListedReviewedAndApproved)
UPDRAFT_CASE(TstCosignUi, theReviewShowsAllOfItAndSignsOnlyWithAnotherKey)
UPDRAFT_CASE(TstCosignUi, resultsSayWhoSigned)
UPDRAFT_CASE(TstCosignUi, controlsWaitTooWhenTheyNeedTwo)
