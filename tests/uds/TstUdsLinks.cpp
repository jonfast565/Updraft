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
        const Ground g;
        const Guard on;
        std::string err;
        REQUIRE(!Files::installFile(g.p("new"), g.p("mine/door/secret"), {}, 0644, &err));
        REQUIRE_MESSAGE(err.find("refusing to follow") != std::string::npos, err.c_str());
        REQUIRE(!Files::writeFile(g.p("mine/door/made"), "x", -1, &err));
        REQUIRE(!Files::copyFile(g.p("new"), g.p("mine/door/made"), &err));
        REQUIRE(!Files::makePath(g.p("mine/door/a/b")));
        REQUIRE(!Files::makeSymlink("x", g.p("mine/door/link"), &err));
        REQUIRE(!Files::rename(g.p("new"), g.p("mine/door/made")));
        REQUIRE(!Files::moveTree(g.p("new"), g.p("mine/door/made"), &err));
        g.untouched();
    }

    void nothingIsRemovedOrReadThroughOne()
    {
        const Ground g;
        const Guard on;
        std::string err;
        std::string text;
        REQUIRE(!Files::removeFileOrLink(g.p("mine/door/secret")));
        REQUIRE(!Files::removeEmptyDir(g.p("mine/door/sub")));
        REQUIRE(!Files::removeTree(g.p("mine/door/sub"), &err));
        REQUIRE(!Files::moveTree(g.p("mine/door/secret"), g.p("taken"), &err));
        REQUIRE(!Files::copyFile(g.p("mine/app/file"), g.p("taken"), &err));
        REQUIRE(!Files::readFileLimited(g.p("mine/app/file"), 1000, &text, &err));
        g.untouched();
    }

    void aFileThatIsALinkIsLeftAlone()
    {
        const Ground g;
        const Guard on;
        std::string err;
        REQUIRE(!Files::writeFile(g.p("mine/app/file"), "x", 0644, &err));
        REQUIRE(!Files::installFile(g.p("new"), g.p("mine/app/file"), {}, 0644, &err));
        REQUIRE(!Files::setMode(g.p("mine/app/file"), 0666));
        // removing it removes the link
        REQUIRE(Files::removeFileOrLink(g.p("mine/app/file")));
        g.untouched();
    }

    void aTreeWithLinksIsRemovedWithoutWhatTheyLeadTo()
    {
        const Ground g;
        const Guard on;
        std::string err;
        REQUIRE_MESSAGE(Files::copyTree(g.p("mine"), g.p("copy"), &err), err.c_str());
        UPDRAFT_COMPARE(Files::readLink(g.p("copy/app/file")), g.p("theirs/secret"));
        REQUIRE_MESSAGE(Files::removeTree(g.p("mine"), &err), err.c_str());
        REQUIRE(!Files::existsAny(g.p("mine")));
        g.untouched();
    }

    // On a Mac anybody may give a file of root a second name; that is no link one could see.
    void aSecondNameOfAFileElsewhereKeepsItsPermissions()
    {
        const Ground g;
        const Guard on;
        REQUIRE(::link(g.p("theirs/secret").c_str(), g.p("mine/app/hard").c_str()) == 0);
        REQUIRE(!Files::setMode(g.p("mine/app/hard"), 0666));
        std::string err;
        REQUIRE_MESSAGE(Files::installFile(g.p("new"), g.p("mine/app/hard"), {}, 0644, &err), err.c_str());
        REQUIRE(Files::removeFileOrLink(g.p("mine/app/hard")));
        g.untouched();
    }

    // The copy belongs to root: with the set-user-id bit of somebody's own program it would be a way to become root.
    void aCopyDoesNotBecomeRootsSetUserIdProgram()
    {
        const Ground g;
        std::string err;
        REQUIRE(::chmod(g.p("new").c_str(), 04755) == 0);
        const Guard on;
        REQUIRE(Files::copyFile(g.p("new"), g.p("mine/app/a"), &err));
        UPDRAFT_COMPARE(Ground::mode(g.p("mine/app/a")), 0755);
        REQUIRE(Files::copyTree(g.p("new"), g.p("mine/app/b"), &err));
        UPDRAFT_COMPARE(Ground::mode(g.p("mine/app/b")), 0755);
    }

    // The system's own links (/tmp and /var on a Mac, /bin on Linux) lead on, and ordinary work goes as ever.
    void ordinaryWorkGoesOn()
    {
        const Ground g;
        const Guard on;
        std::string err;
        std::string text;
        REQUIRE_MESSAGE(Files::installFile(g.p("new"), g.p("mine/a/b/c"), {}, 0750, &err), err.c_str());
        UPDRAFT_COMPARE(Ground::mode(g.p("mine/a/b/c")), 0750);
        REQUIRE(Files::readFileLimited(g.p("mine/a/b/c"), 1000, &text, &err));
        UPDRAFT_COMPARE(text, std::string("new"));
        REQUIRE(Files::rename(g.p("mine/a/b/c"), g.p("mine/a/d")));
        REQUIRE(Files::setMode(g.p("mine/a/d"), 0600));
        REQUIRE(Files::removeEmptyDir(g.p("mine/a/b")));
        REQUIRE(Files::makeSymlink("d", g.p("mine/a/link"), &err));
        REQUIRE(Files::moveTree(g.p("mine/a"), g.p("mine/z"), &err));
        REQUIRE(Files::removeTree(g.p("mine/z"), &err));
        REQUIRE(Files::makePath("/tmp")); // a link on a Mac
    }

    void whatSomebodyElseCanChangeIsNoRecord()
    {
        const Ground g;
        std::string text;
        std::string err;

        if (::geteuid() != 0)
        {
            REQUIRE(Files::readRootOwned(g.p("new"), 1000, &text, &err)); // a person's own setup reads its own
        }

        const Guard on;
        REQUIRE(!Files::readRootOwned(g.p("new"), 1000, &text, &err));
        REQUIRE(!Files::copyRootOwned(g.p("new"), g.p("copy"), &err));
        REQUIRE_MESSAGE(Files::readRootOwned("/etc/hosts", 1 << 20, &text, &err), err.c_str());
    }

    void rootsRecordInSomebodysFolder()
    {
        if (::geteuid() != 0)
        {
            return; // only root can make one
        }

        const Ground g;
        std::string err;
        std::string text;
        REQUIRE_MESSAGE(Files::makeRootOwnedDir(g.p("mine/app/.updraft"), &err), err.c_str());
        REQUIRE(Files::writeFile(g.p("mine/app/.updraft/log"), "ours", 0644, &err));
        REQUIRE_MESSAGE(Files::readRootOwned(g.p("mine/app/.updraft/log"), 100, &text, &err), err.c_str());
        // somebody's own folder under the name is thrown away, not taken over
        fs::create_directories(g.p("mine/planted"));
        REQUIRE(writeFile(g.p("mine/planted/log"), "theirs"));
        REQUIRE(::chown(g.p("mine/planted").c_str(), 1000, 1000) == 0);
        REQUIRE(Files::makeRootOwnedDir(g.p("mine/planted"), &err));
        REQUIRE(!Files::existsAny(g.p("mine/planted/log")));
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
