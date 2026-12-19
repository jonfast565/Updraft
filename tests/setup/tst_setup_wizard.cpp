#include "SetupFixture.h"
#include "CustomPageSupport.h"
#include <QCheckBox>
#include <QJsonObject>
#include <QJsonDocument>
#include <QJsonArray>
#include <QDirIterator>
#include <QLabel>
#include <QComboBox>
#include <QLineEdit>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QPainter>
#include <QPlainTextEdit>
#include <QRegularExpression>
#include <QWizardPage>
#include <algorithm>
#include <functional>
#include "../support/TestUtil.h"
#include "updraft/base/Text.h"
#include "updraft/setup_ui/SetupWizard.h"
#include "../support/Snap.h"
#include <QCoreApplication>

#include <QTemporaryDir>
#include <QTest>

using namespace updraft;
using namespace updraft::setup;
using namespace updraft::setup_ui;

// Drives the real QWizard (offscreen platform) through every page of the example installer.
class TstSetupWizard : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;
    QString root, upkg;

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        root = QFileInfo(m_dir.path()).canonicalFilePath();
        upkg = root + "/hello.upkg";
        QString why;
        QVERIFY2(buildHelloPackage(upkg, &why), qPrintable(why));
    }

    void installsThroughAllPages()
    {
        SetupOptions o;
        o.package = updraft::test::u8(upkg);
        o.sandbox = updraft::test::u8(root + "/sb1");
        o.silent = true;   // message boxes would otherwise block the test
        SetupSession s(o);
        std::string err;
        QVERIFY2(s.load(&err), err.c_str());
        SetupWizard w(s, SetupWizard::Install);
        w.show();
        QCOMPARE(w.currentPage()->title().contains("Welcome"), true);
        QVERIFY2(w.button(QWizard::CancelButton)->isVisible(), "an installer can always be cancelled (Qt hides Cancel on macOS by default)");
        QCOMPARE(w.buttonText(QWizard::CommitButton), QStringLiteral("Install"));
        updraft::test::snap(&w, "6-wizard-welcome");
        w.next();                                                   // directory
        w.setField("installDir", root + "/sb1/chosen");
        QTRY_COMPARE(w.currentPage()->title(), QStringLiteral("Installation folder"));
        updraft::test::snap(&w, "7-wizard-folder");
        w.next();                                                   // hello.uds declares no components page: straight to installing
        QTRY_VERIFY2(w.finished(), "installation did not finish");
        QVERIFY2(w.result().ok, qPrintable(updraft::test::q(w.result().error)));
        QTRY_COMPARE(w.currentPage()->title(), QStringLiteral("Finished"));
        updraft::test::snap(&w, "9-wizard-finished");
        QVERIFY(QFileInfo::exists(root + "/sb1/chosen/bin"));
        QVERIFY2(!QFileInfo::exists(root + "/sb1/chosen/data"), "the optional section must not be installed by default");
    }

    // ---------- custom pages ----------
    void installPageShowsProgressAndTime()
    {
        // one `File /r` step copying 48 MiB: the overall bar must move inside the step, the step bar shows the bytes
        const QString pl = root + "/bigpl";
        QByteArray chunk(1 << 20, Qt::Uninitialized);
        for (int i = 0; i < chunk.size(); ++i) chunk[i] = char((unsigned(i) * 7919u) ^ (unsigned(i) >> 9));   // does not compress away
        for (int f = 0; f < 6; ++f) QVERIFY(updraft::test::writeFile(pl + QString("/data/f%1.bin").arg(f), chunk.repeated(8)));
        const QString big = root + "/big.upkg";
        QString why;
        QVERIFY2(buildPackageFrom("Product \"big\"\nName \"Big App\"\nVersion \"1.0.0\"\nInstallDir \"$HOME/big\"\nPage instfiles\n"
                                  "Section \"s\"\nSetOutPath \"$INSTDIR\"\nFile /r \"data\"\nSectionEnd\n", pl, big, &why), qPrintable(why));
        SetupOptions o;
        o.package = updraft::test::u8(big);
        o.sandbox = updraft::test::u8(root + "/sbbig");
        o.silent = true;
        SetupSession s(o);
        QList<double> prep;
        s.setLoadProgress([&](double f, const std::string &) { prep << f; });
        std::string err;
        QVERIFY2(s.load(&err), err.c_str());
        QVERIFY2(prep.size() >= 3 && prep.last() == 1.0, "preparing a package reports its progress");
        for (int i = 1; i < prep.size(); ++i) QVERIFY(prep[i] >= prep[i - 1]);

        SetupWizard w(s, SetupWizard::Install);
        QList<int> overall;
        QList<qint64> stepBytes;
        bool snapped = false;
        auto *bar = w.page(w.installPageId())->findChild<QProgressBar *>("progress:overall");
        auto *stepBar = w.page(w.installPageId())->findChild<QProgressBar *>("progress:stepBar");
        auto *time = w.page(w.installPageId())->findChild<QLabel *>("progress:time");
        auto *step = w.page(w.installPageId())->findChild<QLabel *>("progress:step");
        QVERIFY(bar && stepBar && time && step);
        connect(&w, &SetupWizard::stepProgressChanged, this, [&](qint64 d, qint64 t, const QString &) {
            stepBytes << d;
            overall << bar->value();
            if (!snapped && bar->value() > 450) { snapped = true; updraft::test::snap(&w, "10-wizard-installing", false); }
            QCOMPARE(t, qint64(48) << 20);
        });
        w.show();
        QTRY_VERIFY2(w.finished(), "installation did not finish");
        QVERIFY2(w.result().ok, qPrintable(updraft::test::q(w.result().error)));
        QVERIFY2(stepBytes.size() >= 2, "a big step must report bytes as it goes");
        QCOMPARE(stepBytes.last(), qint64(48) << 20);
        for (int i = 1; i < overall.size(); ++i) QVERIFY(overall[i] >= overall[i - 1]);   // never backwards
        QVERIFY2(std::adjacent_find(overall.begin(), overall.end(), std::not_equal_to<int>()) != overall.end(), "the bar moves within the step");
        QVERIFY2(time->text().contains("elapsed"), qPrintable(time->text()));
        QVERIFY2(step->text().startsWith("Step "), qPrintable(step->text()));
        QCOMPARE(bar->value(), 1000);
    }

    void customPageCompileErrors()
    {
        const QByteArray head = "Product \"x\"\nName \"x\"\nVersion 1.0.0\nInstallDir \"$TEMP/x\"\nVar A\nVar B\n";
        const auto diag = [&](const QByteArray &body) { return compileDiagnostics(head + body + "\nSection \"S\"\nSectionEnd\n"); };
        QVERIFY(diag("Page custom \"p\" \"P\"\nField text A \"a\"\nPageEnd").isEmpty());
        QVERIFY(diag("Field text A \"a\"").contains("only allowed between"));
        QVERIFY(diag("Page custom \"p\"\nField text A \"a\"").contains("without PageEnd"));
        QVERIFY(diag("Page custom \"p\"\nPageEnd").contains("no Field"));
        QVERIFY(diag("Page custom \"p\"\nField text NOPE \"a\"\nPageEnd").contains("must be declared with Var"));
        QVERIFY(diag("Page custom \"p\"\nField text A \"a\"\nField text A \"b\"\nPageEnd").contains("bound by two fields"));
        QVERIFY(diag("Page custom \"p\"\nField combo A \"a\"\nPageEnd").contains("/options"));
        QVERIFY(diag("Page custom \"p\"\nField combo A \"a\" \"z\" /options \"x|y\"\nPageEnd").contains("not one of the options"));
        QVERIFY(diag("Page custom \"p\"\nField text A \"a\" /pattern \"[\"\nPageEnd").contains("regular expression"));
        QVERIFY(diag("Page custom \"p\"\nField slider A \"a\"\nPageEnd").contains("unknown field kind"));
        QVERIFY(diag("Page custom \"p\"\nField text A \"a\"\nPageEnd\nPage custom \"P\"\nField text B \"b\"\nPageEnd").contains("duplicate page id"));
        QVERIFY(diag("Page custom \"p\"\nPage welcome\nPageEnd").contains("missing PageEnd"));
    }

    void validateFunctionsAndPageAnswers()
    {
        // compile-time: the function must exist, be no callback, and only read
        const QByteArray head = "Product \"x\"\nName \"x\"\nVersion 1.0.0\nInstallDir \"$TEMP/x\"\nVar A\n";
        const auto diag = [&](const QByteArray &body) { return compileDiagnostics(head + body + "\nSection \"S\"\nSectionEnd\n"); };
        const QByteArray page = "Page custom \"p\" \"P\" /validate V\nField text A \"a\"\nPageEnd\n";
        QVERIFY(diag(page + "Function V\n  ${If} $A == \"x\"\n    Abort \"no x\"\n  ${EndIf}\nFunctionEnd").isEmpty());
        QVERIFY(diag(page).contains("undefined validate function"));
        QVERIFY(diag(page + "Function V\n  FileWrite \"$TEMP/f\" \"x\"\nFunctionEnd").contains("may only read"));
        QVERIFY(diag(page + "Function V\n  Call W\nFunctionEnd\nFunction W\n  Exec \"rm -rf /\"\nFunctionEnd").contains("uses Exec"));
        QVERIFY(diag(page + "Function V\n  MessageBox MB_OK \"hi\" /SD IDOK\nFunctionEnd").contains("uses MessageBox"));
        QVERIFY(diag("Page custom \"p\" /validate .onInit\nField text A \"a\"\nPageEnd\nFunction .onInit\nFunctionEnd").contains("callback"));
        QVERIFY(diag("Page custom \"p\" /bogus X\nField text A \"a\"\nPageEnd").contains("unknown or incomplete Page flag"));

        const QString pkg = root + "/vp.upkg";
        QString why;
        QVERIFY2(buildScriptPackage(validatePageScript(), pkg, &why), qPrintable(why));
        const auto run = [&](const QString &name, const QStringList &args) {
            SetupOptions o = SetupOptions::parse(updraft::test::u8(QStringList(QStringList{"--package", pkg, "--sandbox", root + "/" + name, "--dir", root + "/" + name + "/inst", "/S"} + args)));
            if (!o.error.empty()) return updraft::test::q("usage: " + o.error);
            SetupSession s(o);
            std::string err;
            if (!s.load(&err)) return updraft::test::q(err);
            const auto r = s.install(nullptr);
            return r.ok ? QStringLiteral("ok:") + QString::fromUtf8(updraft::test::readAll(root + "/" + name + "/inst/net.txt")) : updraft::test::q(r.error);
        };
        QCOMPARE(run("v1", {}), QStringLiteral("ok:localhost:8080"));
        QCOMPARE(run("v2", {"/PAGE.net.opts.PORT=80", "/PAGE.net.opts.host=web"}), QStringLiteral("page 'net.opts': ports below 1024 only for localhost"));
        QCOMPARE(run("v3", {"/PAGE.net.opts.PORT=70000"}), QStringLiteral("page 'net.opts': port 70000 is out of range"));
        QCOMPARE(run("v4", {"/page.NET.OPTS.port=443"}), QStringLiteral("ok:localhost:443"));          // case-insensitive id and name
        QCOMPARE(run("v5", {"/PAGE.net.opts.HOST=a=b"}), QStringLiteral("ok:a=b:8080"));               // value may contain '='
        // what the user types is data: '$' neither expands another variable nor breaks the install
        QCOMPARE(run("v5b", {"/PAGE.net.opts.HOST=$INSTDIR$(x)"}), QStringLiteral("ok:$INSTDIR$(x):8080"));
        // a trailing line break used to pass the author's "^[0-9]+$" (PCRE's $ matches before a final \n)
        QVERIFY(run("v5c", {"/PAGE.net.opts.PORT=80\n"}).contains("control character"));
        QVERIFY(run("v5d", {"--set", "HOST=a\nb"}).contains("control character"));
        QVERIFY(run("v6", {"/PAGE.nope.PORT=1"}).contains("no custom page 'nope'"));
        QVERIFY(run("v7", {"/PAGE.net.opts.WHO=1"}).contains("has no field WHO"));
        QVERIFY(run("v8", {"/PAGE.net.opts.PORT=1", "--set", "PORT=2"}).contains("given twice"));
        QCOMPARE(run("v9", {"/PAGE.net.opts.PORT=81", "--set", "PORT=81", "/PAGE.net.opts.HOST=localhost"}), QStringLiteral("ok:localhost:81"));
        QVERIFY(run("v10", {"/PAGE.PORT=1"}).startsWith("usage:"));
        QVERIFY(run("v11", {"/PAGE.net.opts.9X=1"}).startsWith("usage:"));
        QVERIFY(!QFileInfo::exists(root + "/v2/inst/net.txt"));   // a rejected page installs nothing

        // the wizard keeps the page open and shows the text
        SetupOptions o;
        o.package = updraft::test::u8(pkg);
        o.sandbox = updraft::test::u8(root + "/vw");
        o.instDir = updraft::test::u8(root + "/vw/inst");
        o.silent = true;
        SetupSession s(o);
        std::string loadErr;
        QVERIFY2(s.load(&loadErr), loadErr.c_str());
        SetupWizard w(s, SetupWizard::Install);
        w.show();
        auto *port = w.currentPage()->findChild<QLineEdit *>("field:PORT");
        auto *host = w.currentPage()->findChild<QLineEdit *>("field:HOST");
        QVERIFY(port && host);
        port->setText("22");
        host->setText("example.org");
        w.next();
        QCOMPARE(w.currentPage()->title(), QStringLiteral("Network"));
        bool shown = false;
        for (auto *l : w.currentPage()->findChildren<QLabel *>()) shown |= l->text().contains("only for localhost");
        QVERIFY(shown);
        host->setText("localhost");
        w.next();
        QTRY_VERIFY2(w.finished(), "installation did not finish");
        QVERIFY2(w.result().ok, qPrintable(updraft::test::q(w.result().error)));
        QCOMPARE(updraft::test::readAll(root + "/vw/inst/net.txt"), QByteArray("localhost:22"));
    }

    void customPageAnswersHeadless()
    {
        const QString pkgPath = root + "/cp.upkg";
        QString why;
        QVERIFY2(buildScriptPackage(customPageScript(), pkgPath, &why), qPrintable(why));
        auto run = [&](const QString &name, const QMap<QString, QString> &vars, uds::RunResult *out) {
            SetupOptions o;
            o.package = updraft::test::u8(pkgPath);
            o.sandbox = updraft::test::u8(root + "/" + name);
            o.instDir = updraft::test::u8(root + "/" + name + "/inst");
            o.silent = true;
            o.vars = updraft::test::u8(vars);
            SetupSession s(o);
            std::string err;
            if (!s.load(&err)) return updraft::test::q(err);
            *out = s.install(nullptr);
            return QString();
        };
        uds::RunResult r;
        QVERIFY(run("h1", {{"AGREE", "1"}, {"WHO", "bob"}, {"MODE", "safe"}}, &r).isEmpty());
        QVERIFY2(r.ok, qPrintable(updraft::test::q(r.error)));
        QFile f(root + "/h1/inst/answers.txt");
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(QString::fromUtf8(f.readAll()), QString("who=bob mode=safe agree=1 data=%1/h1/inst/data").arg(root));

        QVERIFY(run("h2", {{"WHO", "bob"}}, &r).isEmpty());            // I agree is /required and defaults to unticked
        QVERIFY(!r.ok);
        QVERIFY2(updraft::test::q(r.error).contains("I agree"), qPrintable(updraft::test::q(r.error)));
        QVERIFY(!QFileInfo::exists(root + "/h2/inst/answers.txt"));
        QVERIFY(run("h3", {{"AGREE", "yes"}, {"WHO", "Bob1"}}, &r).isEmpty());
        QVERIFY(!r.ok && updraft::test::q(r.error).contains("does not match"));
        QVERIFY(run("h4", {{"AGREE", "1"}, {"MODE", "turbo"}}, &r).isEmpty());
        QVERIFY(!r.ok && updraft::test::q(r.error).contains("not one of"));
    }

    void customPageInTheWizard()
    {
        const QString pkgPath = root + "/cp.upkg";
        QString why;
        QVERIFY2(buildScriptPackage(customPageScript(), pkgPath, &why), qPrintable(why));
        SetupOptions o;
        o.package = updraft::test::u8(pkgPath);
        o.sandbox = updraft::test::u8(root + "/w1");
        o.instDir = updraft::test::u8(root + "/w1/inst");
        o.silent = true;
        SetupSession s(o);
        std::string err;
        QVERIFY2(s.load(&err), err.c_str());
        SetupWizard w(s, SetupWizard::Install);
        w.show();
        w.next();                                                       // welcome -> custom page
        QTRY_COMPARE(w.currentPage()->title(), QStringLiteral("Options"));
        auto *who = w.currentPage()->findChild<QLineEdit *>("field:WHO");
        auto *mode = w.currentPage()->findChild<QComboBox *>("field:MODE");
        auto *agree = w.currentPage()->findChild<QCheckBox *>("field:AGREE");
        QVERIFY(who && mode && agree);
        QCOMPARE(who->text(), QStringLiteral("anon"));
        auto *data = w.currentPage()->findChild<QLineEdit *>("field:DATADIR");
        QVERIFY(data);
        QCOMPARE(data->text(), root + "/w1/inst/data");                 // "$INSTDIR/data" shown as the real folder
        w.next();                                                       // unticked required checkbox: Next is refused
        QCOMPARE(w.currentPage()->title(), QStringLiteral("Options"));
        agree->setChecked(true);
        who->setText("BAD NAME");
        w.next();
        QCOMPARE(w.currentPage()->title(), QStringLiteral("Options"));  // pattern refused
        updraft::test::snap(&w, "8-wizard-custom-page-validation");
        who->setText("alice");
        mode->setCurrentText("safe");
        w.next();
        QTRY_VERIFY2(w.finished(), "installation did not finish");
        QVERIFY2(w.result().ok, qPrintable(updraft::test::q(w.result().error)));
        QFile f(root + "/w1/inst/answers.txt");
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(QString::fromUtf8(f.readAll()), QString("who=alice mode=safe agree=1 data=%1/w1/inst/data").arg(root));
    }

    void typedFolderIsKeptAsTyped()
    {
        const QString pkgPath = root + "/cp2.upkg";
        QString why;
        QVERIFY2(buildScriptPackage(customPageScript(), pkgPath, &why), qPrintable(why));
        SetupOptions o;
        o.package = updraft::test::u8(pkgPath);
        o.sandbox = updraft::test::u8(root + "/w2");
        o.instDir = updraft::test::u8(root + "/w2/inst");
        o.silent = true;
        SetupSession s(o);
        std::string err;
        QVERIFY2(s.load(&err), err.c_str());
        SetupWizard w(s, SetupWizard::Install);
        w.show();
        w.next();
        QTRY_COMPARE(w.currentPage()->title(), QStringLiteral("Options"));
        auto *data = w.currentPage()->findChild<QLineEdit *>("field:DATADIR");
        w.currentPage()->findChild<QCheckBox *>("field:AGREE")->setChecked(true);
        data->selectAll();
        QTest::keyClicks(data, root + "/mine/$HOME");                   // typed by the user: literal, $ and all
        w.back();                                                       // leaving and coming back keeps what was typed
        w.next();
        QCOMPARE(data->text(), root + "/mine/$HOME");
        w.next();
        QTRY_VERIFY2(w.finished(), "installation did not finish");
        QVERIFY2(w.result().ok, qPrintable(updraft::test::q(w.result().error)));
        QFile f(root + "/w2/inst/answers.txt");
        QVERIFY(f.open(QIODevice::ReadOnly));
        QVERIFY2(QString::fromUtf8(f.readAll()).endsWith("data=" + root + "/mine/$HOME"), "the folder the user typed, not expanded");
    }

    // ---------- languages ----------
    void langStringsPickTheRunsLanguage()
    {
        QVERIFY(compileDiagnostics(langStringScript()).isEmpty());
        const QByteArray head = "Product \"x\"\nName \"x\"\nVersion 1.0.0\nInstallDir \"$TEMP/x\"\n";
        const auto d = [&](const QByteArray &body) { return compileDiagnostics(head + body + "\nSection \"S\"\nSectionEnd\n"); };
        QVERIFY(d("LangString A en \"a\"\nLangString A de \"b\"").contains("defined twice"));
        QVERIFY(d("LangString A english \"a\"").contains("language code"));
        QVERIFY(d("LangString A en \"a\" en \"b\"").contains("given twice"));
        QVERIFY(d("LangString A en \"$INSTDIR\"").contains("cannot reference variables"));
        QVERIFY(d("LangString A en").contains("expected"));
        QVERIFY(d("LangString INSTDIR en \"a\"").contains("built-in"));

        const QString pkgPath = root + "/ls.upkg";
        QString why;
        QVERIFY2(buildScriptPackage(langStringScript(), pkgPath, &why), qPrintable(why));
        const auto text = [&](const QString &lang, const QString &name) {
            SetupOptions o;
            o.package = updraft::test::u8(pkgPath);
            o.sandbox = updraft::test::u8(root + "/" + name);
            o.instDir = updraft::test::u8(root + "/" + name + "/inst");
            o.silent = true;
            o.language = updraft::test::u8(lang);
            SetupSession s(o);
            std::string err;
            if (!s.load(&err)) return updraft::test::q(err);
            const auto r = s.install(nullptr);
            return r.ok ? QString::fromUtf8(updraft::test::readAll(updraft::test::q(o.instDir) + "/g.txt")) : updraft::test::q(r.error);
        };
        QCOMPARE(text("de", "ls-de"), QStringLiteral("Hallo"));
        QCOMPARE(text("de_AT", "ls-deat"), QStringLiteral("Hallo"));          // regional variant falls back to the base language
        QCOMPARE(text("pt_BR", "ls-pt"), QString::fromUtf8("Olá"));
        QCOMPARE(text("fr", "ls-fr"), QStringLiteral("Bonjour $USER"));      // $$ is a literal dollar
        QCOMPARE(text("ja", "ls-ja"), QStringLiteral("Hello"));              // unknown language: English
        QCOMPARE(text("", "ls-sys").isEmpty(), false);                       // system locale: whatever it picks, never empty
    }

    void wizardUsesTheTranslation()
    {
        QString why;
        QVERIFY2(buildScriptPackage(langStringScript(), root + "/ls2.upkg", &why), qPrintable(why));
        const auto directoryTitle = [&](const QString &lang) {
            SetupOptions o;
            o.package = updraft::test::u8(root + "/ls2.upkg");
            o.sandbox = updraft::test::u8(root + "/wl-" + lang);
            o.silent = true;
            SetupSession s(o);
            std::string err;
            if (!s.load(&err)) return updraft::test::q(err);
            installTranslations(lang);
            SetupWizard w(s, SetupWizard::Install);
            w.show();
            return w.currentPage()->title() + "|" + w.buttonText(QWizard::NextButton) + "|" + w.buttonText(QWizard::CancelButton);
        };
        QCOMPARE(directoryTitle("de"), QStringLiteral("Installationsordner|Weiter >|Abbrechen"));
        QCOMPARE(directoryTitle("fr_FR"), QStringLiteral("Dossier d'installation|Suivant >|Annuler"));
        QCOMPARE(directoryTitle("es"), QStringLiteral("Carpeta de instalación|Siguiente >|Cancelar"));
        QCOMPARE(directoryTitle("ja"), QStringLiteral("Installation folder|Next >|Cancel"));   // no catalog: English
        QVERIFY(!installTranslations("ja"));
        QVERIFY(installTranslations("de"));
        installTranslations("en");
    }

    void langStringsInPagesAndAFinishPageThatAsksForARestart()
    {
        QDir().mkpath(root + "/lp-payload");
        QVERIFY(updraft::test::writeFile(root + "/lp-payload/app.txt", "brand new content"));
        QString why;
        QVERIFY2(buildScriptPackage(langPageScript(), root + "/lp.upkg", &why, root + "/lp-payload"), qPrintable(why));
        const auto wizardFor = [&](const QString &lang, const QString &name, bool locked, QString *finishText, QString *pageTitle, QString *label) {
            SetupOptions o;
            o.package = updraft::test::u8(root + "/lp.upkg");
            o.sandbox = updraft::test::u8(root + "/" + name);
            o.instDir = updraft::test::u8(root + "/" + name + "/inst");
            o.silent = true;
            o.language = updraft::test::u8(lang);
            if (locked) {
                QVERIFY(updraft::test::writeFile(updraft::test::q(o.instDir) + "/app.txt", "old"));
                o.busyPaths.push_back(o.instDir + "/app.txt");
            }
            SetupSession s(o);
            std::string err;
            QVERIFY2(s.load(&err), err.c_str());
            installTranslations(lang);
            SetupWizard w(s, SetupWizard::Install);
            w.show();
            *pageTitle = w.currentPage()->title();                      // the script starts with the custom page
            *label = w.currentPage()->findChild<QLabel *>()->text();
            w.next();                                                   // -> install -> finish
            QTRY_VERIFY2(w.finished(), "installation did not finish");
            QVERIFY2(w.result().ok, qPrintable(updraft::test::q(w.result().error)));
            QCOMPARE(w.result().rebootRequired, locked);
            QTRY_VERIFY(w.currentPage()->findChildren<QLabel *>().size() > 0);
            w.next();
            QStringList texts;
            for (auto *l : w.currentPage()->findChildren<QLabel *>()) texts << l->text();
            *finishText = texts.join('\n');
        };
        QString fin, title, label;
        wizardFor("de", "lp-de", true, &fin, &title, &label);
        QCOMPARE(title, QStringLiteral("Optionen"));
        QVERIFY2(fin.contains("Starten Sie den Computer neu"), qPrintable(fin));
        wizardFor("en", "lp-en", false, &fin, &title, &label);
        QCOMPARE(title, QStringLiteral("Options"));
        QVERIFY2(!fin.contains("Restart your computer"), qPrintable(fin));
        wizardFor("en", "lp-en2", true, &fin, &title, &label);
        QVERIFY2(fin.contains("Restart your computer"), qPrintable(fin));
        installTranslations("en");
    }

    void failedInstallIsReportedAndRolledBack()
    {
        // unwritable install directory below a file
        QVERIFY(updraft::test::writeFile(root + "/blocker", "x"));
        SetupOptions o;
        o.package = updraft::test::u8(upkg);
        o.sandbox = updraft::test::u8(root + "/sb2");
        o.silent = true;
        SetupSession s(o);
        std::string err;
        QVERIFY2(s.load(&err), err.c_str());
        s.setInstallDir(updraft::test::u8(root + "/blocker/inst"));
        SetupWizard w(s, SetupWizard::Install);
        w.show();
        w.next();   // welcome -> directory (the dir is preset on the session)
        w.next();   // directory -> installing
        QTRY_VERIFY(w.finished());
        QVERIFY(!w.result().ok);
        QVERIFY(!w.result().error.empty());
    }

    // The activity log: every step, DetailPrint lines and the outcome, in the wizard and in the --log file alike
    void activityLogShowsStepsAndOutcome()
    {
        // success: a line per step and the result, the same lines in the --log file
        SetupOptions o;
        o.package = updraft::test::u8(upkg);
        o.sandbox = updraft::test::u8(root + "/log1");
        o.instDir = updraft::test::u8(root + "/log1/inst");
        o.logFile = updraft::test::u8(root + "/log1.log");
        o.silent = true;
        SetupSession s(o);
        std::string err;
        QVERIFY2(s.load(&err), err.c_str());
        SetupWizard w(s, SetupWizard::Install);
        w.show();
        w.next();
        w.next();
        QTRY_VERIFY(w.finished());
        QVERIFY2(w.result().ok, qPrintable(updraft::test::q(w.result().error)));
        const QStringList lines = w.logLines();
        QVERIFY2(lines.size() >= 3, qPrintable(lines.join('\n')));
        static const QRegularExpression stamped("^\\d\\d:\\d\\d:\\d\\d \\[1/\\d+\\] ");
        QVERIFY2(stamped.match(lines.first()).hasMatch(), qPrintable(lines.first()));
        QVERIFY(lines.last().contains("Installation completed"));
        const QString file = QString::fromUtf8(updraft::test::readAll(updraft::test::q(o.logFile)));
        QVERIFY2(file.contains("[1/") && file.contains("Installation completed"), qPrintable(file));
        const QString saved = root + "/log1-saved.log";
        w.pickSavePath = [&] { return saved; };
        w.saveLogInteractive();
        QCOMPARE(QString::fromUtf8(updraft::test::readAll(saved)).trimmed(), lines.join('\n'));

        // failure: the error and the rollback are logged, and the Finish page shows the end of the log
        const QByteArray script = R"(Product "fails"
Name "Failing App"
Version 1.0.0
InstallDir "$PROGRAMFILES/fails"
Page welcome
Page instfiles
Page finish
Section "Main"
  CreateDirectory "$INSTDIR/data"
  FileWrite "$INSTDIR/a.txt" "a"
  DetailPrint "about to fail"
  Abort "the license server said no"
SectionEnd
)";
        const QString pkg = root + "/fails.upkg";
        QVERIFY2(buildScriptPackage(script, pkg, &err), err.c_str());
        SetupOptions fo;
        fo.package = updraft::test::u8(pkg);
        fo.sandbox = updraft::test::u8(root + "/log2");
        fo.instDir = updraft::test::u8(root + "/log2/inst");
        fo.logFile = updraft::test::u8(root + "/log2.log");
        fo.silent = true;
        SetupSession fs(fo);
        QVERIFY2(fs.load(&err), err.c_str());
        SetupWizard fw(fs, SetupWizard::Install);
        fw.show();
        fw.next();   // welcome -> installing
        QTRY_VERIFY(fw.finished());
        QVERIFY(!fw.result().ok);
        QTRY_COMPARE(fw.currentPage()->title(), QStringLiteral("Finished"));
        const QString all = fw.logLines().join('\n');
        QVERIFY2(all.contains("about to fail"), qPrintable(all));
        QVERIFY2(all.contains("Error: ") && all.contains("the license server said no"), qPrintable(all));
        QVERIFY2(all.contains("Rolled back: "), qPrintable(all));
        QVERIFY(!QFileInfo::exists(root + "/log2/inst/a.txt"));
        QPlainTextEdit *tail = nullptr;
        for (auto *e : fw.currentPage()->findChildren<QPlainTextEdit *>()) if (e->isVisible()) tail = e;
        QVERIFY2(tail, "the Finish page shows the log after a failure");
        QVERIFY(tail->toPlainText().contains("Rolled back"));
        QVERIFY(QString::fromUtf8(updraft::test::readAll(updraft::test::q(fo.logFile))).contains("Rolled back"));
        updraft::test::snap(&fw, "15-wizard-log-failure");
    }

    // examples/integrated-app: a "Desktop integration" page whose answers decide what is set up, on each OS
    void integrationPageDrivesTheInstall()
    {
        const QByteArray script = updraft::test::readAll(INTEGRATED_DIR "/integrated.uds");
        const QString payload = INTEGRATED_DIR "/payload";
        struct Os { QString target, menu, desk, assocProof, assocEntry; };
        const QList<Os> oses = {
            {"linux-x64", "/home/startmenu/Acme Notes.desktop", "/home/Desktop/Acme Notes.desktop", "/home/.config/mimeapps.list", "application/x-acme=acmenotes.acme.desktop;"},
            {"macos-arm64", "/home/startmenu/Acme Notes.app", "/home/Desktop/Acme Notes.app", "/sys/launchservices.json", "\".acme\": \"com.example.acmenotes\""},
            {"windows-x64", "/home/startmenu/Acme Notes/Acme Notes.lnk", "/home/Desktop/Acme Notes.lnk", "/sys/registry.json", "acmenotes.acme"},
        };
        for (const Os &os : oses) {
            const QString pkg = root + "/integrated-" + os.target + ".upkg";
            std::string err;
            QVERIFY2(buildScriptPackage(script, pkg, &err, payload, os.target), err.c_str());
            auto install = [&](const QString &name, const QStringList &args) {
                const QString sb = root + "/int-" + os.target + "-" + name;
                SetupOptions o = SetupOptions::parse(updraft::test::u8(QStringList(QStringList{"--package", pkg, "--sandbox", sb, "--dir", sb + "/inst", "--allow-foreign-target", "/S"} + args)));
                if (!o.error.empty()) return updraft::test::q("usage: " + o.error);
                SetupSession s(o);
                if (!s.load(&err)) return updraft::test::q(err);
                const auto r = s.install(nullptr);
                return r.ok ? sb : QStringLiteral("failed: ") + updraft::test::q(r.error);
            };
            // the page's defaults: menu entry, no desktop shortcut, default app for .acme, automatic updates
            const QString a = install("defaults", {});
            QVERIFY2(!a.startsWith("failed") && !a.startsWith("usage"), qPrintable(os.target + ": " + a));
            QVERIFY2(QFileInfo::exists(a + os.menu) || QFileInfo(a + os.menu).isSymLink(), qPrintable(os.target + " menu entry"));
            QVERIFY2(!QFileInfo::exists(a + os.desk) && !QFileInfo(a + os.desk).isSymLink(), qPrintable(os.target + " no desktop shortcut"));
            const QString proof = QString::fromUtf8(updraft::test::readAll(a + os.assocProof));
            QVERIFY2(proof.contains(os.assocEntry), qPrintable(os.target + ": " + proof.left(600)));
            QVERIFY2(!proof.contains("acmenote\"") && !proof.contains("acmenotes.acmenote"), qPrintable(os.target + ": .acmenote is off by default"));
            QVERIFY(QString::fromUtf8(updraft::test::readAll(a + "/inst/config.json")).contains("\"updates\": \"automatic\""));

            // answers given on the command line (the same values the page would set)
            const QString b = install("answers", {"--set", "MENU=0", "--set", "DESK=1", "--set", "UPDATES=off", "/PAGE.integrate.DEFAULT=0", "/PAGE.integrate.ALSONOTE=1"});
            QVERIFY2(!b.startsWith("failed") && !b.startsWith("usage"), qPrintable(os.target + ": " + b));
            QVERIFY(!QFileInfo::exists(b + os.menu) && !QFileInfo(b + os.menu).isSymLink());
            QVERIFY(QFileInfo::exists(b + os.desk) || QFileInfo(b + os.desk).isSymLink());
            const QString none = QString::fromUtf8(updraft::test::readAll(b + os.assocProof));
            QVERIFY2(!none.contains("acmenote"), qPrintable(os.target + ": ALSONOTE only applies while DEFAULT is ticked"));
            QVERIFY(QString::fromUtf8(updraft::test::readAll(b + "/inst/config.json")).contains("\"updates\": \"off\""));
        }

        // the page in the wizard: ALSONOTE shows only while DEFAULT is ticked, and the answers reach the install
        const QString pkg = root + "/integrated-host.upkg";
        std::string err;
        QVERIFY2(buildScriptPackage(script, pkg, &err, payload), err.c_str());
        SetupOptions o;
        o.package = updraft::test::u8(pkg);
        o.sandbox = updraft::test::u8(root + "/int-wizard");
        o.instDir = updraft::test::u8(root + "/int-wizard/inst");
        o.silent = true;
        SetupSession s(o);
        QVERIFY2(s.load(&err), err.c_str());
        SetupWizard w(s, SetupWizard::Install);
        w.show();
        w.next();   // directory
        w.next();   // Desktop integration
        QTRY_COMPARE(w.currentPage()->title(), QStringLiteral("Desktop integration"));
        auto *def = w.currentPage()->findChild<QCheckBox *>("field:DEFAULT");
        auto *also = w.currentPage()->findChild<QCheckBox *>("field:ALSONOTE");
        auto *updates = w.currentPage()->findChild<QComboBox *>("field:UPDATES");
        QVERIFY(def && also && updates);
        QVERIFY(def->isChecked() && also->isVisible());
        def->setChecked(false);
        QVERIFY2(!also->isVisible(), "a /if field hides with its checkbox");
        def->setChecked(true);
        QVERIFY(also->isVisible());
        also->setChecked(true);
        updates->setCurrentText("notify");
        updraft::test::snap(&w, "16-wizard-integration-page");
        w.next();   // install
        QTRY_VERIFY(w.finished());
        QVERIFY2(w.result().ok, qPrintable(updraft::test::q(w.result().error)));
        QVERIFY(QString::fromUtf8(updraft::test::readAll(root + "/int-wizard/inst/config.json")).contains("\"updates\": \"notify\""));
    }

    // Windows only lets the user choose the default app: the Finish page takes them to Settings > Default apps
    // ---------- Modify / Repair ----------
    static QByteArray maintenanceScript(const QString &extra = {})
    {
        return QStringLiteral(R"(Product "acme"
Name "Acme Studio"
Version 1.0.0
InstallDir "$TEMP/acme"
Var COLOR
Page welcome
Page custom "look" "Appearance"
  Field text COLOR "Colour" "blue"
PageEnd
Page components
Page instfiles
Section "Program" MAIN /required
  CreateDirectory "$INSTDIR/shared"
  FileWrite "$INSTDIR/app.txt" "app $COLOR"
  AddUninstallEntry "acme" "Acme Studio" "1.0.0" "Acme" "$INSTDIR/uninstall" /modify "$INSTDIR/setup --modify $INSTDIR"
SectionEnd
Section "Documentation" DOCS
  CreateDirectory "$INSTDIR/docs"
  FileWrite "$INSTDIR/docs/guide.txt" "guide"
  FileWrite "$INSTDIR/shared/docs.idx" "d"
  %1
SectionEnd
Section /o "Samples" SAMPLES
  CreateDirectory "$INSTDIR/samples"
  FileWrite "$INSTDIR/samples/one.txt" "1"
  FileWrite "$INSTDIR/shared/samples.idx" "s"
SectionEnd
Function un.SAMPLES
  FileWrite "$INSTDIR/samples-removed.txt" "bye"
FunctionEnd
)").arg(extra).toUtf8();
    }

    void modifyAddsAndRemovesSections()
    {
        const QString pkg = root + "/maint.upkg";
        std::string err;
        QVERIFY2(buildScriptPackage(maintenanceScript(), pkg, &err), err.c_str());
        const QString dir = root + "/maint/inst";
        {
            SetupOptions o;
            o.package = updraft::test::u8(pkg);
            o.sandbox = updraft::test::u8(root + "/maint");
            o.instDir = updraft::test::u8(dir);
            o.silent = true;
            o.vars["COLOR"] = "green";
            SetupSession s(o);
            QVERIFY2(s.load(&err), err.c_str());
            s.setSections({"DOCS"});
            updraft::uds::Host quiet;
            const auto r = s.install(&quiet);
            QVERIFY2(r.ok, qPrintable(updraft::test::q(r.error)));
        }
        // the record keeps the choices and (because of /modify) the package; the uninstall entry names the command
        const QJsonObject state = QJsonDocument::fromJson(updraft::test::readAll(dir + "/.updraft/state.json")).object();
        QCOMPARE(state.value("sections").toArray().toVariantList(), QVariantList({"MAIN", "DOCS"}));
        QCOMPARE(state.value("answers").toObject().value("COLOR").toString(), QString("green"));
        QVERIFY(QFileInfo(dir + "/.updraft/setup.upkg").isFile());
        QVERIFY(QFileInfo(dir + "/docs/guide.txt").isFile());
        QVERIFY(!QFileInfo::exists(dir + "/samples"));
#ifdef Q_OS_MACOS
        const bool mac = true;
#else
        const bool mac = false;
#endif
        const QString entry = root + "/maint/home/" + (mac ? "Library/Application Support/Updraft/installed/acme.json" : ".local/share/updraft/installed/acme.json");
        QVERIFY2(QJsonDocument::fromJson(updraft::test::readAll(entry)).object().value("modify").toString().endsWith("/maint/inst"), updraft::test::readAll(entry).constData());

#ifdef UPDRAFT_SETUP_EXE
        // swap DOCS for SAMPLES, silently, from the kept package
        QProcess p;
        p.start(UPDRAFT_SETUP_EXE, {"--modify", dir, "--sandbox", root + "/maint", "--sections", "SAMPLES", "/S", "--verbose"});
        QVERIFY(p.waitForFinished(60000));
        QString out = QString::fromUtf8(p.readAllStandardError() + p.readAllStandardOutput());
        QVERIFY2(p.exitCode() == 0, qPrintable(out));
        QVERIFY2(out.contains("Modify: adding SAMPLES; removing DOCS"), qPrintable(out));
        QVERIFY(!QFileInfo::exists(dir + "/docs"));
        QVERIFY(!QFileInfo::exists(dir + "/shared/docs.idx"));
        QVERIFY(QFileInfo(dir + "/samples/one.txt").isFile());
        QCOMPARE(updraft::test::readAll(dir + "/app.txt"), QByteArray("app green"));   // the main section did not run again

        // a failing modify puts everything back
        QVERIFY(buildScriptPackage(maintenanceScript("Rename \"$INSTDIR/missing\" \"$INSTDIR/x\""), root + "/maint-bad.upkg", &err));
        p.start(UPDRAFT_SETUP_EXE, {"--modify", dir, "--package", root + "/maint-bad.upkg", "--sandbox", root + "/maint", "--sections", "DOCS", "/S"});
        QVERIFY(p.waitForFinished(60000));
        out = QString::fromUtf8(p.readAllStandardError() + p.readAllStandardOutput());
        QVERIFY2(p.exitCode() == 1 && out.contains("rolled back"), qPrintable(out));   // SAMPLES was removed, then DOCS failed
        QVERIFY(QFileInfo(dir + "/samples/one.txt").isFile());
        QVERIFY(QFileInfo(dir + "/shared/samples.idx").isFile());
        QVERIFY(!QFileInfo::exists(dir + "/samples-removed.txt"));   // what un.SAMPLES wrote is undone too
        QVERIFY(!QFileInfo::exists(dir + "/docs"));
        QCOMPARE(QJsonDocument::fromJson(updraft::test::readAll(dir + "/.updraft/state.json")).object().value("sections").toArray().toVariantList(),
                 QVariantList({"MAIN", "SAMPLES"}));

        // repair: a deleted file comes back with the recorded answer; the user's own file stays
        QVERIFY(QFile::remove(dir + "/app.txt"));
        QVERIFY(updraft::test::writeFile(dir + "/notes-by-user.txt", "mine"));
        p.start(UPDRAFT_SETUP_EXE, {"--repair", dir, "--sandbox", root + "/maint", "/S"});
        QVERIFY(p.waitForFinished(60000));
        out = QString::fromUtf8(p.readAllStandardError() + p.readAllStandardOutput());
        QVERIFY2(p.exitCode() == 0, qPrintable(out));
        QCOMPARE(updraft::test::readAll(dir + "/app.txt"), QByteArray("app green"));
        QVERIFY(QFileInfo(dir + "/samples/one.txt").isFile());
        QVERIFY(QFileInfo(dir + "/notes-by-user.txt").isFile());

        // and uninstall still removes everything the package put there
        p.start(UPDRAFT_SETUP_EXE, {"--uninstall", dir, "--sandbox", root + "/maint", "/S"});
        QVERIFY(p.waitForFinished(60000));
        QCOMPARE(p.exitCode(), 0);
        QStringList left;
        QDirIterator it(dir, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden, QDirIterator::Subdirectories);
        while (it.hasNext()) left << QDir(dir).relativeFilePath(it.next());
        left.sort();
        QVERIFY2(left == QStringList({"notes-by-user.txt"}), qPrintable(left.join(", ")));
#endif
    }

    void modifyAndRepairWizards()
    {
        const QString pkg = root + "/mw.upkg";
        std::string err;
        QVERIFY2(buildScriptPackage(maintenanceScript(), pkg, &err), err.c_str());
        const QString dir = root + "/mw/inst";
        {
            SetupOptions o;
            o.package = updraft::test::u8(pkg);
            o.sandbox = updraft::test::u8(root + "/mw");
            o.instDir = updraft::test::u8(dir);
            o.silent = true;
            SetupSession s(o);
            QVERIFY2(s.load(&err), err.c_str());
            updraft::uds::Host quiet;
            QVERIFY(s.install(&quiet).ok);
        }
        {
            SetupOptions o;
            o.sandbox = updraft::test::u8(root + "/mw");
            o.silent = true;
            SetupSession s(o);
            QVERIFY2(s.loadForMaintenance(updraft::test::u8(dir), SetupSession::Maintenance::Modify, &err), err.c_str());
            SetupWizard w(s, SetupWizard::Modify);
            w.show();
            QTRY_VERIFY(w.currentPage());
            QVERIFY(w.currentPage()->title().startsWith("Change"));
            w.next();
            auto *docs = w.currentPage()->findChild<QCheckBox *>("section-DOCS");
            auto *samples = w.currentPage()->findChild<QCheckBox *>("section-SAMPLES");
            auto *main = w.currentPage()->findChild<QCheckBox *>("section-MAIN");
            QVERIFY(docs && samples && main);
            QVERIFY(main->isChecked() && !main->isEnabled());   // required
            QVERIFY(docs->isChecked());                         // installed
            QVERIFY(!samples->isChecked());                     // not installed
            docs->setChecked(false);
            samples->setChecked(true);
            QCOMPARE(w.buttonText(QWizard::CommitButton), QString("Change"));
            updraft::test::snap(&w, "19-wizard-modify");
            w.next();
            QTRY_VERIFY_WITH_TIMEOUT(w.finished(), 30000);
            QVERIFY2(w.result().ok, qPrintable(updraft::test::q(w.result().error)));
            QVERIFY(!QFileInfo::exists(dir + "/docs"));
            QVERIFY(QFileInfo(dir + "/samples/one.txt").isFile());
        }
        {
            QVERIFY(QFile::remove(dir + "/samples/one.txt"));
            SetupOptions o;
            o.sandbox = updraft::test::u8(root + "/mw");
            o.silent = true;
            SetupSession s(o);
            QVERIFY2(s.loadForMaintenance(updraft::test::u8(dir), SetupSession::Maintenance::Repair, &err), err.c_str());
            SetupWizard w(s, SetupWizard::Repair);
            w.show();
            QTRY_VERIFY(w.currentPage());
            QVERIFY(w.currentPage()->title().startsWith("Repair"));
            QCOMPARE(w.buttonText(QWizard::CommitButton), QString("Repair"));
            updraft::test::snap(&w, "20-wizard-repair");
            w.next();
            QTRY_VERIFY_WITH_TIMEOUT(w.finished(), 30000);
            QVERIFY2(w.result().ok, qPrintable(updraft::test::q(w.result().error)));
            QVERIFY(QFileInfo(dir + "/samples/one.txt").isFile());
        }
        // a record from an older setup (no state.json) is refused with a reason
        QVERIFY(QFile::remove(dir + "/.updraft/state.json"));
        SetupOptions o;
        o.sandbox = updraft::test::u8(root + "/mw");
        SetupSession s(o);
        QVERIFY(!s.loadForMaintenance(updraft::test::u8(dir), SetupSession::Maintenance::Repair, &err));
        QVERIFY2(updraft::base::Text::contains(err, "did not record its choices"), err.c_str());
    }

    // `Requires`: the Welcome page lists what this computer lacks and will not go on; a silent run exits with 6.
    void welcomePageShowsUnmetRequirements()
    {
        const QByteArray script = R"(Product "acme"
Name "Acme Studio"
Version 1.0.0
InstallDir "$TEMP\Acme"
Requires diskspace 20GB
Requires runtime dotnet-desktop "8.0"
Requires runtime vcredist-x64 "14.38" /installer "vc_redist.x64.exe" /args "/install /quiet /norestart"
Page welcome
Page instfiles
Section "Main"
  CreateDirectory "$INSTDIR\data"
SectionEnd
)";
        const QString payload = root + "/req-payload";
        QVERIFY(updraft::test::writeFile(payload + "/vc_redist.x64.exe", "MZ fake"));
        const QString pkg = root + "/req.upkg";
        std::string err;
        QVERIFY2(buildScriptPackage(script, pkg, &err, payload), err.c_str());
        const QByteArray machine = R"({"free_bytes": 4200000000, "commands": {"dotnet --list-runtimes": "Microsoft.WindowsDesktop.App 6.0.25 [C:\\x]"}})";
        QVERIFY(updraft::test::writeFile(root + "/req/sys/prereqs.json", machine));
        SetupOptions o;
        o.package = updraft::test::u8(pkg);
        o.sandbox = updraft::test::u8(root + "/req");
        o.instDir = updraft::test::u8(root + "/req/inst");
        o.silent = true;
        SetupSession s(o);
        QVERIFY2(s.load(&err), err.c_str());
        SetupWizard w(s, SetupWizard::Install);
        w.show();
        QTRY_VERIFY(w.currentPage());
        auto *label = w.currentPage()->findChild<QLabel *>("requirements");
        QVERIFY(label && label->isVisible());
        const QString text = label->text();
        QVERIFY2(text.contains("Not enough disk space") && text.contains("dotnet-desktop 8.0 is required but not installed")
                     && text.contains("Setup will also install: vcredist-x64 14.38"), qPrintable(text));
        QVERIFY(!w.button(QWizard::NextButton)->isEnabled());
        updraft::test::snap(&w, "18-wizard-prerequisites");

        // install() refuses the same way, before anything runs
        updraft::uds::Host quiet;
        const updraft::uds::RunResult r = s.install(&quiet);
        QVERIFY(!r.ok && s.requirementsFailed());
        QVERIFY(!QFileInfo::exists(root + "/req/inst/data"));
