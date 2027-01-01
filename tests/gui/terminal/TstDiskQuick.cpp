#include "DiskQuickRig.h"

#include "updraft/base/Fs.h"
#include "updraft/session_ui/DiskWords.h"

#include <QGuiApplication>

using base::Fs;
using fleet_ui::DiskDesk;
using fleet_ui::DiskFolder;
using fleet_ui::DiskWords;
using test::QuickLook;

class TstDiskQuick
{
public:
    void cleanup() { keys::KeyRing::use(nullptr); }

    // Everything there is to do with files, one after the other, in the window.
    void filesGoBothWaysAndAreChanged()
    {
        DiskQuickRig rig;
        QQuickWindow* window = rig.c->w();

        UPDRAFT_COMPARE(QuickLook::unnamed(window), QString());
        QuickLook::snapBoth(window, "files-1-ask");
        rig.start(true);
        rig.look("");

        DiskDesk* desk = rig.desk();
        DiskFolder* folder = desk->folder();

        UPDRAFT_COMPARE(rig.names(), QString("archive, logs, notes.txt, old <b>plans.txt, report.pdf"));
        REQUIRE((!QuickLook::enabled(window, "get") && !QuickLook::enabled(window, "delete")));
        REQUIRE((QuickLook::enabled(window, "sendHere") && QuickLook::enabled(window, "newFolder")));
        folder->sortBy(DiskFolder::Size);
        UPDRAFT_COMPARE(rig.names(), QString("archive, logs, report.pdf, notes.txt, old <b>plans.txt"));
        REQUIRE(rig.c->click("hidden"));
        REQUIRE(rig.names().contains(".profile"));
        rig.c->write("folderSearch", "zzz");
        REQUIRE((folder->state() == DiskFolder::NoMatch && rig.c->shown("folderEmpty")));
        rig.c->write("folderSearch", "");
        REQUIRE(rig.c->click("tick-report.pdf"));
        REQUIRE(rig.c->click("tick-logs"));
        UPDRAFT_COMPARE(rig.c->text("folderAbout"), QString("2 ticked, 1 of them folders"));

        // to this computer
        rig.getTo = QString::fromStdString(rig.here("got"));
        REQUIRE(rig.c->click("get"));
        UPDRAFT_TRY(Fs::readFile(rig.here("got/logs/two.log"), 100).value_or("") == "22", 10000);
        UPDRAFT_TRY(Fs::readFile(rig.here("got/report.pdf"), 1 << 20).value_or("").size() == 300'000, 10000);
        UPDRAFT_TRY(desk->queue()->rows()->count() == 1 && desk->queue()->rows()->rows()[0]["here"].toBool(), 10000);
        UPDRAFT_COMPARE(desk->queue()->rows()->rows()[0]["title"].toString(), QString("Get logs and 1 more"));
        UPDRAFT_COMPARE(QuickLook::unnamed(window), QString());
        QuickLook::snapBoth(window, "files-2-folder");

        // once more: what is there is not replaced without a word
        REQUIRE(rig.c->click("get"));
        QuickLook::snapBoth(window, "files-3-replace");
        rig.c->answer(false);
        UPDRAFT_COMPARE(desk->queue()->rows()->count(), 1);

        // and from it
        rig.toSend = { QString::fromStdString(rig.here("letter.txt")) };
        desk->sendFiles();
        UPDRAFT_TRY(Fs::readFile(rig.there("letter.txt"), 100).value_or("") == "dear machine", 10000);
        UPDRAFT_TRY(rig.names().contains("letter.txt"), 10000); // the folder was read again

        // copied within the machine
        REQUIRE(rig.c->click("tick-logs")); // no longer
        REQUIRE(rig.c->click("carry"));
        REQUIRE((rig.c->shown("carried") && !QuickLook::enabled(window, "copyHere")));
        rig.look("archive");
        UPDRAFT_COMPARE(int(folder->state()), int(DiskFolder::Empty));
        QuickLook::snapBoth(window, "files-4-carried");
        REQUIRE(rig.c->click("copyHere"));
        UPDRAFT_TRY(rig.names() == "report.pdf", 10000);
        REQUIRE((!rig.c->shown("carried") && Fs::existsAny(rig.there("report.pdf"))));

        // a new folder, another name
        REQUIRE(rig.c->click("newFolder"));
        rig.c->write("newName", "REPORT.pdf");
        REQUIRE(!desk->naming()->problem().isEmpty());
        QuickLook::snapBoth(window, "files-5-name");
        rig.c->write("newName", "May");
        rig.c->answer(true);
        UPDRAFT_TRY(rig.names() == "May, report.pdf", 10000);
        folder->choose("May");
        REQUIRE(rig.c->click("rename"));
        rig.c->write("newName", "June");
        rig.c->answer(true);
        UPDRAFT_TRY(rig.names() == "June, report.pdf", 10000);

        // gone for good, after it was said how much it is
        folder->choose("report.pdf");
        REQUIRE(rig.c->click("delete"));
        UPDRAFT_TRY(desk->sure()->title() == "Delete report.pdf on build-04?", 5000);
        REQUIRE(desk->sure()->words().startsWith("1 file or folder, 293.0 KiB"));
        rig.c->answer(false);
        REQUIRE(Fs::existsAny(rig.there("archive/report.pdf")));
        REQUIRE(rig.c->click("delete"));
        UPDRAFT_TRY(!desk->said().isEmpty() || !desk->sure()->title().isEmpty(), 5000);
        test::Wait::wait(400);
        rig.c->answer(true);
        UPDRAFT_TRY(rig.names() == "June", 10000);
        REQUIRE(!Fs::existsAny(rig.there("archive/report.pdf")));

        UPDRAFT_TRY(rig.history().find("delete") != std::string::npos, 5000);
        REQUIRE(rig.c->click("up"));
        UPDRAFT_TRY(rig.names().contains("archive"), 5000);
        REQUIRE(rig.c->click("end"));
        rig.c->answer(true);
        UPDRAFT_TRY(!desk->live() && !desk->inSession(), 5000);
    }

    void whoMayOnlyLookCanGet()
    {
        DiskQuickRig rig(false);

        REQUIRE(rig.c->click("scope1"));
        REQUIRE(rig.c->click("start"));
        UPDRAFT_TRY(rig.c->problem() == DiskWords::reason("files-change-off"), 15000);
        REQUIRE(rig.c->click("scope0"));
        rig.start(false);
        rig.look("");
        rig.desk()->folder()->choose("notes.txt");
        QuickLook::settle();

        QQuickWindow* window = rig.c->w();

        REQUIRE((QuickLook::enabled(window, "get") && !QuickLook::enabled(window, "delete") &&
                 !QuickLook::enabled(window, "sendHere") && !QuickLook::enabled(window, "newFolder")));
        UPDRAFT_COMPARE(rig.c->text("folderWhy"), QString("This session is only to look and get."));
        QuickLook::snapBoth(window, "files-6-only-look");

        // the agent's own folder stays closed, and says so
        rig.desk()->go(QString::fromStdString(rig.dir.filePath("state")));
        UPDRAFT_TRY(rig.desk()->folder()->state() == DiskFolder::Failed, 5000);
        UPDRAFT_COMPARE(rig.desk()->folder()->note(), DiskWords::reason("own"));
    }

    // Every code that the library gives has a sentence.
    void everyReasonHasWords()
    {
        for (const char* code :
             {
                 "gone", "exists", "permission", "link", "special", "volume", "full", "not-empty", "not-folder",
                 "failed", "in-use", "name", "own", "not-listed", "system-folder", "path", "into-itself", "same",
                 "size", "disk", "hash", "protocol", "too-many", "links-left", "away", "unknown", "removed", "over",
                 "more", "files-off", "files-change-off", "cosign"
             })
        {
            REQUIRE_MESSAGE(DiskWords::reason(code).endsWith(u'.'), code);
        }
    }
};

UPDRAFT_CASE(TstDiskQuick, filesGoBothWaysAndAreChanged)
UPDRAFT_CASE(TstDiskQuick, whoMayOnlyLookCanGet)
UPDRAFT_CASE(TstDiskQuick, everyReasonHasWords)
