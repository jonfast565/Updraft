#include "../support/QtSetupFixture.h"
#include "../support/QtCustomPageSupport.h"
#include <QJsonObject>
#include <QJsonDocument>
#include <QJsonArray>
#include <QDirIterator>
#include <QProcess>
#include <QPainter>
#include <QRegularExpression>
#include <algorithm>
#include <functional>
#include "../../support/TestUtil.h"
#include "QtTestUtil.h"
#include "updraft/base/Text.h"
#include "updraft/setup_ui/SetupWindow.h"
#include "updraft/uds/Files.h"
#include "updraft/setup_ui/Translations.h"
#include "../support/SetupLook.h"
#include <QCoreApplication>

#include <QTemporaryDir>
#include "QtPump.h"
#include <QTest>

using namespace updraft;
using namespace updraft::setup;
using namespace updraft::setup_ui;
using updraft::test::QuickLook;
using updraft::test::SetupLook;

// Drives the real setup window (offscreen platform) through every page of the example installer.
class TstSetupWizard : public QObject
{
    QTemporaryDir m_dir;
    QString root, upkg;

public:
    void initTestCase()
    {
        REQUIRE(m_dir.isValid());
        root = QFileInfo(m_dir.path()).canonicalFilePath();
        upkg = root + "/hello.upkg";
        QString why;
        REQUIRE_MESSAGE(buildHelloPackage(upkg, &why), qPrintable(why));
    }

    void installsThroughAllPages()
    {
        SetupOptions o;
        o.package = updraft::test::u8(upkg);
        o.sandbox = updraft::test::u8(root + "/sb1");
        o.silent = true; // message boxes would otherwise block the test
        SetupSession s(o);
        std::string err;
        REQUIRE_MESSAGE(s.load(&err), err.c_str());
        SetupLook w(s);
        UPDRAFT_COMPARE(w.title().startsWith("Install "), true);
        REQUIRE_MESSAGE(w.enabled("cancel"), "an installer can always be cancelled");
        REQUIRE(!w.shows("back"));
        UPDRAFT_COMPARE(w.text("next"), QStringLiteral("Next >"));
        UPDRAFT_COMPARE(QuickLook::unnamed(w.window()), QString());
        w.snap("01-welcome");
        w.next(); // directory
        UPDRAFT_COMPARE(w.title(), QStringLiteral("Installation folder"));
        w.type("installDir", root + "/sb1/chosen");
        UPDRAFT_COMPARE(w.problems().size(), 1); // the space it takes, no problem
        REQUIRE_MESSAGE(w.problems().first().startsWith("Required: "), qPrintable(w.problems().first()));
        UPDRAFT_COMPARE(w.text("next"),
                        QStringLiteral("Install")); // hello.uds declares no components page: straight to installing
        UPDRAFT_COMPARE(QuickLook::unnamed(w.window()), QString());
        w.snap("02-folder");
        w.next();
        w.finish();
        REQUIRE_MESSAGE(w->result().ok, qPrintable(w.error()));
        UPDRAFT_COMPARE(w.title(), QStringLiteral("Installed"));
        UPDRAFT_COMPARE(w.text("next"), QStringLiteral("Finish"));
        REQUIRE((!w.shows("cancel") && !w.shows("back")));
        w.snap("03-installed");
        REQUIRE(QFileInfo::exists(root + "/sb1/chosen/bin"));
        REQUIRE_MESSAGE(!QFileInfo::exists(root + "/sb1/chosen/data"),
                        "the optional section must not be installed by default");
        w.next();
        REQUIRE(!w.window()->isVisible());
    }

    // ---------- custom pages ----------
    void installPageShowsProgressAndTime()
    {
        // one `File /r` step copying 48 MiB: the overall bar must move inside the step, the step bar shows the bytes
        const QString pl = root + "/bigpl";
        QByteArray chunk(1 << 20, Qt::Uninitialized);

        for (int i = 0; i < chunk.size(); ++i)
        {
            chunk[i] = char((unsigned(i) * 7919u) ^ (unsigned(i) >> 9)); // does not compress away
        }

        for (int f = 0; f < 6; ++f)
        {
            REQUIRE(updraft::test::writeFile(pl + QString("/data/f%1.bin").arg(f), chunk.repeated(8)));
        }

        const QString big = root + "/big.upkg";
        QString why;
        REQUIRE_MESSAGE(
            buildPackageFrom(
                "Product \"big\"\nName \"Big App\"\nVersion \"1.0.0\"\nInstallDir \"$HOME/big\"\nPage instfiles\n"
                "Section \"s\"\nSetOutPath \"$INSTDIR\"\nFile /r \"data\"\nSectionEnd\n",
                pl, big, &why),
            qPrintable(why));
        SetupOptions o;
        o.package = updraft::test::u8(big);
        o.sandbox = updraft::test::u8(root + "/sbbig");
        o.silent = true;
        SetupSession s(o);
        QList<double> prep;
        s.setLoadProgress(
            [&](double f, const std::string&)
            {
                prep << f;
            });
        std::string err;
        REQUIRE_MESSAGE(s.load(&err), err.c_str());
        REQUIRE_MESSAGE((prep.size() >= 3 && prep.last() == 1.0), "preparing a package reports its progress");

        for (int i = 1; i < prep.size(); ++i)
        {
            REQUIRE(prep[i] >= prep[i - 1]);
        }

        SetupLook w(s);
        UPDRAFT_COMPARE(w.text("next"),
                        QStringLiteral("Install")); // the script has only `Page instfiles`; still a button starts it
        QList<double> overall;
        QList<qint64> stepBytes;
        const auto bar = [&]
        {
            return QuickLook::item(w.window(), "progress:overall")->property("value").toDouble();
        };

        connect(w->run(), &SetupRun::stepProgress, this,
                [&](qint64 d, qint64 t, const QString&)
                {
                    stepBytes << d;
                    overall << bar();
                    REQUIRE_MESSAGE(w.text("progress:time").contains("elapsed"), qPrintable(w.text("progress:time")));
                    REQUIRE_MESSAGE(w.text("progress:step").startsWith("Step "), qPrintable(w.text("progress:step")));
                    REQUIRE_MESSAGE(!w.shows("progress:stepBar"), "one package has one bar");
                    UPDRAFT_COMPARE(t, qint64(48) << 20);
                });
        w.next();
        w.finish();
        REQUIRE_MESSAGE(w->result().ok, qPrintable(w.error()));
        REQUIRE_MESSAGE(stepBytes.size() >= 2, "a big step must report bytes as it goes");
        UPDRAFT_COMPARE(stepBytes.last(), qint64(48) << 20);

        for (int i = 1; i < overall.size(); ++i)
        {
            REQUIRE(overall[i] >= overall[i - 1]); // never backwards
        }

        REQUIRE_MESSAGE(std::adjacent_find(overall.begin(), overall.end(), std::not_equal_to<double>()) !=
                            overall.end(),
                        "the bar moves within the step");
    }

