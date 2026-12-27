// What the setup wizard decides and says, without a window: folders, pages, stopping, the script's questions, the progress.
// The last cases look at the windows for what only they can show.
#include "../support/QtCustomPageSupport.h"
#include "../support/SetupLook.h"
#include "QtPump.h"
#include "updraft/setup_ui/FolderCheck.h"
#include "updraft/setup_ui/SetupNotices.h"
#include "updraft/setup_ui/Translations.h"

#include <QApplication>
#include <QTemporaryDir>

using namespace updraft;
using namespace updraft::setup;
using namespace updraft::setup_ui;
using updraft::test::QuickLook;
using updraft::test::SetupLook;

class TstSetupModel : public QObject
{
    QTemporaryDir m_dir;
    QString root;

    // A session for a script, in a sandbox of its own.
    struct Made
    {
        SetupOptions options;
        std::unique_ptr<SetupSession> session;
    };

    Made make(const QString& name, const QByteArray& body, bool silent = false, const QString& payload = {})
    {
        const QString pkg = root + '/' + name + ".upkg";
        std::string why;
        const QByteArray head = "Product \"m\"\nName \"Model\"\nVersion 1.0.0\nInstallDir \"$TEMP/m\"\n";
        REQUIRE_MESSAGE(buildScriptPackage(head + body, pkg, &why, payload), why.c_str());
        Made m;
        m.options.package = test::u8(pkg);
        m.options.sandbox = test::u8(root + '/' + name);
        m.options.instDir = test::u8(root + '/' + name + "/inst");
        m.options.silent = silent;
        m.session = std::make_unique<SetupSession>(m.options);
        REQUIRE_MESSAGE(m.session->load(&why), why.c_str());
        return m;
    }

    static QByteArray waiting(const char* type, const char* standard)
    {
        return QByteArray(
                   "Page welcome\nPage instfiles\nSection \"s\"\nFileWrite \"$INSTDIR/first.txt\" \"1\"\nMessageBox ") +
               type + " \"Go <b>on</b>?\" /SD " + standard +
               " IDNO no\nFileWrite \"$INSTDIR/yes.txt\" \"1\"\nno:\nFileWrite \"$INSTDIR/last.txt\" \"1\"\nSectionEnd\n";
    }

    bool has(const QString& name, const QString& file) const
    {
        return QFileInfo::exists(root + '/' + name + "/inst/" + file);
    }

public:
    void initTestCase()
    {
        REQUIRE(m_dir.isValid());
        root = QFileInfo(m_dir.path()).canonicalFilePath();
    }

