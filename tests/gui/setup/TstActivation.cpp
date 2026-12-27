// License activation end to end: the real updraft-activation-server (started per test case, driven through its
// admin API), the installer's client, silent installs, the updraft-setup executable and the wizard.
#include "../support/QtCustomPageSupport.h"
#include "../support/QtTestUtil.h"
#include "../support/SetupLook.h"
#include "Server.h"
#include "support/Test.h"
#include "support/TestUtil.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/setup/ActivationClient.h"
#include "updraft/setup/ActivationOutcome.h"
#include "updraft/setup/SetupSession.h"

#include <QDirIterator>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>

using namespace updraft;
using namespace updraft::setup;
using updraft::setup_ui::ScriptPage;
using updraft::test::SetupLook;
using updraft::base::Text;
using updraft::test::q;

namespace
{

const QString kGoodKey = QStringLiteral("ACME-PRO0-1234-5678-9ABC");

QByteArray licensedScript(const QString& url, const QString& extra = {})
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
Activation "%1" /page license /key LICENSE_KEY /out "EDITION" /timeout 2 %2
Section "Main"
  FileWrite "$INSTDIR/edition.txt" "$EDITION $ACTIVATION"
  DetailPrint "Registered to $LICENSE_KEY"
  WriteINIStr "$INSTDIR/license.ini" "license" "key" "$LICENSE_KEY"
SectionEnd
)")
        .arg(url, extra)
        .toUtf8();
}

}

class TstActivation : public QObject
{
    QTemporaryDir m_dir;
    QString root;
    Server srv;

    ActivationClient::Request request(const QString& key, const QString& product = "licensed",
                                      bool signedAnswers = true)
    {
        ActivationClient::Request r;
        r.url = srv.url().toStdString();
        r.product = product.toStdString();
        r.version = "1.0.0";
        r.key = key.toStdString();
        r.platform = "test";

        if (signedAnswers)
        {
            r.rootKey = srv.fleet.root.front().key();
        }

        r.outVars = { "EDITION" };
        r.timeoutSec = 2;
        return r;
    }

public:
    void initTestCase()
    {
        REQUIRE(m_dir.isValid());
        root = QFileInfo(m_dir.path()).canonicalFilePath();
        QString why;
        REQUIRE_MESSAGE(srv.start(root, &why), qPrintable(why));
    }

    void init() { REQUIRE(srv.admin("POST", "/admin/reset").first == 200); }

    void cleanupTestCase() { srv.stop(); }

    void directiveIsChecked()
    {
        const QString base =
            "Var K\nVar E\nPage custom \"lic\"\n  Field text K \"Key\"\n  Field check C \"c\"\nPageEnd\nVar C\n";
        auto diag = [&](const QString& line)
        {
            return compileDiagnostics((base + line + "\n").toUtf8());
        };

        UPDRAFT_COMPARE(diag("Activation \"https://licensing.example.com/v1/activate\" /page lic /key K /out E"),
                        QString());
        UPDRAFT_COMPARE(diag("Activation \"http://127.0.0.1:8080/x\" /page lic /key K"),
                        QString()); // tests and local servers
        REQUIRE(diag("Activation \"http://licensing.example.com/x\" /page lic /key K").contains("must be https"));
        REQUIRE(diag("Activation \"https://h/x\" /page nope /key K").contains("no custom page 'nope'"));
        REQUIRE(diag("Activation \"https://h/x\" /page lic /key X").contains("has no field X"));
        REQUIRE(diag("Activation \"https://h/x\" /page lic /key C").contains("must be a text field"));
        REQUIRE(diag("Activation \"https://h/x\" /page lic /key K /out UNDECLARED").contains("must be declared"));
        REQUIRE(diag("Activation \"https://h/x\" /page lic /key K /pubkey \"x\"")
                    .contains("unknown Activation flag")); // the installer knows its fleet, no script does
        REQUIRE(diag("Activation \"https://h/x\" /page lic /key K /timeout 0").contains("/timeout"));
        REQUIRE(diag("Activation \"https://h/x\" /page lic /key K /offline maybe").contains("/offline"));
        REQUIRE(diag("Activation \"https://$HOME/x\" /page lic /key K").contains("literal"));
        UPDRAFT_COMPARE(diag("Activation \"https://h/v1/activate\" /page lic /key K /deactivate auto"), QString());
        REQUIRE(diag("Activation \"https://h/v1/check\" /page lic /key K /deactivate auto")
                    .contains("ending in /activate"));
        REQUIRE(diag("Activation \"https://h/v1/activate\" /page lic /key K /deactivate \"http://h/x\"")
                    .contains("/deactivate must be"));
        UPDRAFT_COMPARE(
            diag("Activation \"https://h/v1/activate\" /page lic /key K /deactivate \"https://other/free\""),
            QString());
    }

