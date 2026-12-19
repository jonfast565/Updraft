// License activation end to end: the real updraft-activation-server (started per test case, driven through its
// admin API), the installer's client, silent installs, the updraft-setup executable and the wizard.
#include "CustomPageSupport.h"
#include "../support/Snap.h"
#include "../support/TestUtil.h"
#include "updraft/core/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/setup/ActivationClient.h"
#include "updraft/setup/SetupSession.h"
#include "updraft/setup_ui/SetupWizard.h"

#include <QDirIterator>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QProcess>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTest>
#include <QWizardPage>

using namespace updraft;
using namespace updraft::setup;
using updraft::setup_ui::SetupWizard;
using updraft::base::Text;
using updraft::test::q;

namespace {

const QString kToken = QStringLiteral("test-admin-token");
const QString kGoodKey = QStringLiteral("ACME-PRO0-1234-5678-9ABC");

// The real server executable on a free port.
class Server {
public:
    bool start(const QString &dir, QString *why)
    {
        // a signing key, and its public half for the script's /pubkey
        QProcess gen;
        gen.start(ACTIVATION_SERVER_EXE, {"--generate-key", dir + "/signing.key"});
        if (!gen.waitForFinished(10000) || gen.exitCode() != 0) { *why = "--generate-key failed: " + gen.readAllStandardError(); return false; }
        publicKey = QString::fromLatin1(gen.readAllStandardOutput()).trimmed();
        m_proc.setProcessChannelMode(QProcess::SeparateChannels);
        m_proc.start(ACTIVATION_SERVER_EXE, {"--port", "0", "--admin-token", kToken, "--signing-key", dir + "/signing.key", "--data", dir + "/licenses.json"});
        if (!m_proc.waitForStarted(10000)) { *why = "server did not start"; return false; }
        QByteArray line;
        for (int i = 0; i < 100 && !line.contains('\n'); ++i) { m_proc.waitForReadyRead(100); line += m_proc.readAllStandardOutput(); }
        const qsizetype colon = line.lastIndexOf(':');
        port = line.mid(colon + 1).trimmed().toInt();
        if (!line.startsWith("listening on http://127.0.0.1:") || port <= 0) { *why = "unexpected first line: " + line + m_proc.readAllStandardError(); return false; }
        return true;
    }
    void stop() { m_proc.kill(); m_proc.waitForFinished(5000); }
    QString url() const { return QStringLiteral("http://127.0.0.1:%1/v1/activate").arg(port); }

    // The admin API: {status, body}.
    QPair<int, QJsonObject> admin(const QByteArray &method, const QString &path, const QJsonObject &body = {}, const QString &token = kToken)
    {
        QNetworkAccessManager nam;
        QNetworkRequest req(QUrl(QStringLiteral("http://127.0.0.1:%1%2").arg(port).arg(path)));
        req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
        if (!token.isEmpty()) req.setRawHeader("Authorization", "Bearer " + token.toUtf8());
        QNetworkReply *r = nam.sendCustomRequest(req, method, method == "GET" || method == "DELETE" ? QByteArray() : QJsonDocument(body).toJson());
        QEventLoop loop;
        QObject::connect(r, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        loop.exec();
        const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QJsonObject o = QJsonDocument::fromJson(r->readAll()).object();
        r->deleteLater();
        return {status, o};
    }
    bool addKey(const QJsonObject &k) { return admin("POST", "/admin/keys", k).first == 201; }
    bool fault(const QString &mode, int ms = 0, int count = -1)
    {
        return admin("POST", "/admin/fault", {{"mode", mode}, {"ms", ms}, {"count", count}}).first == 200;
    }

    QString publicKey;
    int port = 0;

private:
    QProcess m_proc;
};

QByteArray licensedScript(const QString &url, const QString &pubkey, const QString &extra = {})
{
    return QStringLiteral(R"(Product "licensed"
Name "Licensed App"
Version 1.0.0
InstallDir "$LOCALAPPDATA/Licensed"
Var LICENSE_KEY
Var EDITION
Page welcome
Page custom "license" "License"
  Field text LICENSE_KEY "License key" /required /pattern "^[A-Z0-9-]{16,}$$"
PageEnd
Page instfiles
Page finish
Activation "%1" /page license /key LICENSE_KEY /out "EDITION" /pubkey "%2" /timeout 2 %3
Section "Main"
  FileWrite "$INSTDIR/edition.txt" "$EDITION $ACTIVATION"
  DetailPrint "Registered to $LICENSE_KEY"
  WriteINIStr "$INSTDIR/license.ini" "license" "key" "$LICENSE_KEY"
SectionEnd
)").arg(url, pubkey, extra).toUtf8();
}

} // namespace

class TstActivation : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;
    QString root;
    Server srv;