    void customPageCompileErrors()
    {
        const QByteArray head = "Product \"x\"\nName \"x\"\nVersion 1.0.0\nInstallDir \"$TEMP/x\"\nVar A\nVar B\n";
        const auto diag = [&](const QByteArray& body)
        {
            return compileDiagnostics(head + body + "\nSection \"S\"\nSectionEnd\n");
        };

        REQUIRE(diag("Page custom \"p\" \"P\"\nField text A \"a\"\nPageEnd").isEmpty());
        REQUIRE(diag("Field text A \"a\"").contains("only allowed between"));
        REQUIRE(diag("Page custom \"p\"\nField text A \"a\"").contains("without PageEnd"));
        REQUIRE(diag("Page custom \"p\"\nPageEnd").contains("no Field"));
        REQUIRE(diag("Page custom \"p\"\nField text NOPE \"a\"\nPageEnd").contains("must be declared with Var"));
        REQUIRE(
            diag("Page custom \"p\"\nField text A \"a\"\nField text A \"b\"\nPageEnd").contains("bound by two fields"));
        REQUIRE(diag("Page custom \"p\"\nField combo A \"a\"\nPageEnd").contains("/options"));
        REQUIRE(diag("Page custom \"p\"\nField combo A \"a\" \"z\" /options \"x|y\"\nPageEnd")
                    .contains("not one of the options"));
        REQUIRE(diag("Page custom \"p\"\nField text A \"a\" /pattern \"[\"\nPageEnd").contains("regular expression"));
        REQUIRE(diag("Page custom \"p\"\nField slider A \"a\"\nPageEnd").contains("unknown field kind"));
        REQUIRE(diag("Page custom \"p\"\nField text A \"a\"\nPageEnd\nPage custom \"P\"\nField text B \"b\"\nPageEnd")
                    .contains("duplicate page id"));
        REQUIRE(diag("Page custom \"p\"\nPage welcome\nPageEnd").contains("missing PageEnd"));
    }

    void validateFunctionsAndPageAnswers()
    {
        // compile-time: the function must exist, be no callback, and only read
        const QByteArray head = "Product \"x\"\nName \"x\"\nVersion 1.0.0\nInstallDir \"$TEMP/x\"\nVar A\n";
        const auto diag = [&](const QByteArray& body)
        {
            return compileDiagnostics(head + body + "\nSection \"S\"\nSectionEnd\n");
        };

        const QByteArray page = "Page custom \"p\" \"P\" /validate V\nField text A \"a\"\nPageEnd\n";
        REQUIRE(diag(page + "Function V\n  ${If} $A == \"x\"\n    Abort \"no x\"\n  ${EndIf}\nFunctionEnd").isEmpty());
        REQUIRE(diag(page).contains("undefined validate function"));
        REQUIRE(diag(page + "Function V\n  FileWrite \"$TEMP/f\" \"x\"\nFunctionEnd").contains("may only read"));
        REQUIRE(diag(page + "Function V\n  Call W\nFunctionEnd\nFunction W\n  Exec \"rm -rf /\"\nFunctionEnd")
                    .contains("uses Exec"));
        REQUIRE(diag(page + "Function V\n  MessageBox MB_OK \"hi\" /SD IDOK\nFunctionEnd").contains("uses MessageBox"));
        REQUIRE(diag("Page custom \"p\" /validate .onInit\nField text A \"a\"\nPageEnd\nFunction .onInit\nFunctionEnd")
                    .contains("callback"));
        REQUIRE(diag("Page custom \"p\" /bogus X\nField text A \"a\"\nPageEnd")
                    .contains("unknown or incomplete Page flag"));

        const QString pkg = root + "/vp.upkg";
        std::string why;
        REQUIRE_MESSAGE(buildScriptPackage(validatePageScript(), pkg, &why), why.c_str());
        const auto run = [&](const QString& name, const QStringList& args)
        {
            SetupOptions o = SetupOptions::parse(
                updraft::test::u8(QStringList(QStringList
                {
                    "--package", pkg, "--sandbox", root + "/" + name, "--dir", root + "/" + name + "/inst", "/S"
                } +
                                              args)));

            if (!o.error.empty())
            {
                return updraft::test::q("usage: " + o.error);
            }

            SetupSession s(o);

            std::string err;
            if (!s.load(&err))
            {
                return updraft::test::q(err);
            }

            const auto r = s.install(nullptr);
            return r.ok ? QStringLiteral("ok:") +
                              QString::fromUtf8(updraft::test::readAll(root + "/" + name + "/inst/net.txt"))
                        : updraft::test::q(r.error);
        };

        UPDRAFT_COMPARE(run("v1", {}), QStringLiteral("ok:localhost:8080"));
        UPDRAFT_COMPARE(run("v2", { "/PAGE.net.opts.PORT=80", "/PAGE.net.opts.host=web" }),
                        QStringLiteral("page 'net.opts': ports below 1024 only for localhost"));
        UPDRAFT_COMPARE(run("v3", { "/PAGE.net.opts.PORT=70000" }),
                        QStringLiteral("page 'net.opts': port 70000 is out of range"));
        UPDRAFT_COMPARE(run("v4", { "/page.NET.OPTS.port=443" }),
                        QStringLiteral("ok:localhost:443")); // case-insensitive id and name
        UPDRAFT_COMPARE(run("v5", { "/PAGE.net.opts.HOST=a=b" }),
                        QStringLiteral("ok:a=b:8080")); // value may contain '='
        // what the user types is data: '$' neither expands another variable nor breaks the install
        UPDRAFT_COMPARE(run("v5b", { "/PAGE.net.opts.HOST=$INSTDIR$(x)" }), QStringLiteral("ok:$INSTDIR$(x):8080"));
        // a trailing line break used to pass the author's "^[0-9]+$" (PCRE's $ matches before a final \n)
        REQUIRE(run("v5c", { "/PAGE.net.opts.PORT=80\n" }).contains("control character"));
        REQUIRE(run("v5d", { "--set", "HOST=a\nb" }).contains("control character"));
        REQUIRE(run("v6", { "/PAGE.nope.PORT=1" }).contains("no custom page 'nope'"));
        REQUIRE(run("v7", { "/PAGE.net.opts.WHO=1" }).contains("has no field WHO"));
        REQUIRE(run("v8", { "/PAGE.net.opts.PORT=1", "--set", "PORT=2" }).contains("given twice"));
        UPDRAFT_COMPARE(run("v9", { "/PAGE.net.opts.PORT=81", "--set", "PORT=81", "/PAGE.net.opts.HOST=localhost" }),
                        QStringLiteral("ok:localhost:81"));
        REQUIRE(run("v10", { "/PAGE.PORT=1" }).startsWith("usage:"));
        REQUIRE(run("v11", { "/PAGE.net.opts.9X=1" }).startsWith("usage:"));
        REQUIRE(!QFileInfo::exists(root + "/v2/inst/net.txt")); // a rejected page installs nothing

        // the wizard keeps the page open and shows the text
        SetupOptions o;
        o.package = updraft::test::u8(pkg);
        o.sandbox = updraft::test::u8(root + "/vw");
        o.instDir = updraft::test::u8(root + "/vw/inst");
        o.silent = true;
        SetupSession s(o);
        std::string loadErr;
        REQUIRE_MESSAGE(s.load(&loadErr), loadErr.c_str());
        SetupLook w(s);
        w.type("field:PORT", "22");
        w.type("field:HOST", "example.org");
        w.next();
        UPDRAFT_COMPARE(w.title(), QStringLiteral("Network"));
        REQUIRE_MESSAGE(w.text("pageProblem").contains("only for localhost"), qPrintable(w.text("pageProblem")));
        w.type("field:HOST", "localhost");
        REQUIRE(!w.shows("pageProblem"));
        w.next();
        w.finish();
        REQUIRE_MESSAGE(w->result().ok, qPrintable(w.error()));
        UPDRAFT_COMPARE(updraft::test::readAll(root + "/vw/inst/net.txt"), QByteArray("localhost:22"));
    }

