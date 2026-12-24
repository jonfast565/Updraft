// Staged rollouts in the console (offscreen), against a real in-process fleet server: the panel shows what the state
// machine says, signs one ring at a time, halts with a notice and goes on only with a reason.
// UPDRAFT_SCREENSHOTS=<dir> saves the views in light and dark mode.
#include "../support/Snap.h"
#include "../support/FleetServerTest.h"
#include "FleetServer.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/fleet_ui/ConsoleWindow.h"
#include "updraft/fleet_ui/RolloutPlanDialog.h"
#include "updraft/fleet_ui/RolloutSignDialog.h"
#include "updraft/fleet_ui/RolloutView.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/model/Policy.h"
#include "updraft/publish/PolicyEditor.h"

#include <QJsonDocument>
#include <QAbstractButton>
#include <QApplication>
#include <QHeaderView>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QDir>
#include <QSettings>
#include <QSignalSpy>
#include <QTimer>
#include <QTemporaryDir>
#include "Test.h"
#include <QTest>
#include "QtTestUtil.h"
#include "Me.h"
#include "Vouching.h"
#include "SignedWith.h"

using namespace updraft;
using namespace updraft::fleet_ui;
using base::Json;

namespace {

QPalette darkPalette()
{
    QPalette p;
    const std::pair<QPalette::ColorRole, QColor> colors[] = {{QPalette::Window, "#1e1e1e"}, {QPalette::WindowText, "#efefef"}, {QPalette::Base, "#191919"}, {QPalette::Text, "#efefef"},
                                                            {QPalette::Button, "#2a2a2a"}, {QPalette::ButtonText, "#efefef"}, {QPalette::Highlight, "#338ced"}, {QPalette::PlaceholderText, "#9c9c9c"}};
    for (const auto &[role, color] : colors) p.setColor(role, color);
    return p;
}

// A window in both palettes: <name>-light and <name>-dark.
void snapBoth(QWidget *w, const QString &name)
{
    if (qEnvironmentVariable("UPDRAFT_SCREENSHOTS").isEmpty()) return;
    test::snap(w, name + "-light");
    const QPalette light = qApp->palette();
    qApp->setPalette(darkPalette());
    test::snap(w, name + "-dark");
    qApp->setPalette(light);
}

// One fleet server, its machines, a signing key and a folder for plans and the policy.
struct World {
    std::unique_ptr<FleetServer> server;
    QNetworkAccessManager nam;
    QTemporaryDir dir;
    const test::Me me;
    const base::Crypto::KeyPair &keys = me.who.pair;

    World()
    {
        FleetServer::Options o;
        o.http.port = 0;
        o.adminToken = "admin";
        server = std::make_unique<FleetServer>(o);
        QString err;
        REQUIRE_MESSAGE(FleetServerTest::start(*server, &err), qPrintable(err));
        REQUIRE(base::Fs::writeFileAtomic(keyFile().toStdString(), base::Crypto::toBase64(keys.secretKey)));
        publish::PolicyEditor e = publish::PolicyEditor::empty();
        REQUIRE(e.promote("acme-app", "stable", "2.0.0").empty());
        const auto s = e.finish(keys.secretKey, nullptr);
        REQUIRE((publish::PolicyFile{s->json, s->signature}.write(policyFile(), nullptr)));
    }
    QUrl url() const { return QUrl(QStringLiteral("http://127.0.0.1:%1").arg(server->port())); }
    QString keyFile() const { return dir.filePath("publisher.key"); }
    QString plans() const { return dir.filePath("plans"); }
    std::string policyFile() const { return dir.filePath("channels.json").toStdString(); }
    static std::string machine(int i) { return "00000000000000" + std::to_string(10 + i); }