    // the server: keys, seats, revocation, expiry, admin access

    void serverManagesKeysAndSeats()
    {
        UPDRAFT_COMPARE(srv.admin("GET", "/admin/keys", {}, "wrong-token").first, 401);
        UPDRAFT_COMPARE(srv.admin("GET", "/admin/keys", {}, QString()).first, 401);
        REQUIRE(srv.addKey({ { "key", kGoodKey }, { "edition", "pro" }, { "seats", 2 } }));

        // each product id gives a different machine id: three "computers" for a two-seat key
        ActivationOutcome a = ActivationClient::run(request(kGoodKey, "licensed"));
        UPDRAFT_COMPARE(a.status, ActivationOutcome::Approved);
        UPDRAFT_COMPARE(a.values["EDITION"], std::string("pro"));
        UPDRAFT_COMPARE(ActivationClient::run(request(kGoodKey, "licensed")).status,
                        ActivationOutcome::Approved); // same computer again: no new seat
        UPDRAFT_COMPARE(ActivationClient::run(request(kGoodKey, "licensed-2")).status, ActivationOutcome::Approved);
        const ActivationOutcome third = ActivationClient::run(request(kGoodKey, "licensed-3"));
        UPDRAFT_COMPARE(third.status, ActivationOutcome::Refused);
        REQUIRE_MESSAGE(Text::contains(third.message, "All 2 activations"), third.message.c_str());

        const auto acts = srv.admin("GET", "/admin/activations/" + kGoodKey);
        UPDRAFT_COMPARE(acts.second.value("activations").toArray().size(), 2);
        UPDRAFT_COMPARE(acts.second.value("activations").toArray().at(0).toObject().value("machine").toString(),
                        q(ActivationClient::machineIdFor("licensed")));
        // freeing a seat lets the third computer in
        UPDRAFT_COMPARE(srv.admin("DELETE", "/admin/activations/" + kGoodKey + "/" +
                                                q(ActivationClient::machineIdFor("licensed-2")))
                            .first,
                        200);
        UPDRAFT_COMPARE(ActivationClient::run(request(kGoodKey, "licensed-3")).status, ActivationOutcome::Approved);

        // revoked, expired, unknown, bound to another product
        UPDRAFT_COMPARE(srv.admin("POST", "/admin/keys/" + kGoodKey + "/revoke").first, 200);
        const ActivationOutcome revoked = ActivationClient::run(request(kGoodKey));
        UPDRAFT_COMPARE(revoked.status, ActivationOutcome::Refused);
        REQUIRE(Text::contains(revoked.message, "revoked"));
        REQUIRE(srv.addKey({ { "key", "OLD0-0000-0000-0000" }, { "expires", "2020-01-31" } }));
        REQUIRE(Text::contains(ActivationClient::run(request("OLD0-0000-0000-0000")).message, "expired on 2020-01-31"));
        UPDRAFT_COMPARE(ActivationClient::run(request("NOPE-0000-0000-0000")).status, ActivationOutcome::Refused);
        REQUIRE(srv.addKey({ { "key", "ONLY-OTHER-PRODUCT0" }, { "product", "other" } }));
        UPDRAFT_COMPARE(ActivationClient::run(request("ONLY-OTHER-PRODUCT0")).status, ActivationOutcome::Refused);

        // keys survive a restart of the server (--data)
        UPDRAFT_COMPARE(srv.admin("DELETE", "/admin/keys/OLD0-0000-0000-0000").first, 200);
        REQUIRE(QString::fromUtf8(updraft::test::readAll(root + "/licenses.json")).contains(kGoodKey));
        REQUIRE(!QString::fromUtf8(updraft::test::readAll(root + "/licenses.json")).contains("OLD0-0000"));
    }

