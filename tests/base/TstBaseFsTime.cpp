#include "support/Sys.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "updraft/base/Fs.h"
#include "updraft/base/ScratchDir.h"
#include "updraft/base/ServiceLog.h"
#include "updraft/base/Text.h"
#include "updraft/base/Time.h"
#include "updraft/base/TrustedPath.h"

#include <map>
#include <string>

#ifndef _WIN32
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
#include <filesystem>
#include <fstream>
#include <iterator>

using namespace updraft::base;

class TstBaseFsTime
{
public:
    // remove() takes files and links (a link's target stays) but never a folder; removeTree() takes everything
    void removeAndRemoveTree()
    {
        using updraft::base::Fs;
        const updraft::base::ScratchDir dir;
        const std::string root = dir.path();
        const std::string file = root + "/f";
        const std::string sub = root + "/a/b";
        const std::string link = root + "/l";

        REQUIRE((Fs::makeDirs(sub) && Fs::writeFileAtomic(file, "x") && Fs::writeFileAtomic(sub + "/g", "y")));

        std::error_code ec;

        std::filesystem::create_symlink(Fs::path(file), Fs::path(link), ec);
        REQUIRE(!ec);
        REQUIRE((Fs::remove(link) && Fs::existsAny(file)));
        REQUIRE((Fs::remove(file) && !Fs::existsAny(file)));
        REQUIRE(Fs::remove(root + "/never-there"));
        REQUIRE((!Fs::remove(root + "/a") && Fs::existsAny(sub + "/g")));
        REQUIRE((Fs::removeTree(root + "/a") && !Fs::existsAny(root + "/a")));
        REQUIRE(Fs::freeBytes(root + "/not/yet") > 0);
    }

#ifndef _WIN32
    void aServicesOutputFileStaysSmall()
    {
        const updraft::base::ScratchDir dir;
        const std::string file = dir.path() + "/out.log";
        const int fd = ::open(file.c_str(), O_WRONLY | O_CREAT, 0600); // as launchd hands it over: for writing only

        REQUIRE(fd >= 0);

        const auto say = [fd](const std::string& t)
        {
            REQUIRE(::write(fd, t.data(), t.size()) == ssize_t(t.size()));
        };

        for (int i = 0; i < 100; ++i)
        {
            say("line " + std::to_string(100 + i) + "\n"); // 9 bytes each
        }

        REQUIRE(!ServiceLog::keepSmall(fd, 900, 50));
        REQUIRE(ServiceLog::keepSmall(fd, 899, 50));
        say("after\n");
        ::close(fd);
        UPDRAFT_COMPARE(*Fs::readFile(file, 10000),
                        std::string("line 195\nline 196\nline 197\nline 198\nline 199\nafter\n"));
        REQUIRE(!ServiceLog::keepSmall(-1, 1, 1));
    }
#endif

    void isoRoundTrip()
    {
        const auto iso = Time::parseIso("2026-12-18T09:30:05.123Z");

        REQUIRE(iso);
        UPDRAFT_COMPARE(Time::toIso(*iso, true), std::string("2026-12-18T09:30:05.123Z"));
        UPDRAFT_COMPARE(Time::toIso(*iso), std::string("2026-12-18T09:30:05Z"));
        UPDRAFT_COMPARE(*Time::parseIso("2026-12-18T10:30:05.123+01:00"), *iso);
        UPDRAFT_COMPARE(*Time::parseIso("2024-02-29T00:00:00Z"), *Time::parseIso("2024-02-28T23:00:00-01:00"));

        const auto now = Time::now();

        UPDRAFT_COMPARE(*Time::parseIso(Time::toIso(now, true)), now);
    }

    void isoRefuses()
    {
        for (const char* s :
        {
            "", "2026-12-18", "2026-12-18T09:30:05", "2026-02-30T00:00:00Z", "2026-12-18T24:00:00Z",
            "2026-12-18T09:30:05.Z", "2026-12-18T09:30:05Zjunk", "2026-12-18 09:30:05Z", "2026-1a-18T09:30:05Z",
            "2026-12-18T09:30:05+0100"
        })
        {
            REQUIRE_MESSAGE(!Time::parseIso(s), s);
        }
    }

