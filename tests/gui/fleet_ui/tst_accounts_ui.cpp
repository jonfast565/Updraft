// Signing in to the console (offscreen), against a real in-process server and the stand-in provider: the dialogs, what a
// role disables, a session that ends, My account and the Accounts page. No browser, no keychain, no real provider.
// UPDRAFT_SCREENSHOTS=<dir> also saves the windows in light and dark mode.
#include "../../accounts/AccountsServer.h"
#include "../../accounts/FakeProvider.h"
#include "../support/Snap.h"
#include "updraft/fleet_ui/AccountDialogs.h"
#include "updraft/fleet_ui/ConsoleWindow.h"
#include "updraft/fleet_ui/SignInDialog.h"

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QApplication>
#include <QHeaderView>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <thread>

#include "QtTestUtil.h"

using namespace updraft;
using namespace updraft::fleet_ui;
using accounts::Role;
using base::Json;
using test::AccountsServer;
using test::FakeProvider;

namespace {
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

// A store that says it lasts, still only in memory.
struct Lasting final : secret_store::MemoryStore {
    bool persistent() const override { return true; }
    std::string describe() const override { return "the test store"; }
};
} // namespace

class TstAccountsUi : public QObject {
    struct Company {
        AccountsServer s;
        FakeProvider idp{[this] { return s.clock.load(); }};
        explicit Company(bool sso = true, bool live = true)
        {
            accounts::SsoConfig c;
            c.name = "Example Corp";
            c.issuer = idp.issuer();
            c.clientId = "updraft";
            c.allowLoopbackHttp = true;
            c.groupRoles = {{"staff", Role::Viewer}};
            if (sso) s.options().accounts.sso = c;
            if (!live) s.options().live.offers.clear();
            s.start();
        }
        QUrl url() const { return QUrl(QString::fromStdString(s.base())); }
        void report(const char *body) { UPDRAFT_COMPARE(test::Fetch::run("POST", s.base() + "/v1/report", "", body).status, 200); }
    };
    // The console on that server, with everything it would otherwise do to this computer replaced.
    struct Console {
        QtFleetClient client;
        Lasting store;
        ConsoleWindow w{&client};
        std::vector<QUrl> opened;
        std::thread browser;
        explicit Console(bool follow = true)
        {
            w.session()->setStore(&store);
            w.session()->setBrowser([this, follow](const QUrl &u) {
                opened.push_back(u);
                if (follow && u.path() == u"/authorize") browser = std::thread([url = u.toEncoded().toStdString()] { browse(url); });
                return true;
            });
            w.show();
        }
        ~Console() { if (browser.joinable()) browser.join(); }
        SignInDialog *dialog() { return w.session()->dialog(); }
        void signIn(const Company &c, const QString &user, const QString &password = QString::fromLatin1(AccountsServer::kPassword))
        {
            w.session()->askToSignIn(c.url());
            REQUIRE(dialog());
            dialog()->userEdit()->setText(user);
            dialog()->passwordEdit()->setText(password);
            dialog()->signInButton()->click();
        }
    };
    static void browse(const std::string &url)   // two steps: the provider's page, then back to the listener
    {
        std::string to;
        io::EventLoop loop;
        io::CurlHttpClient http(loop);
        io::HttpClient::Handlers h;
        h.onResponse = [&](const io::HttpResponse &r) { to = r.header("Location"); return true; };
        h.onDone = [&](const base::Error *) { loop.stop(); };
        io::HttpRequest r;
        r.url = url;
        const auto call = http.send(r, std::move(h));
        loop.run();
        test::Fetch::run("GET", to, "");
    }
    // Light and dark, and every control in it has a name.
    static void look(QWidget *w, const QString &name)
    {
        for (auto *b : w->findChildren<QAbstractButton *>())
            if (b->isVisibleTo(w)) REQUIRE_MESSAGE(!(b->accessibleName() + b->text()).trimmed().isEmpty(), qPrintable(name + ": a button without a name"));
        for (auto *e : w->findChildren<QLineEdit *>()) if (e->isVisibleTo(w)) REQUIRE_MESSAGE(!(e->accessibleName() + e->placeholderText()).isEmpty(), qPrintable(name + ": a field without a name"));
        for (auto *e : w->findChildren<QPlainTextEdit *>()) if (e->isVisibleTo(w)) REQUIRE_MESSAGE(!e->accessibleName().isEmpty(), qPrintable(name + ": a text without a name"));
        for (auto *t : w->findChildren<QAbstractItemView *>())
            if (t->isVisibleTo(w) && !qobject_cast<QHeaderView *>(t) && qstrcmp(t->metaObject()->className(), "QComboBoxListView") != 0) REQUIRE_MESSAGE(!t->accessibleName().isEmpty(), qPrintable(name + ": a table without a name"));
        test::snap(w, name + "-light");
        const QPalette light = qApp->palette();
        qApp->setPalette(darkPalette());
        test::snap(w, name + "-dark");
        qApp->setPalette(light);
    }
    template <typename T> static T *top()   // the dialog of this kind that is open
    {
        for (QWidget *x : QApplication::topLevelWidgets()) if (auto *t = qobject_cast<T *>(x); t && t->isVisible()) return t;
        return nullptr;
    }

public:
    void signingInWithAPasswordAndACode()
    {
        Company c(false);
        c.s.add("alice", Role::Operator);
        const std::string secret = c.s.enrol(c.s.token("alice"));
        c.s.clock += 30;
        Console x;
        UPDRAFT_COMPARE(x.w.session()->button()->text(), QString("Not signed in"));
        REQUIRE(x.w.sidebar()->item(ConsoleWindow::AccountsIdx)->isHidden());
        x.w.session()->askToSignIn(QUrl("http://fleet.example.com"));
        x.dialog()->userEdit()->setText("alice");
        x.dialog()->passwordEdit()->setText("whatever it may be");
        x.dialog()->signInButton()->click();
        REQUIRE(x.dialog()->problem()->text().contains("https"));   // refused before anything is sent
        x.dialog()->reject();
        UPDRAFT_TRY(!x.dialog(), 2000);
        x.signIn(c, "alice", "wrong");
        UPDRAFT_TRY(x.dialog()->problem()->isVisible(), 5000);
        UPDRAFT_COMPARE(x.dialog()->problem()->text(), QString("The user name or password is wrong."));
        REQUIRE(!x.dialog()->companyButton()->isVisible());
        look(x.dialog(), "fleet-20-sign-in-wrong");
        x.dialog()->passwordEdit()->setText(AccountsServer::kPassword);
        QTest::keyClick(x.dialog()->passwordEdit(), Qt::Key_Return);   // by keyboard alone
        UPDRAFT_TRY(x.dialog()->step() == SignInDialog::Code, 5000);
        look(x.dialog(), "fleet-21-sign-in-code");
        x.dialog()->codeEdit()->setText("000000");
        x.dialog()->codeButton()->click();
        UPDRAFT_TRY(x.dialog()->problem()->isVisible(), 5000);
        x.dialog()->codeEdit()->setText(QString::fromStdString(c.s.code(secret)));
        QTest::keyClick(x.dialog()->codeEdit(), Qt::Key_Return);
        UPDRAFT_TRY(x.client.connected(), 5000);
        UPDRAFT_TRY(!x.dialog(), 2000);
        UPDRAFT_COMPARE(x.w.session()->button()->text(), QString("alice · operator"));
        UPDRAFT_COMPARE(x.w.currentPage(), ConsoleWindow::OverviewIdx);
        // kept for next time, and signing out forgets it
        const std::string kept = fleet_client::SavedSession::token(x.store, c.s.base()).value();
        UPDRAFT_COMPARE(kept, x.client.token());
        {
            QtFleetClient again;
            ConsoleWindow w(&again);
            w.session()->setStore(&x.store);
            REQUIRE(w.session()->resume(c.url()));
            UPDRAFT_TRY(w.session()->session().has_value(), 5000);
            UPDRAFT_COMPARE(w.session()->button()->text(), QString("alice · operator"));
        }
        x.w.session()->signOut();
        UPDRAFT_TRY(x.dialog(), 5000);
        REQUIRE(!fleet_client::SavedSession::token(x.store, c.s.base()));
        UPDRAFT_COMPARE(c.s.call("GET", "/admin/session", kept).status, 401);
        UPDRAFT_COMPARE(x.dialog()->userEdit()->text(), QString("alice"));
        REQUIRE(x.dialog()->passwordEdit()->text().isEmpty());
    }