    void post(Json entry)
    {
        Json list = Json::Array{};
        list.push(std::move(entry));
        QNetworkRequest r(url().resolved(QUrl("/v1/report")));
        r.setHeader(QNetworkRequest::ContentTypeHeader, QByteArray("application/json"));
        const std::string body = Json().set("reports", std::move(list)).dump();
        r.setRawHeader("Authorization", QByteArray::fromStdString(updraft::test::TestMachines::authorization("POST", r.url().toString().toStdString(), body)));
        QNetworkReply *rep = nam.post(r, QByteArray::fromStdString(body));
        QEventLoop loop;
        QObject::connect(rep, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        loop.exec();
        UPDRAFT_COMPARE(int(Json::parse(rep->readAll().toStdString())->operator[]("accepted").asInt()), 1);
        rep->deleteLater();
    }
    void state(int i, const std::string &version)
    {
        Json groups = Json::Array{}, products = Json::Array{};
        groups.push(i < 4 ? "canary" : "office");
        products.push(Json().set("product", "acme-app").set("installed", version).set("channel", "stable").set("install_mode", "auto"));
        post(Json().set("type", "state").set("machine", machine(i)).set("host_groups", std::move(groups)).set("products", std::move(products)));
    }
    void installed(int i, const std::string &outcome)
    {
        post(Json().set("machine", machine(i)).set("product", "acme-app").set("from", "2.0.0").set("version", "2.1.0").set("kind", "update").set("outcome", outcome)
                 .set("error_code", outcome == "succeeded" ? "" : "health"));
        state(i, outcome == "succeeded" ? "2.1.0" : "2.0.0");
    }
    void result(int i, const std::string &command, const std::string &outcome)
    {
        post(Json().set("type", "command_result").set("machine", machine(i)).set("command", command).set("outcome", outcome).set("code", outcome == "applied" ? "" : "exit").set("final", true)
                 .set("exit_code", 0).set("bytes", 0).set("checks", Json::Array{}));
    }
};

// A connected console with the world's plans.
struct Console {
    QtFleetClient client;
    ConsoleWindow w{&client};
    QList<notify::Notification> notices;