    void foldersAreChecked()
    {
        const auto problem = [](const QString& path, qint64 needed = 1, bool asOthers = false)
        {
            return FolderCheck(path, needed, asOthers).problem();
        };

        UPDRAFT_COMPARE(problem(root), QString());
        UPDRAFT_COMPARE(problem(root + "/not/yet/there"), QString());
        UPDRAFT_COMPARE(problem("  "), QStringLiteral("Choose a folder."));
        UPDRAFT_COMPARE(problem("some/where"), QStringLiteral("Enter the full path of the folder."));
        REQUIRE(test::writeFile(root + "/file", "x"));
        REQUIRE(problem(root + "/file").endsWith("is a file, not a folder."));
        REQUIRE(problem(root + "/file/below").endsWith("is a file, not a folder."));
        REQUIRE(problem(root, qint64(1) << 60).startsWith("Not enough space: "));
        REQUIRE_MESSAGE(problem(root, qint64(1) << 60, true).startsWith("Not enough space: "),
                        "administrators need the space, too");
#ifndef Q_OS_WIN
        REQUIRE(QDir().mkpath(root + "/locked"));
        REQUIRE(QFile::setPermissions(root + "/locked", QFile::ReadOwner | QFile::ExeOwner));

        if (!QFileInfo(root + "/locked").isWritable())
        { // root may always
            REQUIRE(problem(root + "/locked/app").startsWith("You may not write in "));
            UPDRAFT_COMPARE(problem(root + "/locked/app", 1, true),
                            QString()); // who may is known only after the elevation
        }

        QFile::setPermissions(root + "/locked", QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
#endif
    }

    void theFolderPageBlocksWithTheReason()
    {
        const Made m = make(
            "folder", "Page directory\nPage instfiles\nSection \"s\"\nCreateDirectory \"$INSTDIR/d\"\nSectionEnd\n");
        SetupWizard w(*m.session, Mode::Install);
        auto* page = w.current<FolderPage>();
        REQUIRE((page && w.canNext()));
        REQUIRE(test::writeFile(root + "/blocker", "x"));
        w.pickFolder = [this](const QString&)
        {
            return root + "/blocker";
        };

        page->browse();
        REQUIRE(!w.canNext());
        REQUIRE_MESSAGE(w.why().endsWith("is a file, not a folder."), qPrintable(w.why()));
        w.next();
        UPDRAFT_COMPARE(w.page(), page);
        REQUIRE(QFile::remove(root + "/blocker"));
        w.look(); // back from the file manager
        REQUIRE(w.canNext());
        w.pickFolder = [](const QString&)
        {
            return QString();
        };

        page->browse(); // cancelled: it stays
        UPDRAFT_COMPARE(page->path(), root + "/blocker");
    }

    // Nothing runs before a button named for it was pressed.
    void aPageIsAlwaysBeforeTheRun()
    {
        const char* section = "Section \"s\"\nSectionEnd\n";
        const Made only = make("only", QByteArray("Page instfiles\n") + section);
        SetupWizard a(*only.session, Mode::Install);
        UPDRAFT_COMPARE(a.page()->kind(), SetupPage::Welcome);
        UPDRAFT_COMPARE(a.verb(), QStringLiteral("Install"));
        REQUIRE((!a.run()->running() && !a.finished()));
        const Made none = make("none", section);
        SetupWizard b(*none.session, Mode::Install);
        UPDRAFT_COMPARE(b.verb(), QStringLiteral("Next >"));
        b.next();
        UPDRAFT_COMPARE(b.page()->kind(), SetupPage::Folder);
        b.next();
        UPDRAFT_COMPARE(b.page()->kind(), SetupPage::Sections);
        UPDRAFT_COMPARE(b.verb(), QStringLiteral("Install"));
        b.back();
        UPDRAFT_COMPARE(b.page()->kind(), SetupPage::Folder);
    }

    void theLicenseMustBeAccepted()
    {
        REQUIRE(test::writeFile(root + "/lic/LICENSE.txt", "Do <b>no</b> harm.\n"));
        const Made m = make("lic1", "Page license \"LICENSE.txt\"\nPage instfiles\nSection \"s\"\nSectionEnd\n", true,
                            root + "/lic");
        SetupLook w(*m.session);
        REQUIRE_MESSAGE(w.text("license").startsWith("Do <b>no</b> harm."), "shown as it is, never as markup");
        REQUIRE(!w.enabled("next"));
        UPDRAFT_COMPARE(w.why(), QStringLiteral("Accept the license to go on."));
        UPDRAFT_COMPARE(QuickLook::unnamed(w.window()), QString());
        w.snap("20-license");
        w.key(Qt::Key_Space); // the box has the keyboard
        REQUIRE(w.enabled("next"));
        w.key(Qt::Key_Return);
        w.finish();
        REQUIRE_MESSAGE(w->result().ok, qPrintable(w.error()));
    }

    // Cancel during the run asks, goes on meanwhile, and what was done is undone.
    void stoppingAsksAndUndoes()
    {
        const Made m = make("stop", waiting("MB_YESNO", "IDYES"));
        SetupLook w(*m.session);
        w.next();
        UPDRAFT_TRY(w->question()->open(), 10000);
        UPDRAFT_COMPARE(w.text("scriptText"), QStringLiteral("Go <b>on</b>?"));
        w.snap("21-question");
        REQUIRE_MESSAGE((!w.shows("next") && !w.shows("back") && w.shows("cancel")), "only stopping is possible");
        REQUIRE(has("stop", "first.txt"));
        REQUIRE(!w->mayClose()); // the window's own close button asks, too
        REQUIRE(w->asking());
        w->goOn();
        REQUIRE((!w->asking() && w->run()->running()));
        w->cancel();
        QuickLook::settle();
        REQUIRE(w.shows("stop"));
        w.snap("22-stop");
        REQUIRE(w.click("stop"));
        w.finish();
        REQUIRE((!w->result().ok && w->result().cancelled && w->result().rolledBack));
        UPDRAFT_COMPARE(w.title(), QStringLiteral("Not installed"));
        REQUIRE_MESSAGE(w.text("result").contains("rolled back"), qPrintable(w.text("result")));
        REQUIRE((!has("stop", "first.txt") && !has("stop", "last.txt")));
        REQUIRE(w->mayClose());
    }

    void questionsAreAnswered()
    {
        const auto ask = [&](const QString& name, const char* type, const char* standard,
                             const std::function<void(SetupLook&)>& answer)
        {
            const Made m = make(name, waiting(type, standard));
            SetupLook w(*m.session);
            w.next();
            UPDRAFT_TRY(w->question()->open(), 10000);
            QuickLook::settle();
            answer(w);
            w.finish();
            REQUIRE_MESSAGE(w->result().ok, qPrintable(w.error()));
        };

        ask("q1", "MB_YESNO|MB_ICONQUESTION", "IDYES",
            [](SetupLook& w)
            {
                UPDRAFT_COMPARE(w->question()->answers(), QStringList({ "Yes", "No" }));
                REQUIRE(w.click("answer0"));
            });
        REQUIRE(has("q1", "yes.txt"));
        ask("q2", "MB_YESNO", "IDYES",
            [](SetupLook& w)
            {
                REQUIRE(w.click("answer1"));
            });
        REQUIRE((!has("q2", "yes.txt") && has("q2", "last.txt")));
        ask("q3", "MB_YESNO", "IDNO",
            [](SetupLook& w)
            {
                UPDRAFT_TRY(QuickLook::item(w.window(), "answer1")->hasActiveFocus(), 2000);
                w.key(Qt::Key_Space);
            }); // /SD has the keyboard
        REQUIRE(!has("q3", "yes.txt"));
        ask("q4", "MB_YESNO", "IDYES",
            [](SetupLook& w)
            {
                UPDRAFT_TRY(QuickLook::item(w.window(), "answer0")->hasActiveFocus(), 2000);
                w.key(Qt::Key_Escape);
            }); // Escape says no
        REQUIRE(!has("q4", "yes.txt"));
        ask("q5", "MB_ABORTRETRYIGNORE", "IDIGNORE",
            [](SetupLook& w)
            {
                UPDRAFT_COMPARE(w->question()->answers(), QStringList({ "Abort", "Retry", "Ignore" }));
                UPDRAFT_COMPARE(w->question()->standard(), 2);
                w->question()->answer(2);
            });

        // the window goes while a question is open: the run gets the standard answer and ends
        const Made m = make("q6", waiting("MB_OKCANCEL", "IDOK"));
        {
            SetupWizard w(*m.session, Mode::Install);
            w.next();
            UPDRAFT_TRY(w.question()->open(), 10000);
        }

        REQUIRE(!has("q6", "last.txt"));
    }

    // The numbers and words of a run, told by hand.
    void theProgressIsCounted()
    {
        const Made m = make("count", "Section \"s\"\nSectionEnd\n");
        ActivityLog log(*m.session);
        SetupRun run(*m.session, Mode::Install, &log);
        const SetupWords says(*m.session, Mode::Install);
        ProgressPage page(&run, says, nullptr);
        const RunProgress& p = *page.progress();
        REQUIRE((p.value() == 0 && !p.several() && p.package().isEmpty() && p.step().isEmpty()));
        emit run.packages(3);
        emit run.prerequisite("vcredist-x64 14.38");
        UPDRAFT_COMPARE(p.package(), QString::fromUtf8("Package 1 of 3 · vcredist-x64 14.38"));
        UPDRAFT_COMPARE(p.value(), 0.0);
        emit run.line("Installing prerequisite vcredist-x64 14.38");
        emit run.prerequisite("dotnet 8.0");
        UPDRAFT_COMPARE(p.package(), QString::fromUtf8("Package 2 of 3 · dotnet 8.0"));
        REQUIRE((p.value() > 0.33 && p.value() < 0.34 && p.part() == 0));
        emit run.line("Installing prerequisite dotnet 8.0");
        emit run.step(0, 2, "File /r data");
        emit run.stepProgress(50, 100, "data/f1.bin");
        emit run.line("[1/2] File /r data");
        UPDRAFT_COMPARE(p.package(), QString::fromUtf8("Package 3 of 3 · Model"));
        UPDRAFT_COMPARE(p.step(), QString::fromUtf8("Step 1 of 2 · data/f1.bin · 50%"));
        REQUIRE((p.part() > 0.24 && p.part() < 0.26 && p.value() > 0.74 && p.value() < 0.76));
        auto w = QuickLook::stage("Updraft.Setup", "ProgressView", QSize(560, 262),
                                  { { "page", QVariant::fromValue(&page) }, { "log", QVariant::fromValue(&log) } });
        REQUIRE((QuickLook::item(w.get(), "progress:overall") && QuickLook::item(w.get(), "progress:stepBar")));
        UPDRAFT_COMPARE(QuickLook::unnamed(w.get()), QString());
        QQuickWindow* shown = w.get();
        connect(quick_style::Theme::instance(), &quick_style::Theme::changed, shown,
                [shown]
                {
                    shown->setColor(quick_style::Theme::instance()->page());
                });
        QuickLook::snapBoth(shown, "04-progress");
    }

    // Bundled installers come first: one bar for everything, one for the package at hand.
    void severalPackagesHaveTwoBars()
    {
        REQUIRE(test::writeFile(root + "/two/vc.exe", "MZ fake"));
        REQUIRE(test::writeFile(root + "/packages/sys/prereqs.json", R"({"free_bytes": 40000000000, "commands": {}})"));
        QByteArray body = waiting("MB_OK", "IDOK");
        body.prepend("Requires runtime vcredist-x64 \"14.38\" /installer \"vc.exe\" /args \"/quiet\"\n");
        const Made m = make("packages", body, false, root + "/two");
        SetupLook w(*m.session);
        w.next();
        UPDRAFT_TRY(w->question()->open() || w->finished(), 10000);
        REQUIRE_MESSAGE(!w->finished(), qPrintable(w.error()));
        auto* p = w->current<ProgressPage>()->progress();
        REQUIRE(p->several());
        UPDRAFT_COMPARE(p->package(), QString::fromUtf8("Package 2 of 2 · Model"));
        REQUIRE_MESSAGE(p->value() >= 0.5, "the first package is done");
        REQUIRE(p->value() > p->part() / 2);
        REQUIRE((w.shows("progress:stepBar") && w.shows("progress:overall")));
        UPDRAFT_COMPARE(QuickLook::unnamed(w.window()), QString());
        w->question()->answer(0);
        w.finish();
        REQUIRE_MESSAGE(w->result().ok, qPrintable(w.error()));
        UPDRAFT_COMPARE(p->value(), 1.0);
    }

    // The script's own check runs once the typing has stopped, and never keeps Next from being pressed.
    void theScriptChecksAsOneTypes()
    {
        const Made m = make(
            "check",
            "Var PORT\nVar MODE\nPage custom \"p\" \"P\" /validate V\nField text PORT \"Port:\" \"80\" /required /pattern \"^[0-9]+$$\"\n"
            "Field radio MODE \"Mode\" \"a\" /options \"a|b\"\nPageEnd\nPage instfiles\n"
            "Function V\n${If} $PORT > 100\nAbort \"too <i>high</i>\"\n${EndIf}\nFunctionEnd\nSection \"s\"\nFileWrite \"$INSTDIR/a.txt\" \"$PORT$MODE\"\nSectionEnd\n");
        SetupLook w(*m.session);
        w.type("field:PORT", "");
        UPDRAFT_COMPARE(w.problems(), QStringList{ "Port is required" });
        w.type("field:PORT", "101");
        REQUIRE(w.problems().isEmpty());
        UPDRAFT_TRY_COMPARE(w.text("pageProblem"), QStringLiteral("too <i>high</i>"), 3000);
        REQUIRE(w.enabled("next"));
        w.next();
        UPDRAFT_COMPARE(w.title(), QStringLiteral("P"));
        w.type("field:PORT", "7");
        REQUIRE(w.click("field:MODE:b"));
        REQUIRE((w.ticked("field:MODE:b") && !w.ticked("field:MODE:a")));
        UPDRAFT_COMPARE(QuickLook::unnamed(w.window()), QString());
        w.snap("23-fields");
        w.next();
        w.finish();
        REQUIRE_MESSAGE(w->result().ok, qPrintable(w.error()));
        UPDRAFT_COMPARE(test::readAll(root + "/check/inst/a.txt"), QByteArray("7b"));
    }

    void theOutcomeIsSaid()
    {
        const Made m = make("words", "Section \"s\"\nSectionEnd\n");
        const auto outcome = [&](Mode mode, bool ok)
        {
            return SetupWords(*m.session, mode).outcome(ok);
        };

        UPDRAFT_COMPARE(outcome(Mode::Install, true) + '|' + outcome(Mode::Install, false),
                        QStringLiteral("Installed|Not installed"));
        UPDRAFT_COMPARE(outcome(Mode::Uninstall, true) + '|' + outcome(Mode::Uninstall, false),
                        QStringLiteral("Removed|Not removed"));
        UPDRAFT_COMPARE(outcome(Mode::Modify, true) + '|' + outcome(Mode::Modify, false),
                        QStringLiteral("Changed|Not changed"));
        UPDRAFT_COMPARE(outcome(Mode::Repair, true) + '|' + outcome(Mode::Repair, false),
                        QStringLiteral("Repaired|Not repaired"));
        UPDRAFT_COMPARE(SetupWords(*m.session, Mode::Uninstall).verb(), QStringLiteral("Remove"));
    }

    void anUninstallFromTheWindow()
    {
        const Made m = make("gone", "Page welcome\nSection \"s\"\nCreateDirectory \"$INSTDIR/d\"\nSectionEnd\n", true);
        uds::Host quiet;
        REQUIRE(m.session->install(&quiet).ok);
        SetupOptions o = m.options;
        o.uninstall = true;
        SetupSession s(o);
        std::string why;
        REQUIRE_MESSAGE(s.loadInstalled(o.instDir, &why), why.c_str());
        SetupLook w(s, Mode::Uninstall);
        UPDRAFT_COMPARE(w.title(), QStringLiteral("Uninstall Model"));
        UPDRAFT_COMPARE(w.window()->title(), QStringLiteral("Model Uninstall"));
        UPDRAFT_COMPARE(w.text("next"), QStringLiteral("Remove"));
        w.snap("24-uninstall");
        w.next();
        w.finish();
        REQUIRE_MESSAGE(w->result().ok, qPrintable(w.error()));
        UPDRAFT_COMPARE(w.title(), QStringLiteral("Removed"));
        REQUIRE(!has("gone", "d"));
    }

    // Every source text the wizard has is in every catalog.
    void everyTextIsTranslated()
    {
        const Made m = make("words2", "Section \"s\"\nSectionEnd\n");
        for (const QString& lang : { QStringLiteral("de"), QStringLiteral("fr"), QStringLiteral("es") })
        {
            REQUIRE(Translations::install(lang));
            REQUIRE(SetupWords(*m.session, Mode::Install).outcome(false) != "Not installed");

            for (const char* text :
            {
                "Accept the license to go on.", "What was done so far is undone.", "Browse…",
                "Stopping and undoing the changes…", "must be ticked", "Setup can't start"
            })
            {
                REQUIRE_MESSAGE(QObject::tr(text) != QString::fromUtf8(text), text);
            }
        }

        Translations::install("en");
    }

    // A publisher's colour stays in the publisher's window, and is moved until it can be read.
    void theColourIsOneWindowsOwn()
    {
        using quick_style::Palette;
        using quick_style::Theme;
        quick_style::Engine own, other;
        Theme::brand(&own, QColor("#fef08a")); // a yellow nobody could read on white
        Theme *branded = Theme::create(&own, &own), *shared = Theme::create(&other, &other);
        REQUIRE((shared == Theme::instance() && branded != shared));

        for (const bool dark : { true, false })
        {
            Theme::instance()->force(dark);
            REQUIRE(branded->accent() != shared->accent());
            UPDRAFT_COMPARE(branded->page(), shared->page());
            REQUIRE(Palette::contrast(branded->accent(), branded->page()) >= 4.5);
        }
    }

    void theSmallWindows()
    {
        Refusal refusal("the package was <b>changed</b> after it was signed");
        refusal.window()->show();
        QuickLook::settle();
        UPDRAFT_COMPARE(QuickLook::text(refusal.window(), "details"),
                        QStringLiteral("the package was <b>changed</b> after it was signed"));
        UPDRAFT_COMPARE(QuickLook::unnamed(refusal.window()), QString());
        QuickLook::snapBoth(refusal.window(), "25-refusal");
        REQUIRE(QuickLook::click(refusal.window(), "close"));
        REQUIRE(!refusal.window()->isVisible());
        Preparing fast(60000);
        fast.update(0.5, "Copying");
        REQUIRE_MESSAGE(!fast.window(), "a small package never shows it");
        Preparing slow(0);
        slow.update(0.5, "Copying");
        REQUIRE(slow.window());
        UPDRAFT_COMPARE(QuickLook::text(slow.window(), "preparing"), QString::fromUtf8("Preparing setup: copying…"));
        QuickLook::snapBoth(slow.window(), "26-preparing");
    }
};

UPDRAFT_CASE(TstSetupModel, foldersAreChecked)
UPDRAFT_CASE(TstSetupModel, theFolderPageBlocksWithTheReason)
UPDRAFT_CASE(TstSetupModel, aPageIsAlwaysBeforeTheRun)
UPDRAFT_CASE(TstSetupModel, theLicenseMustBeAccepted)
UPDRAFT_CASE(TstSetupModel, stoppingAsksAndUndoes)
UPDRAFT_CASE(TstSetupModel, questionsAreAnswered)
UPDRAFT_CASE(TstSetupModel, theProgressIsCounted)
UPDRAFT_CASE(TstSetupModel, severalPackagesHaveTwoBars)
UPDRAFT_CASE(TstSetupModel, theScriptChecksAsOneTypes)
UPDRAFT_CASE(TstSetupModel, theOutcomeIsSaid)
UPDRAFT_CASE(TstSetupModel, anUninstallFromTheWindow)
UPDRAFT_CASE(TstSetupModel, everyTextIsTranslated)
UPDRAFT_CASE(TstSetupModel, theColourIsOneWindowsOwn)
UPDRAFT_CASE(TstSetupModel, theSmallWindows)

int main(int argc, char** argv)
{
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM"))
    {
        qputenv("QT_QPA_PLATFORM", "offscreen");
    }

    QApplication app(argc, argv);
    ::updraft::test::QtPump::install();
    return ::updraft::test::Main::run(argc, argv);
}
