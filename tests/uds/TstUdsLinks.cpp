// Links that somebody else planted, and an administrator's process that writes there. The guard is forced on here, so
// the folders of this test's own user count as somebody else's. As real root (a container) the same cases run for real.
#include "Ground.h"
#include "Guard.h"
#include "support/Test.h"
#include "support/TestUtil.h"
#include "updraft/uds/Files.h"

#include <filesystem>
#include <sys/stat.h>
#include <unistd.h>

using updraft::uds::Files;
using updraft::test::writeFile;
namespace fs = std::filesystem;

class TstUdsLinks
{
public:
    void nothingIsWrittenThroughAPlantedFolderLink()
    {
        const Ground ground;
        const Guard on;
        std::string err;

        REQUIRE(!Files::installFile(ground.p("new"), ground.p("mine/door/secret"), {}, 0644, &err));
        REQUIRE_MESSAGE(err.find("refusing to follow") != std::string::npos, err.c_str());
        REQUIRE(!Files::writeFile(ground.p("mine/door/made"), "x", -1, &err));
        REQUIRE(!Files::copyFile(ground.p("new"), ground.p("mine/door/made"), &err));
        REQUIRE(!Files::makePath(ground.p("mine/door/a/b")));
        REQUIRE(!Files::makeSymlink("x", ground.p("mine/door/link"), &err));
        REQUIRE(!Files::rename(ground.p("new"), ground.p("mine/door/made")));
        REQUIRE(!Files::moveTree(ground.p("new"), ground.p("mine/door/made"), &err));
        ground.untouched();
    }

    void nothingIsRemovedOrReadThroughOne()
    {
        const Ground ground;
        const Guard on;
        std::string err;
        std::string text;

        REQUIRE(!Files::removeFileOrLink(ground.p("mine/door/secret")));
        REQUIRE(!Files::removeEmptyDir(ground.p("mine/door/sub")));
        REQUIRE(!Files::removeTree(ground.p("mine/door/sub"), &err));
        REQUIRE(!Files::moveTree(ground.p("mine/door/secret"), ground.p("taken"), &err));
        REQUIRE(!Files::copyFile(ground.p("mine/app/file"), ground.p("taken"), &err));
        REQUIRE(!Files::readFileLimited(ground.p("mine/app/file"), 1000, &text, &err));
        ground.untouched();
    }

    void aFileThatIsALinkIsLeftAlone()
    {
        const Ground ground;
        const Guard on;
        std::string err;

        REQUIRE(!Files::writeFile(ground.p("mine/app/file"), "x", 0644, &err));
        REQUIRE(!Files::installFile(ground.p("new"), ground.p("mine/app/file"), {}, 0644, &err));
        REQUIRE(!Files::setMode(ground.p("mine/app/file"), 0666));

        // removing it removes the link
        REQUIRE(Files::removeFileOrLink(ground.p("mine/app/file")));
        ground.untouched();
    }

    void aTreeWithLinksIsRemovedWithoutWhatTheyLeadTo()
    {
        const Ground ground;
        const Guard on;
        std::string err;

        REQUIRE_MESSAGE(Files::copyTree(ground.p("mine"), ground.p("copy"), &err), err.c_str());
        UPDRAFT_COMPARE(Files::readLink(ground.p("copy/app/file")), ground.p("theirs/secret"));
        REQUIRE_MESSAGE(Files::removeTree(ground.p("mine"), &err), err.c_str());
        REQUIRE(!Files::existsAny(ground.p("mine")));
        ground.untouched();
    }

    // On a Mac anybody may give a file of root a second name; that is no link one could see.
    void aSecondNameOfAFileElsewhereKeepsItsPermissions()
    {
        const Ground ground;
        const Guard on;

        REQUIRE(::link(ground.p("theirs/secret").c_str(), ground.p("mine/app/hard").c_str()) == 0);
        REQUIRE(!Files::setMode(ground.p("mine/app/hard"), 0666));

        std::string err;

        REQUIRE_MESSAGE(Files::installFile(ground.p("new"), ground.p("mine/app/hard"), {}, 0644, &err), err.c_str());
        REQUIRE(Files::removeFileOrLink(ground.p("mine/app/hard")));
        ground.untouched();
    }

