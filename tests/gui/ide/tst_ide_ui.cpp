// The script IDE's window: the editor with .uds words and problems, a page designed with the mouse and with the keyboard alone,
// requirements, preview, build and the questions. What is decided behind it: tst_ide_desk. UPDRAFT_SCREENSHOTS=<dir> saves
// every window in light and dark mode, at its normal and its smallest size.
#include "../support/QtTestUtil.h"
#include "../support/QuickLook.h"
#include "IdeScripts.h"

#include "updraft/base/Platform.h"
#include "updraft/ide_ui/IdeWindow.h"
#include "updraft/setup_ui/SetupWindow.h"

#include <QCursor>
#include <QGuiApplication>
#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>

#include <filesystem>

using namespace updraft;
using ide_ui::FieldForm;
using ide_ui::FileAsk;
using ide_ui::IdeDesk;
using ide_ui::IdeWindow;
using test::kForm;
using test::QuickLook;
using test::readAll;
using test::writeFile;

namespace
{

struct Bench
{
    QTemporaryDir dir;
    QSettings settings{ dir.filePath("s.ini"), QSettings::IniFormat };
    IdeWindow ide{ &settings };
    IdeDesk& d = *ide.desk();
    QQuickWindow* w = ide.window();
    QString chosen;

    explicit Bench(const char* script = kForm)
    {
        ide.tabs()->setAsk(
            [this](FileAsk::For, const QString&, const QString&)
            {
                return chosen;
            });
        REQUIRE(writeFile(dir.filePath("form.uds"), QByteArray(script)));
        ide.tabs()->open(dir.filePath("form.uds"));
        ide.show();
        UPDRAFT_TRY(w->isActive(), 5000);

        if (QGuiApplication::platformName() == "offscreen")
        {
            QCursor::setPos(w->mapToGlobal(QPoint(500, 300)));
        }

        QTest::mouseMove(w, { 500, 300 }); // off the first tab, whose tip would be in the pictures
    }

    QString text() { return d.text()->text(); }

    void key(int k, Qt::KeyboardModifiers m = {}) const
    {
        QTest::keyClick(w, Qt::Key(k), m);
        QuickLook::settle();
    }

    void type(const char* s) const
    {
        for (; *s; ++s)
        {
            QTest::keyClick(w, *s);
        }

        QuickLook::settle();
    }

    void click(const char* name) const { REQUIRE_MESSAGE(QuickLook::click(w, QLatin1String(name)), name); }

    // into a field, in place of what is there; it stays in it
    void fill(const char* name, const char* text) const
    {
        click(name);
        key(Qt::Key_A, Qt::ControlModifier);
        type(text);
    }

    QQuickItem* item(const char* name) const { return QuickLook::item(w, QLatin1String(name)); }

    bool has(const char* name) const { return item(name) && item(name)->hasActiveFocus(); }

    void page()
    {
        d.showPage(0);
        QuickLook::settle();
    }

    void toEnd(int line)
    {
        d.goToLine(line);
        key(Qt::Key_End);
    }

    QPoint middle(const char* name) const
    {
        const QQuickItem* i = item(name);
        return i->mapToScene(QPointF(i->width() / 2, i->height() / 2)).toPoint();
    }

    void snap(const char* name, bool small = false) const
    {
        QuickLook::snapBoth(w, QLatin1String(name));

        if (!small)
        {
            return;
        }

        const QSize was = w->size();
        w->resize(w->minimumSize());
        test::Wait::wait(80);
        QuickLook::snapBoth(w, QLatin1String(name) + QStringLiteral("-small"));
        w->resize(was);
        test::Wait::wait(80);
    }
};

} // namespace

class TstIdeUi
{
public:
    void aNewScriptIsReadyToWrite()
    {
        IdeWindow ide;
        ide.show();
        QQuickWindow* w = ide.window();
        UPDRAFT_TRY(w->isActive(), 5000);
        UPDRAFT_COMPARE(QuickLook::text(w, "count"), QString("No problems"));
        REQUIRE(QuickLook::item(w, "problems") == nullptr); // nothing to list: the room is the script's
        REQUIRE((w->minimumHeight() <= 600 && w->minimumWidth() <= 1000));
        REQUIRE(QuickLook::item(w, "script")->hasActiveFocus());
        QuickLook::snapBoth(w, "ide-01-new");
    }

