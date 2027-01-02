// The script IDE's window: the editor with .uds words and problems, a page designed with the mouse and with the
// keyboard alone, requirements, preview, build and the questions. What is decided behind it: tst_ide_desk.
// UPDRAFT_SCREENSHOTS=<dir> saves every window in light and dark mode, at its normal and its smallest size.
#include "../support/QtTestUtil.h"
#include "../support/QuickLook.h"
#include "IdeScripts.h"
#include "IdeUiBench.h"
#include "support/Test.h"
#include "updraft/base/Platform.h"
#include "updraft/ide_ui/IdeWindow.h"
#include "updraft/setup_ui/SetupWindow.h"

#include <QCursor>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>

#include <filesystem>

using namespace updraft;
using ide_ui::IdeDesk;
using ide_ui::IdeWindow;
using test::kForm;
using test::QuickLook;
using test::readAll;
using test::writeFile;

class TstIdeUi
{
public:
    void aNewScriptIsReadyToWrite()
    {
        IdeWindow ide;

        ide.show();

        QQuickWindow* window = ide.window();

        UPDRAFT_TRY(window->isActive(), 5000);
        UPDRAFT_COMPARE(QuickLook::text(window, "count"), QString("No problems"));
        REQUIRE(QuickLook::item(window, "problems") == nullptr); // nothing to list: the room is the script's
        REQUIRE((window->minimumHeight() <= 600 && window->minimumWidth() <= 1000));
        REQUIRE(QuickLook::item(window, "script")->hasActiveFocus());
        QuickLook::snapBoth(window, "ide-01-new");
    }

    void problemsAreListedAndUnderlined()
    {
        IdeUiBench bench;

        bench.toEnd(19);
        bench.key(Qt::Key_Return);
        bench.type("Bogus");
        bench.key(Qt::Key_Escape);
        UPDRAFT_TRY(QuickLook::text(bench.w, "count") == u"1 problem", 5000); // by itself, when typing stops
        REQUIRE(bench.item("problem0"));

        const auto* doc = bench.d.text()->editor();

        REQUIRE(!doc->problemAt(int(bench.text().indexOf("Bogus")) + 1).isEmpty());
        bench.d.goToLine(1);
        bench.click("problem0");
        UPDRAFT_COMPARE(QuickLook::text(bench.w, "position"), QString("Line 20, column 1"));
        REQUIRE(bench.has("script"));
        bench.snap("ide-03-problem", true);
        bench.click("preview");
        REQUIRE(bench.ide.preview() == nullptr);
        REQUIRE(QuickLook::text(bench.w, "bannerText").startsWith("Can't preview"));
    }

    void wordsAreCompleted()
    {
        IdeUiBench bench("Product \"a\"\nVar COLOR\nSection \"S\"\n  \nSectionEnd\n");

        bench.toEnd(4);
        bench.type("DetailPrint \"$CO");
        bench.d.text()->editor()->complete();
        bench.key(Qt::Key_Return);
        REQUIRE(bench.text().contains("DetailPrint \"$COLOR"));
        bench.key(Qt::Key_End);
        bench.key(Qt::Key_Return);
        bench.type("fil");
        bench.key(Qt::Key_Escape);
        bench.d.text()->editor()->complete();
        bench.snap("ide-09-completion");
        bench.key(Qt::Key_Return);
        REQUIRE_MESSAGE(bench.text().contains("\n  File"), qPrintable(bench.text()));
    }

    // While typing nothing is picked: Return is a new line, Tab takes the first word.
    void wordsAreOfferedWhileTyping()
    {
        IdeUiBench bench("Product \"a\"\nVar COLOR\nSection \"S\"\n  \nSectionEnd\n");
        const auto* doc = bench.d.text()->editor();

        bench.toEnd(4);
        bench.type("F");
        REQUIRE(doc->words().isEmpty());
        bench.type("ile");
        REQUIRE((!doc->words().isEmpty() && doc->choice() == -1));
        bench.key(Qt::Key_Return);
        REQUIRE((doc->words().isEmpty() && bench.text().contains("  File\n  \nSectionEnd")));
        bench.type("DetailP");
        bench.key(Qt::Key_Tab);
        REQUIRE_MESSAGE(bench.text().contains("  DetailPrint\nSectionEnd"), qPrintable(bench.text()));
        bench.type(" \"$");
        REQUIRE(!doc->words().isEmpty());
        bench.type("co");
        bench.key(Qt::Key_Down);
        bench.key(Qt::Key_Return);
        REQUIRE_MESSAGE(bench.text().contains("DetailPrint \"$COLOR"), qPrintable(bench.text()));
    }

