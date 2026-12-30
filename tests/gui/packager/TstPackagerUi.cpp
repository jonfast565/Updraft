// The packager's window (offscreen), used as a person would, with clicks and keys. What it decides: tst_packager_desk.
// UPDRAFT_SCREENSHOTS=<dir> saves it in light and dark mode.
#include "../support/QuickLook.h"
#include "PackagerBench.h"
#include "PackagerUiBench.h"
#include "support/FakeGitHub.h"
#include "updraft/base/Platform.h"

#include <QDropEvent>
#include <QFileOpenEvent>
#include <QMimeData>

using namespace updraft;
using test::PackagerBench;
using test::PackagerDesk;
using test::QuickLook;
using test::readAll;
using test::writeFile;

class TstPackagerUi
{
public:
    void aFileFillsItselfIn()
    {
        PackagerUiBench bench;

        CHECK(bench.w->title().endsWith(quick_style::Theme::version()));
        bench.look("packager-1-drop");
        bench.answers << bench.put("notes.exe",
                                   ProgramSamples::windows(0x8664, 2, { "Acme Notes", "2.1.0", "Acme Ltd" }));
        bench.click("chooseFile");
        UPDRAFT_TRY_COMPARE(bench.desk->stage(), PackagerDesk::Filling, 20000);
        QuickLook::settle();
        UPDRAFT_COMPARE(bench.text("what"), QString("Windows program"));
        UPDRAFT_COMPARE(bench.text("name") + '|' + bench.text("product") + '|' + bench.text("version"),
                        QString("Acme Notes|acme-notes|2.1.0"));
        REQUIRE((bench.sees("folder") && bench.sees("offer") && !bench.sees("chooseFile")));

        for (const char* hidden : { "arguments", "attended", "start", "noticed", "lastTime", "repo", "message" })
        {
            REQUIRE_MESSAGE(!bench.sees(hidden), hidden);
        }

        REQUIRE((QuickLook::enabled(bench.w, "make") && bench.focused() == "name"));
        bench.desk->output()->setFolder(bench.dir.filePath("Packages"));
        bench.look("packager-2-program");

        bench.write("Better Notes"); // the ID follows, until it is typed itself
        UPDRAFT_COMPARE(bench.text("name") + '|' + bench.text("product"), QString("Better Notes|better-notes"));
        bench.type("version", "two");
        REQUIRE((!QuickLook::enabled(bench.w, "make") && bench.text("where").startsWith("Version: ")));
        REQUIRE(bench.sees("problem"));
        bench.look("packager-2-problem");
        bench.type("version", "2.2.0");
        REQUIRE((QuickLook::enabled(bench.w, "make") && bench.text("where").contains("Packages")));
    }

    void anInstallerNobodyKnowsNeedsAPerson()
    {
        PackagerUiBench bench;

        bench.open(bench.installer());
        REQUIRE((bench.sees("attended") && bench.sees("arguments") && bench.sees("way") && !bench.sees("folder")));
        REQUIRE(bench.text("noticed").contains("grant"));
        bench.look("packager-3-installer");
        QuickLook::item(bench.w, "way")->forceActiveFocus();
        bench.key(Qt::Key_Down); // or it is only a program after all
        REQUIRE((!bench.sees("attended") && bench.sees("folder") && bench.sees("way")));
        UPDRAFT_COMPARE(bench.desk->recipe()->way(), 1);
        UPDRAFT_COMPARE(QuickLook::item(bench.w, "way")->property("currentIndex").toInt(), 1);
        bench.key(Qt::Key_Up);
        bench.click("attended");
        REQUIRE(!bench.desk->recipe()->attended());
        REQUIRE(bench.sees("attended"));
    }