    void clientHandlesFaults()
    {
        REQUIRE(srv.addKey({ { "key", kGoodKey }, { "edition", "pro" }, { "seats", 5 } }));

        struct Case
        {
            QString mode;
            int ms;
            ActivationOutcome::Status expect;
            QString text;
        };

        const QList<Case> cases =
        {
            {
                "reject",
                0,
                ActivationOutcome::Refused,
                "not valid"
            },
            {
                "http500",
                0,
                ActivationOutcome::Unreachable,
                "HTTP 500"
            },
            {
                "drop",
                0,
                ActivationOutcome::Unreachable,
                "reach"
            },
            {
                "delay",
                4000,
                ActivationOutcome::Unreachable,
                "in time"
            },   // the client gives up after /timeout 2
            {
                "garbage",
                0,
                ActivationOutcome::Untrusted,
                "not approved"
            }, // checked before it is even parsed
            {
                "badsig",
                0,
                ActivationOutcome::Untrusted,
                "not approved"
            },
        };

        for (const Case& c : cases)
        {
            REQUIRE(srv.fault(c.mode, c.ms, 1));
            const ActivationOutcome o = ActivationClient::run(request(kGoodKey));
            REQUIRE_MESSAGE(o.status == c.expect, qPrintable(c.mode + ": " + q(o.message)));
            REQUIRE_MESSAGE(Text::contains(o.message, c.text.toStdString()), qPrintable(c.mode + ": " + q(o.message)));
            REQUIRE_MESSAGE(o.values.empty(), qPrintable(c.mode));
        }

        // after the faults: fine again, signed and checked
        UPDRAFT_COMPARE(ActivationClient::run(request(kGoodKey)).status, ActivationOutcome::Approved);
        // without a root certificate a broken answer is still refused
        REQUIRE(srv.fault("garbage", 0, 1));
        REQUIRE(
            Text::contains(ActivationClient::run(request(kGoodKey, "licensed", false)).message, "could not be read"));
        // and an installer without one accepts the unsigned "badsig" answer (nothing to check it against)
        REQUIRE(srv.fault("badsig", 0, 1));
        UPDRAFT_COMPARE(ActivationClient::run(request(kGoodKey, "licensed", false)).status,
                        ActivationOutcome::Approved);
        // signed by someone else: refused
        ActivationClient::Request wrongKey = request(kGoodKey);
        wrongKey.rootKey = updraft::base::Crypto::generateKeyPair().publicKey;
        UPDRAFT_COMPARE(ActivationClient::run(wrongKey).status, ActivationOutcome::Untrusted);
        // only https, except on this computer
        ActivationClient::Request plain = request(kGoodKey);
        plain.url = "http://licensing.example.com/v1/activate";
        REQUIRE(Text::contains(ActivationClient::run(plain).message, "https"));
    }