    explicit Console(World &world)
    {
        QObject::connect(&w, &ConsoleWindow::notificationRaised, &w, [this](const notify::Notification &n) { notices << n; });
        w.setRolloutPlans(world.plans());
        w.show();
        REQUIRE(client.setServer(world.url(), "admin").isEmpty());
        client.refresh();
        UPDRAFT_TRY(client.connected() && !client.machines().isEmpty(), 10000);
        w.showPage(ConsoleWindow::RolloutsIdx);
    }
    RolloutPlans &plans() { return *w.rolloutPlans(); }
    RolloutPlansPanel &panel() { return *w.rolloutPlans()->panel(); }
    QString cell(int row, int col) { return panel().rings()->item(row, col)->text(); }
    QString status() { return panel().status()->text(); }
    // Sign as the dialog would, with what the panel shows now.
    void sign(const QString &key, const QString &reason = {})
    {
        const RolloutView *v = plans().view(panel().selected());
        REQUIRE((v && v->seen));
        const auto verdict = *v->verdict();
        plans().signRing(panel().selected(), {keys::KeyRef::file(key.toStdString()), reason, verdict.phaseName(), verdict.failures()});
    }
};

void fillVersion(RolloutPlanDialog &d, const World &world, const QStringList &rings)
{
    d.productBox()->setCurrentText("acme-app");
    d.versionEdit()->setText("2.1.0");
    d.policyEdit()->setText(QString::fromStdString(world.policyFile()));
    while (d.ringTable()->rowCount() > rings.size()) { d.ringTable()->selectRow(0); d.removeRingButton()->click(); }
    for (int row = 0; row < rings.size(); ++row) {
        const QStringList cells = rings[row].split(u' ');
        for (int c = 0; c < cells.size(); ++c) d.ringTable()->item(row, c)->setText(cells[c]);
    }
}

void requireNames(QWidget *top)
{
    for (auto *b : top->findChildren<QAbstractButton *>())
        if (b->isVisibleTo(top)) REQUIRE_MESSAGE(!(b->accessibleName() + b->text()).trimmed().isEmpty(), b->metaObject()->className());
    for (auto *t : top->findChildren<QAbstractItemView *>())
        if (!qobject_cast<QHeaderView *>(t) && qstrcmp(t->metaObject()->className(), "QComboBoxListView") != 0) REQUIRE_MESSAGE(!t->accessibleName().isEmpty(), t->metaObject()->className());
    for (auto *c : top->findChildren<QComboBox *>()) REQUIRE(!c->accessibleName().isEmpty());
    for (auto *e : top->findChildren<QLineEdit *>()) REQUIRE_MESSAGE(!e->accessibleName().isEmpty(), qPrintable(e->placeholderText()));
}

// The widgets Tab reaches from `first`, in order.
QList<QWidget *> tabOrder(QWidget *top, QWidget *first)
{
    QList<QWidget *> out;
    first->setFocus();
    for (int i = 0; i < 60; ++i) {
        QWidget *now = top->focusWidget();
        if (!now || out.contains(now)) break;
        out << now;
        QTest::keyClick(now, Qt::Key_Tab);
    }
    return out;
}

} // namespace

class TstRolloutPlans : public QObject {
public:
    void aVersionGoesFromPlanToHaltToOverride()
    {
        World world;
        for (int i = 0; i < 20; ++i) world.state(i, "2.0.0");
        Console c(world);
        REQUIRE(c.panel().rings()->isHidden());
        REQUIRE(c.panel().note()->text().contains("only when someone signs it"));
        snapBoth(&c.w, "rollout-1-empty");

        RolloutPlanDialog d(rollout::Inventory::fromJson(*Json::parse(QJsonDocument(c.client.machines()).toJson().toStdString())), world.url().toString(), &c.w);
        REQUIRE(!d.saveButton()->isEnabled());
        fillVersion(d, world, {"group:canary 0m 20% 4", "50% 4h 20% 3", "everyone 0m 20% 3"});
        d.show();
        REQUIRE_MESSAGE(d.saveButton()->isEnabled(), qPrintable(d.preview()->text()));
        REQUIRE(d.preview()->text().contains("Ring 1 (Group: canary) adds 4"));
        REQUIRE(d.preview()->text().contains("adds about 8"));
        snapBoth(&d, "rollout-2-plan-dialog");
        d.hide();
        REQUIRE(c.plans().save(*d.plan()));
        UPDRAFT_TRY(c.status().contains("Not started"), 10000);
        UPDRAFT_COMPARE(c.panel().action()->text(), QString("Sign ring 1…"));
        REQUIRE(c.panel().editButton()->isVisible());
        snapBoth(&c.w, "rollout-3-not-started");

        c.sign("/nonexistent/key");
        UPDRAFT_TRY(c.w.banner()->text().contains("Can't read the key file"), 10000);
        REQUIRE(!c.plans().view(c.panel().selected())->plan.started());
        UPDRAFT_TRY(c.panel().action()->isEnabled(), 10000);
        c.sign(world.keyFile());
        UPDRAFT_TRY(c.w.banner()->text().contains("is signed into"), 10000);
        UPDRAFT_TRY(c.status().contains("0 of the 4 results"), 10000);
        REQUIRE(c.status().contains("publish the signed policy file"));
        REQUIRE(c.panel().editButton()->isHidden());
        UPDRAFT_COMPARE(c.cell(0, 5), QString("4"));   // waiting

        for (int i = 0; i < 4; ++i) world.installed(i, "succeeded");
        c.client.refresh();
        UPDRAFT_TRY(c.status().contains("Ready for ring 2"), 10000);
        UPDRAFT_COMPARE(c.cell(0, 1), QString("Passed"));
        UPDRAFT_COMPARE(c.notices.size(), 1);
        UPDRAFT_COMPARE(c.notices[0].title, QString("acme-app 2.1.0 (stable) is ready for ring 2"));
        UPDRAFT_COMPARE(c.notices[0].category, QString("rings"));
        REQUIRE_MESSAGE(c.notices[0].body.contains("Ring 1"), qPrintable(c.notices[0].body));
        c.client.refresh();
        test::Wait::wait(300);
        UPDRAFT_COMPARE(c.notices.size(), 1);   // told once
        {
            Console later(world);   // started when it was ready already: not news
            UPDRAFT_TRY(later.status().contains("Ready for ring 2"), 10000);
            REQUIRE(later.notices.isEmpty());
        }
        c.notices.clear();
        c.sign(world.keyFile());
        UPDRAFT_TRY(c.status().contains("Waiting for results"), 10000);
        for (int i = 4; i < 9; ++i) world.installed(i, "succeeded");
        c.client.refresh();
        UPDRAFT_TRY(c.status().contains("Soaking"), 10000);
        REQUIRE(c.cell(1, 6).contains("h"));
        UPDRAFT_COMPARE(c.cell(1, 5), QString("About 3"));
        REQUIRE(c.panel().action()->text().startsWith("Override"));
        UPDRAFT_COMPARE(c.cell(0, 5), QString("0"));   // a host group's machines are known by name
        snapBoth(&c.w, "rollout-4-soaking");
        REQUIRE(c.notices.isEmpty());

        // Deciding on what the page shows while two machines fail: the signature is refused, the halt is found and announced.
        const auto shown = *c.plans().view(c.panel().selected())->verdict();
        for (int i = 9; i < 12; ++i) world.installed(i, "failed");
        c.plans().signRing(c.panel().selected(), {keys::KeyRef::file(world.keyFile().toStdString()), "looks fine to me", shown.phaseName(), shown.failures()});
        UPDRAFT_TRY(c.w.banner()->text().contains("changed while you decided"), 10000);
        UPDRAFT_TRY(c.status().contains("Halted"), 10000);
        UPDRAFT_COMPARE(c.notices.size(), 1);
        UPDRAFT_COMPARE(c.notices[0].title, QString("acme-app 2.1.0 (stable) is halted"));
        UPDRAFT_COMPARE(c.notices[0].action, QString("page:rollouts"));
        REQUIRE(c.status().contains("does not undo the machines already changed"));
        REQUIRE((c.panel().recallButton()->isVisible() && c.panel().rollbackButton()->isVisible()));
        snapBoth(&c.w, "rollout-5-halted");
        c.client.refresh();
        test::Wait::wait(300);
        UPDRAFT_COMPARE(c.notices.size(), 1);   // told once

        c.sign(world.keyFile());   // no reason given
        UPDRAFT_TRY(c.w.banner()->text().contains("needs an override with a reason"), 10000);
        UPDRAFT_COMPARE(c.plans().view(c.panel().selected())->plan.signedRings.size(), std::size_t(2));

        // another console, started later: the halt is still there, and is not news
        {
            Console later(world);
            UPDRAFT_TRY(later.status().contains("Halted"), 10000);
            REQUIRE(later.notices.isEmpty());
        }
        UPDRAFT_TRY(c.panel().action()->isEnabled(), 10000);
        c.sign(world.keyFile(), "Three machines had a full disk");
        UPDRAFT_TRY(c.status().contains("Waiting for results"), 10000);
        const auto &plan = c.plans().view(c.panel().selected())->plan;
        UPDRAFT_COMPARE(plan.signedRings[2].override->reason, std::string("Three machines had a full disk"));
        const auto policy = Policy::fromJson(*base::Fs::readFile(world.policyFile(), 1 << 20));
        UPDRAFT_COMPARE(policy->products.at("acme-app").channels.at("stable").rolloutPct, 100);
        REQUIRE(policy->products.at("acme-app").pins.empty());

        // the separate way back
        c.plans().recall(c.panel().selected(), keys::KeyRef::file(world.keyFile().toStdString()));
        REQUIRE(c.w.banner()->text().contains("is recalled"));
        REQUIRE(Policy::fromJson(*base::Fs::readFile(world.policyFile(), 1 << 20))->products.at("acme-app").recalled.count("2.1.0") == 1);
    }