    void wordsAreFoundAndReplaced()
    {
        IdeUiBench bench;

        bench.key(Qt::Key_F, Qt::ControlModifier);
        REQUIRE(bench.has("findWhat"));
        bench.type("DETAIL");
        bench.key(Qt::Key_Return);
        REQUIRE(!QuickLook::text(bench.w, "findSaid").isEmpty());
        bench.key(Qt::Key_F, Qt::ControlModifier | Qt::AltModifier);
        bench.fill("findWhat", "form.uds-not-there");
        bench.snap("ide-10-find", true);
        bench.fill("findWhat", "DETAIL");
        bench.click("replaceWith");
        bench.type("MOREOVER");
        bench.click("findCase");
        bench.click("replaceAll");
        REQUIRE((bench.text().contains("Var MOREOVER\n") && bench.text().contains("Field text MOREOVER \"Detail\"")));
        bench.key(Qt::Key_Escape);
        REQUIRE((!bench.item("findWhat") && bench.has("script")));
        bench.key(Qt::Key_L, Qt::ControlModifier);
        UPDRAFT_TRY(bench.has("line"), 3000);
        bench.type("99");
        REQUIRE(!QuickLook::enabled(bench.w, "yes"));
        bench.snap("ide-11-line");
        bench.fill("line", "9");
        bench.key(Qt::Key_Return);
        UPDRAFT_TRY(QuickLook::text(bench.w, "position") == u"Line 9, column 1", 3000);
        bench.key(Qt::Key_Slash, Qt::ControlModifier);
        REQUIRE(bench.text().contains("\n; Page custom"));
    }

    // Leaving a property writes it into the script, which draws the page anew: the click that left it still counts.
    void aClickOnAnotherFieldKeepsWhatWasTyped()
    {
        IdeUiBench bench;

        bench.click("page0");
        UPDRAFT_COMPARE(QuickLook::text(bench.w, "kind"), QString("Text"));
        bench.fill("field0", "Nickname");
        bench.click("row1");
        REQUIRE(bench.text().contains("WHO \"Nickname\""));
        UPDRAFT_COMPARE(bench.d.pages()->picked(), 1);
        UPDRAFT_COMPARE(QuickLook::text(bench.w, "field0"), QString("More"));
        REQUIRE(bench.has("canvas"));
        bench.key(Qt::Key_Down);
        UPDRAFT_COMPARE(bench.d.pages()->picked(), 2);
        bench.key(Qt::Key_Delete);
        UPDRAFT_COMPARE(bench.d.pages()->rows().size(), 2);
        REQUIRE(!bench.text().contains("DETAIL"));
        bench.click("asScript");
        REQUIRE(bench.has("script"));
        bench.key(Qt::Key_Z, Qt::ControlModifier);
        UPDRAFT_TRY(bench.d.pages()->rows().size() == 3, 3000);
    }

    // A page made without touching the mouse.
    void aPageIsDesignedByKeyboard()
    {
        IdeUiBench bench;

        bench.page();
        REQUIRE(bench.has("canvas"));
        bench.key(Qt::Key_Return); // to its properties
        REQUIRE(bench.has("field0"));
        bench.key(Qt::Key_A, Qt::ControlModifier);
        bench.type("Who");
        bench.key(Qt::Key_Tab);
        REQUIRE(bench.text().contains("WHO \"Who\""));

        QQuickItem* add = bench.item("addField");

        add->forceActiveFocus(Qt::TabFocusReason);
        bench.key(Qt::Key_Space);
        UPDRAFT_TRY(bench.item("add-radio"), 3000);

        for (int i = 0; i < 5; ++i)
        {
            bench.key(Qt::Key_Down);
        }

        bench.key(Qt::Key_Return);
        UPDRAFT_TRY(bench.d.pages()->rows().size() == 4, 3000);
        UPDRAFT_TRY(bench.has("field0"), 3000); // its label comes next
        bench.type("Colour");
        bench.key(Qt::Key_Escape); // not after all
        UPDRAFT_COMPARE(bench.d.pages()->field()->label(), QString("New choice"));
        REQUIRE(bench.has("canvas"));
        bench.key(Qt::Key_Up, Qt::AltModifier);
        UPDRAFT_COMPARE(bench.d.pages()->picked(), 2);
        bench.key(Qt::Key_Down, Qt::AltModifier);
        UPDRAFT_COMPARE(bench.d.pages()->picked(), 3);
        UPDRAFT_COMPARE(QuickLook::text(bench.w, "count"), QString("No problems"));
    }

