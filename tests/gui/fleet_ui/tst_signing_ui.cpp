// Who may sign, in the console (offscreen), against a real in-process fleet server with an account of its own: requests that wait, renewing all of
// them at once, a person's own next key, and rollouts the server signs. The root's key is only ever in this process.
// UPDRAFT_SCREENSHOTS=<dir> also saves the windows in light and dark mode.
#include "../../accounts/AccountsServer.h"
#include "../support/Snap.h"
#include "Operators.h"
#include "ThisComputer.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/fleet_ui/ConsoleWindow.h"
#include "updraft/fleet_ui/RolloutSignDialog.h"
#include "updraft/fleet_ui/SignInDialog.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/model/Policy.h"
#include "updraft/publish/PolicyPublisher.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QHeaderView>
#include <QTemporaryDir>
#include <QTest>

#include "QtTestUtil.h"

using namespace updraft;
using namespace updraft::fleet_ui;
using accounts::Role;
using base::Crypto;
using base::Fs;
using base::Json;
using base::Time;
using certs::Renewal;
using keys::KeyRing;
using test::AccountsServer;
using test::TestFleet;
using Due = CertificateKeeper::Due;

namespace {
QPalette darkPalette()
{
    QPalette p;
    const std::pair<QPalette::ColorRole, QColor> colors[] = {{QPalette::Window, "#1e1e1e"}, {QPalette::WindowText, "#efefef"}, {QPalette::Base, "#191919"}, {QPalette::Text, "#efefef"},
                                                            {QPalette::Button, "#2a2a2a"}, {QPalette::ButtonText, "#efefef"}, {QPalette::Highlight, "#338ced"}, {QPalette::PlaceholderText, "#9c9c9c"}};
    for (const auto &[role, color] : colors) p.setColor(role, color);
    return p;
}

struct Lasting final : secret_store::MemoryStore {
    bool persistent() const override { return true; }
    std::string describe() const override { return "the test store"; }
};

void look(QWidget *w, const QString &name)
{
    for (auto *b : w->findChildren<QAbstractButton *>()) if (b->isVisibleTo(w)) REQUIRE_MESSAGE(!(b->accessibleName() + b->text()).trimmed().isEmpty(), qPrintable(name + ": a button without a name"));
    for (auto *e : w->findChildren<QLineEdit *>()) if (e->isVisibleTo(w)) REQUIRE_MESSAGE(!e->accessibleName().isEmpty(), qPrintable(name + ": a field without a name"));
    for (auto *b : w->findChildren<QComboBox *>()) if (b->isVisibleTo(w)) REQUIRE_MESSAGE(!b->accessibleName().isEmpty(), qPrintable(name + ": a list without a name"));
    for (auto *t : w->findChildren<QAbstractItemView *>())
        if (t->isVisibleTo(w) && !qobject_cast<QHeaderView *>(t) && qstrcmp(t->metaObject()->className(), "QComboBoxListView") != 0) REQUIRE_MESSAGE(!t->accessibleName().isEmpty(), qPrintable(name + ": a table without a name"));
    test::snap(w, name + "-light");
    const QPalette light = qApp->palette();
    qApp->setPalette(darkPalette());
    test::snap(w, name + "-dark");
    qApp->setPalette(light);
}

// Alex, whose certificate ends soon, at a console; a fleet server that waits for its first certificate; and an admin signed in with a code.
struct Bench {
    QTemporaryDir dir;
    std::string updates = dir.filePath("updates").toStdString();
    TestFleet fleet;
    base::Crypto::KeyPair alex = Crypto::generateKeyPair();
    std::string olga;
    std::shared_ptr<Lasting> store = std::make_shared<Lasting>();
    std::unique_ptr<AccountsServer> s;
    std::string secondFactor;
    QtFleetClient client;
    std::unique_ptr<ConsoleWindow> w;
    QList<notify::Notification> notices;
    std::vector<RootKeyDialog::Text> asked;
    std::vector<std::string> rights;

