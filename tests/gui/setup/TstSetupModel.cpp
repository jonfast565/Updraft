#include "../support/QtCustomPageSupport.h"
#include "../support/SetupLook.h"
#include "support/Test.h"
#include "updraft/setup_ui/FolderCheck.h"
#include "updraft/setup_ui/Preparing.h"
#include "updraft/setup_ui/Refusal.h"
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

        Made made;
        made.options.package = test::u8(pkg);
        made.options.sandbox = test::u8(root + '/' + name);
        made.options.instDir = test::u8(root + '/' + name + "/inst");
        made.options.silent = silent;
        made.session = std::make_unique<SetupSession>(made.options);

        REQUIRE_MESSAGE(made.session->load(&why), why.c_str());
        return made;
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
        {
            // root may always
            REQUIRE(problem(root + "/locked/app").startsWith("You may not write in "));
            UPDRAFT_COMPARE(problem(root + "/locked/app", 1, true),
                            QString()); // who may is known only after the elevation
        }

        QFile::setPermissions(root + "/locked", QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
#endif
    }

    void theFolderPageBlocksWithTheReason()
    {
        const Made made = make(
            "folder", "Page directory\nPage instfiles\nSection \"s\"\nCreateDirectory \"$INSTDIR/d\"\nSectionEnd\n");
        SetupWizard wizard(*made.session, Mode::Install);
        auto* page = wizard.current<FolderPage>();

        REQUIRE((page && wizard.canNext()));
        REQUIRE(test::writeFile(root + "/blocker", "x"));

        wizard.pickFolder = [this](const QString&)
        {
            return root + "/blocker";
        };

        page->browse();
        REQUIRE(!wizard.canNext());
        REQUIRE_MESSAGE(wizard.why().endsWith("is a file, not a folder."), qPrintable(wizard.why()));
        wizard.next();
        UPDRAFT_COMPARE(wizard.page(), page);
        REQUIRE(QFile::remove(root + "/blocker"));
        wizard.look(); // back from the file manager
        REQUIRE(wizard.canNext());

        wizard.pickFolder = [](const QString&)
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
        SetupWizard wizard(*only.session, Mode::Install);

        UPDRAFT_COMPARE(wizard.page()->kind(), SetupPage::Welcome);
        UPDRAFT_COMPARE(wizard.verb(), QStringLiteral("Install"));
        REQUIRE((!wizard.run()->running() && !wizard.finished()));

        const Made none = make("none", section);
        SetupWizard setupWizard(*none.session, Mode::Install);

        UPDRAFT_COMPARE(setupWizard.verb(), QStringLiteral("Next >"));
        setupWizard.next();
        UPDRAFT_COMPARE(setupWizard.page()->kind(), SetupPage::Folder);
        setupWizard.next();
        UPDRAFT_COMPARE(setupWizard.page()->kind(), SetupPage::Sections);
        UPDRAFT_COMPARE(setupWizard.verb(), QStringLiteral("Install"));
        setupWizard.back();
        UPDRAFT_COMPARE(setupWizard.page()->kind(), SetupPage::Folder);
    }

    void theLicenseMustBeAccepted()
    {
        REQUIRE(test::writeFile(root + "/lic/LICENSE.txt", "Do <b>no</b> harm.\n"));

        const Made made = make("lic1", "Page license \"LICENSE.txt\"\nPage instfiles\nSection \"s\"\nSectionEnd\n",
                               true, root + "/lic");
        SetupLook look(*made.session);

        REQUIRE_MESSAGE(look.text("license").startsWith("Do <b>no</b> harm."), "shown as it is, never as markup");
        REQUIRE(!look.enabled("next"));
        UPDRAFT_COMPARE(look.why(), QStringLiteral("Accept the license to go on."));
        UPDRAFT_COMPARE(QuickLook::unnamed(look.window()), QString());
        look.snap("20-license");
        look.key(Qt::Key_Space); // the box has the keyboard
        REQUIRE(look.enabled("next"));
        look.key(Qt::Key_Return);
        look.finish();
        REQUIRE_MESSAGE(look->result().ok, qPrintable(look.error()));
    }

    // Cancel during the run asks, goes on meanwhile, and what was done is undone.
    void stoppingAsksAndUndoes()
    {
        const Made made = make("stop", waiting("MB_YESNO", "IDYES"));
        SetupLook look(*made.session);

        look.next();
        UPDRAFT_TRY(look->question()->open(), 10000);
        UPDRAFT_COMPARE(look.text("scriptText"), QStringLiteral("Go <b>on</b>?"));
        look.snap("21-question");
        REQUIRE_MESSAGE((!look.shows("next") && !look.shows("back") && look.shows("cancel")),
                        "only stopping is possible");
        REQUIRE(has("stop", "first.txt"));
        REQUIRE(!look->mayClose()); // the window's own close button asks, too
        REQUIRE(look->asking());
        look->goOn();
        REQUIRE((!look->asking() && look->run()->running()));
        look->cancel();
        QuickLook::settle();
        REQUIRE(look.shows("stop"));
        look.snap("22-stop");
        REQUIRE(look.click("stop"));
        look.finish();
        REQUIRE((!look->result().ok && look->result().cancelled && look->result().rolledBack));
        UPDRAFT_COMPARE(look.title(), QStringLiteral("Not installed"));
        REQUIRE_MESSAGE(look.text("result").contains("rolled back"), qPrintable(look.text("result")));
        REQUIRE((!has("stop", "first.txt") && !has("stop", "last.txt")));
        REQUIRE(look->mayClose());
    }

    void questionsAreAnswered()
    {
        const auto ask = [&](const QString& name, const char* type, const char* standard,
                             const std::function<void(SetupLook&)>& answer)
        {
            const Made made = make(name, waiting(type, standard));
            SetupLook look(*made.session);

            look.next();
            UPDRAFT_TRY(look->question()->open(), 10000);
            QuickLook::settle();
            answer(look);
            look.finish();
            REQUIRE_MESSAGE(look->result().ok, qPrintable(look.error()));
        };

        const auto answerYes = [](SetupLook& w)
        {
            UPDRAFT_COMPARE(w->question()->answers(), QStringList({ "Yes", "No" }));
            REQUIRE(w.click("answer0"));
        };

        ask("q1", "MB_YESNO|MB_ICONQUESTION", "IDYES", answerYes);
        REQUIRE(has("q1", "yes.txt"));

        const auto answerNo = [](SetupLook& w)
        {
            REQUIRE(w.click("answer1"));
        };

        ask("q2", "MB_YESNO", "IDYES", answerNo);
        REQUIRE((!has("q2", "yes.txt") && has("q2", "last.txt")));

        const auto answerWithSpace = [](SetupLook& w)
        {
            UPDRAFT_TRY(QuickLook::item(w.window(), "answer1")->hasActiveFocus(), 2000);
            w.key(Qt::Key_Space);
        };

        ask("q3", "MB_YESNO", "IDNO",
            answerWithSpace); // /SD has the keyboard
        REQUIRE(!has("q3", "yes.txt"));

        const auto answerWithEscape = [](SetupLook& w)
        {
            UPDRAFT_TRY(QuickLook::item(w.window(), "answer0")->hasActiveFocus(), 2000);
            w.key(Qt::Key_Escape);
        };

        ask("q4", "MB_YESNO", "IDYES",
            answerWithEscape); // Escape says no
        REQUIRE(!has("q4", "yes.txt"));

        const auto answerIgnore = [](SetupLook& w)
        {
            UPDRAFT_COMPARE(w->question()->answers(), QStringList({ "Abort", "Retry", "Ignore" }));
            UPDRAFT_COMPARE(w->question()->standard(), 2);
            w->question()->answer(2);
        };

        ask("q5", "MB_ABORTRETRYIGNORE", "IDIGNORE", answerIgnore);

        // the window goes while a question is open: the run gets the standard answer and ends
        const Made made = make("q6", waiting("MB_OKCANCEL", "IDOK"));
        {
            SetupWizard wizard(*made.session, Mode::Install);

            wizard.next();
            UPDRAFT_TRY(wizard.question()->open(), 10000);
        }

        REQUIRE(!has("q6", "last.txt"));
    }

    // The numbers and words of a run, told by hand.
    void theProgressIsCounted()
    {
        const Made made = make("count", "Section \"s\"\nSectionEnd\n");
        ActivityLog log(*made.session);
        SetupRun run(*made.session, Mode::Install, &log);
        const SetupWords says(*made.session, Mode::Install);
        ProgressPage page(&run, says, nullptr);
        const RunProgress& progress = *page.progress();

        REQUIRE((progress.value() == 0 && !progress.several() && progress.package().isEmpty() &&
                 progress.step().isEmpty()));
        emit run.packages(3);
        emit run.prerequisite("vcredist-x64 14.38");
        UPDRAFT_COMPARE(progress.package(), QString::fromUtf8("Package 1 of 3 · vcredist-x64 14.38"));
        UPDRAFT_COMPARE(progress.value(), 0.0);
        emit run.line("Installing prerequisite vcredist-x64 14.38");
        emit run.prerequisite("dotnet 8.0");
        UPDRAFT_COMPARE(progress.package(), QString::fromUtf8("Package 2 of 3 · dotnet 8.0"));
        REQUIRE((progress.value() > 0.33 && progress.value() < 0.34 && progress.part() == 0));
        emit run.line("Installing prerequisite dotnet 8.0");
        emit run.step(0, 2, "File /r data");
        emit run.stepProgress(50, 100, "data/f1.bin");
        emit run.line("[1/2] File /r data");
        UPDRAFT_COMPARE(progress.package(), QString::fromUtf8("Package 3 of 3 · Model"));
        UPDRAFT_COMPARE(progress.step(), QString::fromUtf8("Step 1 of 2 · data/f1.bin · 50%"));
        REQUIRE(
            (progress.part() > 0.24 && progress.part() < 0.26 && progress.value() > 0.74 && progress.value() < 0.76));

        auto stage = QuickLook::stage("Updraft.Setup", "ProgressView", QSize(560, 262),
                                      { { "page", QVariant::fromValue(&page) }, { "log", QVariant::fromValue(&log) } });

        REQUIRE((QuickLook::item(stage.get(), "progress:overall") && QuickLook::item(stage.get(), "progress:stepBar")));
        UPDRAFT_COMPARE(QuickLook::unnamed(stage.get()), QString());

        QQuickWindow* shown = stage.get();

        auto onChanged = [shown]
        {
            shown->setColor(quick_style::Theme::instance()->page());
        };

        connect(quick_style::Theme::instance(), &quick_style::Theme::changed, shown, std::move(onChanged));
        QuickLook::snapBoth(shown, "04-progress");
    }

    // Bundled installers come first: one bar for everything, one for the package at hand.
    void severalPackagesHaveTwoBars()
    {
        REQUIRE(test::writeFile(root + "/two/vc.exe", "MZ fake"));
        REQUIRE(test::writeFile(root + "/packages/sys/prereqs.json", R"({"free_bytes": 40000000000, "commands": {}})"));

        QByteArray body = waiting("MB_OK", "IDOK");

        body.prepend("Requires runtime vcredist-x64 \"14.38\" /installer \"vc.exe\" /args \"/quiet\"\n");

        const Made made = make("packages", body, false, root + "/two");
        SetupLook look(*made.session);

        look.next();
        UPDRAFT_TRY(look->question()->open() || look->finished(), 10000);
        REQUIRE_MESSAGE(!look->finished(), qPrintable(look.error()));

        auto* progress = look->current<ProgressPage>()->progress();

        REQUIRE(progress->several());
        UPDRAFT_COMPARE(progress->package(), QString::fromUtf8("Package 2 of 2 · Model"));
        REQUIRE_MESSAGE(progress->value() >= 0.5, "the first package is done");
        REQUIRE(progress->value() > progress->part() / 2);
        REQUIRE((look.shows("progress:stepBar") && look.shows("progress:overall")));
        UPDRAFT_COMPARE(QuickLook::unnamed(look.window()), QString());
        look->question()->answer(0);
        look.finish();
        REQUIRE_MESSAGE(look->result().ok, qPrintable(look.error()));
        UPDRAFT_COMPARE(progress->value(), 1.0);
    }

    // The script's own check runs once the typing has stopped, and never keeps Next from being pressed.
    void theScriptChecksAsOneTypes()
    {
        const Made made = make(
            "check",
            "Var PORT\nVar MODE\nPage custom \"p\" \"P\" /validate V\nField text PORT \"Port:\" \"80\" /required /pattern \"^[0-9]+$$\"\n"
            "Field radio MODE \"Mode\" \"a\" /options \"a|b\"\nPageEnd\nPage instfiles\n"
            "Function V\n${If} $PORT > 100\nAbort \"too <i>high</i>\"\n${EndIf}\nFunctionEnd\nSection \"s\"\nFileWrite \"$INSTDIR/a.txt\" \"$PORT$MODE\"\nSectionEnd\n");
        SetupLook look(*made.session);

        look.type("field:PORT", "");
        UPDRAFT_COMPARE(look.problems(), QStringList{ "Port is required" });
        look.type("field:PORT", "101");
        REQUIRE(look.problems().isEmpty());
        UPDRAFT_TRY_COMPARE(look.text("pageProblem"), QStringLiteral("too <i>high</i>"), 3000);
        REQUIRE(look.enabled("next"));
        look.next();
        UPDRAFT_COMPARE(look.title(), QStringLiteral("P"));
        look.type("field:PORT", "7");
        REQUIRE(look.click("field:MODE:b"));
        REQUIRE((look.ticked("field:MODE:b") && !look.ticked("field:MODE:a")));
        UPDRAFT_COMPARE(QuickLook::unnamed(look.window()), QString());
        look.snap("23-fields");
        look.next();
        look.finish();
        REQUIRE_MESSAGE(look->result().ok, qPrintable(look.error()));
        UPDRAFT_COMPARE(test::readAll(root + "/check/inst/a.txt"), QByteArray("7b"));
    }

    void theOutcomeIsSaid()
    {
        const Made made = make("words", "Section \"s\"\nSectionEnd\n");

        const auto outcome = [&](Mode mode, bool ok)
        {
            return SetupWords(*made.session, mode).outcome(ok);
        };

        UPDRAFT_COMPARE(outcome(Mode::Install, true) + '|' + outcome(Mode::Install, false),
                        QStringLiteral("Installed|Not installed"));
        UPDRAFT_COMPARE(outcome(Mode::Uninstall, true) + '|' + outcome(Mode::Uninstall, false),
                        QStringLiteral("Removed|Not removed"));
        UPDRAFT_COMPARE(outcome(Mode::Modify, true) + '|' + outcome(Mode::Modify, false),
                        QStringLiteral("Changed|Not changed"));
        UPDRAFT_COMPARE(outcome(Mode::Repair, true) + '|' + outcome(Mode::Repair, false),
                        QStringLiteral("Repaired|Not repaired"));
        UPDRAFT_COMPARE(SetupWords(*made.session, Mode::Uninstall).verb(), QStringLiteral("Remove"));
    }

    void anUninstallFromTheWindow()
    {
        const Made made =
            make("gone", "Page welcome\nSection \"s\"\nCreateDirectory \"$INSTDIR/d\"\nSectionEnd\n", true);
        uds::Host quiet;

        REQUIRE(made.session->install(&quiet).ok);

        SetupOptions options = made.options;
        options.uninstall = true;
        SetupSession session(options);
        std::string why;

        REQUIRE_MESSAGE(session.loadInstalled(options.instDir, &why), why.c_str());

        SetupLook look(session, Mode::Uninstall);

        UPDRAFT_COMPARE(look.title(), QStringLiteral("Uninstall Model"));
        UPDRAFT_COMPARE(look.window()->title(), QStringLiteral("Model Uninstall"));
        UPDRAFT_COMPARE(look.text("next"), QStringLiteral("Remove"));
        look.snap("24-uninstall");
        look.next();
        look.finish();
        REQUIRE_MESSAGE(look->result().ok, qPrintable(look.error()));
        UPDRAFT_COMPARE(look.title(), QStringLiteral("Removed"));
        REQUIRE(!has("gone", "d"));
    }

    // Every source text the wizard has is in every catalog.
    void everyTextIsTranslated()
    {
        const Made made = make("words2", "Section \"s\"\nSectionEnd\n");
        for (const QString& lang : { QStringLiteral("de"), QStringLiteral("fr"), QStringLiteral("es") })
        {
            REQUIRE(Translations::install(lang));
            REQUIRE(SetupWords(*made.session, Mode::Install).outcome(false) != "Not installed");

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
        quick_style::Engine own;
        quick_style::Engine other;

        Theme::brand(&own, QColor("#fef08a")); // a yellow nobody could read on white

        Theme* branded = Theme::create(&own, &own);
        Theme* shared = Theme::create(&other, &other);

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