    void customPageAnswersHeadless()
    {
        const QString pkgPath = root + "/cp.upkg";
        std::string why;
        REQUIRE_MESSAGE(buildScriptPackage(customPageScript(), pkgPath, &why), why.c_str());
        auto run = [&](const QString& name, const QMap<QString, QString>& vars, uds::RunResult* out)
        {
            SetupOptions o;
            o.package = updraft::test::u8(pkgPath);
            o.sandbox = updraft::test::u8(root + "/" + name);
            o.instDir = updraft::test::u8(root + "/" + name + "/inst");
            o.silent = true;
            o.vars = updraft::test::u8(vars);
            SetupSession s(o);

            std::string err;
            if (!s.load(&err))
            {
                return updraft::test::q(err);
            }

            *out = s.install(nullptr);
            return QString();
        };

        uds::RunResult r;
        REQUIRE(run("h1", { { "AGREE", "1" }, { "WHO", "bob" }, { "MODE", "safe" } }, &r).isEmpty());
        REQUIRE_MESSAGE(r.ok, qPrintable(updraft::test::q(r.error)));
        QFile f(root + "/h1/inst/answers.txt");
        REQUIRE(f.open(QIODevice::ReadOnly));
        UPDRAFT_COMPARE(QString::fromUtf8(f.readAll()),
                        QString("who=bob mode=safe agree=1 data=%1/h1/inst/data").arg(root));

        REQUIRE(run("h2", { { "WHO", "bob" } }, &r).isEmpty()); // I agree is /required and defaults to unticked
        REQUIRE(!r.ok);
        REQUIRE_MESSAGE(updraft::test::q(r.error).contains("I agree"), qPrintable(updraft::test::q(r.error)));
        REQUIRE(!QFileInfo::exists(root + "/h2/inst/answers.txt"));
        REQUIRE(run("h3", { { "AGREE", "yes" }, { "WHO", "Bob1" } }, &r).isEmpty());
        REQUIRE((!r.ok && updraft::test::q(r.error).contains("does not match")));
        REQUIRE(run("h4", { { "AGREE", "1" }, { "MODE", "turbo" } }, &r).isEmpty());
        REQUIRE((!r.ok && updraft::test::q(r.error).contains("not one of")));
    }

    void customPageInTheWizard()
    {
        const QString pkgPath = root + "/cp.upkg";
        std::string why;
        REQUIRE_MESSAGE(buildScriptPackage(customPageScript(), pkgPath, &why), why.c_str());
        SetupOptions o;
        o.package = updraft::test::u8(pkgPath);
        o.sandbox = updraft::test::u8(root + "/w1");
        o.instDir = updraft::test::u8(root + "/w1/inst");
        o.silent = true;
        SetupSession s(o);
        std::string err;
        REQUIRE_MESSAGE(s.load(&err), err.c_str());
        SetupLook w(s);
        w.next(); // welcome -> custom page
        UPDRAFT_COMPARE(w.title(), QStringLiteral("Options"));
        UPDRAFT_COMPARE(w.text("field:WHO"), QStringLiteral("anon"));
        UPDRAFT_COMPARE(w.text("field:DATADIR"), root + "/w1/inst/data"); // "$INSTDIR/data" shown as the real folder
        REQUIRE(!w.enabled("next")); // the box has to be ticked, and beside the button it says so
        UPDRAFT_COMPARE(w.why(), QStringLiteral("I agree must be ticked"));
        REQUIRE_MESSAGE(w.problems().isEmpty(), "nobody is told off before touching anything");
        w.type("field:WHO", "BAD NAME");
        UPDRAFT_COMPARE(w.problems().size(), 1); // at the field, as it is typed
        REQUIRE_MESSAGE(w.problems().first().startsWith("Your name 'BAD NAME' does not match"),
                        qPrintable(w.problems().first()));
        REQUIRE(w.click("field:AGREE"));
        REQUIRE(!w.enabled("next")); // pattern refused
        UPDRAFT_COMPARE(QuickLook::unnamed(w.window()), QString());
        w.snap("05-page-problem");
        w.type("field:WHO", "alice");
        REQUIRE((w.problems().isEmpty() && w.enabled("next")));
        QuickLook::item(w.window(), "field:MODE")->forceActiveFocus();
        w.key(Qt::Key_Down);
        UPDRAFT_COMPARE(w->current<ScriptPage>()->field("MODE")->text(), QStringLiteral("safe"));
        w.next();
        w.finish();
        REQUIRE_MESSAGE(w->result().ok, qPrintable(w.error()));
        QFile f(root + "/w1/inst/answers.txt");
        REQUIRE(f.open(QIODevice::ReadOnly));
        UPDRAFT_COMPARE(QString::fromUtf8(f.readAll()),
                        QString("who=alice mode=safe agree=1 data=%1/w1/inst/data").arg(root));
    }

    void typedFolderIsKeptAsTyped()
    {
        const QString pkgPath = root + "/cp2.upkg";
        std::string why;
        REQUIRE_MESSAGE(buildScriptPackage(customPageScript(), pkgPath, &why), why.c_str());
        SetupOptions o;
        o.package = updraft::test::u8(pkgPath);
        o.sandbox = updraft::test::u8(root + "/w2");
        o.instDir = updraft::test::u8(root + "/w2/inst");
        o.silent = true;
        SetupSession s(o);
        std::string err;
        REQUIRE_MESSAGE(s.load(&err), err.c_str());
        SetupLook w(s);
        w.next();
        REQUIRE(w.click("field:AGREE"));
        w.type("field:DATADIR", root + "/mine/$HOME"); // typed by the user: literal, $ and all
        w.back();                                      // leaving and coming back keeps what was typed
        w.next();
        UPDRAFT_COMPARE(w.text("field:DATADIR"), root + "/mine/$HOME");
        w.next();
        w.finish();
        REQUIRE_MESSAGE(w->result().ok, qPrintable(w.error()));
        QFile f(root + "/w2/inst/answers.txt");
        REQUIRE(f.open(QIODevice::ReadOnly));
        REQUIRE_MESSAGE(QString::fromUtf8(f.readAll()).endsWith("data=" + root + "/mine/$HOME"),
                        "the folder the user typed, not expanded");
    }