    ActivationClient::Request request(const QString &key, const QString &product = "licensed", bool signedAnswers = true)
    {
        ActivationClient::Request r;
        r.url = srv.url().toStdString();
        r.product = product.toStdString();
        r.version = "1.0.0";
        r.key = key.toStdString();
        r.platform = "test";
        r.publicKey = updraft::test::u8(signedAnswers ? srv.publicKey.toStdString() : std::string());
        r.outVars = {"EDITION"};
        r.timeoutSec = 2;
        return r;
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        root = QFileInfo(m_dir.path()).canonicalFilePath();
        QString why;
        QVERIFY2(srv.start(root, &why), qPrintable(why));
    }
    void init() { QVERIFY(srv.admin("POST", "/admin/reset").first == 200); }
    void cleanupTestCase() { srv.stop(); }

    // ---------- the script directive ----------
    void directiveIsChecked()
    {
        const QString base = "Var K\nVar E\nPage custom \"lic\"\n  Field text K \"Key\"\n  Field check C \"c\"\nPageEnd\nVar C\n";
        auto diag = [&](const QString &line) { return compileDiagnostics((base + line + "\n").toUtf8()); };
        QCOMPARE(diag("Activation \"https://licensing.example.com/v1/activate\" /page lic /key K /out E"), QString());
        QCOMPARE(diag("Activation \"http://127.0.0.1:8080/x\" /page lic /key K"), QString());   // tests and local servers
        QVERIFY(diag("Activation \"http://licensing.example.com/x\" /page lic /key K").contains("must be https"));
        QVERIFY(diag("Activation \"https://h/x\" /page nope /key K").contains("no custom page 'nope'"));
        QVERIFY(diag("Activation \"https://h/x\" /page lic /key X").contains("has no field X"));
        QVERIFY(diag("Activation \"https://h/x\" /page lic /key C").contains("must be a text field"));
        QVERIFY(diag("Activation \"https://h/x\" /page lic /key K /out UNDECLARED").contains("must be declared"));
        QVERIFY(diag("Activation \"https://h/x\" /page lic /key K /pubkey \"bm90IGEga2V5\"").contains("/pubkey must be"));
        QVERIFY(diag("Activation \"https://h/x\" /page lic /key K /timeout 0").contains("/timeout"));
        QVERIFY(diag("Activation \"https://h/x\" /page lic /key K /offline maybe").contains("/offline"));
        QVERIFY(diag("Activation \"https://$HOME/x\" /page lic /key K").contains("literal"));
        QCOMPARE(diag("Activation \"https://h/v1/activate\" /page lic /key K /deactivate auto"), QString());
        QVERIFY(diag("Activation \"https://h/v1/check\" /page lic /key K /deactivate auto").contains("ending in /activate"));
        QVERIFY(diag("Activation \"https://h/v1/activate\" /page lic /key K /deactivate \"http://h/x\"").contains("/deactivate must be"));
        QCOMPARE(diag("Activation \"https://h/v1/activate\" /page lic /key K /deactivate \"https://other/free\""), QString());
    }