    void aFieldIsDragged()
    {
        IdeUiBench bench;

        bench.page();

        for (const char* kind : { "dir", "combo" })
        {
            bench.d.pages()->addField(QLatin1String(kind));
        }

        test::Wait::wait(80);
        bench.snap("ide-02-form", true);

        const QPoint from = bench.middle("row4");
        const QPoint to = bench.middle("row0");

        QTest::mousePress(bench.w, Qt::LeftButton, {}, from);
        QTest::mouseMove(bench.w, from - QPoint(0, 20));
        QTest::mouseMove(bench.w, to);
        QuickLook::settle();
        bench.snap("ide-02-drag");
        QTest::mouseRelease(bench.w, Qt::LeftButton, {}, to);
        QuickLook::settle();
        UPDRAFT_COMPARE(bench.d.pages()->picked(), 0);
        UPDRAFT_COMPARE(QuickLook::text(bench.w, "kind"), QString("Dropdown"));
        REQUIRE(bench.text().indexOf("Field combo") < bench.text().indexOf("Field text WHO"));
        UPDRAFT_COMPARE(QuickLook::text(bench.w, "count"), QString("No problems"));
    }

    // The page stands in a picture of the wizard, drawn by the wizard's own views: its controls take no part.
    void thePageLooksLikeTheWizard()
    {
        IdeUiBench bench;

        bench.page();
        UPDRAFT_COMPARE(QuickLook::text(bench.w, "caption"), QString("Form Setup"));
        UPDRAFT_COMPARE(QuickLook::text(bench.w, "heading"), QString("Options"));
        REQUIRE(bench.item("field:WHO"));
        bench.click("field:WHO");
        REQUIRE(bench.has("canvas")); // not into it
        bench.type("x");
        UPDRAFT_COMPARE(QuickLook::text(bench.w, "field:WHO"), QString("anon"));

        for (int i = 0; i < 40; ++i)
        {
            // nor by Tab
            bench.key(Qt::Key_Tab);

            const QQuickItem* at = bench.w->activeFocusItem();

            REQUIRE((!at || !at->objectName().startsWith("field:")));
        }

        bench.fill("pageTitle", "About $NAME");
        bench.key(Qt::Key_Return);
        UPDRAFT_COMPARE(QuickLook::text(bench.w, "heading"), QString("About Form"));
        bench.fill("field1", "INSTDIR");
        REQUIRE(bench.item("field1")->property("wrong").toBool());
        bench.snap("ide-04-refused");
    }

    void requirementsAreFilledIn()
    {
        IdeUiBench bench;

        bench.click("needs-place");
        bench.click("on-macos");
        bench.fill("least-macos", "12");
        bench.fill("least-memory", "lots");
        REQUIRE(QuickLook::text(bench.w, "problem-memory").contains("takes one size"));
        bench.snap("ide-05-requirements-wrong");
        bench.fill("least-memory", "4 GB");
        bench.click("addNeed");
        bench.click("runtime3");
        UPDRAFT_TRY(bench.has("least-2"), 3000); // what comes next is typed at once
        bench.type("8.0");
        bench.click("addNeed");
        bench.click("otherProgram");
        UPDRAFT_TRY(bench.has("name-3"), 3000);
        bench.type("python3");
        bench.key(Qt::Key_Tab);
        REQUIRE(bench.has("least-3")); // the rows are the same ones
        bench.type("3.10");
        bench.key(Qt::Key_Return);
        REQUIRE_MESSAGE(
            bench.text().contains(
                "Requires os \"macos>=12\"\nRequires memory \"4 GB\"\nRequires runtime dotnet 8.0\nRequires command \"python3>=3.10\"\n"),
            qPrintable(bench.text()));
        bench.snap("ide-05-requirements", true);

        QSignalSpy checked(bench.d.needs(), &ide_ui::NeedsForm::checked);

        bench.click("checkHere");
        REQUIRE((!checked.isEmpty() || checked.wait(20000)));
        REQUIRE(bench.item("results"));
        bench.snap("ide-06-checked");
        bench.click("remove-3");
        REQUIRE(!bench.text().contains("python3"));
    }

