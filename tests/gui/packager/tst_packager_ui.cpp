// The packager's window (offscreen), used as a person would, with clicks and keys. What it decides: tst_packager_desk.
// UPDRAFT_SCREENSHOTS=<dir> saves it in light and dark mode.
#include "../support/QuickLook.h"
#include "FakeGitHub.h"
#include "PackagerBench.h"

#include "updraft/base/Platform.h"
#include "updraft/packager_ui/PackagerWindow.h"

#include <QDropEvent>
#include <QFileOpenEvent>
#include <QMimeData>

using namespace updraft;
using packager_ui::PackagerWindow;
using test::PackagerBench;
using test::PackagerDesk;
using test::QuickLook;
using test::readAll;
using test::writeFile;

namespace
{

struct Bench : PackagerBench
{
    PackagerWindow made{ nullptr };
    PackagerDesk* desk = made.desk();
    QQuickWindow* w = made.window();

    Bench()
    {
        take(desk);
        made.show();
        UPDRAFT_TRY(w->isActive(), 5000);
    }

    void open(const QString& path) const
    {
        PackagerBench::open(desk, path);
        QuickLook::settle();
    }

    bool sees(const QString& name) const { return QuickLook::item(w, name) != nullptr; }

    QString text(const QString& name) const { return QuickLook::text(w, name); }

    // Scrolls to it first, as someone with a mouse would.
    void click(const QString& name) const
    {
        QQuickItem* i = QuickLook::item(w, name);
        REQUIRE_MESSAGE(i, qPrintable(name));
        i->forceActiveFocus(Qt::TabFocusReason);
        REQUIRE_MESSAGE(QuickLook::click(w, name), qPrintable(name));
    }

    void type(const QString& field, const QString& text) const
    {
        QQuickItem* f = QuickLook::item(w, field);
        REQUIRE_MESSAGE(f, qPrintable(field));
        f->forceActiveFocus();
        write(text);
    }

    void write(const QString& text) const // over what is in the field that has the keyboard
    {
        QTest::keyClick(w, Qt::Key_A, Qt::ControlModifier);
        QTest::keyClick(w, Qt::Key_Backspace);

        for (const QChar c : text)
        {
            QTest::keyClick(w, c.toLatin1());
        }

        QuickLook::settle();
    }

    void key(Qt::Key k, Qt::KeyboardModifiers with = {}) const
    {
        QTest::keyClick(w, k, with);
        QuickLook::settle();
    }

    QString focused() const { return w->activeFocusItem() ? w->activeFocusItem()->objectName() : QString(); }

    // With Tab alone; fails when it can't be reached.
    void tabTo(const QString& name) const
    {
        for (int i = 0; i < 40 && focused() != name; ++i)
        {
            key(Qt::Key_Tab);
        }

        UPDRAFT_COMPARE(focused(), name);
        const QQuickItem* at = w->activeFocusItem(); // and it is in sight
        const QRectF where = at->mapRectToScene(QRectF(0, 0, at->width(), at->height()));
        REQUIRE_MESSAGE((where.top() >= 0 && where.bottom() <= w->height()), qPrintable(name));
    }

    QString message() const { return sees("message") ? text("messageText") : QString(); }

    // The usual size, and the smallest.
    void look(const QString& name) const
    {
        UPDRAFT_COMPARE(QuickLook::unnamed(w), QString());
        QuickLook::snapBoth(w, name);

        if (qEnvironmentVariableIsEmpty("UPDRAFT_SCREENSHOTS"))
        {
            return;
        }

        const QSize was = w->size();
        w->resize(w->minimumSize());
        test::Wait::wait(100);
        QuickLook::snapBoth(w, name + "-small");
        w->resize(was);
        test::Wait::wait(100);
    }
};

} // namespace