    void anInstallerWithoutUpdraftAsksForItsPublisher()
    {
        PackagerUiBench bench;

        REQUIRE(writeFile(bench.dir.filePath("Kit/kit.sh"), "#!/bin/sh\n"));
        bench.open(bench.dir.filePath("Kit"));
        bench.desk->recipe()->setSystem("linux-x64");
        QuickLook::settle();
        REQUIRE((!bench.sees("publisher") && !bench.sees("opens")));
        bench.desk->recipe()->setWay(1);
        QuickLook::settle();
        REQUIRE((bench.sees("publisher") && bench.sees("opens") && bench.sees("folder") && !bench.sees("start")));
        bench.type("version", "1.0.0");
        REQUIRE((!QuickLook::enabled(bench.w, "make") && bench.text("where").startsWith("Publisher: ")));
        bench.type("publisher", "Acme");
        REQUIRE(QuickLook::enabled(bench.w, "make"));
        bench.look("packager-3-bare");
    }

    void aPackageIsMadeAndReplacedOnlyWhenAsked()
    {
        PackagerUiBench bench;

        bench.open(bench.script(PackagerBench::kOurs));
        bench.desk->recipe()->setSystem(base::Platform::currentPlatformId());
        QuickLook::settle();
        bench.click("make");
        UPDRAFT_TRY(!bench.message().isEmpty(), 60000);
        REQUIRE_MESSAGE(bench.message().endsWith("is ready."), qPrintable(bench.message()));

        const QString file = bench.dir.filePath("out/tidy-up-1.2.0-" +
                                                QString::fromStdString(base::Platform::currentPlatformId()) + ".upkg");

        REQUIRE(QFileInfo::exists(file));
        bench.look("packager-4-made");
        bench.click("show");
        UPDRAFT_COMPARE(bench.shown.size(), 1);

        REQUIRE(writeFile(file, "mine"));
        bench.click("make");
        UPDRAFT_TRY(bench.sees("yes"), 60000);
        test::Wait::wait(200);
        bench.look("packager-4-replace");
        bench.key(Qt::Key_Return); // Cancel has the keyboard
        UPDRAFT_TRY(!bench.sees("yes"), 5000);
        REQUIRE((readAll(file) == "mine" && !bench.desk->busy()));
        bench.click("make");
        UPDRAFT_TRY(bench.sees("yes"), 60000);
        test::Wait::wait(200);
        REQUIRE(QuickLook::click(bench.w, "yes"));
        UPDRAFT_TRY(readAll(file) != "mine" && !bench.desk->busy(), 60000);
    }

    void aReleaseIsApproved()
    {
        PackagerUiBench bench;

        bench.open(bench.script());
        bench.click("release");
        REQUIRE((!QuickLook::enabled(bench.w, "make") && bench.sees("keyFile") && bench.sees("notes") &&
                 bench.sees("output") && !bench.sees("repo")));
        bench.answers << bench.dir.filePath("updates") << bench.keyFile();
        bench.click("chooseOutput");
        UPDRAFT_COMPARE(bench.text("output"), bench.dir.filePath("updates"));
        bench.click("keyFile");
        UPDRAFT_COMPARE(bench.text("keyName"), QString("release.key"));
        bench.type("notes", "Tidier.");
        UPDRAFT_COMPARE(bench.desk->output()->notes(), QString("Tidier."));
        bench.look("packager-5-release");
        bench.click("make");
        UPDRAFT_TRY(!bench.message().isEmpty(), 60000);
        REQUIRE_MESSAGE(bench.message().contains("is approved"), qPrintable(bench.message()));
        bench.click("startOver");
        REQUIRE(
            (bench.sees("chooseFile") && bench.focused() == "chooseFile" && bench.desk->output()->notes().isEmpty()));
        bench.open(bench.script());
        UPDRAFT_COMPARE(bench.text("notes"), QString()); // the field too, although it was typed in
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

        PackagerUiBench bench;

        bench.desk->setGitHub(api);
        bench.desk->offerRollouts();
        bench.open(bench.script());
        bench.click("release");
        bench.desk->output()->setPlace(packager_ui::OutputModel::GitHub);
        bench.desk->output()->key()->use(bench.keyFile());
        QuickLook::settle();
        REQUIRE((bench.sees("repo") && bench.sees("token") && !bench.sees("output")));
        bench.type("repo", "acme");
        REQUIRE(bench.text("where").contains("owner/repo"));
        bench.type("repo", "acme/tidy");
        REQUIRE(bench.text("where").contains("token"));
        bench.type("token", "ghp_madeUp");
        UPDRAFT_COMPARE(bench.text("where"), QString("Approves and publishes to GitHub acme/tidy"));
        UPDRAFT_COMPARE(bench.text("make"), QString("Make release…"));
        bench.look("packager-8-github");
        bench.click("make");
        UPDRAFT_TRY(bench.sees("yes"), 5000);
        test::Wait::wait(200);
        UPDRAFT_COMPARE(bench.text("yes"), QString("Publish"));
        bench.look("packager-8-publish");
        bench.key(Qt::Key_Escape);
        UPDRAFT_TRY(!bench.sees("yes"), 5000);
        REQUIRE((!bench.desk->busy() && gh.assetNames("acme", "tidy", "v1.0.0").empty()));
        bench.click("make");
        UPDRAFT_TRY(bench.sees("yes"), 5000);
        test::Wait::wait(200);
        REQUIRE(QuickLook::click(bench.w, "yes"));
        UPDRAFT_TRY(!bench.message().isEmpty(), 60000);
        REQUIRE_MESSAGE(bench.message().endsWith("on GitHub."), qPrintable(bench.message()));
        bench.look("packager-9-on-github");

        QSignalSpy wanted(bench.desk, &PackagerDesk::rolloutRequested);

        bench.click("rollOut");
        UPDRAFT_COMPARE(wanted.size(), 1);
    }