    // ---------- the server: keys, seats, revocation, expiry, admin access ----------
    void serverManagesKeysAndSeats()
    {
        QCOMPARE(srv.admin("GET", "/admin/keys", {}, "wrong-token").first, 401);
        QCOMPARE(srv.admin("GET", "/admin/keys", {}, QString()).first, 401);
        QVERIFY(srv.addKey({{"key", kGoodKey}, {"edition", "pro"}, {"seats", 2}}));

        // each product id gives a different machine id: three "computers" for a two-seat key
        ActivationOutcome a = ActivationClient::run(request(kGoodKey, "licensed"));
        QCOMPARE(a.status, ActivationOutcome::Approved);
        QCOMPARE(a.values["EDITION"], std::string("pro"));
        QCOMPARE(ActivationClient::run(request(kGoodKey, "licensed")).status, ActivationOutcome::Approved);   // same computer again: no new seat
        QCOMPARE(ActivationClient::run(request(kGoodKey, "licensed-2")).status, ActivationOutcome::Approved);
        const ActivationOutcome third = ActivationClient::run(request(kGoodKey, "licensed-3"));
        QCOMPARE(third.status, ActivationOutcome::Rejected);
        QVERIFY2(Text::contains(third.message, "All 2 activations"), third.message.c_str());

        const auto acts = srv.admin("GET", "/admin/activations/" + kGoodKey);
        QCOMPARE(acts.second.value("activations").toArray().size(), 2);
        QCOMPARE(acts.second.value("activations").toArray().at(0).toObject().value("machine").toString(), q(ActivationClient::machineIdFor("licensed")));
        // freeing a seat lets the third computer in
        QCOMPARE(srv.admin("DELETE", "/admin/activations/" + kGoodKey + "/" + q(ActivationClient::machineIdFor("licensed-2"))).first, 200);
        QCOMPARE(ActivationClient::run(request(kGoodKey, "licensed-3")).status, ActivationOutcome::Approved);

        // revoked, expired, unknown, bound to another product
        QCOMPARE(srv.admin("POST", "/admin/keys/" + kGoodKey + "/revoke").first, 200);
        const ActivationOutcome revoked = ActivationClient::run(request(kGoodKey));
        QCOMPARE(revoked.status, ActivationOutcome::Rejected);
        QVERIFY(Text::contains(revoked.message, "revoked"));
        QVERIFY(srv.addKey({{"key", "OLD0-0000-0000-0000"}, {"expires", "2020-01-31"}}));
        QVERIFY(Text::contains(ActivationClient::run(request("OLD0-0000-0000-0000")).message, "expired on 2020-01-31"));
        QCOMPARE(ActivationClient::run(request("NOPE-0000-0000-0000")).status, ActivationOutcome::Rejected);
        QVERIFY(srv.addKey({{"key", "ONLY-OTHER-PRODUCT0"}, {"product", "other"}}));
        QCOMPARE(ActivationClient::run(request("ONLY-OTHER-PRODUCT0")).status, ActivationOutcome::Rejected);

        // keys survive a restart of the server (--data)
        QCOMPARE(srv.admin("DELETE", "/admin/keys/OLD0-0000-0000-0000").first, 200);
        QVERIFY(QString::fromUtf8(updraft::test::readAll(root + "/licenses.json")).contains(kGoodKey));
        QVERIFY(!QString::fromUtf8(updraft::test::readAll(root + "/licenses.json")).contains("OLD0-0000"));
    }

    // ---------- what the client makes of a misbehaving server ----------
    void clientHandlesFaults()
    {
        QVERIFY(srv.addKey({{"key", kGoodKey}, {"edition", "pro"}, {"seats", 5}}));
        struct Case { QString mode; int ms; ActivationOutcome::Status expect; QString text; };
        const QList<Case> cases = {
            {"reject", 0, ActivationOutcome::Rejected, "not valid"},
            {"http500", 0, ActivationOutcome::Unreachable, "HTTP 500"},
            {"drop", 0, ActivationOutcome::Unreachable, "reach"},
            {"delay", 4000, ActivationOutcome::Unreachable, "in time"},       // the client gives up after /timeout 2
            {"garbage", 0, ActivationOutcome::Untrusted, "not signed"},   // checked before it is even parsed
            {"badsig", 0, ActivationOutcome::Untrusted, "not signed"},
        };
        for (const Case &c : cases) {
            QVERIFY(srv.fault(c.mode, c.ms, 1));
            const ActivationOutcome o = ActivationClient::run(request(kGoodKey));
            QVERIFY2(o.status == c.expect, qPrintable(c.mode + ": " + q(o.message)));
            QVERIFY2(Text::contains(o.message, c.text.toStdString()), qPrintable(c.mode + ": " + q(o.message)));
            QVERIFY2(o.values.empty(), qPrintable(c.mode));
        }
        // after the faults: fine again, signed and checked
        QCOMPARE(ActivationClient::run(request(kGoodKey)).status, ActivationOutcome::Approved);
        // without /pubkey a broken answer is still refused
        QVERIFY(srv.fault("garbage", 0, 1));
        QVERIFY(Text::contains(ActivationClient::run(request(kGoodKey, "licensed", false)).message, "could not be read"));
        // a script without /pubkey accepts the unsigned "badsig" answer (nothing to check it against)
        QVERIFY(srv.fault("badsig", 0, 1));
        QCOMPARE(ActivationClient::run(request(kGoodKey, "licensed", false)).status, ActivationOutcome::Approved);
        // signed by someone else: refused
        ActivationClient::Request wrongKey = request(kGoodKey);
        wrongKey.publicKey = updraft::test::u8(crypto::toBase64(crypto::generateKeyPair().publicKey).toStdString());
        QCOMPARE(ActivationClient::run(wrongKey).status, ActivationOutcome::Untrusted);
        // only https, except on this computer
        ActivationClient::Request plain = request(kGoodKey);
        plain.url = "http://licensing.example.com/v1/activate";
        QVERIFY(Text::contains(ActivationClient::run(plain).message, "https"));
    }