    void problemsAreListedAndUnderlined()
    {
        Bench b;
        b.toEnd(19);
        b.key(Qt::Key_Return);
        b.type("Bogus");
        b.key(Qt::Key_Escape);
        UPDRAFT_TRY(QuickLook::text(b.w, "count") == u"1 problem", 5000); // by itself, when typing stops
        REQUIRE(b.item("problem0"));
        const auto* doc = b.d.text()->editor();
        REQUIRE(!doc->problemAt(int(b.text().indexOf("Bogus")) + 1).isEmpty());
        b.d.goToLine(1);
        b.click("problem0");
        UPDRAFT_COMPARE(QuickLook::text(b.w, "position"), QString("Line 20, column 1"));
        REQUIRE(b.has("script"));
        b.snap("ide-03-problem", true);
        b.click("preview");
        REQUIRE(b.ide.preview() == nullptr);
        REQUIRE(QuickLook::text(b.w, "bannerText").startsWith("Can't preview"));
    }

    void wordsAreCompleted()
    {
        Bench b("Product \"a\"\nVar COLOR\nSection \"S\"\n  \nSectionEnd\n");
        b.toEnd(4);
        b.type("DetailPrint \"$CO");
        b.d.text()->editor()->complete();
        b.key(Qt::Key_Return);
        REQUIRE(b.text().contains("DetailPrint \"$COLOR"));
        b.key(Qt::Key_End);
        b.key(Qt::Key_Return);
        b.type("fil");
        b.key(Qt::Key_Escape);
        b.d.text()->editor()->complete();
        b.snap("ide-09-completion");
        b.key(Qt::Key_Return);
        REQUIRE_MESSAGE(b.text().contains("\n  File"), qPrintable(b.text()));
    }

    // While typing nothing is picked: Return is a new line, Tab takes the first word.
    void wordsAreOfferedWhileTyping()
    {
        Bench b("Product \"a\"\nVar COLOR\nSection \"S\"\n  \nSectionEnd\n");
        const auto* doc = b.d.text()->editor();
        b.toEnd(4);
        b.type("F");
        REQUIRE(doc->words().isEmpty());
        b.type("ile");
        REQUIRE((!doc->words().isEmpty() && doc->choice() == -1));
        b.key(Qt::Key_Return);
        REQUIRE((doc->words().isEmpty() && b.text().contains("  File\n  \nSectionEnd")));
        b.type("DetailP");
        b.key(Qt::Key_Tab);
        REQUIRE_MESSAGE(b.text().contains("  DetailPrint\nSectionEnd"), qPrintable(b.text()));
        b.type(" \"$");
        REQUIRE(!doc->words().isEmpty());
        b.type("co");
        b.key(Qt::Key_Down);
        b.key(Qt::Key_Return);
        REQUIRE_MESSAGE(b.text().contains("DetailPrint \"$COLOR"), qPrintable(b.text()));
    }

    void wordsAreFoundAndReplaced()
    {
        Bench b;
        b.key(Qt::Key_F, Qt::ControlModifier);
        REQUIRE(b.has("findWhat"));
        b.type("DETAIL");
        b.key(Qt::Key_Return);
        REQUIRE(!QuickLook::text(b.w, "findSaid").isEmpty());
        b.key(Qt::Key_F, Qt::ControlModifier | Qt::AltModifier);
        b.fill("findWhat", "form.uds-not-there");
        b.snap("ide-10-find", true);
        b.fill("findWhat", "DETAIL");
        b.click("replaceWith");
        b.type("MOREOVER");
        b.click("findCase");
        b.click("replaceAll");
        REQUIRE((b.text().contains("Var MOREOVER\n") && b.text().contains("Field text MOREOVER \"Detail\"")));
        b.key(Qt::Key_Escape);
        REQUIRE((!b.item("findWhat") && b.has("script")));
        b.key(Qt::Key_L, Qt::ControlModifier);
        UPDRAFT_TRY(b.has("line"), 3000);
        b.type("99");
        REQUIRE(!QuickLook::enabled(b.w, "yes"));
        b.snap("ide-11-line");
        b.fill("line", "9");
        b.key(Qt::Key_Return);
        UPDRAFT_TRY(QuickLook::text(b.w, "position") == u"Line 9, column 1", 3000);
        b.key(Qt::Key_Slash, Qt::ControlModifier);
        REQUIRE(b.text().contains("\n; Page custom"));
    }