    void whatCannotBePackagedSaysWhy()
    {
        PackagerUiBench bench;
#ifdef _WIN32
        const QString name = "&lt;b&gt;nothing.txt"; // its names can't have < and >
#else
        const QString name = "<b>nothing<b>.txt";
#endif

        bench.open(bench.put(name, ""));
        REQUIRE_MESSAGE(bench.message().startsWith(name + " can't be packaged: "), qPrintable(bench.message()));
        REQUIRE((bench.sees("chooseFile") && !bench.sees("make")));
        bench.look("packager-6-refused");
        bench.click("dismiss");
        REQUIRE(!bench.sees("message"));
        bench.open(bench.script());
        REQUIRE((!bench.sees("message") && bench.sees("name")));
    }

    void aFolderIsDropped()
    {
        PackagerUiBench bench;

        bench.put("Kit 1.0/install.sh", PackagerBench::kScript);
        bench.put("Kit 1.0/data.txt", "x");

        const QUrl kit = QUrl::fromLocalFile(bench.dir.filePath("Kit 1.0"));
        const QUrl script = QUrl::fromLocalFile(bench.script());
        QMimeData web;
        QMimeData one;
        QMimeData two;

        web.setUrls({ QUrl("https://example.org/a.zip") });
        one.setUrls({ kit });
        two.setUrls({ kit, script });

        const auto drag = [&bench](QMimeData* data, bool drop)
        {
            QDragEnterEvent enter(QPoint(50, 50), Qt::CopyAction, data, Qt::LeftButton, Qt::NoModifier);

            enter.setAccepted(false);
            QCoreApplication::sendEvent(bench.w, &enter);

            const bool taken = enter.isAccepted();
            QDropEvent let(QPointF(50, 50), Qt::CopyAction, data, Qt::LeftButton, Qt::NoModifier);
            QDragLeaveEvent leave;

            QCoreApplication::sendEvent(bench.w, drop && taken ? static_cast<QEvent*>(&let) : &leave);
            return taken;
        };

        REQUIRE(!drag(&web, true));
        REQUIRE(!bench.desk->busy());
        REQUIRE(drag(&one, false)); // only passing by
        REQUIRE(!bench.desk->busy());
        REQUIRE(drag(&two, true));
        UPDRAFT_TRY_COMPARE(bench.desk->stage(), PackagerDesk::Filling, 20000);
        QuickLook::settle();
        REQUIRE(bench.message().contains("Only one"));
        REQUIRE((bench.sees("start") && bench.sees("arguments")));
        bench.look("packager-7-folder");
        QuickLook::item(bench.w, "start")->forceActiveFocus();
        bench.key(Qt::Key_Up);
        REQUIRE(!bench.sees("arguments"));
    }