    explicit Bench(int alexHasDays = 20)
    {
        rights = {Right::kPolicy, Right::kRelease, "command:run-script", "command:terminal"};
        fleet.lasts = std::chrono::hours(24) * alexHasDays;
        fleet.enter("alex", Account::Kind::Person, rights, "Alex from IT", alex);
        fleet.lasts = std::chrono::hours(24) * 90;
        olga = fleet.person("olga", {"command:run-script"});
        REQUIRE(Fs::makeDirs(updates));
        for (const auto &[name, text] : {std::pair<std::string, std::string>{"trust.json", fleet.json()}, {"trust.json.sig", fleet.sig()}}) REQUIRE(Fs::writeFileAtomic(updates + "/" + name, text));
        REQUIRE(Fs::writeFileAtomic(rootFile(), fleet.root.front().pem()));
        REQUIRE(Fs::writeFileAtomic(rootKey(), Crypto::toBase64(fleet.rootPair.secretKey)));
        test::ThisComputer::know(fleet);
        KeyRing::use(std::make_unique<KeyRing>(store, dir.filePath("keys.json").toStdString()));
        std::string why;
        REQUIRE_MESSAGE(KeyRing::shared().add(alex.secretKey, &why), why);
        s = std::make_unique<AccountsServer>();
        s->options().updates.folder = updates;
        s->options().rootFile = rootFile();
        s->options().signer = {"server-berlin", dir.filePath("signer").toStdString()};
        s->start();
        s->add("ada", Role::Admin);
        secondFactor = s->enrol(s->token("ada"));
        s->clock += 30;
        w = std::make_unique<ConsoleWindow>(&client);
        w->session()->setStore(store.get());
        w->publishing()->setCopies(dir.filePath("policies"));
        QObject::connect(w.get(), &ConsoleWindow::notificationRaised, w.get(), [this](const notify::Notification &n) { notices << n; });
        panel().askRoot = [this](const RootKeyDialog::Text &t) { asked.push_back(t); return fleet.rootPair.secretKey; };
        w->resize(1100, 760);
        w->show();
    }
    ~Bench()
    {
        w.reset();
        KeyRing::use(std::make_unique<KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));
        test::ThisComputer::forget();
    }
    std::string rootFile() const { return dir.filePath("root.pem").toStdString(); }
    std::string rootKey() const { return dir.filePath("root.key").toStdString(); }
    void signIn()
    {
        w->session()->askToSignIn(QUrl(QString::fromStdString(s->base())));
        SignInDialog *d = w->session()->dialog();
        d->userEdit()->setText("ada");
        d->passwordEdit()->setText(AccountsServer::kPassword);
        d->signInButton()->click();
        UPDRAFT_TRY(d->step() == SignInDialog::Code, 5000);
        d->codeEdit()->setText(QString::fromStdString(s->code(secondFactor)));
        d->codeButton()->click();
        UPDRAFT_TRY(client.connected(), 10000);
    }
    void openSigning()
    {
        w->showPage(ConsoleWindow::AccountsIdx);
        w->accounts()->tabs()->setCurrentWidget(&panel());
        UPDRAFT_TRY(panel().people()->rowCount() == 2, 10000);
    }
    SignersPanel &panel() { return *w->accounts()->signers(); }
    static int rowOf(const QTableWidget *t, const QString &name)
    {
        for (int r = 0; r < t->rowCount(); ++r) if (t->item(r, 0)->text() == name) return r;
        return -1;
    }
    QString waitingAs(const QString &name) { const int r = rowOf(panel().waiting(), name); return r < 0 ? QString() : panel().waiting()->item(r, 2)->text(); }
    const Renewal &request(const std::string &id)
    {
        for (const Renewal &r : w->signingDesk()->round()->requests) if (r.account() == id) return r;
        FAIL("no request of " << id);
        return w->signingDesk()->round()->requests.front();
    }
    void admitServer()
    {
        UPDRAFT_TRY(!waitingAs("server-berlin").isEmpty(), 10000);
        const Renewal r = request("server-berlin");
        AccountRightsDialog d(r, *w->signingDesk()->file(), w.get());
        d.kindBox()->setCurrentIndex(1);
        panel().grant(r, d);
        UPDRAFT_TRY(panel().services()->rowCount() == 1, 10000);
    }
    const TrustFile &known() { return *w->core()->fleetTrust()->trust().file(); }
    publish::PolicyFile policy() const { return publish::PolicyFile::read(updates + "/channels.json", nullptr).value_or(publish::PolicyFile{}); }
};
} // namespace