    void silentInstallActivatesFirst()
    {
        REQUIRE(srv.addKey({ { "key", kGoodKey }, { "edition", "pro" }, { "seats", 5 } }));
        const QString pkg = root + "/licensed.upkg";
        std::string err;
        REQUIRE_MESSAGE(srv.package(licensedScript(srv.url()), pkg, &err), err.c_str());
        auto run = [&](const QString& name, const QStringList& args, bool* activationFailed = nullptr)
        {
            const QString sb = root + "/" + name;
            SetupOptions o = SetupOptions::parse(
                updraft::test::u8(QStringList(QStringList
                {
                    "--package", pkg, "--root", srv.root, "--sandbox", sb, "--dir", sb + "/inst", "--log", sb + ".log",
                    "/S"
                } +
                                              args)));
            SetupSession s(o);

            std::string e;
            if (!s.load(&e))
            {
                return updraft::test::q("load: " + e);
            }

            const auto r = s.install(nullptr);

            if (activationFailed)
            {
                *activationFailed = s.activationFailed();
            }

            return r.ok ? QStringLiteral("ok:") + QString::fromUtf8(updraft::test::readAll(sb + "/inst/edition.txt"))
                        : updraft::test::q(r.error);
        };

        // approved: the server's edition reaches the script; --set cannot pose as the server
        UPDRAFT_COMPARE(run("s-ok", { "--set", "LICENSE_KEY=" + kGoodKey, "--set", "EDITION=enterprise" }),
                        QStringLiteral("ok:pro online"));
        // the key never reaches the log, even where the script prints it
        const QString log = QString::fromUtf8(updraft::test::readAll(root + "/s-ok.log"));
        REQUIRE_MESSAGE(!log.contains(kGoodKey), qPrintable(log));
        REQUIRE_MESSAGE((log.contains("Registered to ACME…9ABC") && log.contains("Activation: approved")),
                        qPrintable(log));
        REQUIRE_MESSAGE(log.contains("license.ini"), qPrintable(log)); // the step line of an op that carries the key

        // nowhere on disk except where the script put it on purpose (the install record, journals, logs)
        QDirIterator it(root + "/s-ok", QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot,
                        QDirIterator::Subdirectories);
        while (it.hasNext())
        {
            const QString f = it.next();

            if (f.endsWith("/license.ini"))
            {
                continue;
            }

            REQUIRE_MESSAGE(!updraft::test::readAll(f).contains(kGoodKey.toUtf8()), qPrintable(f));
        }

        REQUIRE(updraft::test::readAll(root + "/s-ok/inst/license.ini").contains(kGoodKey.toUtf8()));

        // refused: nothing is installed, and the caller can tell (exit code)
        bool failed = false;
        const QString bad = run("s-bad", { "--set", "LICENSE_KEY=WRONG-0000-0000-0000" }, &failed);
        REQUIRE_MESSAGE((bad.contains("license activation failed") && bad.contains("not valid")), qPrintable(bad));
        REQUIRE(failed);
        REQUIRE(!QFileInfo::exists(root + "/s-bad/inst"));

        // unreachable: refused by default ...
        REQUIRE(srv.fault("drop"));
        REQUIRE(run("s-down", { "--set", "LICENSE_KEY=" + kGoodKey }).contains("reach"));
        // ... or installed without activation where the script allows it
        const QString pkg2 = root + "/licensed-offline.upkg";
        REQUIRE_MESSAGE(srv.package(licensedScript(srv.url(), "/offline allow"), pkg2, &err), err.c_str());
        const QString sb = root + "/s-offline";
        SetupSession s(SetupOptions::parse(updraft::test::u8(
            QStringList
            {
                "--package", pkg2, "--root", srv.root, "--sandbox", sb, "--dir", sb + "/inst", "/S", "--set",
                "LICENSE_KEY=" + kGoodKey, "--set", "EDITION=enterprise"
            })));
        REQUIRE(s.load(&err));
        const auto r = s.install(nullptr);
        REQUIRE_MESSAGE(r.ok, qPrintable(updraft::test::q(r.error)));
        UPDRAFT_COMPARE(QString::fromUtf8(updraft::test::readAll(sb + "/inst/edition.txt")),
                        QStringLiteral(" offline")); // no edition without the server
        REQUIRE(srv.fault("none"));
    }