#ifdef UPDRAFT_SETUP_EXE
        QProcess p;
        p.start(UPDRAFT_SETUP_EXE, {"--package", pkg, "--sandbox", root + "/req", "--dir", root + "/req/inst", "/S"});
        QVERIFY(p.waitForFinished(60000));
        QCOMPARE(p.exitCode(), 6);
        // once the machine has what it needs, the installer for the missing runtime runs and the install goes on
        QVERIFY(updraft::test::writeFile(root + "/req/sys/prereqs.json",
                R"({"free_bytes": 40000000000, "commands": {"dotnet --list-runtimes": "Microsoft.WindowsDesktop.App 8.0.4 [C:\\x]"}})"));
        p.start(UPDRAFT_SETUP_EXE, {"--package", pkg, "--sandbox", root + "/req", "--dir", root + "/req/inst", "/S", "--verbose"});
        QVERIFY(p.waitForFinished(60000));
        const QString out = QString::fromUtf8(p.readAllStandardError() + p.readAllStandardOutput());
        QVERIFY2(p.exitCode() == 0 && out.contains("would run vc_redist.x64.exe"), qPrintable(out));
        QVERIFY(QFileInfo(root + "/req/inst/data").isDir());
#endif
    }

    void defaultAppFollowUpOnFinishPage()
    {
        const QByteArray script = R"(Product "acme"
Name "Acme Studio"
Version 1.0.0
InstallDir "$LOCALAPPDATA\Acme"
Page welcome
Page instfiles
Page finish
Section "Main"
  RegisterFileAssoc ".acme" "$INSTDIR\acme.exe" /desc "Acme document" /default
SectionEnd
)";
        const QString pkg = root + "/defapps.upkg";
        std::string err;
        QVERIFY2(buildScriptPackage(script, pkg, &err, {}, "windows-x64"), err.c_str());
        SetupOptions o;
        o.package = updraft::test::u8(pkg);
        o.sandbox = updraft::test::u8(root + "/defapps");
        o.instDir = updraft::test::u8(root + "/defapps/inst");
        o.allowForeignTarget = true;   // a Windows package; the sandbox stands in for its registry
        o.silent = true;
        SetupSession s(o);
        QVERIFY2(s.load(&err), err.c_str());
        SetupWizard w(s, SetupWizard::Install);
        QList<QUrl> opened;
        w.openUrl = [&](const QUrl &u) { opened << u; };
        w.show();
        w.next();
        QTRY_VERIFY(w.finished());
        QVERIFY2(w.result().ok, qPrintable(updraft::test::q(w.result().error)));
        QTRY_COMPARE(w.currentPage()->title(), QStringLiteral("Finished"));
        auto *button = w.currentPage()->findChild<QPushButton *>("defaultApps");
        QVERIFY(button && button->isVisible());
        button->click();
        QCOMPARE(opened, QList<QUrl>{QUrl("ms-settings:defaultapps?registeredAppUser=Acme%20Studio")});
        QVERIFY(w.logLines().join('\n').contains("Settings > Default apps"));   // and silent runs log it
        updraft::test::snap(&w, "14-wizard-default-app");
    }

    // WizardIcon / WizardImage / WizardColor: the publisher's art and colour replace the neutral defaults
    void publisherBranding()
    {
        const QString payload = root + "/brand-payload";
        QDir().mkpath(payload + "/art");
        QImage icon(128, 128, QImage::Format_ARGB32);
        icon.fill(Qt::transparent);
        {
            QPainter p(&icon);
            p.setRenderHint(QPainter::Antialiasing);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor("#f97316"));
            p.drawRoundedRect(QRectF(4, 4, 120, 120), 28, 28);
            p.setBrush(Qt::white);
            p.drawEllipse(QPointF(64, 64), 26, 26);
            p.setBrush(QColor("#f97316"));
            p.drawEllipse(QPointF(64, 64), 12, 12);
        }
        QVERIFY(icon.save(payload + "/art/icon.png"));
        QImage side(300, 600, QImage::Format_RGB32);
        {
            QPainter p(&side);
            QLinearGradient g(0, 0, 0, 600);
            g.setColorAt(0, QColor("#0e7490"));
            g.setColorAt(1, QColor("#164e63"));
            p.fillRect(side.rect(), g);
            p.setRenderHint(QPainter::Antialiasing);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(255, 255, 255, 40));
            p.drawEllipse(QPointF(250, 120), 140, 140);
            p.drawEllipse(QPointF(40, 470), 90, 90);
        }
        QVERIFY(side.save(payload + "/art/side.png"));
        const QByteArray script = R"(Product "brand"