    // With a place set once, a ring and a recall end up where machines look, without a file copied by hand.
    void aSignedRingIsPublished()
    {
        World world;
        for (int i = 0; i < 20; ++i) world.state(i, "2.0.0");
        QSettings settings(world.dir.filePath("s.ini"), QSettings::IniFormat);
        const QString site = world.dir.filePath("site");
        REQUIRE(QDir().mkpath(site));
        const auto published = [&] { return publish::PolicyFile::read((site + "/channels.json").toStdString(), nullptr); };
        const auto stable = [&] { return Policy::fromJson(published()->json)->products.at("acme-app").channels.at("stable"); };
        Console c(world);
        c.w.publishing()->setSettings(&settings);
        PublishingPanel &form = *c.w.publishingPanel();
        UPDRAFT_COMPARE(form.kindBox()->currentText(), QString("By hand"));
        form.kindBox()->setCurrentIndex(1);
        form.saveButton()->click();
        REQUIRE_MESSAGE(form.result()->text().contains("Choose the folder"), qPrintable(form.result()->text()));
        REQUIRE(!c.w.publishing()->on());
        form.folderEdit()->setPath(site);
        form.saveButton()->click();
        UPDRAFT_TRY(form.result()->text().contains("No policy is there yet"), 10000);
        {
            Publishing later;
            later.setSettings(&settings);
            UPDRAFT_COMPARE(later.name(), site);
        }

        RolloutPlanDialog d(rollout::Inventory::fromJson(*Json::parse(QJsonDocument(c.client.machines()).toJson().toStdString())), world.url().toString(), &c.w);
        fillVersion(d, world, {"group:canary 0m 20% 4", "everyone 0m 20% 3"});
        REQUIRE(c.plans().save(*d.plan()));
        UPDRAFT_TRY(c.panel().action()->isEnabled() && c.status().contains("Not started"), 10000);
        REQUIRE(!c.panel().publishButton()->isVisible());
        c.sign(world.keyFile());
        UPDRAFT_TRY(c.w.banner()->text().contains("and published to"), 10000);
        UPDRAFT_COMPARE(published()->json, *base::Fs::readFile(world.policyFile(), 1 << 20));
        REQUIRE(test::SignedWith::key(world.keys.publicKey, DocumentKind::Policy, published()->json, published()->signature));
        UPDRAFT_TRY(c.status().contains("Waiting for results"), 10000);
        REQUIRE(!c.status().contains("publish the signed policy file"));
        snapBoth(&c.w, "rollout-8-published");

        // the folder goes away while a ring is ready: nothing is signed, and the plan stays where it was
        for (int i = 0; i < 4; ++i) world.installed(i, "succeeded");
        c.client.refresh();
        UPDRAFT_TRY(c.status().contains("Ready for ring 2"), 10000);
        REQUIRE(QDir().rename(site, site + "-away"));
        c.sign(world.keyFile());
        UPDRAFT_TRY(c.w.banner()->text().contains("Nothing was signed. The folder is not there"), 10000);
        UPDRAFT_COMPARE(c.plans().view(c.panel().selected())->plan.signedRings.size(), std::size_t(1));
        REQUIRE(QDir().rename(site + "-away", site));

        // somebody else published meanwhile: nothing is signed over it
        const publish::PolicyFile mine = *published();
        auto e = *publish::PolicyEditor::parse(mine.json);
        REQUIRE(e.promote("other-app", "stable", "1.0.0").empty());
        const auto theirs = e.finish(world.keys.secretKey, nullptr);
        REQUIRE((publish::PolicyFile{theirs->json, theirs->signature}.write((site + "/channels.json").toStdString(), nullptr)));
        UPDRAFT_TRY(c.panel().action()->isEnabled(), 10000);
        c.sign(world.keyFile());
        UPDRAFT_TRY(c.w.banner()->text().contains("Somebody else published serial"), 10000);
        UPDRAFT_COMPARE(published()->json, theirs->json);
        REQUIRE(mine.write((site + "/channels.json").toStdString(), nullptr));

        // written but lost afterwards: once more, with the key that signed
        REQUIRE(base::Fs::remove((site + "/channels.json.sig").toStdString()));
        REQUIRE(base::Fs::remove((site + "/channels.json").toStdString()));
        UPDRAFT_TRY(c.panel().publishButton()->isVisible(), 10000);
        keys::KeyRing::use(std::make_unique<keys::KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));
        std::string why;
        REQUIRE(keys::KeyRing::shared().add(base::Crypto::generateKeyPair().secretKey, &why));   // another key is saved: the one that signed counts
        c.panel().publishButton()->click();
        UPDRAFT_TRY(c.w.banner()->text().contains("The policy is published to"), 10000);
        keys::KeyRing::use(std::make_unique<keys::KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));
        UPDRAFT_COMPARE(published()->signature, mine.signature);