    void thePreviewInstallsNothing()
    {
        QByteArray needy(kForm);

        needy.replace("Page welcome", "Requires command \"no-such-program-here\"\nPage welcome");

        IdeUiBench bench(needy.constData());
        const QString inst = QString::fromStdString(base::Platform::homeDir()) + "/Applications/Form";

        bench.click("preview");
        REQUIRE_MESSAGE(bench.ide.preview(), qPrintable(bench.d.message()));

        setup_ui::SetupWizard* wizard = bench.ide.preview()->wizard();

        REQUIRE(bench.ide.preview()->window()->title().contains("nothing is installed"));

        QSignalSpy ran(wizard->run(), &setup_ui::SetupRun::ended);

        for (int i = 0; i < 6 && ran.isEmpty(); ++i)
        {
            wizard->next();

            if (i == 0)
            {
                QuickLook::snapBoth(bench.ide.preview()->window(), "ide-07-preview");
            }

            QTest::qWait(50);
        }

        REQUIRE((!ran.isEmpty() || ran.wait(20000)));
        REQUIRE(ran.first().first().toBool());
        REQUIRE(!QFileInfo::exists(inst));
        bench.d.preview(); // again: the first one is gone
        REQUIRE((bench.ide.preview() && bench.ide.preview()->window()->isVisible() && !bench.d.modified()));
        bench.w->close(); // it goes with its script
        REQUIRE(!bench.ide.preview()->window()->isVisible());
    }

    void aPackageIsBuilt()
    {
        IdeUiBench bench;

        REQUIRE(QDir(bench.dir.path()).mkpath("files"));

        QByteArray big(24 * 1024 * 1024, Qt::Uninitialized);

        quint32 x = 1;
        for (char& c : big)
        {
            x = x * 1664525u + 1013904223u;
            c = char(x >> 24);
        }

        REQUIRE(writeFile(bench.dir.filePath("files/app.bin"), big));

        if (!qEnvironmentVariableIsEmpty("UPDRAFT_SCREENSHOTS")) // long enough for a picture
        {
            for (int i = 0; i < 80; ++i)
            {
                std::filesystem::create_hard_link(bench.dir.filePath("files/app.bin").toStdString(),
                                                  bench.dir.filePath("files/%1.bin").arg(i).toStdString());
            }
        }

        bench.click("build");
        UPDRAFT_TRY(bench.has("payload"), 3000);
        UPDRAFT_COMPARE(QuickLook::text(bench.w, "why"), QString("Choose the files folder"));
        REQUIRE(!QuickLook::enabled(bench.w, "yes"));
        bench.type("nowhere");
        bench.snap("ide-08-build-wrong");
        bench.chosen = bench.dir.filePath("files");
        bench.click("choose-payload");
        bench.chosen = bench.dir.filePath("out");
        bench.click("choose-output");
        bench.snap("ide-08-build", true);
        UPDRAFT_COMPARE(QuickLook::unnamed(bench.w), QString());

        QSignalSpy built(&bench.d, &IdeDesk::built);
        bool couldStop = false; // noted as it happens: on a busy computer the build is over before a wait looks again

        const auto onProgress = [&]
        {
            couldStop = couldStop || (bench.d.building() && bench.d.progress() > 0 && bench.has("stop"));
        };

        const auto noting = QObject::connect(&bench.d, &IdeDesk::progressChanged, &bench.d, onProgress);

        bench.click("yes");
        UPDRAFT_TRY(couldStop, 30000);
        QObject::disconnect(noting);
        bench.snap("ide-08-building");
        REQUIRE((!built.isEmpty() || built.wait(120000)));
        REQUIRE_MESSAGE(QuickLook::text(bench.w, "bannerText").startsWith("Built form-1.0.0-"),
                        qPrintable(bench.d.message()));
        bench.snap("ide-08-built", true);

        QUrl shown;

        const auto show = [&](const QUrl& u)
        {
            shown = u;
        };

        bench.d.setShow(show);
        bench.click("bannerAction");
        UPDRAFT_COMPARE(shown.toLocalFile(), bench.dir.filePath("out"));

        const QString file = built.first().first().toString();
        const QDateTime then = QFileInfo(file).lastModified();

        bench.click("build");
        UPDRAFT_TRY(QuickLook::text(bench.w, "yes") == u"Build…", 3000);
        bench.click("yes");
        UPDRAFT_TRY(QuickLook::text(bench.w, "yes") == u"Replace", 3000);
        UPDRAFT_TRY(bench.has("no"), 3000); // the keyboard is on Cancel
        bench.snap("ide-08-replace");
        bench.key(Qt::Key_Escape);
        UPDRAFT_TRY(QuickLook::text(bench.w, "yes") == u"Build…", 3000); // back to where it was asked
        bench.key(Qt::Key_Escape);
        UPDRAFT_TRY(!bench.item("payload"), 3000);
        UPDRAFT_COMPARE(QFileInfo(file).lastModified(), then);
    }

