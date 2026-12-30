// The help window, driven as a person would, and which viewer the help opens in.
#include "../support/QuickLook.h"
#include "support/Test.h"
#include "updraft/help_ui/HelpFiles.h"
#include "updraft/help_ui/HelpViewer.h"
#include "updraft/quick_style/ArticleText.h"
#include "updraft/quick_style/HelpDoor.h"
#include "updraft/quick_style/ReleaseNotes.h"

#include <QSettings>
#include <QTemporaryDir>

using namespace updraft;
using test::QuickLook;

class TstHelpUi
{
public:
    QTemporaryDir dir;
    QSettings settings{ dir.filePath("s.ini"), QSettings::IniFormat };

    static bool none(const QString&) { return false; }

    void itOpensWhereSomebodyIs()
    {
        help_ui::HelpViewer viewer(&settings, &none);

        CHECK(quick_style::HelpDoor::there());
        quick_style::HelpDoor::open("console.overview");
        REQUIRE(viewer.window());

        QQuickWindow* w = viewer.window()->window();

        UPDRAFT_TRY(w->isVisible(), 5000);
        UPDRAFT_COMPARE(viewer.window()->desk()->topic(), QString("find-your-way"));
        UPDRAFT_COMPARE(QuickLook::text(w, "articleTitle"), QString("Find your way around"));
        quick_style::HelpDoor::open("second-factor"); // an article itself, in the same window
        UPDRAFT_COMPARE(viewer.window()->desk()->topic(), QString("second-factor"));
        quick_style::HelpDoor::open("no.such.page");
        UPDRAFT_COMPARE(viewer.window()->desk()->topic(), QString("what-updraft-does"));
        CHECK(QuickLook::unnamed(w).isEmpty());
        QuickLook::snapBoth(w, "help-start");
        quick_style::HelpDoor::open("set-up-a-fleet");
        QuickLook::snapBoth(w, "help-article");
        quick_style::HelpDoor::open("roll-out-a-version");
        QuickLook::snapBoth(w, "help-picture");
    }

    void theSystemsViewerComesFirst()
    {
        QStringList shown;

        const auto system = [&shown](const QString& topic)
        {
            shown << topic;
            return true;
        };

        {
            help_ui::HelpViewer viewer(&settings, system);

            quick_style::HelpDoor::open("console.overview");
            quick_style::HelpDoor::open("add-a-machine");
            UPDRAFT_COMPARE(shown, QStringList({ "find-your-way", "add-a-machine" }));
            CHECK(!viewer.window());
        }

        CHECK(!quick_style::HelpDoor::there());
        quick_style::HelpDoor::open("console.overview"); // nobody is there any more
        UPDRAFT_COMPARE(shown.size(), qsizetype(2));
    }

    void searchingByKeyboard()
    {
        help_ui::HelpViewer viewer(&settings, &none);

        viewer.show("set-up-a-fleet");

        QQuickWindow* w = viewer.window()->window();
        help_ui::HelpDesk* desk = viewer.window()->desk();

        UPDRAFT_TRY(w->isActive(), 5000);
        QTest::keySequence(w, QKeySequence::Find);

        for (const char c : { 'p', 'h', 'o', 'n', 'e' })
        {
            QTest::keyClick(w, c);
        }

        UPDRAFT_COMPARE(desk->search(), QString("phone"));
        UPDRAFT_COMPARE(desk->topics()->rows().first().value("key").toString(), QString("second-factor"));
        QuickLook::settle();
        QuickLook::snapBoth(w, "help-search");
        UPDRAFT_COMPARE(QuickLook::version(w), "Updraft " + quick_style::Theme::version());
        QTest::keyClick(w, Qt::Key_Return);
        UPDRAFT_COMPARE(desk->topic(), QString("second-factor"));
        desk->setSearch("zzzz");
        QuickLook::settle();
        CHECK(QuickLook::item(w, "nothingFound"));
        QuickLook::snapBoth(w, "help-nothing");
        REQUIRE(QuickLook::click(w, "emptyAction"));
        CHECK(!QuickLook::item(w, "nothingFound"));
        UPDRAFT_COMPARE(size_t(desk->topics()->count()), help_ui::HelpFiles::book().topics().size());
    }

    void backAndForward()
    {
        help_ui::HelpViewer viewer(&settings, &none);

        viewer.show("what-updraft-does");

        QQuickWindow* w = viewer.window()->window();
        help_ui::HelpDesk* desk = viewer.window()->desk();

        UPDRAFT_TRY(w->isActive(), 5000);
        CHECK(!QuickLook::enabled(w, "back"));
        REQUIRE(QuickLook::click(w, "related-set-up-a-fleet"));
        UPDRAFT_COMPARE(desk->topic(), QString("set-up-a-fleet"));
        REQUIRE(QuickLook::click(w, "back"));
        UPDRAFT_COMPARE(desk->topic(), QString("what-updraft-does"));
        REQUIRE(QuickLook::click(w, "forward"));
        UPDRAFT_COMPARE(desk->topic(), QString("set-up-a-fleet"));
        CHECK(!QuickLook::enabled(w, "forward"));
        desk->back();
        desk->open("second-factor"); // from here on another way
        CHECK(!desk->canGoForward());
    }

    void onlyTheWebLeavesTheWindow()
    {
        QList<QUrl> opened;
        const auto before = quick_style::ReleaseNotes::opener();

        quick_style::ReleaseNotes::opener() = [&opened](const QUrl& u)
        {
            opened << u;
        };

        help_ui::HelpDesk desk(help_ui::HelpFiles::book());

        desk.follow("help:add-a-machine");
        UPDRAFT_COMPARE(desk.topic(), QString("add-a-machine"));
        desk.follow("file:///etc/passwd");
        desk.follow("help:gone");
        desk.follow("https://example.org/a");
        UPDRAFT_COMPARE(desk.topic(), QString("add-a-machine"));
        UPDRAFT_COMPARE(opened, QList<QUrl>{ QUrl("https://example.org/a") });
        quick_style::ReleaseNotes::opener() = before;
    }

    void picturesAreOnlyOurs()
    {
        const QString html = quick_style::ArticleText::html(
            "![a](https://example.org/x.png) ![b](pictures/no-such.png) <b>raw</b>", QColor(Qt::blue), 400);

        CHECK(!html.contains("<img"));
        CHECK(!html.contains("example.org/x.png"));
    }
};

UPDRAFT_CASE(TstHelpUi, itOpensWhereSomebodyIs)
UPDRAFT_CASE(TstHelpUi, theSystemsViewerComesFirst)
UPDRAFT_CASE(TstHelpUi, searchingByKeyboard)
UPDRAFT_CASE(TstHelpUi, backAndForward)
UPDRAFT_CASE(TstHelpUi, onlyTheWebLeavesTheWindow)
UPDRAFT_CASE(TstHelpUi, picturesAreOnlyOurs)