class TstSigningUi {
public:
    void everyWaitingRequestIsRenewedAtOnce()
    {
        Bench b;
        const auto before = KeyRing::shared().signer()->publicKey;
        b.signIn();
        UPDRAFT_TRY(KeyRing::shared().next().has_value(), 10000);              // the console made Alex's next key by itself
        UPDRAFT_COMPARE(KeyRing::shared().signer()->publicKey, before);        // which signs nothing yet
        b.openSigning();
        UPDRAFT_TRY(b.waitingAs("alex") == "Renewal, proven" && b.waitingAs("server-berlin") == "New account", 10000);
        UPDRAFT_COMPARE(b.panel().renewButton()->text(), QString("Renew all (1)…"));
        UPDRAFT_COMPARE(b.panel().people()->item(Bench::rowOf(b.panel().people(), "Alex from IT"), 4)->text(), QString("Ends in 20 days"));
        REQUIRE(b.w->overview()->warnings()->text().contains("The certificate of Alex from IT ends in 20 days."));
        REQUIRE(std::any_of(b.notices.begin(), b.notices.end(), [](const auto &n) { return n.category == FleetEvents::kCertificates && n.title.contains("Alex"); }));
        look(b.w.get(), "signing-1-waiting");
        b.panel().renewButton()->click();
        UPDRAFT_TRY(KeyRing::shared().signer()->publicKey != before, 10000);   // listed, so it signs from now on
        REQUIRE(!KeyRing::shared().next());
        UPDRAFT_COMPARE(b.asked.back().summary, QString("90 more days for: alex."));
        UPDRAFT_COMPARE(b.known().find("alex")->certificates.size(), std::size_t(2));
        UPDRAFT_COMPARE(b.known().find("alex")->may, b.rights);
        REQUIRE(!b.known().find("server-berlin"));                             // a new account is never among them
        UPDRAFT_TRY(b.waitingAs("alex").isEmpty() && !b.panel().renewButton()->isEnabled(), 10000);
        UPDRAFT_TRY(b.w->overview()->warnings()->isHidden(), 5000);
        UPDRAFT_COMPARE(b.panel().people()->item(Bench::rowOf(b.panel().people(), "Alex from IT"), 4)->text(), QString("Old and new both count"));

        // the old one is ended by hand
        b.panel().people()->selectRow(Bench::rowOf(b.panel().people(), "Alex from IT"));
        REQUIRE(b.panel().dropButton()->isEnabled());
        b.panel().dropButton()->click();
        UPDRAFT_TRY(b.known().find("alex")->certificates.size() == 1, 10000);
        UPDRAFT_COMPARE(b.known().find("alex")->certificates.front().key, KeyRing::shared().signer()->publicKey);
    }

    void aNewAccountIsGrantedOnlyAfterComparing()
    {
        Bench b(60);
        b.signIn();
        REQUIRE(!KeyRing::shared().next());   // 60 days left: nothing to do yet
        b.openSigning();
        UPDRAFT_TRY(b.waitingAs("server-berlin") == "New account", 10000);
        const Renewal r = b.request("server-berlin");
        AccountRightsDialog d(r, *b.w->signingDesk()->file(), b.w.get());
        REQUIRE(!d.okButton()->isEnabled());
        d.kindBox()->setCurrentIndex(1);
        UPDRAFT_COMPARE(d.may(), (std::vector<std::string>{"policy", "settings", "software"}));   // what a fleet server can hold
        d.comparedBox()->setChecked(true);
        REQUIRE(d.okButton()->isEnabled());
        d.show();
        QString shown;
        for (auto *l : d.findChildren<QLabel *>()) if (l->accessibleName() == "Fingerprint") { shown = l->text(); REQUIRE(l->width() >= l->sizeHint().width()); }   // none of it is cut off
        UPDRAFT_COMPARE(shown.remove(u' ').remove(u'\n'), QString::fromStdString(r.fingerprint()));
        look(&d, "signing-2-grant");
        d.hide();
        b.admitServer();
        UPDRAFT_COMPARE(b.known().find("server-berlin")->may, (std::vector<std::string>{"policy", "settings", "software"}));
        UPDRAFT_TRY(b.panel().serverLabel()->text() == "This server signs as server-berlin.", 5000);
        UPDRAFT_COMPARE(b.panel().modeBox()->currentText(), QString("The server signs"));
        look(b.w.get(), "signing-3-accounts");

        // another mode: rights are what changes
        b.panel().modeBox()->setCurrentIndex(1);
        emit b.panel().modeBox()->activated(1);
        UPDRAFT_TRY(b.known().needsTwo("run-script"), 10000);
        REQUIRE(!b.known().find("alex")->allows("command:terminal"));
        UPDRAFT_TRY(b.panel().modeBox()->currentIndex() == 1, 5000);
        b.panel().modeBox()->setCurrentIndex(2);
        emit b.panel().modeBox()->activated(2);
        UPDRAFT_TRY(b.known().find("server-berlin")->may.empty(), 10000);
        UPDRAFT_TRY(!b.w->publishing()->on(), 5000);   // it signs nothing, so policies don't go there

        // called off: nothing happens
        const auto serial = b.known().serial;
        b.panel().askRoot = [](const auto &) { return std::string(); };
        b.panel().people()->selectRow(0);
        b.panel().revokeButton()->click();
        b.panel().askRoot = [](const auto &) { return Crypto::generateKeyPair().secretKey; };   // and with another key
        b.panel().revokeButton()->click();
        UPDRAFT_TRY(b.panel().result()->text().contains("Nothing was changed"), 10000);
        UPDRAFT_COMPARE(b.known().serial, serial);
    }