        c.sign(world.keyFile());
        UPDRAFT_TRY(c.w.banner()->text().contains("Ring 2"), 10000);
        UPDRAFT_COMPARE(stable().rolloutPct, 100);
        UPDRAFT_TRY(c.status().contains("Waiting for results"), 10000);
        c.plans().recall(c.panel().selected(), keys::KeyRef::file(world.keyFile().toStdString()));
        UPDRAFT_TRY(c.w.banner()->text().contains("The recall of acme-app 2.1.0 is signed and published"), 10000);
        REQUIRE(Policy::fromJson(published()->json)->products.at("acme-app").recalled.count("2.1.0") == 1);
        c.w.showPage(ConsoleWindow::SettingsIdx);
        requireNames(&form);
        form.kindBox()->setCurrentIndex(2);
        REQUIRE(form.result()->isHidden());   // it was about the folder
        snapBoth(&c.w, "settings-publishing");
        snapBoth(form.parentWidget(), "settings-publishing-card");
    }

    // Signed here, but the place can't be reached, and meanwhile a colleague publishes: that ring is taken back and signed again.
    void aRingSomebodyOvertookIsSignedAgain()
    {
        World world;
        for (int i = 0; i < 20; ++i) world.state(i, "2.0.0");
        const std::string site = world.dir.filePath("site").toStdString(), there = site + "/channels.json";
        REQUIRE(QDir().mkpath(QString::fromStdString(site)));
        REQUIRE(publish::PolicyFile::read(world.policyFile(), nullptr)->write(there, nullptr));
        Console c(world);
        publish::Destination to;
        to.kind = publish::Destination::Kind::Folder;
        to.folder = site;
        c.w.publishing()->setDestination(to);
        RolloutPlanDialog d(rollout::Inventory::fromJson(*Json::parse(QJsonDocument(c.client.machines()).toJson().toStdString())), world.url().toString(), &c.w);
        fillVersion(d, world, {"group:canary 0m 20% 4", "everyone 0m 20% 3"});
        REQUIRE(c.plans().save(*d.plan()));
        UPDRAFT_TRY(c.panel().action()->isEnabled() && c.status().contains("Not started"), 10000);
        // the console signs into the local file; before it publishes, theirs is there
        const publish::PolicyFile base = *publish::PolicyFile::read(world.policyFile(), nullptr);
        c.sign(world.keyFile());
        UPDRAFT_TRY(c.w.banner()->text().contains("and published to"), 10000);
        const publish::PolicyFile ours = *publish::PolicyFile::read(world.policyFile(), nullptr);
        auto e = *publish::PolicyEditor::parse(base.json);
        REQUIRE(e.promote("other-app", "stable", "1.0.0").empty());
        const auto rival = e.finish(world.keys.secretKey, nullptr);
        REQUIRE((publish::PolicyFile{rival->json, rival->signature}.write(there, nullptr)));
        UPDRAFT_TRY(c.panel().publishButton()->isVisible(), 10000);
        c.panel().publishButton()->click();
        UPDRAFT_TRY(c.w.banner()->text().contains("This ring is open again"), 10000);
        REQUIRE(!c.plans().view(c.panel().selected())->plan.started());
        UPDRAFT_COMPARE(publish::PolicyFile::read(world.policyFile(), nullptr)->json, rival->json);
        UPDRAFT_COMPARE(publish::PolicyFile::read(there, nullptr)->json, rival->json);
        UPDRAFT_TRY(c.panel().action()->isEnabled() && c.status().contains("Not started"), 10000);
        c.sign(world.keyFile());
        UPDRAFT_TRY(c.w.banner()->text().contains("and published to"), 10000);
        const auto policy = Policy::fromJson(publish::PolicyFile::read(there, nullptr)->json);
        REQUIRE((policy->product("other-app") && policy->product("acme-app")->pins.count("host-group:canary") == 1));   // both changes

        // a colleague who built on this ring does not undo it
        const publish::PolicyFile mine = *publish::PolicyFile::read(there, nullptr);
        auto more = *publish::PolicyEditor::parse(mine.json);
        REQUIRE(more.promote("third-app", "stable", "1.0.0").empty());
        const auto newer = more.finish(world.keys.secretKey, nullptr);
        REQUIRE((publish::PolicyFile{newer->json, newer->signature}.write(there, nullptr)));
        UPDRAFT_TRY(c.panel().publishButton()->isVisible(), 10000);
        c.panel().publishButton()->click();
        UPDRAFT_TRY(c.w.banner()->text().contains("this ring is in it"), 10000);
        UPDRAFT_COMPARE(c.plans().view(c.panel().selected())->plan.signedRings.size(), std::size_t(1));
        REQUIRE(ours.json != mine.json);
    }

    void aReleaseLeadsToItsRollout()
    {
        World world;
        world.state(0, "2.0.0");
        QSettings settings(world.dir.filePath("s.ini"), QSettings::IniFormat);
        Console c(world);
        c.w.publishing()->setSettings(&settings);
        publish::Destination to;
        to.kind = publish::Destination::Kind::Folder;
        to.folder = world.dir.path().toStdString();
        c.w.publishing()->setDestination(to);
        QString product, version, policy;
        QTimer look;
        QObject::connect(&look, &QTimer::timeout, &c.w, [&] {
            auto *d = qobject_cast<RolloutPlanDialog *>(QApplication::activeModalWidget());
            if (!d) return;
            product = d->productBox()->currentText();
            version = d->versionEdit()->text();
            policy = d->policyEdit()->text();
            REQUIRE_MESSAGE(d->saveButton()->isEnabled(), qPrintable(d->preview()->text()));
            d->reject();
        });
        look.start(20);
        c.w.showPage(ConsoleWindow::OverviewIdx);
        emit c.w.packager()->rolloutRequested("acme-app", "2.1.0");
        UPDRAFT_TRY(!version.isEmpty(), 10000);
        UPDRAFT_COMPARE(product + '|' + version, QString("acme-app|2.1.0"));
        UPDRAFT_COMPARE(policy.toStdString(), world.policyFile());   // the published one
        REQUIRE(c.panel().rings()->isHidden());                      // cancelled: nothing was saved
    }

    void aScriptIsSentToEachRingOnce()
    {
        World world;
        for (int i = 0; i < 12; ++i) world.state(i, "2.0.0");
        for (int i = 0; i < 12; ++i) test::Vouching::by(world.me.fleet, world.me.who, *world.server, World::machine(i));
        const QString script = world.dir.filePath("hi.sh");
        REQUIRE(base::Fs::writeFileAtomic(script.toStdString(), "echo hi\n"));
        Console c(world);
        RolloutPlanDialog d(rollout::Inventory{}, world.url().toString(), &c.w);
        d.whatBox()->setCurrentIndex(1);
        REQUIRE(d.preview()->text().contains("Choose the script"));
        d.scriptEdit()->setText(script);
        d.ringTable()->item(0, RolloutPlanDialog::Who)->setText("group:canary");
        d.ringTable()->item(0, RolloutPlanDialog::Soak)->setText("0m");
        d.ringTable()->selectRow(1);
        d.removeRingButton()->click();
        d.show();
        snapBoth(&d, "rollout-7-script-dialog");
        d.hide();
        REQUIRE(d.plan());
        REQUIRE(c.plans().save(*d.plan()));
        UPDRAFT_TRY(c.panel().action()->isEnabled() && c.status().contains("Not started"), 10000);
        c.sign(world.keyFile());
        UPDRAFT_TRY(c.status().contains("0 of the 3 results"), 10000);
        const auto sends = c.plans().view(c.panel().selected())->plan.signedRings[0].sends;
        UPDRAFT_COMPARE(sends.size(), std::size_t(1));
        REQUIRE(sends[0].confirmed);
        UPDRAFT_COMPARE(sends[0].machines.size(), std::size_t(4));
        UPDRAFT_TRY_COMPARE(c.w.rollouts()->table()->rowCount(), 1, 10000);   // an ordinary command, with the others
        for (int i = 0; i < 4; ++i) world.result(i, sends[0].command, "applied");
        c.client.refresh();
        UPDRAFT_TRY(c.status().contains("Ready for ring 2"), 10000);
        c.sign(world.keyFile());
        UPDRAFT_TRY(c.cell(1, 5) == "8", 10000);
        UPDRAFT_COMPARE(c.plans().view(c.panel().selected())->plan.addressed().size(), std::size_t(12));
        REQUIRE(c.panel().recallButton()->isHidden());   // a script has no version to recall
        UPDRAFT_COMPARE(c.panel().action()->isHidden(), true);   // no ring left
    }

    void plansAreEditedBeforeTheyStartAndBadFilesAreShown()
    {
        World world;
        for (int i = 0; i < 6; ++i) world.state(i, "2.0.0");
        Console c(world);
        const auto inv = rollout::Inventory::fromJson(*Json::parse(QJsonDocument(c.client.machines()).toJson().toStdString()));
        RolloutPlanDialog d(inv, world.url().toString(), &c.w);
        fillVersion(d, world, {"5% 4h 10% 3", "everyone 4h 10% 3"});
        REQUIRE(d.preview()->text().contains("could only be passed with an override"));   // 5% of six machines
        REQUIRE(c.plans().save(*d.plan()));
        const QString id = c.panel().selected();
        RolloutPlanDialog e(inv, c.plans().view(id)->plan, &c.w);
        UPDRAFT_COMPARE(e.versionEdit()->text(), QString("2.1.0"));
        UPDRAFT_COMPARE(e.ringTable()->rowCount(), 2);
        UPDRAFT_COMPARE(e.ringTable()->item(0, 1)->text(), QString("4h"));
        e.ringTable()->item(0, 0)->setText("60%");
        e.nameEdit()->setText("Acme for all");
        REQUIRE(c.plans().save(*e.plan()));
        UPDRAFT_COMPARE(c.panel().selected(), id);
        UPDRAFT_COMPARE(c.panel().plans()->currentText(), QString("Acme for all"));
        UPDRAFT_COMPARE(c.cell(0, 0), QString("Ring 1 (60%)"));
        for (const auto &[text, why] : {std::pair{"60", "choose who as"}, {"200%", "percentage"}, {"group:", "choose who as"}}) {
            e.ringTable()->item(0, 0)->setText(text);
            REQUIRE(!e.saveButton()->isEnabled());
            REQUIRE_MESSAGE(e.preview()->text().contains(why), qPrintable(e.preview()->text()));
        }
        REQUIRE(base::Fs::writeFileAtomic((world.plans() + "/rollout-00000000000000ff.json").toStdString(), "{}"));
        c.plans().refresh();
        REQUIRE(c.panel().refused()->isVisible());
        REQUIRE(c.panel().refused()->text().contains("rollout-00000000000000ff.json"));
        c.plans().remove(id);
        REQUIRE(c.panel().rings()->isHidden());

        // a plan for another server is not judged by this one
        rollout::Plan other = *d.plan();
        other.server = "https://elsewhere.example.com";
        other.id = rollout::Plan::newId();
        REQUIRE(c.plans().save(other));
        REQUIRE(c.status().contains("another fleet server"));
        REQUIRE(!c.panel().action()->isVisible());
    }

    void aNewPlanStartsLikeTheLastOne()
    {
        World world;
        world.state(0, "2.0.0");
        Console c(world);
        const rollout::Plan first = c.plans().fresh();
        REQUIRE(!first.version);
        UPDRAFT_COMPARE(int(first.rings.size()), 3);
        const auto inv = rollout::Inventory::fromJson(*Json::parse(QJsonDocument(c.client.machines()).toJson().toStdString()));
        RolloutPlanDialog d(inv, first, &c.w);
        fillVersion(d, world, {"group:canary 2h 5% 1", "everyone 0m 5% 1"});
        REQUIRE(c.plans().save(*d.plan()));
        rollout::Plan elsewhere = *d.plan();   // newer, but of another fleet
        elsewhere.id = rollout::Plan::newId();
        elsewhere.server = "https://elsewhere.example.com";
        elsewhere.created += std::chrono::hours(1);
        elsewhere.rings.erase(elsewhere.rings.begin());
        REQUIRE(c.plans().save(elsewhere));

        const rollout::Plan next = c.plans().fresh();
        REQUIRE((next.id != d.plan()->id && next.revision == 0 && !next.started()));
        RolloutPlanDialog e(inv, next, &c.w);
        UPDRAFT_COMPARE(e.policyEdit()->text().toStdString(), world.policyFile());
        UPDRAFT_COMPARE(e.ringTable()->rowCount(), 2);
        UPDRAFT_COMPARE(e.ringTable()->item(0, 0)->text(), QString("group:canary"));
        REQUIRE((e.versionEdit()->text().isEmpty() && !e.saveButton()->isEnabled()));   // what goes out is still chosen
        REQUIRE(base::Fs::remove(world.policyFile()));
        REQUIRE(c.plans().fresh().version->policyFile.empty());
    }

    void everythingHasANameAndAKey()
    {
        World world;
        for (int i = 0; i < 6; ++i) world.state(i, "2.0.0");
        Console c(world);
        RolloutPlanDialog d(rollout::Inventory{}, world.url().toString(), &c.w);
        fillVersion(d, world, {"50% 4h 10% 3", "everyone 4h 10% 3"});
        REQUIRE(c.plans().save(*d.plan()));
        UPDRAFT_TRY(c.panel().action()->isEnabled(), 10000);
        requireNames(&c.panel());
        d.show();
        requireNames(&d);
        const auto order = tabOrder(&d, d.nameEdit());
        for (QWidget *w : std::initializer_list<QWidget *>{d.whatBox(), d.versionEdit(), d.channelEdit(), d.policyEdit(), d.ringTable(), d.addRingButton(), d.saveButton()})
            REQUIRE_MESSAGE((order.contains(w) || order.contains(w->parentWidget())), qPrintable(w->accessibleName()));
        d.whatBox()->setCurrentIndex(1);
        requireNames(&d);
        d.hide();
        const auto page = tabOrder(&c.w, c.panel().plans());
        for (QWidget *w : std::initializer_list<QWidget *>{c.panel().editButton(), c.panel().createButton(), c.panel().rings(), c.panel().action()})
            REQUIRE(page.contains(w));

        RolloutSignDialog s({"Ring 2 (25%)", "Sets acme-app 2.1.0 on stable to 25% in /srv/updraft/channels.json (adds about 40 machines).",
                      "Ring 1 (5%): 3 of the 11 machines that answered failed (27%); the guard rail allows 20%. You are going on although this plan says not to. The failures so far are accepted; any new one halts the rollout again.",
                      "Override and sign", true}, &c.w);
        s.show();
        requireNames(&s);
        s.keyEdit()->setText(world.keyFile());
        REQUIRE(!s.signButton()->isEnabled());   // a reason is not optional
        s.reasonEdit()->setPlainText("  ");
        REQUIRE(!s.signButton()->isEnabled());
        s.reasonEdit()->setPlainText("Known bad disks");
        REQUIRE(s.signButton()->isEnabled());
        const auto keys = tabOrder(&s, s.reasonEdit());
        REQUIRE((keys.contains(s.keyEdit()) && keys.contains(s.signButton())));
        snapBoth(&s, "rollout-6-override");
        QTest::keyClick(&s, Qt::Key_Escape);
        REQUIRE(!s.isVisible());
    }
};

UPDRAFT_CASE(TstRolloutPlans, aVersionGoesFromPlanToHaltToOverride)
UPDRAFT_CASE(TstRolloutPlans, aSignedRingIsPublished)
UPDRAFT_CASE(TstRolloutPlans, aRingSomebodyOvertookIsSignedAgain)
UPDRAFT_CASE(TstRolloutPlans, aReleaseLeadsToItsRollout)
UPDRAFT_CASE(TstRolloutPlans, aScriptIsSentToEachRingOnce)
UPDRAFT_CASE(TstRolloutPlans, plansAreEditedBeforeTheyStartAndBadFilesAreShown)
UPDRAFT_CASE(TstRolloutPlans, aNewPlanStartsLikeTheLastOne)
UPDRAFT_CASE(TstRolloutPlans, everythingHasANameAndAKey)