    void files()
    {
        ::updraft::test::TempDir dir;
        const std::string base = dir.path();
        const std::string text = base + "/a/b/c.txt";

        REQUIRE(Fs::makeDirs(base + "/a/b"));
        REQUIRE(!Fs::existsAny(text));
        REQUIRE(Fs::writeFileAtomic(text, std::string("hello\0world", 11)));
        UPDRAFT_COMPARE(*Fs::readFile(text, 100), std::string("hello\0world", 11));
        std::filesystem::permissions(text, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write);
        REQUIRE(Fs::writeFileAtomic(text, "new"));
#ifndef _WIN32
        UPDRAFT_COMPARE(int(std::filesystem::status(text).permissions() & std::filesystem::perms::all),
                        0600); // not widened by the umask
#endif
        UPDRAFT_COMPARE(*Fs::readFile(text, 100), std::string("new"));

        std::string why;

        REQUIRE((!Fs::readFile(Fs::utf8(Fs::path(text).parent_path()), 100, &why) &&
                 !why.empty())); // a folder is no empty file

        std::string err;

        REQUIRE((!Fs::readFile(text, 2, &err) && !err.empty()));
        REQUIRE(!Fs::readFile(base + "/missing", 10));
        std::filesystem::create_symlink(base + "/nowhere", base + "/dangling");
        REQUIRE(Fs::existsAny(base + "/dangling"));
        UPDRAFT_COMPARE(std::distance(std::filesystem::directory_iterator(base + "/a/b"), {}),
                        1L); // no temp file left behind
    }

    void scratchDirIsPrivateAndGoesAway()
    {
        std::string path;

        {
            const updraft::base::ScratchDir dir;

            REQUIRE(dir.isValid());
            path = dir.path();
#ifdef _WIN32
            REQUIRE(updraft::base::TrustedPath::isPrivate(path)); // Windows: an owner-only access list
#else
            const auto perms = std::filesystem::status(updraft::base::Fs::path(path)).permissions();

            UPDRAFT_COMPARE(perms & std::filesystem::perms::all, std::filesystem::perms::owner_all);
#endif
            REQUIRE(updraft::base::Fs::makeDirs(path + "/a/b"));
            REQUIRE(updraft::base::Fs::writeFileAtomic(path + "/a/b/f", "x"));

            const updraft::base::ScratchDir other;

            REQUIRE(other.path() != path);
        }

        REQUIRE(!updraft::base::Fs::existsAny(path));
    }

    void sharedAndPrivateWrites()
    {
        using updraft::base::Fs;
        const updraft::base::ScratchDir dir;

        namespace fs = std::filesystem;

#ifdef _WIN32
        // no mode bits: a private file has the owner-only access list, a replaced file keeps the list it had
        using updraft::base::TrustedPath;

        REQUIRE(Fs::writeFileAtomic(dir.path() + "/key", "s", Fs::Access::Private));
        REQUIRE(TrustedPath::isPrivate(dir.path() + "/key"));
        REQUIRE(Fs::writeFileAtomic(dir.path() + "/new", "n"));
        REQUIRE(TrustedPath::isPrivate(dir.path() + "/new"));
        REQUIRE(Fs::writeFileAtomic(dir.path() + "/key", "t", Fs::Access::KeepOrShared));
        REQUIRE(TrustedPath::isPrivate(dir.path() + "/key"));

        // in the temp folder, whose rights flow into a new shared file
        const std::string inherited =
            Fs::utf8(fs::temp_directory_path()) + "/updraft-fstime-" + std::to_string(::updraft::test::Sys::pid());

        REQUIRE(Fs::writeFileAtomic(inherited, "p", Fs::Access::KeepOrShared));
        REQUIRE(!TrustedPath::isPrivate(inherited));
        REQUIRE(Fs::writeFileAtomic(inherited, "r", Fs::Access::Private)); // unless it must be private
        REQUIRE(TrustedPath::isPrivate(inherited));
        REQUIRE(Fs::remove(inherited));
#else
        const auto mode = [](const std::string& p)
        {
            return fs::status(Fs::path(p)).permissions() & fs::perms::all;
        };

        REQUIRE(Fs::writeFileAtomic(dir.path() + "/key", "s", Fs::Access::Private));
        UPDRAFT_COMPARE(mode(dir.path() + "/key"), fs::perms::owner_read | fs::perms::owner_write);
        REQUIRE(Fs::writeFileAtomic(dir.path() + "/new", "n"));
        UPDRAFT_COMPARE(mode(dir.path() + "/new"), fs::perms::owner_read | fs::perms::owner_write);
        REQUIRE(Fs::writeFileAtomic(dir.path() + "/shared", "p", Fs::Access::KeepOrShared));
        REQUIRE((mode(dir.path() + "/shared") & fs::perms::owner_read) != fs::perms::none);
        fs::permissions(Fs::path(dir.path() + "/shared"),
                        fs::perms::owner_read | fs::perms::owner_write | fs::perms::group_read);
        REQUIRE(Fs::writeFileAtomic(dir.path() + "/shared", "q",
                                    Fs::Access::KeepOrShared)); // a replaced file keeps its mode
        UPDRAFT_COMPARE(mode(dir.path() + "/shared"),
                        fs::perms::owner_read | fs::perms::owner_write | fs::perms::group_read);
        REQUIRE(Fs::writeFileAtomic(dir.path() + "/shared", "r", Fs::Access::Private)); // unless it must be private
        UPDRAFT_COMPARE(mode(dir.path() + "/shared"), fs::perms::owner_read | fs::perms::owner_write);
#endif
    }