    void closingAsksAboutUnsavedText()
    {
        IdeUiBench bench;

        bench.page();
        bench.fill("field0", "Edited"); // not left yet
        bench.w->close();
        REQUIRE(bench.w->isVisible());
        UPDRAFT_TRY(QuickLook::text(bench.w, "yes") == u"Save", 3000);
        bench.snap("ide-12-unsaved");
        bench.key(Qt::Key_Escape);
        UPDRAFT_TRY(!bench.item("yes"), 3000);
        REQUIRE((bench.w->isVisible() && bench.d.modified()));
        REQUIRE(bench.item("unsaved0"));
        bench.w->close();
        UPDRAFT_TRY(bench.item("yes"), 3000);
        bench.click("yes");
        UPDRAFT_TRY(!bench.w->isVisible(), 3000);
        REQUIRE(readAll(bench.dir.filePath("form.uds")).contains("\"Edited\""));
        bench.ide.show();
        UPDRAFT_TRY(bench.w->isActive(), 3000);
        bench.fill("field0", "Thrown away");
        bench.w->close();
        UPDRAFT_TRY(bench.item("link"), 3000);
        bench.click("link");
        UPDRAFT_TRY(!bench.w->isVisible(), 3000);
        REQUIRE((bench.text().contains("\"Edited\"") && !bench.d.modified()));
    }

    void everyScriptHasItsTab()
    {
        IdeUiBench bench;

        REQUIRE(writeFile(bench.dir.filePath("second.uds"), "Product \"second\"\nName \"Second\"\n"));
        bench.toEnd(1);
        bench.type(" ; mine");
        REQUIRE(bench.item("unsaved0"));
        bench.chosen = bench.dir.filePath("second.uds");
        bench.key(Qt::Key_O, Qt::ControlModifier);
        UPDRAFT_TRY(bench.item("tab1"), 3000);
        REQUIRE((bench.has("script") && bench.ide.desk()->name() == "second.uds" &&
                 bench.w->title().startsWith("second.uds")));
        bench.key(Qt::Key_End);
        bench.type(" ; other");
        REQUIRE((bench.ide.desk()->text()->text().startsWith("Product \"second\" ; other") &&
                 !bench.text().contains("other")));
        bench.click("newTab");
        REQUIRE((bench.ide.tabs()->rowCount() == 3 && bench.has("script")));
        bench.key(Qt::Key_N, Qt::ControlModifier);
        UPDRAFT_COMPARE(bench.w->title(), QString::fromUtf8("Untitled 2 – Updraft IDE")); // as its tab says
        bench.key(Qt::Key_W, Qt::ControlModifier);
        bench.snap("ide-16-tabs", true);
        UPDRAFT_COMPARE(QuickLook::unnamed(bench.w), QString());
        bench.click("tab0"); // as it was left: its line, and what can be undone
        REQUIRE((bench.ide.desk() == &bench.d && bench.has("script")));
        UPDRAFT_COMPARE(QuickLook::text(bench.w, "position").section(',', 0, 0), QString("Line 1"));
        bench.key(Qt::Key_Z, Qt::ControlModifier);
        REQUIRE((!bench.text().contains("; mine") && bench.ide.tabs()->at(1)->text()->text().contains("; other")));
        bench.page(); // each has its own place, too
#ifdef Q_OS_MACOS
        bench.key(Qt::Key_Tab, Qt::MetaModifier);
        UPDRAFT_COMPARE(bench.ide.tabs()->current(), 1);
        bench.key(Qt::Key_Backtab, Qt::MetaModifier | Qt::ShiftModifier);
        UPDRAFT_COMPARE(bench.ide.tabs()->current(), 0);
#else
        bench.key(Qt::Key_Tab, Qt::ControlModifier);
        UPDRAFT_COMPARE(bench.ide.tabs()->current(), 1);
        bench.key(Qt::Key_Backtab, Qt::ControlModifier | Qt::ShiftModifier);
        UPDRAFT_COMPARE(bench.ide.tabs()->current(), 0);
#endif
        REQUIRE(bench.has("canvas"));
        REQUIRE(QuickLook::press(bench.w, "tab1")); // as a screen reader does
        REQUIRE(bench.has("script"));
        bench.key(Qt::Key_W, Qt::ControlModifier); // it has changes
        UPDRAFT_TRY(bench.item("link"), 3000);
        bench.snap("ide-16-tab-unsaved");
        bench.click("link");
        UPDRAFT_TRY(bench.ide.tabs()->rowCount() == 2, 3000);
        REQUIRE(bench.w->isVisible());
        bench.click("closeTab1"); // nothing in it
        UPDRAFT_COMPARE(bench.ide.tabs()->rowCount(), 1);

        for (int i = 0; i < 12; ++i)
        {
            bench.ide.tabs()->startNew(); // more than fit
        }

        test::Wait::wait(80);
        bench.snap("ide-16-tabs-many", true);

        const QQuickItem* last = bench.item("tab12");

        REQUIRE((last && last->mapToScene(QPointF(last->width(), 0)).x() <= bench.w->width()));
        bench.w->close();
        UPDRAFT_TRY(!bench.w->isVisible(), 3000);
    }