    // Leaving a property writes it into the script, which draws the page anew: the click that left it still counts.
    void aClickOnAnotherFieldKeepsWhatWasTyped()
    {
        Bench b;
        b.click("page0");
        UPDRAFT_COMPARE(QuickLook::text(b.w, "kind"), QString("Text"));
        b.fill("field0", "Nickname");
        b.click("row1");
        REQUIRE(b.text().contains("WHO \"Nickname\""));
        UPDRAFT_COMPARE(b.d.pages()->picked(), 1);
        UPDRAFT_COMPARE(QuickLook::text(b.w, "field0"), QString("More"));
        REQUIRE(b.has("canvas"));
        b.key(Qt::Key_Down);
        UPDRAFT_COMPARE(b.d.pages()->picked(), 2);
        b.key(Qt::Key_Delete);
        UPDRAFT_COMPARE(b.d.pages()->rows().size(), 2);
        REQUIRE(!b.text().contains("DETAIL"));
        b.click("asScript");
        REQUIRE(b.has("script"));
        b.key(Qt::Key_Z, Qt::ControlModifier);
        UPDRAFT_TRY(b.d.pages()->rows().size() == 3, 3000);
    }

    // A page made without touching the mouse.
    void aPageIsDesignedByKeyboard()
    {
        Bench b;
        b.page();
        REQUIRE(b.has("canvas"));
        b.key(Qt::Key_Return); // to its properties
        REQUIRE(b.has("field0"));
        b.key(Qt::Key_A, Qt::ControlModifier);
        b.type("Who");
        b.key(Qt::Key_Tab);
        REQUIRE(b.text().contains("WHO \"Who\""));
        QQuickItem* add = b.item("addField");
        add->forceActiveFocus(Qt::TabFocusReason);
        b.key(Qt::Key_Space);
        UPDRAFT_TRY(b.item("add-radio"), 3000);

        for (int i = 0; i < 5; ++i)
        {
            b.key(Qt::Key_Down);
        }

        b.key(Qt::Key_Return);
        UPDRAFT_TRY(b.d.pages()->rows().size() == 4, 3000);
        UPDRAFT_TRY(b.has("field0"), 3000); // its label comes next
        b.type("Colour");
        b.key(Qt::Key_Escape); // not after all
        UPDRAFT_COMPARE(b.d.pages()->field()->label(), QString("New choice"));
        REQUIRE(b.has("canvas"));
        b.key(Qt::Key_Up, Qt::AltModifier);
        UPDRAFT_COMPARE(b.d.pages()->picked(), 2);
        b.key(Qt::Key_Down, Qt::AltModifier);
        UPDRAFT_COMPARE(b.d.pages()->picked(), 3);
        UPDRAFT_COMPARE(QuickLook::text(b.w, "count"), QString("No problems"));
    }

    void aFieldIsDragged()
    {
        Bench b;
        b.page();

        for (const char* kind : { "dir", "combo" })
        {
            b.d.pages()->addField(QLatin1String(kind));
        }

        test::Wait::wait(80);
        b.snap("ide-02-form", true);
        const QPoint from = b.middle("row4"), to = b.middle("row0");
        QTest::mousePress(b.w, Qt::LeftButton, {}, from);
        QTest::mouseMove(b.w, from - QPoint(0, 20));
        QTest::mouseMove(b.w, to);
        QuickLook::settle();
        b.snap("ide-02-drag");
        QTest::mouseRelease(b.w, Qt::LeftButton, {}, to);
        QuickLook::settle();
        UPDRAFT_COMPARE(b.d.pages()->picked(), 0);
        UPDRAFT_COMPARE(QuickLook::text(b.w, "kind"), QString("Dropdown"));
        REQUIRE(b.text().indexOf("Field combo") < b.text().indexOf("Field text WHO"));
        UPDRAFT_COMPARE(QuickLook::text(b.w, "count"), QString("No problems"));
    }