class TstPackagerUi
{
public:
    void aFileFillsItselfIn()
    {
        Bench b;
        b.look("packager-1-drop");
        b.answers << b.put("notes.exe", ProgramSamples::windows(0x8664, 2, { "Acme Notes", "2.1.0", "Acme Ltd" }));
        b.click("chooseFile");
        UPDRAFT_TRY_COMPARE(b.desk->stage(), PackagerDesk::Filling, 20000);
        QuickLook::settle();
        UPDRAFT_COMPARE(b.text("what"), QString("Windows program"));
        UPDRAFT_COMPARE(b.text("name") + '|' + b.text("product") + '|' + b.text("version"),
                        QString("Acme Notes|acme-notes|2.1.0"));
        REQUIRE((b.sees("folder") && b.sees("offer") && !b.sees("chooseFile")));

        for (const char* hidden : { "arguments", "attended", "start", "noticed", "lastTime", "repo", "message" })
        {
            REQUIRE_MESSAGE(!b.sees(hidden), hidden);
        }

        REQUIRE((QuickLook::enabled(b.w, "make") && b.focused() == "name"));
        b.desk->output()->setFolder(b.dir.filePath("Packages"));
        b.look("packager-2-program");

        b.write("Better Notes"); // the ID follows, until it is typed itself
        UPDRAFT_COMPARE(b.text("name") + '|' + b.text("product"), QString("Better Notes|better-notes"));
        b.type("version", "two");
        REQUIRE((!QuickLook::enabled(b.w, "make") && b.text("where").startsWith("Version: ")));
        REQUIRE(b.sees("problem"));
        b.look("packager-2-problem");
        b.type("version", "2.2.0");
        REQUIRE((QuickLook::enabled(b.w, "make") && b.text("where").contains("Packages")));
    }

    void anInstallerNobodyKnowsNeedsAPerson()
    {
        Bench b;
        b.open(b.installer());
        REQUIRE((b.sees("attended") && b.sees("arguments") && b.sees("way") && !b.sees("folder")));
        REQUIRE(b.text("noticed").contains("grant"));
        b.look("packager-3-installer");
        QuickLook::item(b.w, "way")->forceActiveFocus();
        b.key(Qt::Key_Down); // or it is only a program after all
        REQUIRE((!b.sees("attended") && b.sees("folder") && b.sees("way")));
        UPDRAFT_COMPARE(b.desk->recipe()->way(), 1);
        UPDRAFT_COMPARE(QuickLook::item(b.w, "way")->property("currentIndex").toInt(), 1);
        b.key(Qt::Key_Up);
        b.click("attended");
        REQUIRE(!b.desk->recipe()->attended());
        REQUIRE(b.sees("attended"));
    }

    void aPackageIsMadeAndReplacedOnlyWhenAsked()
    {
        Bench b;
        b.open(b.script(PackagerBench::kOurs));
        b.desk->recipe()->setSystem(base::Platform::currentPlatformId());
        QuickLook::settle();
        b.click("make");
        UPDRAFT_TRY(!b.message().isEmpty(), 60000);
        REQUIRE_MESSAGE(b.message().endsWith("is ready."), qPrintable(b.message()));
        const QString file = b.dir.filePath("out/tidy-up-1.2.0-" +
                                            QString::fromStdString(base::Platform::currentPlatformId()) + ".upkg");
        REQUIRE(QFileInfo::exists(file));
        b.look("packager-4-made");
        b.click("show");
        UPDRAFT_COMPARE(b.shown.size(), 1);

        REQUIRE(writeFile(file, "mine"));
        b.click("make");
        UPDRAFT_TRY(b.sees("yes"), 60000);
        test::Wait::wait(200);
        b.look("packager-4-replace");
        b.key(Qt::Key_Return); // Cancel has the keyboard
        UPDRAFT_TRY(!b.sees("yes"), 5000);
        REQUIRE((readAll(file) == "mine" && !b.desk->busy()));
        b.click("make");
        UPDRAFT_TRY(b.sees("yes"), 60000);
        test::Wait::wait(200);
        REQUIRE(QuickLook::click(b.w, "yes"));
        UPDRAFT_TRY(readAll(file) != "mine" && !b.desk->busy(), 60000);
    }

    void aReleaseIsApproved()
    {
        Bench b;
        b.open(b.script());
        b.click("release");
        REQUIRE((!QuickLook::enabled(b.w, "make") && b.sees("keyFile") && b.sees("notes") && b.sees("output") &&
                 !b.sees("repo")));
        b.answers << b.dir.filePath("updates") << b.keyFile();
        b.click("chooseOutput");
        UPDRAFT_COMPARE(b.text("output"), b.dir.filePath("updates"));
        b.click("keyFile");
        UPDRAFT_COMPARE(b.text("keyName"), QString("release.key"));
        b.type("notes", "Tidier.");
        UPDRAFT_COMPARE(b.desk->output()->notes(), QString("Tidier."));
        b.look("packager-5-release");
        b.click("make");
        UPDRAFT_TRY(!b.message().isEmpty(), 60000);
        REQUIRE_MESSAGE(b.message().contains("is approved"), qPrintable(b.message()));
        b.click("startOver");
        REQUIRE((b.sees("chooseFile") && b.focused() == "chooseFile" && b.desk->output()->notes().isEmpty()));
        b.open(b.script());
        UPDRAFT_COMPARE(b.text("notes"), QString()); // the field too, although it was typed in
    }