    void throughTheCompanyWithAWaitingStateAndCancel()
    {
        Company c;
        {
            Console x(false);   // the browser opens and nobody comes back
            x.w.session()->askToSignIn(c.url());
            UPDRAFT_TRY(x.dialog()->companyButton()->isVisible(), 5000);
            UPDRAFT_COMPARE(x.dialog()->companyButton()->text(), QString("Sign in with Example Corp"));
            look(x.dialog(), "fleet-22-sign-in-company");
            x.dialog()->companyButton()->click();
            UPDRAFT_COMPARE(int(x.dialog()->step()), int(SignInDialog::Browser));
            UPDRAFT_TRY(x.opened.size() == 1, 5000);
            look(x.dialog(), "fleet-23-sign-in-waiting");
            const std::string listener = http::Query::parse(x.opened[0].query(QUrl::FullyEncoded).toStdString()).value("redirect_uri");
            UPDRAFT_COMPARE(test::Fetch::run("GET", listener, "").status, 404);
            x.dialog()->cancelWaitButton()->click();
            UPDRAFT_COMPARE(int(x.dialog()->step()), int(SignInDialog::Form));
            UPDRAFT_COMPARE(test::Fetch::run("GET", listener, "").status, 0);   // it stopped listening
        }
        Console x;
        x.w.session()->askToSignIn(c.url());
        UPDRAFT_TRY(x.dialog()->companyButton()->isVisible(), 5000);
        x.dialog()->companyButton()->click();
        UPDRAFT_TRY(x.client.connected(), 10000);
        UPDRAFT_COMPARE(x.w.session()->button()->text(), QString("pat@example.com · viewer"));
        x.w.session()->signOut();
        UPDRAFT_TRY(x.opened.size() == 2, 5000);
        UPDRAFT_COMPARE(x.opened[1].path(), QString("/logout"));   // the company's own sign-out page
    }