    // The page stands in a picture of the wizard, drawn by the wizard's own views: its controls take no part.
    void thePageLooksLikeTheWizard()
    {
        Bench b;
        b.page();
        UPDRAFT_COMPARE(QuickLook::text(b.w, "caption"), QString("Form Setup"));
        UPDRAFT_COMPARE(QuickLook::text(b.w, "heading"), QString("Options"));
        REQUIRE(b.item("field:WHO"));
        b.click("field:WHO");
        REQUIRE(b.has("canvas")); // not into it
        b.type("x");
        UPDRAFT_COMPARE(QuickLook::text(b.w, "field:WHO"), QString("anon"));

        for (int i = 0; i < 40; ++i)
        { // nor by Tab
            b.key(Qt::Key_Tab);
            const QQuickItem* at = b.w->activeFocusItem();
            REQUIRE((!at || !at->objectName().startsWith("field:")));
        }

        b.fill("pageTitle", "About $NAME");
        b.key(Qt::Key_Return);
        UPDRAFT_COMPARE(QuickLook::text(b.w, "heading"), QString("About Form"));
        b.fill("field1", "INSTDIR");
        REQUIRE(b.item("field1")->property("wrong").toBool());
        b.snap("ide-04-refused");
    }

    void requirementsAreFilledIn()
    {
        Bench b;
        b.click("needs-place");
        b.click("on-macos");
        b.fill("least-macos", "12");
        b.fill("least-memory", "lots");
        REQUIRE(QuickLook::text(b.w, "problem-memory").contains("takes one size"));
        b.snap("ide-05-requirements-wrong");
        b.fill("least-memory", "4 GB");
        b.click("addNeed");
        b.click("runtime3");
        UPDRAFT_TRY(b.has("least-2"), 3000); // what comes next is typed at once
        b.type("8.0");
        b.click("addNeed");
        b.click("otherProgram");
        UPDRAFT_TRY(b.has("name-3"), 3000);
        b.type("python3");
        b.key(Qt::Key_Tab);
        REQUIRE(b.has("least-3")); // the rows are the same ones
        b.type("3.10");
        b.key(Qt::Key_Return);
        REQUIRE_MESSAGE(
            b.text().contains(
                "Requires os \"macos>=12\"\nRequires memory \"4 GB\"\nRequires runtime dotnet 8.0\nRequires command \"python3>=3.10\"\n"),
            qPrintable(b.text()));
        b.snap("ide-05-requirements", true);
        QSignalSpy checked(b.d.needs(), &ide_ui::NeedsForm::checked);
        b.click("checkHere");
        REQUIRE((!checked.isEmpty() || checked.wait(20000)));
        REQUIRE(b.item("results"));
        b.snap("ide-06-checked");
        b.click("remove-3");
        REQUIRE(!b.text().contains("python3"));
    }

    void thePreviewInstallsNothing()
    {
        QByteArray needy(kForm);
        needy.replace("Page welcome", "Requires command \"no-such-program-here\"\nPage welcome");
        Bench b(needy.constData());
        const QString inst = QString::fromStdString(base::Platform::homeDir()) + "/Applications/Form";
        b.click("preview");
        REQUIRE_MESSAGE(b.ide.preview(), qPrintable(b.d.message()));
        setup_ui::SetupWizard* w = b.ide.preview()->wizard();
        REQUIRE(b.ide.preview()->window()->title().contains("nothing is installed"));
        QSignalSpy ran(w->run(), &setup_ui::SetupRun::ended);

        for (int i = 0; i < 6 && ran.isEmpty(); ++i)
        {
            w->next();

            if (i == 0)
            {
                QuickLook::snapBoth(b.ide.preview()->window(), "ide-07-preview");
            }

            QTest::qWait(50);
        }

        REQUIRE((!ran.isEmpty() || ran.wait(20000)));
        REQUIRE(ran.first().first().toBool());
        REQUIRE(!QFileInfo::exists(inst));
        b.d.preview(); // again: the first one is gone
        REQUIRE((b.ide.preview() && b.ide.preview()->window()->isVisible() && !b.d.modified()));
        b.w->close(); // it goes with its script
        REQUIRE(!b.ide.preview()->window()->isVisible());
    }