    void publishingAsksFirst()
    {
        test::FakeGitHub gh;
        REQUIRE(gh.start());
        gh.requiredToken = "ghp_madeUp";
        std::string api = gh.baseUrl().toString();

        while (api.ends_with('/'))
        {
            api.pop_back();
        }

        Bench b;
        b.desk->setGitHub(api);
        b.desk->offerRollouts();
        b.open(b.script());
        b.click("release");
        b.desk->output()->setPlace(packager_ui::OutputModel::GitHub);
        b.desk->output()->key()->use(b.keyFile());
        QuickLook::settle();
        REQUIRE((b.sees("repo") && b.sees("token") && !b.sees("output")));
        b.type("repo", "acme");
        REQUIRE(b.text("where").contains("owner/repo"));
        b.type("repo", "acme/tidy");
        REQUIRE(b.text("where").contains("token"));
        b.type("token", "ghp_madeUp");
        UPDRAFT_COMPARE(b.text("where"), QString("Approves and publishes to GitHub acme/tidy"));
        UPDRAFT_COMPARE(b.text("make"), QString("Make release…"));
        b.look("packager-8-github");
        b.click("make");
        UPDRAFT_TRY(b.sees("yes"), 5000);
        test::Wait::wait(200);
        UPDRAFT_COMPARE(b.text("yes"), QString("Publish"));
        b.look("packager-8-publish");
        b.key(Qt::Key_Escape);
        UPDRAFT_TRY(!b.sees("yes"), 5000);
        REQUIRE((!b.desk->busy() && gh.assetNames("acme", "tidy", "v1.0.0").empty()));
        b.click("make");
        UPDRAFT_TRY(b.sees("yes"), 5000);
        test::Wait::wait(200);
        REQUIRE(QuickLook::click(b.w, "yes"));
        UPDRAFT_TRY(!b.message().isEmpty(), 60000);
        REQUIRE_MESSAGE(b.message().endsWith("on GitHub."), qPrintable(b.message()));
        b.look("packager-9-on-github");
        QSignalSpy wanted(b.desk, &PackagerDesk::rolloutRequested);
        b.click("rollOut");
        UPDRAFT_COMPARE(wanted.size(), 1);
    }

    void whatCannotBePackagedSaysWhy()
    {
        Bench b;
#ifdef _WIN32
        const QString name = "&lt;b&gt;nothing.txt"; // its names can't have < and >
#else
        const QString name = "<b>nothing<b>.txt";
#endif
        b.open(b.put(name, ""));
        REQUIRE_MESSAGE(b.message().startsWith(name + " can't be packaged: "), qPrintable(b.message()));
        REQUIRE((b.sees("chooseFile") && !b.sees("make")));
        b.look("packager-6-refused");
        b.click("dismiss");
        REQUIRE(!b.sees("message"));
        b.open(b.script());
        REQUIRE((!b.sees("message") && b.sees("name")));
    }

    void aFolderIsDropped()
    {
        Bench b;
        b.put("Kit 1.0/install.sh", PackagerBench::kScript);
        b.put("Kit 1.0/data.txt", "x");
        const QUrl kit = QUrl::fromLocalFile(b.dir.filePath("Kit 1.0")), script = QUrl::fromLocalFile(b.script());
        QMimeData web, one, two;
        web.setUrls({ QUrl("https://example.org/a.zip") });
        one.setUrls({ kit });
        two.setUrls({ kit, script });
        const auto drag = [&b](QMimeData* data, bool drop)
        {
            QDragEnterEvent enter(QPoint(50, 50), Qt::CopyAction, data, Qt::LeftButton, Qt::NoModifier);
            enter.setAccepted(false);
            QCoreApplication::sendEvent(b.w, &enter);
            const bool taken = enter.isAccepted();
            QDropEvent let(QPointF(50, 50), Qt::CopyAction, data, Qt::LeftButton, Qt::NoModifier);
            QDragLeaveEvent leave;
            QCoreApplication::sendEvent(b.w, drop && taken ? static_cast<QEvent*>(&let) : &leave);
            return taken;
        };

        REQUIRE(!drag(&web, true));
        REQUIRE(!b.desk->busy());
        REQUIRE(drag(&one, false)); // only passing by
        REQUIRE(!b.desk->busy());
        REQUIRE(drag(&two, true));
        UPDRAFT_TRY_COMPARE(b.desk->stage(), PackagerDesk::Filling, 20000);
        QuickLook::settle();
        REQUIRE(b.message().contains("Only one"));
        REQUIRE((b.sees("start") && b.sees("arguments")));
        b.look("packager-7-folder");
        QuickLook::item(b.w, "start")->forceActiveFocus();
        b.key(Qt::Key_Up);
        REQUIRE(!b.sees("arguments"));
    }