    void uninstallFreesTheSeat()
    {
        REQUIRE(srv.addKey({ { "key", kGoodKey }, { "edition", "pro" }, { "seats", 1 } }));
        const QString pkg = root + "/licensed-deact.upkg";
        std::string err;
        REQUIRE_MESSAGE(srv.package(licensedScript(srv.url(), "/deactivate auto"), pkg, &err), err.c_str());
        auto install = [&](const QString& sb)
        {
            SetupSession s(SetupOptions::parse(
                updraft::test::u8(QStringList
                {
                    "--package", pkg, "--root", srv.root, "--sandbox", sb, "--dir", sb + "/inst", "/S", "--set",
                    "LICENSE_KEY=" + kGoodKey
                })));

            std::string e;
            if (!s.load(&e))
            {
                return updraft::test::q(e);
            }

            const auto r = s.install(nullptr);
            return r.ok ? QString() : updraft::test::q(r.error);
        };

        auto uninstall = [&](const QString& sb, QStringList* warnings)
        {
            SetupSession s(SetupOptions::parse(
                updraft::test::u8(QStringList{ "--sandbox", sb, "--uninstall", sb + "/inst", "/S" })));

            std::string e;
            if (!s.loadInstalled(updraft::test::u8(sb + "/inst"), &e))
            {
                return updraft::test::q(e);
            }

            const auto r = s.uninstall(nullptr);
            *warnings = updraft::test::q(r.warnings);
            return r.ok ? QString() : updraft::test::q(r.error);
        };

        auto seats = [&]
        {
            return srv.admin("GET", "/admin/activations/" + kGoodKey).second.value("activations").toArray().size();
        };

        const QString sb = root + "/deact";
        UPDRAFT_COMPARE(install(sb), QString());
        UPDRAFT_COMPARE(seats(), 1);
        // the record identifies the key by its hash only
        const QByteArray rec = updraft::test::readAll(sb + "/inst/.updraft/activation.json");
        REQUIRE_MESSAGE((rec.contains(QByteArray::fromStdString(ActivationClient::keyHash(kGoodKey.toStdString()))) &&
                         !rec.contains(kGoodKey.toUtf8())),
                        rec.constData());
        QStringList warnings;
        UPDRAFT_COMPARE(uninstall(sb, &warnings), QString());
        REQUIRE_MESSAGE(!warnings.join('\n').contains("seat"), qPrintable(warnings.join('\n')));
        UPDRAFT_COMPARE(seats(), 0);

        // server down during uninstall: removed anyway, with a warning; the seat stays taken
        const QString sb2 = root + "/deact2";
        UPDRAFT_COMPARE(install(sb2), QString());
        REQUIRE(srv.fault("drop"));
        UPDRAFT_COMPARE(uninstall(sb2, &warnings), QString());
        REQUIRE_MESSAGE(warnings.join('\n').contains("could not free this computer's license seat"),
                        qPrintable(warnings.join('\n')));
        REQUIRE(!QFileInfo::exists(sb2 + "/inst/.updraft")); // uninstalled (the script's edited files stay)
        REQUIRE(srv.fault("none"));
        UPDRAFT_COMPARE(seats(), 1);
    }

    void setupExecutableExitsWithActivationCode()
    {
#ifndef UPDRAFT_SETUP_EXE
        UPDRAFT_SKIP("updraft-setup is not built");
#else
        REQUIRE(srv.addKey({ { "key", kGoodKey }, { "edition", "pro" } }));
        const QString pkg = root + "/licensed-exe.upkg";
        std::string err;
        REQUIRE_MESSAGE(srv.package(licensedScript(srv.url()), pkg, &err), err.c_str());
        QProcess p;
        p.start(UPDRAFT_SETUP_EXE,
                {
                    "--package", pkg, "--root", srv.root, "--sandbox", root + "/exe", "--dir", root + "/exe/inst", "/S",
                    "--verbose", "--set", "LICENSE_KEY=WRONG-0000-0000-0000"
                });
        REQUIRE(p.waitForFinished(60000));
        UPDRAFT_COMPARE(p.exitCode(), 5);
        const QString out = QString::fromUtf8(p.readAllStandardError() + p.readAllStandardOutput());
        REQUIRE_MESSAGE((out.contains("not valid") && !out.contains("WRONG-0000-0000-0000")), qPrintable(out));
        p.start(UPDRAFT_SETUP_EXE,
        {
            "--package", pkg, "--root", srv.root, "--sandbox", root + "/exe2", "--dir", root + "/exe2/inst", "/S",
            "--verbose", "--set", "LICENSE_KEY=" + kGoodKey
        });
        REQUIRE(p.waitForFinished(60000));
        const QString out2 = QString::fromUtf8(p.readAllStandardError() + p.readAllStandardOutput());
        REQUIRE_MESSAGE(p.exitCode() == 0, qPrintable(out2));
        REQUIRE_MESSAGE(!out2.contains(kGoodKey), qPrintable(out2));
#endif
    }