    void aPackageIsBuilt()
    {
        Bench b;
        REQUIRE(QDir(b.dir.path()).mkpath("files"));
        QByteArray big(24 * 1024 * 1024, Qt::Uninitialized);

        quint32 x = 1;
        for (char& c : big)
        {
            x = x * 1664525u + 1013904223u;
            c = char(x >> 24);
        }

        REQUIRE(writeFile(b.dir.filePath("files/app.bin"), big));

        if (!qEnvironmentVariableIsEmpty("UPDRAFT_SCREENSHOTS")) // long enough for a picture
        {
            for (int i = 0; i < 80; ++i)
            {
                std::filesystem::create_hard_link(b.dir.filePath("files/app.bin").toStdString(),
                                                  b.dir.filePath("files/%1.bin").arg(i).toStdString());
            }
        }

        b.click("build");
        UPDRAFT_TRY(b.has("payload"), 3000);
        UPDRAFT_COMPARE(QuickLook::text(b.w, "why"), QString("Choose the files folder"));
        REQUIRE(!QuickLook::enabled(b.w, "yes"));
        b.type("nowhere");
        b.snap("ide-08-build-wrong");
        b.chosen = b.dir.filePath("files");
        b.click("choose-payload");
        b.chosen = b.dir.filePath("out");
        b.click("choose-output");
        b.snap("ide-08-build", true);
        UPDRAFT_COMPARE(QuickLook::unnamed(b.w), QString());
        QSignalSpy built(&b.d, &IdeDesk::built);
        b.click("yes");
        UPDRAFT_TRY(b.d.progress() > 0, 30000);
        UPDRAFT_TRY(b.has("stop"), 3000);
        b.snap("ide-08-building");
        REQUIRE((!built.isEmpty() || built.wait(120000)));
        REQUIRE_MESSAGE(QuickLook::text(b.w, "bannerText").startsWith("Built form-1.0.0-"), qPrintable(b.d.message()));
        b.snap("ide-08-built", true);
        QUrl shown;
        b.d.setShow(
            [&](const QUrl& u)
            {
                shown = u;
            });
        b.click("bannerAction");
        UPDRAFT_COMPARE(shown.toLocalFile(), b.dir.filePath("out"));

        const QString file = built.first().first().toString();
        const QDateTime then = QFileInfo(file).lastModified();
        b.click("build");
        UPDRAFT_TRY(QuickLook::text(b.w, "yes") == u"Build…", 3000);
        b.click("yes");
        UPDRAFT_TRY(QuickLook::text(b.w, "yes") == u"Replace", 3000);
        UPDRAFT_TRY(b.has("no"), 3000); // the keyboard is on Cancel
        b.snap("ide-08-replace");
        b.key(Qt::Key_Escape);
        UPDRAFT_TRY(QuickLook::text(b.w, "yes") == u"Build…", 3000); // back to where it was asked
        b.key(Qt::Key_Escape);
        UPDRAFT_TRY(!b.item("payload"), 3000);
        UPDRAFT_COMPARE(QFileInfo(file).lastModified(), then);
    }

    void closingAsksAboutUnsavedText()
    {
        Bench b;
        b.page();
        b.fill("field0", "Edited"); // not left yet
        b.w->close();
        REQUIRE(b.w->isVisible());
        UPDRAFT_TRY(QuickLook::text(b.w, "yes") == u"Save", 3000);
        b.snap("ide-12-unsaved");
        b.key(Qt::Key_Escape);
        UPDRAFT_TRY(!b.item("yes"), 3000);
        REQUIRE((b.w->isVisible() && b.d.modified()));
        REQUIRE(b.item("unsaved0"));
        b.w->close();
        UPDRAFT_TRY(b.item("yes"), 3000);
        b.click("yes");
        UPDRAFT_TRY(!b.w->isVisible(), 3000);
        REQUIRE(readAll(b.dir.filePath("form.uds")).contains("\"Edited\""));
        b.ide.show();
        UPDRAFT_TRY(b.w->isActive(), 3000);
        b.fill("field0", "Thrown away");
        b.w->close();
        UPDRAFT_TRY(b.item("link"), 3000);
        b.click("link");
        UPDRAFT_TRY(!b.w->isVisible(), 3000);
        REQUIRE((b.text().contains("\"Edited\"") && !b.d.modified()));
    }