    // ---------- languages ----------
    void langStringsPickTheRunsLanguage()
    {
        REQUIRE(compileDiagnostics(QByteArray(langStringScript())).isEmpty());
        const QByteArray head = "Product \"x\"\nName \"x\"\nVersion 1.0.0\nInstallDir \"$TEMP/x\"\n";
        const auto d = [&](const QByteArray& body)
        {
            return compileDiagnostics(head + body + "\nSection \"S\"\nSectionEnd\n");
        };

        REQUIRE(d("LangString A en \"a\"\nLangString A de \"b\"").contains("defined twice"));
        REQUIRE(d("LangString A english \"a\"").contains("language code"));
        REQUIRE(d("LangString A en \"a\" en \"b\"").contains("given twice"));
        REQUIRE(d("LangString A en \"$INSTDIR\"").contains("cannot reference variables"));
        REQUIRE(d("LangString A en").contains("expected"));
        REQUIRE(d("LangString INSTDIR en \"a\"").contains("built-in"));

        const QString pkgPath = root + "/ls.upkg";
        std::string why;
        REQUIRE_MESSAGE(buildScriptPackage(langStringScript(), pkgPath, &why), why.c_str());
        const auto text = [&](const QString& lang, const QString& name)
        {
            SetupOptions o;
            o.package = updraft::test::u8(pkgPath);
            o.sandbox = updraft::test::u8(root + "/" + name);
            o.instDir = updraft::test::u8(root + "/" + name + "/inst");
            o.silent = true;
            o.language = updraft::test::u8(lang);
            SetupSession s(o);

            std::string err;
            if (!s.load(&err))
            {
                return updraft::test::q(err);
            }

            const auto r = s.install(nullptr);
            return r.ok ? QString::fromUtf8(updraft::test::readAll(updraft::test::q(o.instDir) + "/g.txt"))
                        : updraft::test::q(r.error);
        };

        UPDRAFT_COMPARE(text("de", "ls-de"), QStringLiteral("Hallo"));
        UPDRAFT_COMPARE(text("de_AT", "ls-deat"),
                        QStringLiteral("Hallo")); // regional variant falls back to the base language
        UPDRAFT_COMPARE(text("pt_BR", "ls-pt"), QString::fromUtf8("Olá"));
        UPDRAFT_COMPARE(text("fr", "ls-fr"), QStringLiteral("Bonjour $USER")); // $$ is a literal dollar
        UPDRAFT_COMPARE(text("ja", "ls-ja"), QStringLiteral("Hello"));         // unknown language: English
        UPDRAFT_COMPARE(text("", "ls-sys").isEmpty(), false); // system locale: whatever it picks, never empty
    }

    void wizardUsesTheTranslation()
    {
        std::string why;
        REQUIRE_MESSAGE(buildScriptPackage(langStringScript(), root + "/ls2.upkg", &why), why.c_str());
        const auto directoryTitle = [&](const QString& lang)
        {
            SetupOptions o;
            o.package = updraft::test::u8(root + "/ls2.upkg");
            o.sandbox = updraft::test::u8(root + "/wl-" + lang);
            o.silent = true;
            SetupSession s(o);

            std::string err;
            if (!s.load(&err))
            {
                return updraft::test::q(err);
            }

            Translations::install(lang);
            SetupLook w(s);

            if (lang == u"de")
            {
                w.snap("06-folder-german");
            }

            return w.title() + "|" + w.text("next") + "|" + w.text("cancel") + "|" + w.text("browse:installDir");
        };

        UPDRAFT_COMPARE(directoryTitle("de"),
                        QStringLiteral("Installationsordner|Installieren|Abbrechen|Durchsuchen…"));
        UPDRAFT_COMPARE(directoryTitle("fr_FR"), QStringLiteral("Dossier d'installation|Installer|Annuler|Parcourir…"));
        UPDRAFT_COMPARE(directoryTitle("es"), QStringLiteral("Carpeta de instalación|Instalar|Cancelar|Examinar…"));
        UPDRAFT_COMPARE(directoryTitle("ja"),
                        QStringLiteral("Installation folder|Install|Cancel|Browse…")); // no catalog: English
        REQUIRE(!Translations::install("ja"));
        REQUIRE(Translations::install("de"));
        Translations::install("en");
    }

    void langStringsInPagesAndAFinishPageThatAsksForARestart()
    {
        QDir().mkpath(root + "/lp-payload");
        REQUIRE(updraft::test::writeFile(root + "/lp-payload/app.txt", "brand new content"));
        std::string why;
        REQUIRE_MESSAGE(buildScriptPackage(langPageScript(), root + "/lp.upkg", &why, root + "/lp-payload"),
                        why.c_str());
        const auto wizardFor = [&](const QString& lang, const QString& name, bool locked, QString* finishText,
                                   QString* pageTitle, QString* label)
        {
            SetupOptions o;
            o.package = updraft::test::u8(root + "/lp.upkg");
            o.sandbox = updraft::test::u8(root + "/" + name);
            o.instDir = updraft::test::u8(root + "/" + name + "/inst");
            o.silent = true;
            o.language = updraft::test::u8(lang);

            if (locked)
            {
                REQUIRE(updraft::test::writeFile(updraft::test::q(o.instDir) + "/app.txt", "old"));
                o.busyPaths.push_back(o.instDir + "/app.txt");
            }

            SetupSession s(o);
            std::string err;
            REQUIRE_MESSAGE(s.load(&err), err.c_str());
            Translations::install(lang);
            SetupLook w(s);
            *pageTitle = w.title(); // the script starts with the custom page
            *label = w->current<ScriptPage>()->field("WHO")->label();
            w.next(); // -> install -> finish
            w.finish();
            REQUIRE_MESSAGE(w->result().ok, qPrintable(w.error()));
            UPDRAFT_COMPARE(w->result().rebootRequired, locked);
            *finishText = w.text("result");
        };

        QString fin, title, label;
        wizardFor("de", "lp-de", true, &fin, &title, &label);
        UPDRAFT_COMPARE(title, QStringLiteral("Optionen"));
        UPDRAFT_COMPARE(label, QStringLiteral("Ihr Name"));
        REQUIRE_MESSAGE(fin.contains("Starten Sie den Computer neu"), qPrintable(fin));
        wizardFor("en", "lp-en", false, &fin, &title, &label);
        UPDRAFT_COMPARE(title, QStringLiteral("Options"));
        REQUIRE_MESSAGE(!fin.contains("Restart your computer"), qPrintable(fin));
        wizardFor("en", "lp-en2", true, &fin, &title, &label);
        REQUIRE_MESSAGE(fin.contains("Restart your computer"), qPrintable(fin));
        Translations::install("en");
    }