    // ---------- silent installs ----------
    void silentInstallActivatesFirst()
    {
        QVERIFY(srv.addKey({{"key", kGoodKey}, {"edition", "pro"}, {"seats", 5}}));
        const QString pkg = root + "/licensed.upkg";
        std::string err;
        QVERIFY2(buildScriptPackage(licensedScript(srv.url(), srv.publicKey), pkg, &err), err.c_str());
        auto run = [&](const QString &name, const QStringList &args, bool *activationFailed = nullptr) {
            const QString sb = root + "/" + name;
            SetupOptions o = SetupOptions::parse(updraft::test::u8(QStringList(QStringList{"--package", pkg, "--sandbox", sb, "--dir", sb + "/inst", "--log", sb + ".log", "/S"} + args)));
            SetupSession s(o);
            std::string e;
            if (!s.load(&e)) return updraft::test::q("load: " + e);
            const auto r = s.install(nullptr);
            if (activationFailed) *activationFailed = s.activationFailed();
            return r.ok ? QStringLiteral("ok:") + QString::fromUtf8(updraft::test::readAll(sb + "/inst/edition.txt")) : updraft::test::q(r.error);
        };
        // approved: the server's edition reaches the script; --set cannot pose as the server
        QCOMPARE(run("s-ok", {"--set", "LICENSE_KEY=" + kGoodKey, "--set", "EDITION=enterprise"}), QStringLiteral("ok:pro online"));
        // the key never reaches the log, even where the script prints it
        const QString log = QString::fromUtf8(updraft::test::readAll(root + "/s-ok.log"));
        QVERIFY2(!log.contains(kGoodKey), qPrintable(log));
        QVERIFY2(log.contains("Registered to ACME…9ABC") && log.contains("Activation: approved"), qPrintable(log));
        QVERIFY2(log.contains("license.ini"), qPrintable(log));   // the step line of an op that carries the key
        // nowhere on disk except where the script put it on purpose (the install record, journals, logs)
        QDirIterator it(root + "/s-ok", QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString f = it.next();
            if (f.endsWith("/license.ini")) continue;
            QVERIFY2(!updraft::test::readAll(f).contains(kGoodKey.toUtf8()), qPrintable(f));
        }
        QVERIFY(updraft::test::readAll(root + "/s-ok/inst/license.ini").contains(kGoodKey.toUtf8()));

        // refused: nothing is installed, and the caller can tell (exit code)
        bool failed = false;
        const QString bad = run("s-bad", {"--set", "LICENSE_KEY=WRONG-0000-0000-0000"}, &failed);
        QVERIFY2(bad.contains("license activation failed") && bad.contains("not valid"), qPrintable(bad));
        QVERIFY(failed);
        QVERIFY(!QFileInfo::exists(root + "/s-bad/inst"));

        // unreachable: refused by default ...
        QVERIFY(srv.fault("drop"));
        QVERIFY(run("s-down", {"--set", "LICENSE_KEY=" + kGoodKey}).contains("reach"));
        // ... or installed without activation where the script allows it
        const QString pkg2 = root + "/licensed-offline.upkg";
        QVERIFY2(buildScriptPackage(licensedScript(srv.url(), srv.publicKey, "/offline allow"), pkg2, &err), err.c_str());
        const QString sb = root + "/s-offline";
        SetupSession s(SetupOptions::parse(updraft::test::u8(QStringList{"--package", pkg2, "--sandbox", sb, "--dir", sb + "/inst", "/S", "--set", "LICENSE_KEY=" + kGoodKey, "--set", "EDITION=enterprise"})));
        QVERIFY(s.load(&err));
        const auto r = s.install(nullptr);
        QVERIFY2(r.ok, qPrintable(updraft::test::q(r.error)));
        QCOMPARE(QString::fromUtf8(updraft::test::readAll(sb + "/inst/edition.txt")), QStringLiteral(" offline"));   // no edition without the server
        QVERIFY(srv.fault("none"));
    }