    void aStolenKeyIsReplaced()
    {
        Bench b(60);
        b.signIn();
        b.openSigning();
        b.admitServer();
        b.panel().askText = [](const QString &, const QString &, const QString &suggestion) { return suggestion; };
        b.panel().replaceServerButton()->click();
        UPDRAFT_TRY(b.waitingAs("server-berlin-2") == "New account", 10000);
        const Renewal r = b.request("server-berlin-2");
        AccountRightsDialog d(r, *b.w->signingDesk()->file(), b.w.get());
        d.forBox()->setCurrentIndex(d.forBox()->findData("server-berlin"));
        REQUIRE(!d.rights()->isEnabled());
        b.panel().grant(r, d);
        UPDRAFT_TRY(b.known().find("server-berlin-2") && !b.known().find("server-berlin"), 10000);
        REQUIRE(b.asked.back().warning.contains("counts no longer"));
        UPDRAFT_COMPARE(b.known().revoked, std::vector<std::string>{"server-berlin"});
        UPDRAFT_TRY(b.panel().serverLabel()->text() == "This server signs as server-berlin-2.", 10000);

        b.panel().people()->selectRow(Bench::rowOf(b.panel().people(), "olga"));
        b.panel().revokeButton()->click();
        UPDRAFT_TRY(!b.known().find("olga"), 10000);
        UPDRAFT_TRY(b.panel().people()->rowCount() == 1, 5000);
    }

    // Kept on this computer, off unless a person says so: then nobody has to click.
    void aRootKeptHereRenewsByItself()
    {
        Bench b;
        std::string why;
        {
            RootKeyDialog d({"Renew certificates", "90 more days for: alex.", {}, "Renew"}, b.w.get());
            REQUIRE((!d.okButton()->isEnabled() && !d.keepBox()->isChecked()));
            d.keyEdit()->setText(QString::fromStdString(b.dir.filePath("nothing").toStdString()));
            d.okButton()->click();
            REQUIRE(!d.problem()->text().isEmpty());
            const QString other = b.dir.filePath("other.key");
            REQUIRE(Fs::writeFileAtomic(other.toStdString(), Crypto::toBase64(Crypto::generateKeyPair().secretKey)));
            d.keyEdit()->setText(other);
            d.okButton()->click();
            REQUIRE_MESSAGE(d.problem()->text().contains("not the key of Test fleet"), qPrintable(d.problem()->text()));
            REQUIRE(d.secret().empty());
            d.show();
            look(&d, "signing-4-root-key");
            d.keyEdit()->setText(QString::fromStdString(b.rootKey()));
            d.keepBox()->setChecked(true);
            d.okButton()->click();
            UPDRAFT_COMPARE(d.secret(), b.fleet.rootPair.secretKey);
        }
        REQUIRE(KeyRing::shared().hasRootKey(b.fleet.rootPair.publicKey));
        UPDRAFT_COMPARE(KeyRing::shared().all().size(), std::size_t(1));       // it is not one of the keys that sign commands
        REQUIRE(!base::Text::contains(*Fs::readFile(b.dir.filePath("keys.json").toStdString(), 1 << 16), Crypto::toBase64(b.fleet.rootPair.secretKey)));
        const auto before = KeyRing::shared().signer()->publicKey;
        b.signIn();
        UPDRAFT_TRY(KeyRing::shared().next().has_value(), 10000);
        UPDRAFT_TRY((b.w->certificates()->look(Time::now()), KeyRing::shared().signer()->publicKey != before), 15000);
        REQUIRE(b.asked.empty());
        REQUIRE(!b.known().find("server-berlin"));                             // a new account still takes a person
        RootKeyDialog again({"Renew certificates", "", {}, "Renew"}, b.w.get());
        REQUIRE(again.okButton()->isEnabled());
        again.forgetButton()->click();
        REQUIRE((!KeyRing::shared().hasRootKey(b.fleet.rootPair.publicKey) && !again.okButton()->isEnabled()));
    }