    void whatWasPutRightIsSaid()
    {
        Bench b;
        b.open(b.installer("3.0", "Thing Ltd"));
        b.type("product", "acme-thing");
        b.type("arguments", "--quiet");
        PackagerBench::make(b.desk);
        b.open(b.installer("4.0", "Thing Ltd"));
        UPDRAFT_COMPARE(b.text("lastTime"), QString("As last time: ID, arguments."));
        UPDRAFT_COMPARE(b.text("product"), QString("acme-thing"));
        b.look("packager-10-as-last-time");
        b.click("suggestion");
        REQUIRE((!b.sees("lastTime") && b.text("product") != "acme-thing" && b.text("arguments").isEmpty()));
    }

    void makingShowsHowFarItIs()
    {
        Bench b;
        std::string noise(48 << 20, '\0');

        unsigned x = 1;
        for (char& c : noise)
        {
            c = char((x = x * 1664525u + 1013904223u) >> 24);
        }

        const bool pictures = !qEnvironmentVariableIsEmpty("UPDRAFT_SCREENSHOTS");

        for (int i = 0; i < (pictures ? 12 : 1); ++i)
        {
            b.put(QStringLiteral("Kit 1.0/noise-%1.bin").arg(i), noise);
        }

        b.open(b.dir.filePath("Kit 1.0"));

        if (pictures)
        { // they take a while themselves
            b.click("make");
            UPDRAFT_TRY(b.sees("bar"), 20000);
            QuickLook::snapBoth(b.w, "packager-11-making");
            UPDRAFT_TRY(!b.desk->busy(), 60000);
            b.desk->dismiss();
        }

        b.type("version", "2.0.0");
        b.click("make");
        UPDRAFT_TRY(b.sees("bar"), 20000);
        REQUIRE((!b.sees("make") && b.focused() == "cancel" && !QuickLook::enabled(b.w, "name")));
        b.key(Qt::Key_Return);
        UPDRAFT_TRY(!b.desk->busy(), 20000);
        REQUIRE((b.sees("make") && b.message().isEmpty() && b.focused() == "make"));
        REQUIRE(QDir(b.dir.filePath("out")).entryList({ "*2.0.0*" }).isEmpty());
    }

    void aFileOnTheIconIsOpened()
    {
        Bench b;
        QFileOpenEvent e(b.script());
        QCoreApplication::sendEvent(qApp, &e);
        UPDRAFT_TRY_COMPARE(b.desk->stage(), PackagerDesk::Filling, 20000);
        QuickLook::settle();
        UPDRAFT_COMPARE(b.text("name"), QString("tidy"));
    }

    // From the file to the signed release without a mouse, in the smallest window.
    void theKeyboardAlone()
    {
        Bench b;
        b.w->resize(b.w->minimumSize());
        test::Wait::wait(100);
        b.answers << b.script("tidy.sh") << b.dir.filePath("updates") << b.keyFile();
        UPDRAFT_COMPARE(b.focused(), QString("chooseFile"));
        b.key(Qt::Key_Return);
        UPDRAFT_TRY_COMPARE(b.desk->stage(), PackagerDesk::Filling, 20000);
        QuickLook::settle();
        UPDRAFT_COMPARE(b.focused(), QString("version")); // it has none yet
        b.write("1.4.0");
        b.tabTo("arguments");
        b.write("--deep \"two words\"");
        b.tabTo("release");
        b.key(Qt::Key_Space);
        b.tabTo("place");
        b.tabTo("chooseOutput");
        b.key(Qt::Key_Return);
        b.tabTo("keyFile");
        b.key(Qt::Key_Return);
        b.tabTo("notes");
        b.write("Tidier.");
        b.tabTo("make");
        b.key(Qt::Key_Return);
        UPDRAFT_TRY(!b.message().isEmpty(), 60000);
        REQUIRE_MESSAGE(b.message().startsWith("tidy 1.4.0 for "), qPrintable(b.message()));
        REQUIRE(b.message().contains("is approved"));
        const QByteArray manifest = readAll(b.dir.filePath("updates/releases/tidy/v1.4.0/manifest.json"));
        REQUIRE(manifest.contains("Tidier."));
        b.key(Qt::Key_N, Qt::ControlModifier);
        UPDRAFT_COMPARE(b.focused(), QString("chooseFile"));
    }