    void whatWasPutRightIsSaid()
    {
        PackagerUiBench bench;

        bench.open(bench.installer("3.0", "Thing Ltd"));
        bench.type("product", "acme-thing");
        bench.type("arguments", "--quiet");
        PackagerBench::make(bench.desk);
        bench.open(bench.installer("4.0", "Thing Ltd"));
        UPDRAFT_COMPARE(bench.text("lastTime"), QString("As last time: ID, arguments."));
        UPDRAFT_COMPARE(bench.text("product"), QString("acme-thing"));
        bench.look("packager-10-as-last-time");
        bench.click("suggestion");
        REQUIRE(
            (!bench.sees("lastTime") && bench.text("product") != "acme-thing" && bench.text("arguments").isEmpty()));
    }

    void makingShowsHowFarItIs()
    {
        PackagerUiBench bench;
        std::string noise(48 << 20, '\0');

        unsigned x = 1;
        for (char& c : noise)
        {
            c = char((x = x * 1664525u + 1013904223u) >> 24);
        }

        const bool pictures = !qEnvironmentVariableIsEmpty("UPDRAFT_SCREENSHOTS");

        for (int i = 0; i < (pictures ? 12 : 1); ++i)
        {
            bench.put(QStringLiteral("Kit 1.0/noise-%1.bin").arg(i), noise);
        }

        bench.open(bench.dir.filePath("Kit 1.0"));

        if (pictures)
        {
            // they take a while themselves
            bench.click("make");
            UPDRAFT_TRY(bench.sees("bar"), 20000);
            QuickLook::snapBoth(bench.w, "packager-11-making");
            UPDRAFT_TRY(!bench.desk->busy(), 60000);
            bench.desk->dismiss();
        }

        bench.type("version", "2.0.0");
        bench.click("make");
        UPDRAFT_TRY(bench.sees("bar"), 20000);
        REQUIRE((!bench.sees("make") && bench.focused() == "cancel" && !QuickLook::enabled(bench.w, "name")));
        bench.key(Qt::Key_Return);
        UPDRAFT_TRY(!bench.desk->busy(), 20000);
        REQUIRE((bench.sees("make") && bench.message().isEmpty() && bench.focused() == "make"));
        REQUIRE(QDir(bench.dir.filePath("out")).entryList({ "*2.0.0*" }).isEmpty());
    }

    void aFileOnTheIconIsOpened()
    {
        PackagerUiBench bench;
        QFileOpenEvent event(bench.script());

        QCoreApplication::sendEvent(qApp, &event);
        UPDRAFT_TRY_COMPARE(bench.desk->stage(), PackagerDesk::Filling, 20000);
        QuickLook::settle();
        UPDRAFT_COMPARE(bench.text("name"), QString("tidy"));
    }

    // From the file to the signed release without a mouse, in the smallest window.
    void theKeyboardAlone()
    {
        PackagerUiBench bench;

        bench.w->resize(bench.w->minimumSize());
        test::Wait::wait(100);
        bench.answers << bench.script("tidy.sh") << bench.dir.filePath("updates") << bench.keyFile();
        UPDRAFT_COMPARE(bench.focused(), QString("chooseFile"));
        bench.key(Qt::Key_Return);
        UPDRAFT_TRY_COMPARE(bench.desk->stage(), PackagerDesk::Filling, 20000);
        QuickLook::settle();
        UPDRAFT_COMPARE(bench.focused(), QString("version")); // it has none yet
        bench.write("1.4.0");
        bench.tabTo("arguments");
        bench.write("--deep \"two words\"");
        bench.tabTo("release");
        bench.key(Qt::Key_Space);
        bench.tabTo("place");
        bench.tabTo("chooseOutput");
        bench.key(Qt::Key_Return);
        bench.tabTo("keyFile");
        bench.key(Qt::Key_Return);
        bench.tabTo("notes");
        bench.write("Tidier.");
        bench.tabTo("make");
        bench.key(Qt::Key_Return);
        UPDRAFT_TRY(!bench.message().isEmpty(), 60000);
        REQUIRE_MESSAGE(bench.message().startsWith("tidy 1.4.0 for "), qPrintable(bench.message()));
        REQUIRE(bench.message().contains("is approved"));

        const QByteArray manifest = readAll(bench.dir.filePath("updates/releases/tidy/v1.4.0/manifest.json"));

        REQUIRE(manifest.contains("Tidier."));
        bench.key(Qt::Key_N, Qt::ControlModifier);
        UPDRAFT_COMPARE(bench.focused(), QString("chooseFile"));
    }