    // The copy belongs to root: with the set-user-id bit of somebody's own program it would be a way to become root.
    void aCopyDoesNotBecomeRootsSetUserIdProgram()
    {
        const Ground ground;
        std::string err;

        REQUIRE(::chmod(ground.p("new").c_str(), 04755) == 0);

        const Guard on;

        REQUIRE(Files::copyFile(ground.p("new"), ground.p("mine/app/a"), &err));
        UPDRAFT_COMPARE(Ground::mode(ground.p("mine/app/a")), 0755);
        REQUIRE(Files::copyTree(ground.p("new"), ground.p("mine/app/b"), &err));
        UPDRAFT_COMPARE(Ground::mode(ground.p("mine/app/b")), 0755);
    }

    // The system's own links (/tmp and /var on a Mac, /bin on Linux) lead on, and ordinary work goes as ever.
    void ordinaryWorkGoesOn()
    {
        const Ground ground;
        const Guard on;
        std::string err;
        std::string text;

        REQUIRE_MESSAGE(Files::installFile(ground.p("new"), ground.p("mine/a/b/c"), {}, 0750, &err), err.c_str());
        UPDRAFT_COMPARE(Ground::mode(ground.p("mine/a/b/c")), 0750);
        REQUIRE(Files::readFileLimited(ground.p("mine/a/b/c"), 1000, &text, &err));
        UPDRAFT_COMPARE(text, std::string("new"));
        REQUIRE(Files::rename(ground.p("mine/a/b/c"), ground.p("mine/a/d")));
        REQUIRE(Files::setMode(ground.p("mine/a/d"), 0600));
        REQUIRE(Files::removeEmptyDir(ground.p("mine/a/b")));
        REQUIRE(Files::makeSymlink("d", ground.p("mine/a/link"), &err));
        REQUIRE(Files::moveTree(ground.p("mine/a"), ground.p("mine/z"), &err));
        REQUIRE(Files::removeTree(ground.p("mine/z"), &err));
        REQUIRE(Files::makePath("/tmp")); // a link on a Mac
    }

    void whatSomebodyElseCanChangeIsNoRecord()
    {
        const Ground ground;
        std::string text;
        std::string err;

        if (::geteuid() != 0)
        {
            REQUIRE(Files::readRootOwned(ground.p("new"), 1000, &text, &err)); // a person's own setup reads its own
        }

        const Guard on;

        REQUIRE(!Files::readRootOwned(ground.p("new"), 1000, &text, &err));
        REQUIRE(!Files::copyRootOwned(ground.p("new"), ground.p("copy"), &err));
        REQUIRE_MESSAGE(Files::readRootOwned("/etc/hosts", 1 << 20, &text, &err), err.c_str());
    }

    void rootsRecordInSomebodysFolder()
    {
        if (::geteuid() != 0)
        {
            return; // only root can make one
        }

        const Ground ground;
        std::string err;
        std::string text;

        REQUIRE_MESSAGE(Files::makeRootOwnedDir(ground.p("mine/app/.updraft"), &err), err.c_str());
        REQUIRE(Files::writeFile(ground.p("mine/app/.updraft/log"), "ours", 0644, &err));
        REQUIRE_MESSAGE(Files::readRootOwned(ground.p("mine/app/.updraft/log"), 100, &text, &err), err.c_str());

        // somebody's own folder under the name is thrown away, not taken over
        fs::create_directories(ground.p("mine/planted"));
        REQUIRE(writeFile(ground.p("mine/planted/log"), "theirs"));
        REQUIRE(::chown(ground.p("mine/planted").c_str(), 1000, 1000) == 0);
        REQUIRE(Files::makeRootOwnedDir(ground.p("mine/planted"), &err));
        REQUIRE(!Files::existsAny(ground.p("mine/planted/log")));
    }
};

UPDRAFT_CASE(TstUdsLinks, nothingIsWrittenThroughAPlantedFolderLink)
UPDRAFT_CASE(TstUdsLinks, nothingIsRemovedOrReadThroughOne)
UPDRAFT_CASE(TstUdsLinks, aFileThatIsALinkIsLeftAlone)
UPDRAFT_CASE(TstUdsLinks, aTreeWithLinksIsRemovedWithoutWhatTheyLeadTo)
UPDRAFT_CASE(TstUdsLinks, aSecondNameOfAFileElsewhereKeepsItsPermissions)
UPDRAFT_CASE(TstUdsLinks, aCopyDoesNotBecomeRootsSetUserIdProgram)
UPDRAFT_CASE(TstUdsLinks, ordinaryWorkGoesOn)
UPDRAFT_CASE(TstUdsLinks, whatSomebodyElseCanChangeIsNoRecord)
UPDRAFT_CASE(TstUdsLinks, rootsRecordInSomebodysFolder)