    void theRootCanStayOnAnotherComputer()
    {
        Bench b;
        b.signIn();
        b.openSigning();
        UPDRAFT_TRY(b.waitingAs("alex") == "Renewal, proven", 10000);
        const QString out = b.dir.filePath("requests.json"), back = b.dir.filePath("answer.json");
        b.panel().askFile = [&](bool save) { return save ? out : back; };
        const auto item = [&](const QString &part) {
            for (QAction *a : b.panel().findChildren<QAction *>()) if (a->text().contains(part)) return a;
            FAIL("no such item");
            return static_cast<QAction *>(nullptr);
        };
        item("Save requests")->trigger();
        const std::string carried = *Fs::readFile(out.toStdString(), certs::RenewalRound::kMaxBytes);
        REQUIRE(!base::Text::contains(carried, Crypto::toBase64(b.alex.secretKey)));
        std::string why;
        const auto round = certs::RenewalRound::parse(*Json::parse(carried), &why);
        REQUIRE_MESSAGE(round, why);
        auto e = round->edit(*certs::Issuer::with(b.fleet.root.front(), b.fleet.rootPair.secretKey, &why), certs::Certificate::trustIn(b.fleet.root.front()), &why);
        UPDRAFT_COMPARE(round->renewAll(&*e, SigningDesk::validity()).renewed, std::vector<std::string>{"alex"});
        REQUIRE(Fs::writeFileAtomic(back.toStdString(), "{}"));
        item("Open its answer")->trigger();
        REQUIRE(b.panel().result()->text().contains("not the answer"));
        REQUIRE(Fs::writeFileAtomic(back.toStdString(), round->answer(*e->finish(Time::now(), &why), round->roots).dump()));
        item("Open its answer")->trigger();
        UPDRAFT_TRY(b.known().find("alex")->certificates.size() == 2, 10000);
        REQUIRE(b.asked.empty());
    }

    void theServerSignsARolloutAndItsRecall()
    {
        Bench b(60);
        b.signIn();
        b.openSigning();
        b.admitServer();
        UPDRAFT_TRY(b.w->publishing()->byServer(), 10000);   // nobody had to choose it
        for (int i = 0; i < 4; ++i) {
            const std::string report = R"({"reports":[{"type":"state","machine":")" + std::string(15, 'a') + std::to_string(i) + R"(","products":[{"product":"app","installed":"1.0.0","channel":"stable","install_mode":"auto"}]}]})";
            UPDRAFT_COMPARE(test::Fetch::run("POST", b.s->base() + "/v1/report", "", report).status, 200);
        }
        const Json first = Json(Json::Array{Json().set("do", "promote").set("product", "app").set("channel", "stable").set("version", "1.0.0")});
        bool started = false;
        b.client.request("POST", "/admin/policy", QByteArray::fromStdString(Json().set("base", "").set("changes", first).dump()), [&](int status, const QJsonObject &) { started = status == 200; });
        UPDRAFT_TRY(started, 5000);
        b.w->setRolloutPlans(b.dir.filePath("plans"));
        b.client.refresh();
        UPDRAFT_TRY(b.client.machines().size() == 4, 10000);

        QString copied = "?";
        b.w->publishing()->bringUpToDate([&](const QString &why) { copied = why; });
        UPDRAFT_TRY(copied != "?", 10000);
        UPDRAFT_COMPARE(copied, QString());
        RolloutPlans &plans = *b.w->rolloutPlans();
        rollout::Plan p = plans.fresh();
        p.name = "App 1.1";
        const auto ring = rollout::PlanCodec::ringFromText("everyone,soak=0m,max-failures=20%,min-results=3");
        REQUIRE(ring);
        p.rings = {*ring};
        REQUIRE(p.version);
        p.version->product = "app";
        p.version->version = "1.1.0";
        REQUIRE(plans.save(p));
        const QString id = plans.panel()->selected();
        UPDRAFT_TRY(plans.view(id) && plans.view(id)->seen, 10000);
        const auto verdict = *plans.view(id)->verdict();
        plans.signRing(id, {{}, {}, verdict.phaseName(), verdict.failures()});   // no key anywhere
        UPDRAFT_TRY(b.w->banner()->text().contains("is signed by the fleet server and published"), 10000);
        UPDRAFT_COMPARE(Policy::fromJson(b.policy().json)->products.at("app").channels.at("stable").version.toString(), std::string("1.1.0"));
        UPDRAFT_COMPARE(plans.view(id)->plan.signedRings.back().policySerial, std::int64_t(publish::PolicyPublisher::serial(b.policy())));
        UPDRAFT_COMPARE(publish::PolicyFile::read(b.w->publishing()->workingCopy().toStdString(), nullptr)->json, b.policy().json);
        b.w->showPage(ConsoleWindow::RolloutsIdx);
        REQUIRE(!plans.panel()->publishButton()->isVisible());

        plans.recall(id, {});
        UPDRAFT_TRY(b.w->banner()->text().contains("app 1.1.0 is recalled and published"), 10000);
        REQUIRE(Policy::fromJson(b.policy().json)->products.at("app").recalled.count("1.1.0") == 1);

        RolloutSignDialog d({"Ring 1", "Sets app 1.1.0 on stable to 100%.", {}, "Sign this ring", false, true}, b.w.get());
        REQUIRE((d.signButton()->isEnabled() && !d.keyField()->isVisibleTo(&d)));
        d.show();
        look(&d, "signing-5-ring");
    }