    void failedInstallIsReportedAndRolledBack()
    {
        // a folder below a file; the script doesn't ask for the folder, so only the run finds out
        REQUIRE(updraft::test::writeFile(root + "/blocker", "x"));
        std::string err;
        REQUIRE_MESSAGE(
            buildScriptPackage(
                "Product \"b\"\nName \"Blocked\"\nVersion 1.0.0\nInstallDir \"$TEMP/b\"\nPage welcome\nPage instfiles\n"
                "Section \"s\"\nFileWrite \"$INSTDIR/a.txt\" \"a\"\nSectionEnd\n",
                root + "/blocked.upkg", &err),
            err.c_str());
        SetupOptions o;
        o.package = updraft::test::u8(root + "/blocked.upkg");
        o.sandbox = updraft::test::u8(root + "/sb2");
        o.instDir = updraft::test::u8(root + "/blocker/inst");
        o.silent = true;
        SetupSession s(o);
        REQUIRE_MESSAGE(s.load(&err), err.c_str());
        SetupLook w(s);
        w.next(); // welcome -> installing
        w.finish();
        REQUIRE(!w->result().ok);
        REQUIRE(!w->result().error.empty());
        UPDRAFT_COMPARE(w.title(), QStringLiteral("Not installed"));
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
        REQUIRE_MESSAGE(s.load(&err), err.c_str());
        SetupLook w(s);
        w.next();
        w.next();
        w.finish();
        REQUIRE_MESSAGE(w->result().ok, qPrintable(w.error()));
        const QStringList lines = w->log()->lines();
        REQUIRE_MESSAGE(lines.size() >= 3, qPrintable(lines.join('\n')));
        static const QRegularExpression stamped("^\\d\\d:\\d\\d:\\d\\d \\[1/\\d+\\] ");
        REQUIRE_MESSAGE(stamped.match(lines.first()).hasMatch(), qPrintable(lines.first()));
        REQUIRE(lines.last().contains("Installation completed"));
        const QString file = QString::fromUtf8(updraft::test::readAll(updraft::test::q(o.logFile)));
        REQUIRE_MESSAGE((file.contains("[1/") && file.contains("Installation completed")), qPrintable(file));
        const QString saved = root + "/log1-saved.log";
        w->log()->pickPath = [&]
        {
            return saved;
        };

        w->log()->save();
        // a text file: CRLF on Windows (QIODevice::Text), so compared by line
        UPDRAFT_COMPARE(QString::fromUtf8(updraft::test::readAll(saved)).remove(u'\r').trimmed(), lines.join('\n'));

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
        REQUIRE_MESSAGE(buildScriptPackage(script, pkg, &err), err.c_str());
        SetupOptions fo;
        fo.package = updraft::test::u8(pkg);
        fo.sandbox = updraft::test::u8(root + "/log2");
        fo.instDir = updraft::test::u8(root + "/log2/inst");
        fo.logFile = updraft::test::u8(root + "/log2.log");
        fo.silent = true;
        SetupSession fs(fo);
        REQUIRE_MESSAGE(fs.load(&err), err.c_str());
        SetupLook fw(fs);
        fw.next(); // welcome -> installing
        fw.finish();
        REQUIRE(!fw->result().ok);
        UPDRAFT_COMPARE(fw.title(), QStringLiteral("Not installed"));
        REQUIRE_MESSAGE(fw.text("result").contains("the license server said no"), qPrintable(fw.text("result")));
        const QString all = fw->log()->lines().join('\n');
        REQUIRE_MESSAGE(all.contains("about to fail"), qPrintable(all));
        REQUIRE_MESSAGE((all.contains("Error: ") && all.contains("the license server said no")), qPrintable(all));
        REQUIRE_MESSAGE(all.contains("Rolled back: "), qPrintable(all));
        REQUIRE(!QFileInfo::exists(root + "/log2/inst/a.txt"));
        REQUIRE_MESSAGE(fw.shows("log"), "the last page shows the log after a failure");
        UPDRAFT_COMPARE(QuickLook::item(fw.window(), "log")->property("count").toInt(), int(fw->log()->lines().size()));
        REQUIRE((fw.shows("copyLog") && fw.shows("saveLog") && fw.shows("logFolder")));
        UPDRAFT_COMPARE(QuickLook::unnamed(fw.window()), QString());
        REQUIRE(QString::fromUtf8(updraft::test::readAll(updraft::test::q(fo.logFile))).contains("Rolled back"));
        fw.snap("07-not-installed");
    }

    // examples/integrated-app: a "Desktop integration" page whose answers decide what is set up, on each OS
    void integrationPageDrivesTheInstall()
    {
        const QByteArray script = updraft::test::readAll(QStringLiteral(INTEGRATED_DIR "/integrated.uds"));
        const QString payload = INTEGRATED_DIR "/payload";

        struct Os
        {
            QString target, menu, desk, assocProof, assocEntry;
        };

        const QList<Os> oses =
        {
            {
                "linux-x64",
                "/home/startmenu/Acme Notes.desktop",
                "/home/Desktop/Acme Notes.desktop",
                "/home/.config/mimeapps.list",
                "application/x-acme=acmenotes.acme.desktop;"
            },
            {
                "macos-arm64",
                "/home/startmenu/Acme Notes.app",
                "/home/Desktop/Acme Notes.app",
                "/sys/launchservices.json",
                "\".acme\": \"com.example.acmenotes\""
            },
            {
                "windows-x64",
                "/home/startmenu/Acme Notes/Acme Notes.lnk",
                "/home/Desktop/Acme Notes.lnk",
                "/sys/registry.json",
                "acmenotes.acme"
            },
        };

        for (const Os& os : oses)
        {
            const QString pkg = root + "/integrated-" + os.target + ".upkg";
            std::string err;
            REQUIRE_MESSAGE(buildScriptPackage(script, pkg, &err, payload, os.target), err.c_str());
            auto install = [&](const QString& name, const QStringList& args)
            {
                const QString sb = root + "/int-" + os.target + "-" + name;
                SetupOptions o = SetupOptions::parse(
                    updraft::test::u8(QStringList(QStringList
                    {
                        "--package", pkg, "--sandbox", sb, "--dir", sb + "/inst", "--allow-foreign-target", "/S"
                    } +
                                                  args)));

                if (!o.error.empty())
                {
                    return updraft::test::q("usage: " + o.error);
                }

                SetupSession s(o);

                if (!s.load(&err))
                {
                    return updraft::test::q(err);
                }

                const auto r = s.install(nullptr);
                return r.ok ? sb : QStringLiteral("failed: ") + updraft::test::q(r.error);
            };

            // the page's defaults: menu entry, no desktop shortcut, default app for .acme, automatic updates
            const QString a = install("defaults", {});

#ifdef Q_OS_WIN
            if (os.target.startsWith("macos"))
            { // a macOS menu entry is a symlink, which Windows refuses by design
                UPDRAFT_COMPARE(a, QString("failed: CreateShortcut: symlinks are not supported on this platform"));
                continue;
            }
#endif

            REQUIRE_MESSAGE((!a.startsWith("failed") && !a.startsWith("usage")), qPrintable(os.target + ": " + a));
            REQUIRE_MESSAGE((QFileInfo::exists(a + os.menu) || QFileInfo(a + os.menu).isSymLink()),
                            qPrintable(os.target + " menu entry"));
            REQUIRE_MESSAGE((!QFileInfo::exists(a + os.desk) && !QFileInfo(a + os.desk).isSymLink()),
                            qPrintable(os.target + " no desktop shortcut"));
            const QString proof = QString::fromUtf8(updraft::test::readAll(a + os.assocProof));
            REQUIRE_MESSAGE(proof.contains(os.assocEntry), qPrintable(os.target + ": " + proof.left(600)));
            REQUIRE_MESSAGE((!proof.contains("acmenote\"") && !proof.contains("acmenotes.acmenote")),
                            qPrintable(os.target + ": .acmenote is off by default"));
            REQUIRE(QString::fromUtf8(updraft::test::readAll(a + "/inst/config.json"))
                        .contains("\"updates\": \"automatic\""));

            // answers given on the command line (the same values the page would set)
            const QString b = install("answers",
            {
                "--set", "MENU=0", "--set", "DESK=1", "--set", "UPDATES=off", "/PAGE.integrate.DEFAULT=0",
                "/PAGE.integrate.ALSONOTE=1"
            });
            REQUIRE_MESSAGE((!b.startsWith("failed") && !b.startsWith("usage")), qPrintable(os.target + ": " + b));
            REQUIRE((!QFileInfo::exists(b + os.menu) && !QFileInfo(b + os.menu).isSymLink()));
            REQUIRE((QFileInfo::exists(b + os.desk) || QFileInfo(b + os.desk).isSymLink()));
            const QString none = QString::fromUtf8(updraft::test::readAll(b + os.assocProof));
            REQUIRE_MESSAGE(!none.contains("acmenote"),
                            qPrintable(os.target + ": ALSONOTE only applies while DEFAULT is ticked"));
            REQUIRE(
                QString::fromUtf8(updraft::test::readAll(b + "/inst/config.json")).contains("\"updates\": \"off\""));
        }

        // the page in the wizard: ALSONOTE shows only while DEFAULT is ticked, and the answers reach the install
        const QString pkg = root + "/integrated-host.upkg";
        std::string err;
        REQUIRE_MESSAGE(buildScriptPackage(script, pkg, &err, payload), err.c_str());
        SetupOptions o;
        o.package = updraft::test::u8(pkg);
        o.sandbox = updraft::test::u8(root + "/int-wizard");
        o.instDir = updraft::test::u8(root + "/int-wizard/inst");
        o.silent = true;
        SetupSession s(o);
        REQUIRE_MESSAGE(s.load(&err), err.c_str());
        SetupLook w(s);
        w.next(); // directory
        w.next(); // Desktop integration
        UPDRAFT_COMPARE(w.title(), QStringLiteral("Desktop integration"));
        REQUIRE((w.ticked("field:DEFAULT") && w.shows("field:ALSONOTE")));
        REQUIRE(w.click("field:DEFAULT"));
        REQUIRE_MESSAGE(!w.shows("field:ALSONOTE"), "a /if field hides with its checkbox");
        REQUIRE(w.click("field:DEFAULT"));
        REQUIRE(w.click("field:ALSONOTE"));
        w->current<ScriptPage>()->field("UPDATES")->setText("notify");
        UPDRAFT_COMPARE(QuickLook::unnamed(w.window()), QString());
        w.snap("08-integration");
        w.next(); // install
        w.finish();
        REQUIRE_MESSAGE(w->result().ok, qPrintable(w.error()));
        REQUIRE(QString::fromUtf8(updraft::test::readAll(root + "/int-wizard/inst/config.json"))
                    .contains("\"updates\": \"notify\""));
    }