    void wizardChecksTheKeyOnItsPage()
    {
        REQUIRE(srv.addKey({ { "key", kGoodKey }, { "edition", "pro" } }));
        const QString pkg = root + "/licensed-wiz.upkg";
        std::string err;
        REQUIRE_MESSAGE(srv.package(licensedScript(srv.url()), pkg, &err), err.c_str());
        SetupOptions o;
        o.package = updraft::test::u8(pkg);
        o.root = updraft::test::u8(srv.root);
        o.sandbox = updraft::test::u8(root + "/wiz");
        o.instDir = updraft::test::u8(root + "/wiz/inst");
        o.silent = true; // message boxes would block
        SetupSession s(o);
        REQUIRE_MESSAGE(s.load(&err), err.c_str());
        SetupLook w(s);
        w.next();
        UPDRAFT_COMPARE(w.title(), QStringLiteral("License"));
        auto* page = w->current<ScriptPage>();
        REQUIRE(page);

        // a key the server refuses: the page stays, with the server's reason
        w.type("field:LICENSE_KEY", "WRONG-0000-0000-0000");
        w.next();
        UPDRAFT_TRY_MESSAGE(w.text("pageProblem").contains("not valid"), "the server's reason is shown", 5000);
        UPDRAFT_COMPARE(w->page(), page);
        REQUIRE(!w.shows("activation:retry")); // a different key is needed, not a retry
        w.snap("16-key-refused");

        // the server is slow: a timeout, then Retry
        w.type("field:LICENSE_KEY", kGoodKey);
        REQUIRE(!w.shows("pageProblem")); // that was about the other key
        REQUIRE(srv.fault("delay", 4000, 1));
        w.next();
        REQUIRE(page->busy());
        REQUIRE((!w.enabled("next") && !w.enabled("back") && !w.enabled("field:LICENSE_KEY") && w.enabled("cancel")));
        UPDRAFT_COMPARE(w.why(), QStringLiteral("Checking your license…"));
        page->field("LICENSE_KEY")->setText("OTHER-0000-0000-0000"); // what is approved is the key that was sent
        UPDRAFT_COMPARE(page->field("LICENSE_KEY")->text(), kGoodKey);
        w.snap("17-key-checking");
        UPDRAFT_TRY(w.shows("activation:retry"), 8000);
        UPDRAFT_COMPARE(w->page(), page);
        w.snap("18-key-unreachable");
        REQUIRE(w.click("activation:retry"));
        w.finish(); // approved: on through installing
        REQUIRE_MESSAGE(w->result().ok, qPrintable(w.error()));
        UPDRAFT_COMPARE(QString::fromUtf8(updraft::test::readAll(root + "/wiz/inst/edition.txt")),
                        QStringLiteral("pro online"));
        const QString log = w->log()->lines().join('\n');
        REQUIRE_MESSAGE((log.contains("Activation: approved") && !log.contains(kGoodKey)), qPrintable(log));
    }
};

UPDRAFT_CASE(TstActivation, directiveIsChecked)
UPDRAFT_CASE(TstActivation, serverManagesKeysAndSeats)
UPDRAFT_CASE(TstActivation, clientHandlesFaults)
UPDRAFT_CASE(TstActivation, silentInstallActivatesFirst)
UPDRAFT_CASE(TstActivation, uninstallFreesTheSeat)
UPDRAFT_CASE(TstActivation, setupExecutableExitsWithActivationCode)
UPDRAFT_CASE(TstActivation, wizardChecksTheKeyOnItsPage)