    void everyControlHasAName()
    {
        IdeUiBench bench;

        UPDRAFT_COMPARE(QuickLook::unnamed(bench.w), QString());
        bench.click("open");
        UPDRAFT_TRY(bench.item("chooseFile"), 3000);
        bench.snap("ide-13-open");
        bench.key(Qt::Key_Escape);
        UPDRAFT_TRY(!bench.item("chooseFile"), 3000);
        bench.click("more");
        UPDRAFT_TRY(bench.item("new"), 3000);
        bench.snap("ide-13-more");
        bench.key(Qt::Key_Escape);
        bench.d.pages()->addField("combo");
        bench.d.pages()->addField("check");

        for (const auto place : { IdeDesk::Pages, IdeDesk::Needs })
        {
            place == IdeDesk::Pages ? bench.d.showPage(0) : bench.d.showNeeds();
            test::Wait::wait(60);
            UPDRAFT_COMPARE(QuickLook::unnamed(bench.w), QString());
        }

        bench.ide.tabs()->startNew();
        bench.ide.desk()->addPage();
        QuickLook::settle();
        bench.click("removePage");
        REQUIRE(bench.item("emptyAction"));
        bench.snap("ide-14-no-page");

        for (const char* name : { "integrated-app/integrated.uds", "hello-app/hello.uds" })
        {
            bench.ide.tabs()->open(QStringLiteral(UPDRAFT_EXAMPLES_DIR "/") + QLatin1String(name));
            test::Wait::wait(60);
            bench.snap(qPrintable(QStringLiteral("ide-15-") + QString(name).section('/', 0, 0)));
        }
    }
};

UPDRAFT_CASE(TstIdeUi, aNewScriptIsReadyToWrite)
UPDRAFT_CASE(TstIdeUi, problemsAreListedAndUnderlined)
UPDRAFT_CASE(TstIdeUi, wordsAreCompleted)
UPDRAFT_CASE(TstIdeUi, wordsAreOfferedWhileTyping)
UPDRAFT_CASE(TstIdeUi, wordsAreFoundAndReplaced)
UPDRAFT_CASE(TstIdeUi, aClickOnAnotherFieldKeepsWhatWasTyped)
UPDRAFT_CASE(TstIdeUi, aPageIsDesignedByKeyboard)
UPDRAFT_CASE(TstIdeUi, aFieldIsDragged)
UPDRAFT_CASE(TstIdeUi, thePageLooksLikeTheWizard)
UPDRAFT_CASE(TstIdeUi, requirementsAreFilledIn)
UPDRAFT_CASE(TstIdeUi, thePreviewInstallsNothing)
UPDRAFT_CASE(TstIdeUi, aPackageIsBuilt)
UPDRAFT_CASE(TstIdeUi, closingAsksAboutUnsavedText)
UPDRAFT_CASE(TstIdeUi, everyScriptHasItsTab)
UPDRAFT_CASE(TstIdeUi, everyControlHasAName)