    // Windows only lets the user choose the default app: the Finish page takes them to Settings > Default apps
    // ---------- Modify / Repair ----------
    static QByteArray maintenanceScript(const QString& extra = {})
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
)")
            .arg(extra)
            .toUtf8();
    }

    void modifyAddsAndRemovesSections()
    {
        const QString pkg = root + "/maint.upkg";
        std::string err;
        REQUIRE_MESSAGE(buildScriptPackage(maintenanceScript(), pkg, &err), err.c_str());
        const QString dir = root + "/maint/inst";

        {
            SetupOptions o;
            o.package = updraft::test::u8(pkg);
            o.sandbox = updraft::test::u8(root + "/maint");
            o.instDir = updraft::test::u8(dir);
            o.silent = true;
            o.vars["COLOR"] = "green";
            SetupSession s(o);
            REQUIRE_MESSAGE(s.load(&err), err.c_str());
            s.setSections({ "DOCS" });
            updraft::uds::Host quiet;
            const auto r = s.install(&quiet);
            REQUIRE_MESSAGE(r.ok, qPrintable(updraft::test::q(r.error)));
        }

        // the record keeps the choices and (because of /modify) the package; the uninstall entry names the command
        const QJsonObject state =
            QJsonDocument::fromJson(updraft::test::readAll(dir + "/.updraft/state.json")).object();
        UPDRAFT_COMPARE(state.value("sections").toArray().toVariantList(), QVariantList({ "MAIN", "DOCS" }));
        UPDRAFT_COMPARE(state.value("answers").toObject().value("COLOR").toString(), QString("green"));
        REQUIRE(QFileInfo(dir + "/.updraft/setup.upkg").isFile());
        REQUIRE(QFileInfo(dir + "/docs/guide.txt").isFile());
        REQUIRE(!QFileInfo::exists(dir + "/samples"));
#ifdef Q_OS_WIN
        // Windows keeps the entry in the registry: Add/Remove Programs' Modify runs the command
        const QByteArray reg = updraft::test::readAll(root + "/maint/sys/registry.json");
        REQUIRE_MESSAGE(reg.contains((dir + "/setup --modify " + dir).toUtf8()), reg.constData());
#else
#ifdef Q_OS_MACOS
        const bool mac = true;
#else
        const bool mac = false;
#endif
        const QString entry = root + "/maint/home/" +
                              (mac ? "Library/Application Support/Updraft/installed/acme.json"
                                   : ".local/share/updraft/installed/acme.json");
        REQUIRE_MESSAGE(QJsonDocument::fromJson(updraft::test::readAll(entry))
                            .object()
                            .value("modify")
                            .toString()
                            .endsWith("/maint/inst"),
                        updraft::test::readAll(entry).constData());
#endif

#ifdef UPDRAFT_SETUP_EXE
        // swap DOCS for SAMPLES, silently, from the kept package
        QProcess p;
        p.start(UPDRAFT_SETUP_EXE,
                { "--modify", dir, "--sandbox", root + "/maint", "--sections", "SAMPLES", "/S", "--verbose" });
        REQUIRE(p.waitForFinished(60000));
        QString out = QString::fromUtf8(p.readAllStandardError() + p.readAllStandardOutput());
        REQUIRE_MESSAGE(p.exitCode() == 0, qPrintable(out));
        REQUIRE_MESSAGE(out.contains("Modify: adding SAMPLES; removing DOCS"), qPrintable(out));
        REQUIRE(!QFileInfo::exists(dir + "/docs"));
        REQUIRE(!QFileInfo::exists(dir + "/shared/docs.idx"));
        REQUIRE(QFileInfo(dir + "/samples/one.txt").isFile());
        UPDRAFT_COMPARE(updraft::test::readAll(dir + "/app.txt"),
                        QByteArray("app green")); // the main section did not run again

        // a failing modify puts everything back
        REQUIRE(buildScriptPackage(maintenanceScript("Rename \"$INSTDIR/missing\" \"$INSTDIR/x\""),
                                   root + "/maint-bad.upkg", &err));
        p.start(UPDRAFT_SETUP_EXE,
        {
            "--modify", dir, "--package", root + "/maint-bad.upkg", "--sandbox", root + "/maint", "--sections", "DOCS",
            "/S"
        });
        REQUIRE(p.waitForFinished(60000));
        out = QString::fromUtf8(p.readAllStandardError() + p.readAllStandardOutput());
        REQUIRE_MESSAGE((p.exitCode() == 1 && out.contains("rolled back")),
                        qPrintable(out)); // SAMPLES was removed, then DOCS failed
        REQUIRE(QFileInfo(dir + "/samples/one.txt").isFile());
        REQUIRE(QFileInfo(dir + "/shared/samples.idx").isFile());
        REQUIRE(!QFileInfo::exists(dir + "/samples-removed.txt")); // what un.SAMPLES wrote is undone too
        REQUIRE(!QFileInfo::exists(dir + "/docs"));
        UPDRAFT_COMPARE(QJsonDocument::fromJson(updraft::test::readAll(dir + "/.updraft/state.json"))
                            .object()
                            .value("sections")
                            .toArray()
                            .toVariantList(),
                        QVariantList({ "MAIN", "SAMPLES" }));

        // repair: a deleted file comes back with the recorded answer; the user's own file stays
        REQUIRE(QFile::remove(dir + "/app.txt"));
        REQUIRE(updraft::test::writeFile(dir + "/notes-by-user.txt", "mine"));
        p.start(UPDRAFT_SETUP_EXE, { "--repair", dir, "--sandbox", root + "/maint", "/S" });
        REQUIRE(p.waitForFinished(60000));
        out = QString::fromUtf8(p.readAllStandardError() + p.readAllStandardOutput());
        REQUIRE_MESSAGE(p.exitCode() == 0, qPrintable(out));
        UPDRAFT_COMPARE(updraft::test::readAll(dir + "/app.txt"), QByteArray("app green"));
        REQUIRE(QFileInfo(dir + "/samples/one.txt").isFile());
        REQUIRE(QFileInfo(dir + "/notes-by-user.txt").isFile());

        // and uninstall still removes everything the package put there
        p.start(UPDRAFT_SETUP_EXE, { "--uninstall", dir, "--sandbox", root + "/maint", "/S" });
        REQUIRE(p.waitForFinished(60000));
        UPDRAFT_COMPARE(p.exitCode(), 0);
        QStringList left;

        QDirIterator it(dir, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden, QDirIterator::Subdirectories);
        while (it.hasNext())
        {
            left << QDir(dir).relativeFilePath(it.next());
        }

        left.sort();
        REQUIRE_MESSAGE(left == QStringList({ "notes-by-user.txt" }), qPrintable(left.join(", ")));
#endif
    }

    void modifyAndRepairWizards()
    {
        const QString pkg = root + "/mw.upkg";
        std::string err;
        REQUIRE_MESSAGE(buildScriptPackage(maintenanceScript(), pkg, &err), err.c_str());
        const QString dir = root + "/mw/inst";

        {
            SetupOptions o;
            o.package = updraft::test::u8(pkg);
            o.sandbox = updraft::test::u8(root + "/mw");
            o.instDir = updraft::test::u8(dir);
            o.silent = true;
            SetupSession s(o);
            REQUIRE_MESSAGE(s.load(&err), err.c_str());
            updraft::uds::Host quiet;
            REQUIRE(s.install(&quiet).ok);
        }

        {
            SetupOptions o;
            o.sandbox = updraft::test::u8(root + "/mw");
            o.silent = true;
            SetupSession s(o);
            REQUIRE_MESSAGE(s.loadForMaintenance(updraft::test::u8(dir), SetupSession::Maintenance::Modify, &err),
                            err.c_str());
            SetupLook w(s, Mode::Modify);
            REQUIRE(w.title().startsWith("Change"));
            w.next();
            REQUIRE((w.ticked("section-MAIN") && !w.enabled("section-MAIN")));     // required
            REQUIRE(w.ticked("section-DOCS"));                                     // installed
            REQUIRE((w.shows("section-SAMPLES") && !w.ticked("section-SAMPLES"))); // not installed
            REQUIRE(w.click("section-DOCS"));
            REQUIRE(w.click("section-SAMPLES"));
            UPDRAFT_COMPARE(w.text("next"), QString("Change"));
            UPDRAFT_COMPARE(QuickLook::unnamed(w.window()), QString());
            w.snap("09-change");
            w.next();
            w.finish();
            REQUIRE_MESSAGE(w->result().ok, qPrintable(w.error()));
            UPDRAFT_COMPARE(w.title(), QString("Changed"));
            REQUIRE(!QFileInfo::exists(dir + "/docs"));
            REQUIRE(QFileInfo(dir + "/samples/one.txt").isFile());
        }

        {
            REQUIRE(QFile::remove(dir + "/samples/one.txt"));
            SetupOptions o;
            o.sandbox = updraft::test::u8(root + "/mw");
            o.silent = true;
            SetupSession s(o);
            REQUIRE_MESSAGE(s.loadForMaintenance(updraft::test::u8(dir), SetupSession::Maintenance::Repair, &err),
                            err.c_str());
            SetupLook w(s, Mode::Repair);
            REQUIRE(w.title().startsWith("Repair"));
            UPDRAFT_COMPARE(w.text("next"), QString("Repair"));
            w.snap("10-repair");
            w.next();
            w.finish();
            REQUIRE_MESSAGE(w->result().ok, qPrintable(w.error()));
            UPDRAFT_COMPARE(w.title(), QString("Repaired"));
            REQUIRE(QFileInfo(dir + "/samples/one.txt").isFile());
        }

        // a record from an older setup (no state.json) is refused with a reason
        REQUIRE(QFile::remove(dir + "/.updraft/state.json"));
        SetupOptions o;
        o.sandbox = updraft::test::u8(root + "/mw");
        SetupSession s(o);
        REQUIRE(!s.loadForMaintenance(updraft::test::u8(dir), SetupSession::Maintenance::Repair, &err));
        REQUIRE_MESSAGE(updraft::base::Text::contains(err, updraft::uds::Files::guarded()
                                                               ? "belongs to another folder: unknown"
                                                               : "did not record its choices"),
                        err.c_str()); // an administrator trusts less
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
        REQUIRE(updraft::test::writeFile(payload + "/vc_redist.x64.exe", "MZ fake"));
        const QString pkg = root + "/req.upkg";
        std::string err;
        REQUIRE_MESSAGE(buildScriptPackage(script, pkg, &err, payload), err.c_str());
        const QByteArray machine =
            R"({"free_bytes": 4200000000, "commands": {"dotnet --list-runtimes": "Microsoft.WindowsDesktop.App 6.0.25 [C:\\x]"}})";
        REQUIRE(updraft::test::writeFile(root + "/req/sys/prereqs.json", machine));
        SetupOptions o;
        o.package = updraft::test::u8(pkg);
        o.sandbox = updraft::test::u8(root + "/req");
        o.instDir = updraft::test::u8(root + "/req/inst");
        o.silent = true;
        SetupSession s(o);
        REQUIRE_MESSAGE(s.load(&err), err.c_str());
        SetupLook w(s);
        REQUIRE(w.shows("requirements"));
        const QString text = w->current<WelcomePage>()->missing().join('\n') + '\n' + w.text("installs");
        REQUIRE_MESSAGE((text.contains("Not enough disk space") &&
                         text.contains("dotnet-desktop 8.0 is required but not installed") &&
                         text.contains("Setup will also install: vcredist-x64 14.38")),
                        qPrintable(text));
        REQUIRE(!w.enabled("next"));
        UPDRAFT_COMPARE(w.why(), QStringLiteral("This computer does not meet the requirements."));
        w.snap("11-requirements");

        // install() refuses the same way, before anything runs
        updraft::uds::Host quiet;
        const updraft::uds::RunResult r = s.install(&quiet);
        REQUIRE((!r.ok && s.requirementsFailed()));
        REQUIRE(!QFileInfo::exists(root + "/req/inst/data"));
#ifdef UPDRAFT_SETUP_EXE
        QProcess p;
        p.start(UPDRAFT_SETUP_EXE, { "--package", pkg, "--sandbox", root + "/req", "--dir", root + "/req/inst", "/S" });
        REQUIRE(p.waitForFinished(60000));
        UPDRAFT_COMPARE(p.exitCode(), 6);
        // once the machine has what it needs, the installer for the missing runtime runs and the install goes on
        REQUIRE(updraft::test::writeFile(
            root + "/req/sys/prereqs.json",
            R"({"free_bytes": 40000000000, "commands": {"dotnet --list-runtimes": "Microsoft.WindowsDesktop.App 8.0.4 [C:\\x]"}})"));
        p.start(UPDRAFT_SETUP_EXE,
                { "--package", pkg, "--sandbox", root + "/req", "--dir", root + "/req/inst", "/S", "--verbose" });
        REQUIRE(p.waitForFinished(60000));
        const QString out = QString::fromUtf8(p.readAllStandardError() + p.readAllStandardOutput());
        REQUIRE_MESSAGE((p.exitCode() == 0 && out.contains("would run vc_redist.x64.exe")), qPrintable(out));
        REQUIRE(QFileInfo(root + "/req/inst/data").isDir());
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
        REQUIRE_MESSAGE(buildScriptPackage(script, pkg, &err, {}, "windows-x64"), err.c_str());
        SetupOptions o;
        o.package = updraft::test::u8(pkg);
        o.sandbox = updraft::test::u8(root + "/defapps");
        o.instDir = updraft::test::u8(root + "/defapps/inst");
        o.allowForeignTarget = true; // a Windows package; the sandbox stands in for its registry
        o.silent = true;
        SetupSession s(o);
        REQUIRE_MESSAGE(s.load(&err), err.c_str());
        SetupLook w(s);
        QList<QUrl> opened;
        w->openUrl = [&](const QUrl& u)
        {
            opened << u;
        };

        w.next();
        w.finish();
        REQUIRE_MESSAGE(w->result().ok, qPrintable(w.error()));
        REQUIRE(w.click("defaultApps"));
        UPDRAFT_COMPARE(opened, QList<QUrl>{ QUrl("ms-settings:defaultapps?registeredAppUser=Acme%20Studio") });
        REQUIRE(w->log()->lines().join('\n').contains("Settings > Default apps")); // and silent runs log it
        w.snap("12-default-app");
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

        REQUIRE(icon.save(payload + "/art/icon.png"));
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

        REQUIRE(side.save(payload + "/art/side.png"));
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
        std::string why;
        REQUIRE_MESSAGE(buildScriptPackage(script, pkgPath, &why, payload), why.c_str());
        SetupOptions o;
        o.package = updraft::test::u8(pkgPath);
        o.sandbox = updraft::test::u8(root + "/b1");
        o.instDir = updraft::test::u8(root + "/b1/inst");
        o.silent = true;
        SetupSession s(o);
        std::string err;
        REQUIRE_MESSAGE(s.load(&err), err.c_str());
        UPDRAFT_COMPARE(s.program().wizardColor, QStringLiteral("#0F766E"));
        SetupLook w(s);
        const auto pixel = [&](const QString& name, double x, double y)
        {
            updraft::test::Wait::wait(60);
            const QQuickItem* i = QuickLook::item(w.window(), name);
            const QImage all = w.window()->grabWindow();
            return i ? QColor(
                           all.pixel((i->mapToScene(QPointF(i->width() * x, i->height() * y)) * all.devicePixelRatio())
                                         .toPoint()))
                           .name()
                     : QStringLiteral("(not shown)");
        };

        // the publisher's icon in the header, their picture at the side, cropped to fill it
        UPDRAFT_COMPARE(pixel("icon", 0.5, 0.15), QStringLiteral("#f97316"));
        UPDRAFT_COMPARE(pixel("icon", 0.5, 0.5), QStringLiteral("#f97316")); // the hub
        REQUIRE_MESSAGE(pixel("art", 0.02, 0.01).startsWith("#0e74"), "the top of a gradient");
        // their colour on the main button, and only in this window
        UPDRAFT_COMPARE(pixel("next", 0.06, 0.2), QStringLiteral("#0f766e"));
        REQUIRE(quick_style::Theme::instance()->accent() != QColor("#0f766e"));
        w.snap("13-branded-welcome");
        w.next();
        REQUIRE_MESSAGE(!w.shows("art"), "the picture is beside the first and the last page");
        w.snap("14-branded-folder");
        w.next();
        w.finish();
        REQUIRE(w->result().ok);
        REQUIRE_MESSAGE(pixel("art", 0.02, 0.01).startsWith("#0e74"), "the top of a gradient");
        REQUIRE(w.shows("outcome"));
        w.snap("15-branded-installed");

        // a script without branding keeps the neutral look: a package, not the publisher's icon
        SetupOptions o2;
        o2.package = updraft::test::u8(upkg);
        o2.sandbox = updraft::test::u8(root + "/b2");
        o2.instDir = updraft::test::u8(root + "/b2/inst");
        SetupSession plain(o2);
        REQUIRE_MESSAGE(plain.load(&err), err.c_str());
        SetupLook pw(plain);
        REQUIRE((!pw.shows("icon") && !pw.shows("art")));
        REQUIRE(!pw->accent().isValid());
    }
};