    // ---------- uninstall frees the seat ----------
    void uninstallFreesTheSeat()
    {
        QVERIFY(srv.addKey({{"key", kGoodKey}, {"edition", "pro"}, {"seats", 1}}));
        const QString pkg = root + "/licensed-deact.upkg";
        std::string err;
        QVERIFY2(buildScriptPackage(licensedScript(srv.url(), srv.publicKey, "/deactivate auto"), pkg, &err), err.c_str());
        auto install = [&](const QString &sb) {
            SetupSession s(SetupOptions::parse(updraft::test::u8(QStringList{"--package", pkg, "--sandbox", sb, "--dir", sb + "/inst", "/S", "--set", "LICENSE_KEY=" + kGoodKey})));
            std::string e;
            if (!s.load(&e)) return updraft::test::q(e);
            const auto r = s.install(nullptr);
            return r.ok ? QString() : updraft::test::q(r.error);
        };
        auto uninstall = [&](const QString &sb, QStringList *warnings) {
            SetupSession s(SetupOptions::parse(updraft::test::u8(QStringList{"--sandbox", sb, "--uninstall", sb + "/inst", "/S"})));
            std::string e;
            if (!s.loadInstalled(updraft::test::u8(sb + "/inst"), &e)) return updraft::test::q(e);
            const auto r = s.uninstall(nullptr);
            *warnings = updraft::test::q(r.warnings);
            return r.ok ? QString() : updraft::test::q(r.error);
        };
        auto seats = [&] { return srv.admin("GET", "/admin/activations/" + kGoodKey).second.value("activations").toArray().size(); };

        const QString sb = root + "/deact";
        QCOMPARE(install(sb), QString());
        QCOMPARE(seats(), 1);
        // the record identifies the key by its hash only
        const QByteArray rec = updraft::test::readAll(sb + "/inst/.updraft/activation.json");
        QVERIFY2(rec.contains(QByteArray::fromStdString(ActivationClient::keyHash(kGoodKey.toStdString()))) && !rec.contains(kGoodKey.toUtf8()), rec.constData());
        QStringList warnings;
        QCOMPARE(uninstall(sb, &warnings), QString());
        QVERIFY2(!warnings.join('\n').contains("seat"), qPrintable(warnings.join('\n')));
        QCOMPARE(seats(), 0);

        // server down during uninstall: removed anyway, with a warning; the seat stays taken
        const QString sb2 = root + "/deact2";
        QCOMPARE(install(sb2), QString());
        QVERIFY(srv.fault("drop"));
        QCOMPARE(uninstall(sb2, &warnings), QString());
        QVERIFY2(warnings.join('\n').contains("could not free this computer's license seat"), qPrintable(warnings.join('\n')));
        QVERIFY(!QFileInfo::exists(sb2 + "/inst/.updraft"));   // uninstalled (the script's edited files stay)
        QVERIFY(srv.fault("none"));
        QCOMPARE(seats(), 1);
    }