    void whatARoleCannotDoIsDisabledAndSaysWhy()
    {
        Company c(false);
        c.report(R"({"reports":[{"type":"state","machine":"0123456789abcdef","products":[{"product":"acme-app","installed":"2.1.0","channel":"stable","install_mode":"auto"}]}]})");
        c.s.call("PUT", "/admin/rules", "shared", *Json::parse(R"({"rules":[{"id":"disk","title":"Disk","fact":"disk.free_gb","op":"present"}]})"));
        c.s.add("vera", Role::Viewer);
        c.s.add("omar", Role::Operator);
        Console x;
        x.signIn(c, "vera");
        UPDRAFT_TRY(x.w.machines()->model()->rowCount() == 1, 10000);
        UPDRAFT_TRY(!x.w.rules().isEmpty(), 5000);
        for (QPushButton *b : {x.w.rollouts()->pushButton(), x.w.compliance()->addButton(), x.w.compliance()->editButton()}) {
            REQUIRE_MESSAGE(!b->isEnabled(), qPrintable(b->text()));
            UPDRAFT_COMPARE(b->toolTip(), QString("Needs the operator role. You are signed in as viewer."));
            UPDRAFT_COMPARE(b->accessibleDescription(), b->toolTip());
        }
        REQUIRE(x.w.compliance()->copyButton()->isEnabled());
        for (QPushButton *b : x.w.software()->findChildren<QPushButton *>()) REQUIRE(!b->isEnabled());
        x.w.compliance()->editButton()->setEnabled(true);          // what the page does when a rule is selected
        REQUIRE(!x.w.compliance()->editButton()->isEnabled());
        x.w.openPush(fleet::CommandAction::Install, "acme-app");   // another way in (it would open a dialog)
        REQUIRE(x.w.banner()->text().contains("operator role"));
        REQUIRE(x.w.sidebar()->item(ConsoleWindow::AccountsIdx)->isHidden());
        x.w.showPage(ConsoleWindow::ComplianceIdx);
        look(&x.w, "fleet-24-viewer");
        x.w.saveRules({});                                         // and the server refuses it regardless
        UPDRAFT_TRY(x.w.banner()->text().contains("needs the operator role"), 5000);
        UPDRAFT_COMPARE(c.s.call("GET", "/admin/rules", "shared").body["rules"].size(), std::size_t(1));
        x.w.session()->signOut();
        UPDRAFT_TRY(x.dialog(), 5000);
        x.signIn(c, "omar");
        UPDRAFT_TRY(x.w.compliance()->addButton()->isEnabled(), 5000);
        REQUIRE(x.w.rollouts()->pushButton()->isEnabled());
        REQUIRE(x.w.rollouts()->pushButton()->toolTip().isEmpty());
    }