    void whatEndsIsNamedInTime()
    {
        const auto now = std::chrono::floor<std::chrono::seconds>(Time::now());
        const std::chrono::hours day{24};
        TestFleet f(now);
        const std::string alex = f.person("alex", {"policy"}, "Alex");
        f.service("server", {"policy"}, "Berlin");
        const auto rootEnds = now + 3650 * day;
        UPDRAFT_COMPARE(CertificateKeeper::find(f.trust(), rootEnds, {}, {}, now).size(), 0);
        const std::string json = R"({"serial":1})", sig = Signatures::file(DocumentKind::Policy, json, alex);
        const auto later = now + 85 * day;
        const auto due = CertificateKeeper::find(f.trust(), rootEnds, json, sig, later);
        UPDRAFT_COMPARE(due.size(), 3);   // two accounts and the policy
        QStringList texts;
        for (const Due &d : due) texts << d.text(later);
        REQUIRE_MESSAGE(texts.contains("The certificate of Berlin ends in 5 days."), qPrintable(texts.join('|')));
        REQUIRE_MESSAGE(texts.contains("The policy ends in 5 days, with the certificate of Alex. Sign it again: updraftctl policy resign."), qPrintable(texts.join('|')));
        REQUIRE(due.first().urgent(later));
        REQUIRE(due.first().text(now + 100 * day).contains("has ended"));
        // renewed: only the policy is left, which was signed with the old key
        f.file.serial = 2;
        f.certify("alex", 200 * day);
        f.certify("server", 200 * day);
        const auto after = CertificateKeeper::find(f.trust(), rootEnds, json, sig, later);
        UPDRAFT_COMPARE(after.size(), 1);
        UPDRAFT_COMPARE(int(after.first().kind), int(Due::Kind::Policy));
        UPDRAFT_COMPARE(int(CertificateKeeper::find(f.trust(), now + 100 * day, {}, {}, now).first().kind), int(Due::Kind::Root));
    }
};

UPDRAFT_CASE(TstSigningUi, everyWaitingRequestIsRenewedAtOnce)
UPDRAFT_CASE(TstSigningUi, aNewAccountIsGrantedOnlyAfterComparing)
UPDRAFT_CASE(TstSigningUi, aStolenKeyIsReplaced)
UPDRAFT_CASE(TstSigningUi, aRootKeptHereRenewsByItself)
UPDRAFT_CASE(TstSigningUi, theRootCanStayOnAnotherComputer)
UPDRAFT_CASE(TstSigningUi, theServerSignsARolloutAndItsRecall)
UPDRAFT_CASE(TstSigningUi, whatEndsIsNamedInTime)