    // The form grows above the field that has the keyboard: it stays in sight, although nobody moved to another one.
    void theFieldStaysInSightWhenTheFormGrows()
    {
        Bench b;
        b.w->resize(b.w->minimumSize());
        b.open(b.installer());
        b.desk->output()->setRelease(true);
        QuickLook::settle();
        QQuickItem* notes = QuickLook::item(b.w, "notes");
        REQUIRE(notes);
        notes->forceActiveFocus();
        const auto inSight = [&]
        {
            const QRectF where = notes->mapRectToScene(QRectF(0, 0, notes->width(), notes->height()));
            return where.top() >= 0 &&
                   where.bottom() <=
                       QuickLook::item(b.w, "make")->mapToScene(QPointF()).y(); // above the bar with the button
        };

        UPDRAFT_TRY(inSight(), 5000);
        b.desk->output()->setPlace(packager_ui::OutputModel::FleetServer);
        UPDRAFT_TRY(QuickLook::item(b.w, "session"), 5000);
        QuickLook::settle(); // the fields below move only with the next frame
        UPDRAFT_TRY(inSight(), 5000);
        b.look("packager-server");
    }

    void everyControlHasAName()
    {
        Bench b;
        UPDRAFT_COMPARE(QuickLook::unnamed(b.w), QString());
        b.open(b.installer());
        UPDRAFT_COMPARE(QuickLook::unnamed(b.w), QString());
        b.desk->output()->setRelease(true);
        QuickLook::settle();
        UPDRAFT_COMPARE(QuickLook::unnamed(b.w), QString());
        b.desk->output()->setPlace(packager_ui::OutputModel::GitHub);
        QuickLook::settle();
        UPDRAFT_COMPARE(QuickLook::unnamed(b.w), QString());
    }

    // As the console will show it: only the pane, on a desk of the console's own.
    void thePaneStandsAlone()
    {
        PackagerBench b;
        PackagerDesk desk;
        b.take(&desk);
        const auto w = QuickLook::stage("Updraft.Packager", "PackagerPane", { 760, 520 },
                                        { { "desk", QVariant::fromValue(&desk) } });
        PackagerBench::open(&desk, b.script());
        QuickLook::settle();
        UPDRAFT_COMPARE(QuickLook::text(w.get(), "name"), QString("tidy"));
        QuickLook::snapBoth(w.get(), "packager-12-pane");
        keys::KeyRing& ring = keys::KeyRing::shared(); // saved elsewhere while another page was shown
        std::string why;
        REQUIRE(ring.add(base::Crypto::generateKeyPair().secretKey, &why));
        QQuickItem* pane = w->contentItem()->childItems().first();
        pane->setVisible(false);
        pane->setVisible(true);
        REQUIRE(desk.output()->key()->saved());
    }
};

UPDRAFT_CASE(TstPackagerUi, aFileFillsItselfIn)
UPDRAFT_CASE(TstPackagerUi, anInstallerNobodyKnowsNeedsAPerson)
UPDRAFT_CASE(TstPackagerUi, aPackageIsMadeAndReplacedOnlyWhenAsked)
UPDRAFT_CASE(TstPackagerUi, aReleaseIsApproved)
UPDRAFT_CASE(TstPackagerUi, publishingAsksFirst)
UPDRAFT_CASE(TstPackagerUi, whatCannotBePackagedSaysWhy)
UPDRAFT_CASE(TstPackagerUi, aFolderIsDropped)
UPDRAFT_CASE(TstPackagerUi, whatWasPutRightIsSaid)
UPDRAFT_CASE(TstPackagerUi, makingShowsHowFarItIs)
UPDRAFT_CASE(TstPackagerUi, aFileOnTheIconIsOpened)
UPDRAFT_CASE(TstPackagerUi, theKeyboardAlone)
UPDRAFT_CASE(TstPackagerUi, theFieldStaysInSightWhenTheFormGrows)
UPDRAFT_CASE(TstPackagerUi, everyControlHasAName)
UPDRAFT_CASE(TstPackagerUi, thePaneStandsAlone)