    void anEndedSessionAsksAgainAndLosesNothing()
    {
        Company c(false);
        c.report(R"({"reports":[{"type":"telemetry","machine":"0123456789abcdef","platform":"macos-arm64","agent":"1.2.0","label":"Build Mac","host_groups":["lab"],"facts":{"disk.free_gb":40}}]})");
        const std::string id = c.s.add("alice", Role::Operator);
        Console x;
        x.signIn(c, "alice");
        UPDRAFT_TRY(x.w.machines()->model()->rowCount() == 1, 10000);
        UPDRAFT_TRY(!x.dialog(), 2000);
        x.w.showPage(ConsoleWindow::MachinesIdx);
        const auto end = [&] { c.s.server().exclusively([&] { c.s.server().accounts().store().endSessions(id); }); };
        end();
        const QJsonArray rules{QJsonObject{{"id", "disk"}, {"title", "Disk"}, {"fact", "disk.free_gb"}, {"op", "present"}}};
        x.w.saveRules(rules);   // someone was in the middle of this
        UPDRAFT_TRY(x.dialog(), 5000);
        UPDRAFT_COMPARE(x.w.machines()->model()->rowCount(), 1);
        UPDRAFT_COMPARE(x.w.currentPage(), ConsoleWindow::MachinesIdx);
        REQUIRE(x.w.bannerButton()->isVisible());
        UPDRAFT_COMPARE(x.w.session()->button()->text(), QString("Not signed in"));
        look(&x.w, "fleet-25-session-ended");
        look(x.dialog(), "fleet-26-sign-in-again");
        x.dialog()->reject();   // later, from the banner
        UPDRAFT_TRY(!x.dialog(), 2000);
        x.w.bannerButton()->click();
        REQUIRE(x.dialog());
        UPDRAFT_COMPARE(x.dialog()->userEdit()->text(), QString("alice"));
        x.dialog()->passwordEdit()->setText(AccountsServer::kPassword);
        x.dialog()->signInButton()->click();
        UPDRAFT_TRY(top<QMessageBox>(), 5000);
        UPDRAFT_COMPARE(c.s.call("GET", "/admin/rules", "shared").body["rules"].size(), std::size_t(0));   // not repeated by itself
        top<QMessageBox>()->button(QMessageBox::Yes)->click();
        UPDRAFT_TRY(c.s.call("GET", "/admin/rules", "shared").body["rules"].size() == 1, 5000);
        REQUIRE(!x.w.bannerButton()->isVisible());
        // with a dialog open it does not jump in front: the banner says so
        QDialog busy(&x.w);
        busy.setModal(true);
        busy.open();
        end();
        x.client.refresh();
        UPDRAFT_TRY(x.w.bannerButton()->isVisible(), 5000);
        REQUIRE(!x.dialog());
    }