Name "Orbit Studio"
Version 2.1.0
InstallDir "$PROGRAMFILES/orbit"
WizardIcon "art/icon.png"
WizardImage "art/side.png"
WizardColor "#0f766e"
Page welcome
Page directory
Page instfiles
Page finish
Section "Main"
  FileWrite "$INSTDIR/ok.txt" "ok"
SectionEnd
)";
        const QString pkgPath = root + "/brand.upkg";
        QString why;
        QVERIFY2(buildScriptPackage(script, pkgPath, &why, payload), qPrintable(why));
        SetupOptions o;
        o.package = updraft::test::u8(pkgPath);
        o.sandbox = updraft::test::u8(root + "/b1");
        o.instDir = updraft::test::u8(root + "/b1/inst");
        o.silent = true;
        SetupSession s(o);
        std::string err;
        QVERIFY2(s.load(&err), err.c_str());
        QCOMPARE(s.program().wizardColor, QStringLiteral("#0F766E"));
        SetupWizard w(s, SetupWizard::Install);
        w.show();
        // header logo: the publisher's icon (orange corner), not the neutral package tile
        const QImage logo = w.pixmap(QWizard::LogoPixmap).toImage();
        QVERIFY(!logo.isNull());
        QCOMPARE(QColor(logo.pixel(logo.width() / 2, logo.height() / 6)).name(), QStringLiteral("#f97316"));
        QCOMPARE(QColor(logo.pixel(logo.width() / 2, logo.height() / 2)).name(), QStringLiteral("#f97316"));   // the hub
        // side art: the publisher's image, cropped to fill the panel
        const QImage welcomeArt = w.currentPage()->pixmap(QWizard::WatermarkPixmap).toImage();
        QVERIFY(!welcomeArt.isNull());
        QCOMPARE(QColor(welcomeArt.pixel(4, 4)).name(), QStringLiteral("#0e7490"));
        // accent: buttons and bars use the publisher's colour
        QVERIFY2(w.styleSheet().contains("rgba(15,118,110"), "WizardColor drives the accent");
        updraft::test::snap(&w, "11-wizard-branded-welcome");
        w.next();
        QTRY_COMPARE(w.currentPage()->title(), QStringLiteral("Installation folder"));
        updraft::test::snap(&w, "12-wizard-branded-folder");
        w.next();
        QTRY_VERIFY_WITH_TIMEOUT(w.finished(), 10000);
        QTRY_COMPARE(w.currentPage()->title(), QStringLiteral("Finished"));
        QVERIFY(w.result().ok);
        // finish page: the same art with a success badge in the lower left
        const QImage done = w.currentPage()->pixmap(QWizard::WatermarkPixmap).toImage();
        const qreal dpr = done.devicePixelRatio();
        QCOMPARE(QColor(done.pixel(int(4 * dpr), int(4 * dpr))).name(), QStringLiteral("#0e7490"));
        const QColor badge(done.pixel(int(22 * dpr), int(426 * dpr)));
        QVERIFY2(badge.green() > badge.red() + 60, qPrintable(badge.name()));
        updraft::test::snap(&w, "13-wizard-branded-finished");

        // a script without branding keeps the neutral art: a package tile, not the publisher's icon
        SetupOptions o2;
        o2.package = updraft::test::u8(upkg);
        o2.sandbox = updraft::test::u8(root + "/b2");
        o2.instDir = updraft::test::u8(root + "/b2/inst");
        SetupSession plain(o2);
        QVERIFY2(plain.load(&err), err.c_str());
        SetupWizard pw(plain, SetupWizard::Install);
        const QImage neutral = pw.pixmap(QWizard::LogoPixmap).toImage();
        QVERIFY(!neutral.isNull());
        QVERIFY(QColor(neutral.pixel(neutral.width() / 2, neutral.height() / 6)).name() != QStringLiteral("#f97316"));
        QVERIFY(!pw.styleSheet().contains("rgba(15,118,110"));
    }
};

int main(int argc, char **argv)
{
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");   // screenshots: set it to cocoa
    QApplication app(argc, argv);
    TstSetupWizard t;
    return QTest::qExec(&t, argc, argv);
}
#include "tst_setup_wizard.moc"