UPDRAFT_CASE(TstSetupWizard, installsThroughAllPages)
UPDRAFT_CASE(TstSetupWizard, installPageShowsProgressAndTime)
UPDRAFT_CASE(TstSetupWizard, customPageCompileErrors)
UPDRAFT_CASE(TstSetupWizard, validateFunctionsAndPageAnswers)
UPDRAFT_CASE(TstSetupWizard, customPageAnswersHeadless)
UPDRAFT_CASE(TstSetupWizard, customPageInTheWizard)
UPDRAFT_CASE(TstSetupWizard, typedFolderIsKeptAsTyped)
UPDRAFT_CASE(TstSetupWizard, langStringsPickTheRunsLanguage)
UPDRAFT_CASE(TstSetupWizard, wizardUsesTheTranslation)
UPDRAFT_CASE(TstSetupWizard, langStringsInPagesAndAFinishPageThatAsksForARestart)
UPDRAFT_CASE(TstSetupWizard, failedInstallIsReportedAndRolledBack)
UPDRAFT_CASE(TstSetupWizard, activityLogShowsStepsAndOutcome)
UPDRAFT_CASE(TstSetupWizard, integrationPageDrivesTheInstall)
UPDRAFT_CASE(TstSetupWizard, modifyAddsAndRemovesSections)
UPDRAFT_CASE(TstSetupWizard, modifyAndRepairWizards)
UPDRAFT_CASE(TstSetupWizard, welcomePageShowsUnmetRequirements)
UPDRAFT_CASE(TstSetupWizard, defaultAppFollowUpOnFinishPage)
UPDRAFT_CASE(TstSetupWizard, publisherBranding)

int main(int argc, char** argv)
{
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM"))
    {
        qputenv("QT_QPA_PLATFORM", "offscreen"); // screenshots: set it to cocoa
    }

    QApplication app(argc, argv);
    ::updraft::test::QtPump::install();
    return ::updraft::test::Main::run(argc, argv);
}