    // A console left open is nobody using it: its timers must not keep the session alive, on any page.
    void anUnattendedConsoleSignsOut()
    {
        for (const auto page : {ConsoleWindow::OverviewIdx, ConsoleWindow::ScriptsIdx, ConsoleWindow::MachinesIdx, ConsoleWindow::RolloutsIdx}) {
            Company c(false, false);   // no live channel, so the timers do all the asking (tst_fleet_live has the other way)
            c.report(R"({"reports":[{"type":"install_log","machine":"0123456789abcdef","log":"log-1","product":"acme-app","version":"2.0.0","kind":"install","state":"running"},
                {"type":"telemetry","machine":"0123456789abcdef","platform":"macos-arm64","agent":"1.2.0","facts":{"disk.free_gb":40}}]})");
            c.s.add("alice", Role::Operator);
            Console x;
            x.signIn(c, "alice");
            UPDRAFT_TRY(x.w.machines()->model()->rowCount() == 1, 10000);
            UPDRAFT_TRY(!x.dialog(), 2000);
            x.w.showPage(page);
            if (page == ConsoleWindow::MachinesIdx) x.w.machines()->selectMachine("0123456789abcdef");
            test::Wait::wait(300);   // what opening the page asks for
            x.client.startPolling(100);
            for (auto *t : x.w.findChildren<QTimer *>()) t->setInterval(100);   // the pages' own
            for (int h = 0; h < 11; ++h) {
                c.s.clock += 3600;
                test::Wait::wait(250);
                REQUIRE_MESSAGE(!x.w.session()->ended(), h);
            }
            c.s.clock += 2 * 3600;
            UPDRAFT_TRY(x.w.session()->ended(), 5000);
        }
        // someone who uses it stays
        Company c(false);
        c.s.add("alice", Role::Operator);
        Console x;
        x.signIn(c, "alice");
        UPDRAFT_TRY(x.client.connected(), 10000);
        for (int h = 0; h < 4; ++h) {
            c.s.clock += 6 * 3600;
            QTest::keyClick(x.w.sidebar(), Qt::Key_Down);
            x.client.refresh();
            test::Wait::wait(250);
        }
        REQUIRE(!x.w.session()->ended());
    }

    // Without a keyring the old shared token stays in the settings file, for its own server and nobody else.
    void aTokenLeftInTheSettingsStaysWithItsServer()
    {
        QTemporaryDir dir;
        QSettings s(dir.filePath("console.ini"), QSettings::IniFormat);
        const auto fill = [&] { s.setValue("server", "https://a.example.com"); s.setValue("token", "made-up"); };
        fill();
        UPDRAFT_COMPARE(SessionController::leftInSettings(s, QUrl("https://a.example.com:443/")), QString("made-up"));
        UPDRAFT_COMPARE(SessionController::leftInSettings(s, QUrl("https://b.example.com")), QString());
        UPDRAFT_COMPARE(SessionController::leftInSettings(s, QUrl("http://a.example.com")), QString());
        SessionController::rememberServer(s, QUrl("https://a.example.com"), "made-up");   // still the one in use
        REQUIRE(s.contains("token"));
        SessionController::rememberServer(s, QUrl("https://a.example.com"), "a session");  // a person signed in instead
        REQUIRE(!s.contains("token"));
        fill();
        SessionController::rememberServer(s, QUrl("https://b.example.com"), "made-up");
        REQUIRE(!s.contains("token"));
        UPDRAFT_COMPARE(s.value("server").toString(), QString("https://b.example.com"));
    }

    void whatIsOwedIsSettledRightAfterSigningIn()
    {
        Company c(false);
        c.s.add("root", Role::Admin, true);
        REQUIRE(c.s.admin([](accounts::AccountAdmin &a) { return a.setSettings({{"require_2fa_admin", true}}, {}); }).empty());
        Console x;
        x.signIn(c, "root");
        UPDRAFT_TRY(top<PasswordDialog>(), 5000);
        auto *p = top<PasswordDialog>();
        look(p, "fleet-27-choose-password");
        p->currentEdit()->setText(AccountsServer::kPassword);
        p->newEdit()->setText("words of my own");
        p->againEdit()->setText("words of my own!");
        p->okButton()->click();
        UPDRAFT_COMPARE(p->problem()->text(), QString("The two new passwords are not the same."));
        p->againEdit()->setText("words of my own");
        p->okButton()->click();
        UPDRAFT_TRY(top<SecondFactorDialog>(), 5000);
        auto *f = top<SecondFactorDialog>();
        f->passwordEdit()->setText("words of my own");
        QTest::keyClick(f->passwordEdit(), Qt::Key_Return);
        UPDRAFT_TRY(f->step() == SecondFactorDialog::Key, 5000);
        look(f, "fleet-28-second-factor");
        const std::string secret = base::Base32::decode(f->keyEdit()->text().toStdString()).value();
        f->codeEdit()->setText("123123");
        f->nextButton()->click();
        UPDRAFT_TRY(f->problem()->isVisible(), 5000);
        f->codeEdit()->setText(QString::fromStdString(c.s.code(secret)));
        f->nextButton()->click();
        UPDRAFT_TRY(f->step() == SecondFactorDialog::Recovery, 5000);
        UPDRAFT_COMPARE(int(f->codes()->toPlainText().split('\n').size()), 10);
        REQUIRE(!f->nextButton()->isEnabled());   // not before they say the codes are kept
        look(f, "fleet-29-recovery-codes");
        f->savedBox()->click();
        f->nextButton()->click();
        UPDRAFT_TRY(x.client.connected(), 10000);
        UPDRAFT_TRY(x.w.session()->session()->owes.empty(), 5000);
        REQUIRE(!x.w.sidebar()->item(ConsoleWindow::AccountsIdx)->isHidden());
    }

    void myAccount()
    {
        Company c(false);
        c.s.add("alice", Role::Viewer);
        c.s.signIn("alice");
        Console x;
        x.signIn(c, "alice");
        UPDRAFT_TRY(x.client.connected(), 10000);
        x.w.session()->showAccount();
        AccountDialog *d = x.w.session()->accountDialog();
        UPDRAFT_TRY(d->sessions()->table()->rowCount() == 2, 5000);
        look(d, "fleet-30-my-account");
        for (int row = 0; row < 2; ++row) {
            d->sessions()->table()->selectRow(row);
            const bool mine = d->sessions()->table()->item(row, 0)->text().contains("(this one)");
            UPDRAFT_COMPARE(d->sessions()->endButton()->isEnabled(), !mine);
            if (!mine) { d->sessions()->endButton()->click(); break; }
        }
        UPDRAFT_TRY(d->sessions()->table()->rowCount() == 1, 5000);
        const std::string before = x.client.token();
        d->passwordButton()->click();
        UPDRAFT_TRY(top<PasswordDialog>(), 2000);
        top<PasswordDialog>()->currentEdit()->setText(AccountsServer::kPassword);
        top<PasswordDialog>()->newEdit()->setText("words of my own");
        top<PasswordDialog>()->againEdit()->setText("words of my own");
        top<PasswordDialog>()->okButton()->click();
        UPDRAFT_TRY(x.client.token() != before, 5000);
        UPDRAFT_COMPARE(fleet_client::SavedSession::token(x.store, c.s.base()).value(), x.client.token());
        x.client.refresh();
        UPDRAFT_TRY(x.client.connected(), 5000);
        REQUIRE(!x.w.session()->ended());
    }

    void adminsLookAfterAccounts()
    {
        Company c;
        c.s.add("root", Role::Admin);
        c.s.add("omar", Role::Operator);
        Console x;
        x.signIn(c, "root");
        UPDRAFT_TRY(x.client.connected(), 10000);
        REQUIRE(!x.w.sidebar()->item(ConsoleWindow::AccountsIdx)->isHidden());
        x.w.showPage(ConsoleWindow::AccountsIdx);
        AccountsPage *p = x.w.accounts();
        UPDRAFT_TRY(p->table()->rowCount() == 2, 5000);
        p->addButton()->click();
        UPDRAFT_TRY(top<NewAccountDialog>(), 2000);
        auto *n = top<NewAccountDialog>();
        n->userEdit()->setText("vera");
        n->nameEdit()->setText("Vera V");
        n->passwordEdit()->setText("short");
        n->okButton()->click();
        UPDRAFT_TRY(n->problem()->isVisible(), 5000);
        look(n, "fleet-31-new-account");
        n->passwordEdit()->setText("handed over in person");
        n->okButton()->click();
        UPDRAFT_TRY(p->table()->rowCount() == 3, 5000);
        p->table()->selectRow(1);   // root, the last admin
        UPDRAFT_COMPARE(p->table()->item(1, 0)->text(), QString("root"));
        p->enableButton()->click();
        UPDRAFT_TRY(p->result()->text().contains("last enabled admin"), 5000);
        p->table()->selectRow(0);
        p->enableButton()->click();
        UPDRAFT_TRY(p->table()->item(0, 3)->text() == "Disabled", 5000);
        UPDRAFT_COMPARE(p->enableButton()->text(), QString("Enable"));
        look(&x.w, "fleet-32-accounts");
        REQUIRE(p->setting("shared_token")->isChecked());
        p->setting("shared_token")->click();
        UPDRAFT_TRY(c.s.call("GET", "/admin/machines", "shared").status == 401, 5000);
        p->setting("sso_only")->click();   // refused: no admin has a second factor
        UPDRAFT_TRY(p->result()->text().contains("second factor"), 5000);
        UPDRAFT_TRY(!p->setting("sso_only")->isChecked(), 5000);
    }

    void noTokenIsEverInTheSettingsFile()
    {
        QTemporaryDir dir;
        const QString file = dir.filePath("console.ini");
        const auto text = [&](QSettings &s) { s.sync(); QFile f(file); REQUIRE(f.open(QIODevice::ReadOnly)); return f.readAll(); };
        Lasting keyring;
        secret_store::MemoryStore none;
        QSettings s(file, QSettings::IniFormat);
        s.setValue("server", "https://fleet.example.com");
        s.setValue("token", "made-up-shared-token");
        SessionController::moveOutOfSettings(s, none);     // nowhere lasting to put it: left alone, as before
        REQUIRE(text(s).contains("made-up-shared-token"));
        SessionController::moveOutOfSettings(s, keyring);
        REQUIRE(!text(s).contains("made-up-shared-token"));
        UPDRAFT_COMPARE(fleet_client::SavedSession::token(keyring, "https://fleet.example.com").value(), std::string("made-up-shared-token"));

        Company c(false);
        c.s.add("alice", Role::Viewer);
        Console x;
        QObject::connect(&x.w, &ConsoleWindow::serverChosen, [&](const QUrl &u) { s.setValue("server", u.toString()); });
        x.signIn(c, "alice");
        UPDRAFT_TRY(x.client.connected(), 10000);
        REQUIRE(!text(s).contains(QByteArray::fromStdString(x.client.token())));
        REQUIRE(text(s).contains("127.0.0.1"));
        // the shared token, in the same window; a wrong one is said there
        const auto withToken = [&](const QString &token) {
            x.w.settings()->signInButton()->click();
            x.dialog()->useTokenButton()->click();
            UPDRAFT_COMPARE(int(x.dialog()->step()), int(SignInDialog::Token));
            x.dialog()->tokenEdit()->setText(token);
            x.dialog()->connectButton()->click();
        };
        withToken("wrong");
        UPDRAFT_TRY(x.dialog()->problem()->isVisible(), 5000);
        UPDRAFT_COMPARE(x.dialog()->problem()->text(), QString("The server refused the admin token."));
        look(x.dialog(), "fleet-34-sign-in-token");
        UPDRAFT_COMPARE(x.w.session()->button()->text(), QString("alice · viewer"));   // nothing changed yet
        x.dialog()->reject();
        UPDRAFT_TRY(!x.dialog(), 2000);
        withToken("shared");
        UPDRAFT_TRY(x.w.session()->session() && x.w.session()->session()->shared, 5000);
        UPDRAFT_COMPARE(x.w.session()->button()->text(), QString("Shared admin token"));
        REQUIRE(x.w.sidebar()->item(ConsoleWindow::AccountsIdx)->isHidden());
        REQUIRE(!text(s).contains("shared"));
        x.w.showPage(ConsoleWindow::SettingsIdx);
        look(&x.w, "fleet-33-settings");
        withToken({});   // the one last used with this server
        UPDRAFT_TRY(!x.dialog(), 5000);
    }
};

UPDRAFT_CASE(TstAccountsUi, signingInWithAPasswordAndACode)
UPDRAFT_CASE(TstAccountsUi, throughTheCompanyWithAWaitingStateAndCancel)
UPDRAFT_CASE(TstAccountsUi, whatARoleCannotDoIsDisabledAndSaysWhy)
UPDRAFT_CASE(TstAccountsUi, anEndedSessionAsksAgainAndLosesNothing)
UPDRAFT_CASE(TstAccountsUi, anUnattendedConsoleSignsOut)
UPDRAFT_CASE(TstAccountsUi, aTokenLeftInTheSettingsStaysWithItsServer)
UPDRAFT_CASE(TstAccountsUi, whatIsOwedIsSettledRightAfterSigningIn)
UPDRAFT_CASE(TstAccountsUi, myAccount)
UPDRAFT_CASE(TstAccountsUi, adminsLookAfterAccounts)
UPDRAFT_CASE(TstAccountsUi, noTokenIsEverInTheSettingsFile)