    void everyScriptHasItsTab()
    {
        Bench b;
        REQUIRE(writeFile(b.dir.filePath("second.uds"), "Product \"second\"\nName \"Second\"\n"));
        b.toEnd(1);
        b.type(" ; mine");
        REQUIRE(b.item("unsaved0"));
        b.chosen = b.dir.filePath("second.uds");
        b.key(Qt::Key_O, Qt::ControlModifier);
        UPDRAFT_TRY(b.item("tab1"), 3000);
        REQUIRE((b.has("script") && b.ide.desk()->name() == "second.uds" && b.w->title().startsWith("second.uds")));
        b.key(Qt::Key_End);
        b.type(" ; other");
        REQUIRE((b.ide.desk()->text()->text().startsWith("Product \"second\" ; other") && !b.text().contains("other")));
        b.click("newTab");
        REQUIRE((b.ide.tabs()->rowCount() == 3 && b.has("script")));
        b.key(Qt::Key_N, Qt::ControlModifier);
        UPDRAFT_COMPARE(b.w->title(), QString::fromUtf8("Untitled 2 – Updraft IDE")); // as its tab says
        b.key(Qt::Key_W, Qt::ControlModifier);
        b.snap("ide-16-tabs", true);
        UPDRAFT_COMPARE(QuickLook::unnamed(b.w), QString());
        b.click("tab0"); // as it was left: its line, and what can be undone
        REQUIRE((b.ide.desk() == &b.d && b.has("script")));
        UPDRAFT_COMPARE(QuickLook::text(b.w, "position").section(',', 0, 0), QString("Line 1"));
        b.key(Qt::Key_Z, Qt::ControlModifier);
        REQUIRE((!b.text().contains("; mine") && b.ide.tabs()->at(1)->text()->text().contains("; other")));
        b.page(); // each has its own place, too
#ifdef Q_OS_MACOS
        b.key(Qt::Key_Tab, Qt::MetaModifier);
        UPDRAFT_COMPARE(b.ide.tabs()->current(), 1);
        b.key(Qt::Key_Backtab, Qt::MetaModifier | Qt::ShiftModifier);
        UPDRAFT_COMPARE(b.ide.tabs()->current(), 0);
#else
        b.key(Qt::Key_Tab, Qt::ControlModifier);
        UPDRAFT_COMPARE(b.ide.tabs()->current(), 1);
        b.key(Qt::Key_Backtab, Qt::ControlModifier | Qt::ShiftModifier);
        UPDRAFT_COMPARE(b.ide.tabs()->current(), 0);
#endif
        REQUIRE(b.has("canvas"));
        b.click("tab1");
        REQUIRE(b.has("script"));
        b.key(Qt::Key_W, Qt::ControlModifier); // it has changes
        UPDRAFT_TRY(b.item("link"), 3000);
        b.snap("ide-16-tab-unsaved");
        b.click("link");
        UPDRAFT_TRY(b.ide.tabs()->rowCount() == 2, 3000);
        REQUIRE(b.w->isVisible());
        b.click("closeTab1"); // nothing in it
        UPDRAFT_COMPARE(b.ide.tabs()->rowCount(), 1);

        for (int i = 0; i < 12; ++i)
        {
            b.ide.tabs()->startNew(); // more than fit
        }

        test::Wait::wait(80);
        b.snap("ide-16-tabs-many", true);
        const QQuickItem* last = b.item("tab12");
        REQUIRE((last && last->mapToScene(QPointF(last->width(), 0)).x() <= b.w->width()));
        b.w->close();
        UPDRAFT_TRY(!b.w->isVisible(), 3000);
    }

    void everyControlHasAName()
    {
        Bench b;
        UPDRAFT_COMPARE(QuickLook::unnamed(b.w), QString());
        b.click("open");
        UPDRAFT_TRY(b.item("chooseFile"), 3000);
        b.snap("ide-13-open");
        b.key(Qt::Key_Escape);
        UPDRAFT_TRY(!b.item("chooseFile"), 3000);
        b.click("more");
        UPDRAFT_TRY(b.item("new"), 3000);
        b.snap("ide-13-more");
        b.key(Qt::Key_Escape);
        b.d.pages()->addField("combo");
        b.d.pages()->addField("check");

        for (const auto place : { IdeDesk::Pages, IdeDesk::Needs })
        {
            place == IdeDesk::Pages ? b.d.showPage(0) : b.d.showNeeds();
            test::Wait::wait(60);
            UPDRAFT_COMPARE(QuickLook::unnamed(b.w), QString());
        }

        b.ide.tabs()->startNew();
        b.ide.desk()->addPage();
        QuickLook::settle();
        b.click("removePage");
        REQUIRE(b.item("emptyAction"));
        b.snap("ide-14-no-page");

        for (const char* name : { "integrated-app/integrated.uds", "hello-app/hello.uds" })
        {
            b.ide.tabs()->open(QStringLiteral(UPDRAFT_EXAMPLES_DIR "/") + QLatin1String(name));
            test::Wait::wait(60);
            b.snap(qPrintable(QStringLiteral("ide-15-") + QString(name).section('/', 0, 0)));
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