    // Paths on Windows: backslashes are separators, "//server/share" a UNC root, "C:/" a drive root; an absolute path
    // is what the system makes of it. A file another reader holds can still be replaced.
    // They come from the network and from packages: such a name is there or not, but it never throws.
    void namesThatAreNotUnicode()
    {
        ScratchDir dir;
        for (const char* bad :
        {
            "\xc3",
            "a\xff"
            "b.txt",
            "\xed\xa0\x80", "\xf0\x9f"
        })
        {
            const std::string path = dir.path() + "/" + bad;

            REQUIRE(!Fs::readFile(path, 100));
            REQUIRE(!Fs::isAbsolute(bad));
            REQUIRE(!Fs::utf8(Fs::path(path)).empty());
        }

        UPDRAFT_COMPARE(Fs::utf8(Fs::path("caf\xc3\xa9/\xf0\x9f\x98\x80")),
                        std::string("caf\xc3\xa9/\xf0\x9f\x98\x80"));
    }

    void windowsPaths()
    {
#ifdef _WIN32
        UPDRAFT_COMPARE(Fs::cleanPath("C:\\a\\..\\b"), std::string("C:/b"));
        UPDRAFT_COMPARE(Fs::cleanPath("//srv/share/a/.."), std::string("//srv/share"));
        UPDRAFT_COMPARE(Fs::cleanPath("//srv/.."), std::string("/"));
        UPDRAFT_COMPARE(Fs::cleanPath("//"), std::string("/"));
        UPDRAFT_COMPARE(Fs::cleanPath("\\/x"), std::string("//x")); // server x
        UPDRAFT_COMPARE(Fs::absolutePath("c:/x"), std::string("C:/x"));
        REQUIRE(Fs::isAbsolute("/x"));
        UPDRAFT_COMPARE(Fs::absolutePath("C:/../a."), std::string("C:/a"));

        const ::updraft::test::TempDir dir;
        const std::string text = dir.path() + "/held";

        REQUIRE(Fs::writeFileAtomic(text, "one"));

        {
            std::ifstream reader(Fs::path(text)); // the streams do not share deletion

            REQUIRE(reader.good());

            std::string why;
            const bool replaced = Fs::writeFileAtomic(text, "two", &why);

            REQUIRE_MESSAGE(!replaced, "a held file cannot be replaced: the retry gives up");
            REQUIRE_MESSAGE(::updraft::base::Text::contains(why, "cannot replace"), why.c_str());
        }

        for (const auto& e : std::filesystem::directory_iterator(Fs::path(dir.path())))
        {
            UPDRAFT_COMPARE(Fs::utf8(e.path().filename()), std::string("held"));
        }

        REQUIRE(Fs::writeFileAtomic(text, "two"));
        UPDRAFT_COMPARE(*Fs::readFile(text, 16), std::string("two"));
#else
        UPDRAFT_SKIP("Windows paths");
#endif
    }