    void setupExecutableExitsWithActivationCode()
    {
#ifndef UPDRAFT_SETUP_EXE
        QSKIP("updraft-setup is not built");
#else
        QVERIFY(srv.addKey({{"key", kGoodKey}, {"edition", "pro"}}));
        const QString pkg = root + "/licensed-exe.upkg";
        std::string err;
        QVERIFY2(buildScriptPackage(licensedScript(srv.url(), srv.publicKey), pkg, &err), err.c_str());
        QProcess p;
        p.start(UPDRAFT_SETUP_EXE, {"--package", pkg, "--sandbox", root + "/exe", "--dir", root + "/exe/inst", "/S", "--verbose", "--set", "LICENSE_KEY=WRONG-0000-0000-0000"});
        QVERIFY(p.waitForFinished(60000));
        QCOMPARE(p.exitCode(), 5);
        const QString out = QString::fromUtf8(p.readAllStandardError() + p.readAllStandardOutput());
        QVERIFY2(out.contains("not valid") && !out.contains("WRONG-0000-0000-0000"), qPrintable(out));
        p.start(UPDRAFT_SETUP_EXE, {"--package", pkg, "--sandbox", root + "/exe2", "--dir", root + "/exe2/inst", "/S", "--verbose", "--set", "LICENSE_KEY=" + kGoodKey});
        QVERIFY(p.waitForFinished(60000));
        const QString out2 = QString::fromUtf8(p.readAllStandardError() + p.readAllStandardOutput());
        QVERIFY2(p.exitCode() == 0, qPrintable(out2));
        QVERIFY2(!out2.contains(kGoodKey), qPrintable(out2));
#endif
    }

    // ---------- the wizard ----------
    void wizardChecksTheKeyOnItsPage()
    {
        QVERIFY(srv.addKey({{"key", kGoodKey}, {"edition", "pro"}}));
        const QString pkg = root + "/licensed-wiz.upkg";
        std::string err;
        QVERIFY2(buildScriptPackage(licensedScript(srv.url(), srv.publicKey), pkg, &err), err.c_str());
        SetupOptions o;
        o.package = updraft::test::u8(pkg);
        o.sandbox = updraft::test::u8(root + "/wiz");
        o.instDir = updraft::test::u8(root + "/wiz/inst");
        o.silent = true;   // message boxes would block
        SetupSession s(o);
        QVERIFY2(s.load(&err), err.c_str());
        SetupWizard w(s, SetupWizard::Install);
        w.show();
        w.next();
        QTRY_COMPARE(w.currentPage()->title(), QStringLiteral("License"));
        QWizardPage *page = w.currentPage();
        auto *key = page->findChild<QLineEdit *>("field:LICENSE_KEY");
        auto *status = page->findChild<QLabel *>("activation:status");
        auto *retry = page->findChild<QPushButton *>("activation:retry");
        QVERIFY(key && status && retry);

        // a key the server refuses: the page stays, with the server's reason
        key->setText("WRONG-0000-0000-0000");
        w.next();
        auto shows = [page](const QString &text) {
            const QList<QLabel *> labels = page->findChildren<QLabel *>();
            return std::any_of(labels.cbegin(), labels.cend(), [&](QLabel *l) { return l->isVisible() && l->text().contains(text); });
        };
        QTRY_VERIFY2(shows("not valid"), "the server's reason is shown");
        QCOMPARE(w.currentPage(), page);
        QVERIFY(!retry->isVisible());   // a different key is needed, not a retry
        updraft::test::snap(&w, "17-wizard-activation-refused");

        // the server is slow: a timeout, then Retry
        key->setText(kGoodKey);
        QVERIFY(srv.fault("delay", 4000, 1));
        w.next();
        QTRY_VERIFY_WITH_TIMEOUT(retry->isVisible(), 8000);
        QCOMPARE(w.currentPage(), page);
        retry->click();
        QTRY_VERIFY_WITH_TIMEOUT(w.finished(), 15000);   // approved: on through installing
        QVERIFY2(w.result().ok, qPrintable(updraft::test::q(w.result().error)));
        QCOMPARE(QString::fromUtf8(updraft::test::readAll(root + "/wiz/inst/edition.txt")), QStringLiteral("pro online"));
        const QString log = w.logLines().join('\n');
        QVERIFY2(log.contains("Activation: approved") && !log.contains(kGoodKey), qPrintable(log));
    }
};

QTEST_MAIN(TstActivation)
#include "tst_activation.moc"