    // The form grows above the field that has the keyboard: it stays in sight, although nobody moved to another one.
    void theFieldStaysInSightWhenTheFormGrows()
    {
        PackagerUiBench bench;

        bench.w->resize(bench.w->minimumSize());
        bench.open(bench.installer());
        bench.desk->output()->setRelease(true);
        QuickLook::settle();

        QQuickItem* notes = QuickLook::item(bench.w, "notes");

        REQUIRE(notes);
        notes->forceActiveFocus();

        const auto inSight = [&]
        {
            const QRectF where = notes->mapRectToScene(QRectF(0, 0, notes->width(), notes->height()));

            return where.top() >= 0 &&
                   where.bottom() <=
                       QuickLook::item(bench.w, "make")->mapToScene(QPointF()).y(); // above the bar with the button
        };

        UPDRAFT_TRY(inSight(), 5000);
        bench.desk->output()->setPlace(packager_ui::OutputModel::FleetServer);
        UPDRAFT_TRY(QuickLook::item(bench.w, "session"), 5000);
        QuickLook::settle(); // the fields below move only with the next frame
        UPDRAFT_TRY(inSight(), 5000);
        bench.look("packager-server");
    }

    void everyControlHasAName()
    {
        PackagerUiBench bench;

        UPDRAFT_COMPARE(QuickLook::unnamed(bench.w), QString());
        bench.open(bench.installer());
        UPDRAFT_COMPARE(QuickLook::unnamed(bench.w), QString());
        bench.desk->output()->setRelease(true);
        QuickLook::settle();
        UPDRAFT_COMPARE(QuickLook::unnamed(bench.w), QString());
        bench.desk->output()->setPlace(packager_ui::OutputModel::GitHub);
        QuickLook::settle();
        UPDRAFT_COMPARE(QuickLook::unnamed(bench.w), QString());
    }

    // As the console will show it: only the pane, on a desk of the console's own.
    void thePaneStandsAlone()
    {
        PackagerBench bench;
        PackagerDesk desk;

        bench.take(&desk);

        const auto stage = QuickLook::stage("Updraft.Packager", "PackagerPane", { 760, 520 },
                                            { { "desk", QVariant::fromValue(&desk) } });

        PackagerBench::open(&desk, bench.script());
        QuickLook::settle();
        UPDRAFT_COMPARE(QuickLook::text(stage.get(), "name"), QString("tidy"));
        QuickLook::snapBoth(stage.get(), "packager-12-pane");

        keys::KeyRing& ring = keys::KeyRing::shared(); // saved elsewhere while another page was shown
        std::string why;

        REQUIRE(ring.add(base::Crypto::generateKeyPair().secretKey, &why));

        QQuickItem* pane = stage->contentItem()->childItems().first();

        pane->setVisible(false);
        pane->setVisible(true);
        REQUIRE(desk.output()->key()->saved());
    }
};

UPDRAFT_CASE(TstPackagerUi, aFileFillsItselfIn)
UPDRAFT_CASE(TstPackagerUi, anInstallerNobodyKnowsNeedsAPerson)
UPDRAFT_CASE(TstPackagerUi, anInstallerWithoutUpdraftAsksForItsPublisher)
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