    // Where somebody else may have put anything: only a file is read, and nothing is waited for.
    void onlyRegularFiles()
    {
#ifdef _WIN32
        UPDRAFT_SKIP("no pipe has a name among files");
#else
        const ScratchDir d;
        const std::string file = d.path() + "/f";
        const std::string pipe = d.path() + "/p";
        const std::string link = d.path() + "/l";

        REQUIRE(Fs::writeFileAtomic(file, "text"));
        REQUIRE(::mkfifo(pipe.c_str(), 0600) == 0);
        REQUIRE(::symlink(pipe.c_str(), link.c_str()) == 0);

        std::string why;

        UPDRAFT_COMPARE(Fs::readRegular(file, 4).value_or("?"), std::string("text"));
        REQUIRE((!Fs::readRegular(file, 3, &why) && Text::contains(why, "larger")));
        REQUIRE((!Fs::readRegular(pipe, 10, &why) && Text::contains(why, "not a file")));
        REQUIRE(!Fs::readRegular(link, 10));
        REQUIRE(!Fs::readRegular(d.path(), 10));
        REQUIRE(!Fs::readRegular("/dev/zero", 10));
        REQUIRE(!Fs::readRegular(file + "x", 10));

        // A program in a folder of a person's is not one the administrator may start unasked.
        REQUIRE(TrustedPath::onlyAdministratorsChange("/bin/sh"));
        REQUIRE((::geteuid() == 0 || !TrustedPath::onlyAdministratorsChange(file)));
        REQUIRE(!TrustedPath::onlyAdministratorsChange(file + "x"));
#endif
    }

    void pathsAreMadeClean()
    {
        for (const auto& [path, want] : std::map<std::string, std::string>
        {
            { "/a/b/../c", "/a/c" },
            { "a/./b", "a/b" },
            { "a//b/", "a/b" },
            { "./a", "a" },
            { "a/..", "." },
            { "../a", "../a" },
            { "a/../../b", "../b" },
            { "/..", "/.." },
            { "/../x", "/../x" },
            { "/", "/" },
            { "...", "..." },
            { ".a/a.", ".a/a." },
            { "x y/\u00e9", "x y/\u00e9" },
            { "", "" },
            { ".", "." },
            { "/x/../", "/" },
            { "..//../x", "../../x" }
        })
        {
            UPDRAFT_COMPARE(Fs::cleanPath(path), want);
            UPDRAFT_COMPARE(Fs::cleanPath(want), want);
        }

        UPDRAFT_COMPARE(Fs::cleanFromRoot("/../../x/./y/.."), std::string("/x"));
        UPDRAFT_COMPARE(Fs::cleanFromRoot("/.."), std::string("/"));
        UPDRAFT_COMPARE(Fs::cleanFromRoot("../x"), std::string("../x"));
        UPDRAFT_COMPARE(Fs::folderOf("/x"), std::string("/"));
        UPDRAFT_COMPARE(Fs::folderOf("a/b/c"), std::string("a/b"));
        UPDRAFT_COMPARE(Fs::folderOf("c"), std::string("."));

        const std::string here = Fs::cleanPath(Fs::utf8(std::filesystem::current_path().generic_u8string()));

        UPDRAFT_COMPARE(Fs::absolutePath("a/../b"), here + "/b");
        UPDRAFT_COMPARE(Fs::absolutePath("."), here);
#ifndef _WIN32
        UPDRAFT_COMPARE(Fs::absolutePath("/x/./y"), std::string("/x/y"));
#endif

        // a folder that is not there yet is on the drive of the nearest one that is
        REQUIRE((Fs::freeBytes("") > 0 && Fs::freeBytes(here + "/not/yet/there") > 0));
        REQUIRE(Fs::freeBytes("no-such-folder/here") > 0);
    }
};

UPDRAFT_CASE(TstBaseFsTime, onlyRegularFiles)
UPDRAFT_CASE(TstBaseFsTime, removeAndRemoveTree)
UPDRAFT_CASE(TstBaseFsTime, isoRoundTrip)
UPDRAFT_CASE(TstBaseFsTime, isoRefuses)
UPDRAFT_CASE(TstBaseFsTime, files)
UPDRAFT_CASE(TstBaseFsTime, scratchDirIsPrivateAndGoesAway)
UPDRAFT_CASE(TstBaseFsTime, sharedAndPrivateWrites)
UPDRAFT_CASE(TstBaseFsTime, namesThatAreNotUnicode)
UPDRAFT_CASE(TstBaseFsTime, windowsPaths)
#ifndef _WIN32
UPDRAFT_CASE(TstBaseFsTime, aServicesOutputFileStaysSmall)
#endif
UPDRAFT_CASE(TstBaseFsTime, pathsAreMadeClean)
