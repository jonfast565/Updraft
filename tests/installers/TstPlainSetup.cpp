// The core of the setup program for plain installers, on a folder of this computer: every change it makes to the disk
// is broken off once, and the version from before has to be there.
#include "BenchDisk.h"
#include "BenchGround.h"
#include "BenchSource.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "updraft/installers/SetupWriter.h"
#include "updraft/pictures/Picture.h"
#include "updraft/plain_setup/SetupPayload.h"
#include "updraft/plain_setup/SetupRun.h"

using updraft::base::Fs;
using updraft::installers::Layout;
using updraft::installers::PackedFile;
using updraft::installers::SetupWriter;
using updraft::test::TempDir;
using End = plain::SetupRun::End;
using Tree = std::map<std::string, std::string>;

class TstPlainSetup
{
public:
    static constexpr std::size_t kMost = 1 << 26;

    static Layout notes(const std::string& version, std::vector<PackedFile> files)
    {
        Layout layout;
        layout.id = "acme-notes";
        layout.name = "Größe 日本";
        layout.version = version;
        layout.publisher = "Müller";
        layout.platform = "windows-x64";
        layout.folder = "C:\\Program Files\\Größe 日本";
        layout.offer = Layout::Offer::Menu;
        layout.starts = "bin/notes.exe";
        layout.files = std::move(files);

        return layout;
    }

    static Layout first()
    {
        return notes("1.2.0",
        {
            PackedFile::folder("bin"), PackedFile::text("bin/notes.exe", "one"), PackedFile::folder("old/deep"),
            PackedFile::text("old/deep/gone.txt", "gone"), PackedFile::text("same.txt", ""), PackedFile::folder("empty")
        });
    }

    static Layout second()
    {
        return notes("1.3.0",
        {
            PackedFile::text("bin/notes.exe", std::string(200000, 'n')), PackedFile::text("new/メモ.txt", "new"),
            PackedFile::text("same.txt", "")
        });
    }

    // The least that has a place for everything the application's own words and picture go into.
    static std::string program()
    {
        std::string out = "MZ the program";

        for (const std::string mark : { "@@MAKER", "@@ABOUT", "@@VERSION1", "@@PRODUCT", "@@VERSION2" })
        {
            for (std::size_t i = 0; i < 80; ++i)
            {
                out += i < mark.size() ? mark[i] : '_';
                out += '\0';
            }
        }

        out += std::string("\xbd\x04\xef\xfe", 4) + std::string(48, '\0');

        for (const char side : { 16, 32, 48 })
        {
            out += std::string("\x28\0\0\0", 4) + side + std::string(3, '\0') + char(side * 2) + std::string(3, '\0') +
                   std::string("\1\0\x20\0", 4) + std::string(24 + std::size_t(side * side * 4 + side * 8), '\0');
        }

        return out;
    }

    static std::string made(const Layout& layout)
    {
        const TempDir folder;

        UPDRAFT_COMPARE(SetupWriter::write(layout, program(), folder.path() + "/a.exe", {}), std::string());
        return *Fs::readFile(folder.path() + "/a.exe", kMost);
    }

    static Tree tree(const std::string& folder)
    {
        Tree out;

        if (!fs::exists(Fs::path(folder)))
        {
            return out;
        }

        for (const auto& entry : fs::recursive_directory_iterator(Fs::path(folder)))
        {
            const std::string name = Fs::utf8(fs::relative(entry.path(), Fs::path(folder)));

            out[name] = entry.is_directory() ? "/" : *Fs::readFile(Fs::utf8(entry.path()), kMost);
        }

        return out;
    }

    static End install(const std::string& bytes, BenchDisk& disk, BenchGround& ground, const std::string& to,
                       std::string* why = nullptr)
    {
        BenchSource source(bytes);
        std::string problem;
        const auto payload = plain::SetupPayload::find(source, &problem);

        REQUIRE_MESSAGE(payload, problem);

        const auto log = [](int)
        {
            return true;
        };

        plain::SetupRun run(disk, ground, log);

        const End end = run.install(*payload, source, to);

        if (why)
        {
            *why = run.why();
        }

        return end;
    }

    static End remove(BenchDisk& disk, BenchGround& ground, const std::string& from)
    {
        const auto log = [](int)
        {
            return true;
        };

        return plain::SetupRun(disk, ground, log).remove(from);
    }

    void itInstallsReplacesAndRemoves()
    {
        const TempDir folder;
        const std::string to = folder.path() + "/Notes";
        BenchDisk disk;
        BenchGround ground;

        REQUIRE(install(made(first()), disk, ground, to) == End::Done);

        Tree now = tree(to);

        UPDRAFT_COMPARE(now["bin/notes.exe"], std::string("one"));
        UPDRAFT_COMPARE(now["empty"], std::string("/"));
        CHECK(now["uninstall.exe"].starts_with("MZ the program"));
        UPDRAFT_COMPARE(now["uninstall.exe"].size(), program().size());
        CHECK_FALSE(now.contains("~setup"));
        UPDRAFT_COMPARE(ground.shown["acme-notes"], to + " 1.2.0");

        REQUIRE(Fs::writeFileAtomic(to + "/old/mine.txt", "a person's"));
        REQUIRE(install(made(second()), disk, ground, to) == End::Done);
        now = tree(to);

        UPDRAFT_COMPARE(now["bin/notes.exe"].size(), std::size_t(200000));
        UPDRAFT_COMPARE(now["new/メモ.txt"], std::string("new"));
        CHECK_FALSE(now.contains("old/deep"));
        CHECK_FALSE(now.contains("empty"));
        CHECK(now.contains("old/mine.txt"));
        UPDRAFT_COMPARE(ground.shown["acme-notes"], to + " 1.3.0");

        std::string why;

        REQUIRE(install(made(first()), disk, ground, to, &why) == End::Failed);
        CHECK(why.find("newer") != std::string::npos);
        CHECK(tree(to) == now);

        REQUIRE(remove(disk, ground, to) == End::Done);
        UPDRAFT_COMPARE(tree(to).size(), std::size_t(2)); // what a person put there, and its folder
        CHECK(ground.shown.empty());
    }

    void everyFailureLeavesWhatWasThere()
    {
        const std::string one = made(first());
        const std::string two = made(second());
        for (const bool isUpgrade : { false, true })
        {
            for (int at = 0;; ++at)
            {
                const TempDir folder;
                const std::string to = folder.path() + "/Notes";
                BenchDisk disk;
                BenchGround ground;

                if (isUpgrade)
                {
                    REQUIRE(install(one, disk, ground, to) == End::Done);
                }

                const Tree before = tree(to);
                const auto shown = ground.shown;

                disk.failAt = at;

                const End end = install(two, disk, ground, to);

                INFO(isUpgrade, " ", at);

                if (disk.failAt > 0)
                {
                    REQUIRE(end == End::Done);
                    break; // it has fewer steps
                }

                if (end == End::Failed)
                {
                    REQUIRE(tree(to) == before);
                    REQUIRE(ground.shown == shown);
                    continue;
                }

                REQUIRE(tree(to)["bin/notes.exe"].size() == std::size_t(200000)); // only the tidying went wrong
            }
        }
    }

    void whatWasCutOffIsPutRight()
    {
        const std::string one = made(first());
        const std::string two = made(second());
        for (int at = 0;; ++at)
        {
            const TempDir folder;
            const std::string to = folder.path() + "/Notes";
            BenchDisk disk;
            BenchGround ground;

            REQUIRE(install(one, disk, ground, to) == End::Done);
            disk.failAt = at;
            disk.staysBroken = true;
            install(two, disk, ground, to);

            const bool isOver = disk.failAt > 0;

            disk.failAt = -1;
            disk.staysBroken = false;
            INFO(at);
            REQUIRE(install(two, disk, ground, to) == End::Done);

            const Tree now = tree(to);

            REQUIRE(now.at("bin/notes.exe").size() == std::size_t(200000));
            REQUIRE_FALSE(now.contains("~setup"));
            REQUIRE_FALSE(now.contains("old/deep/gone.txt"));

            if (isOver)
            {
                break;
            }
        }
    }

    void filesInUse()
    {
        const TempDir folder;
        const std::string to = folder.path() + "/Notes";
        BenchDisk disk;
        BenchGround ground;
        std::string why;

        REQUIRE(install(made(first()), disk, ground, to) == End::Done);

        const Tree before = tree(to);

        disk.locked = { "notes.exe" };
        REQUIRE(install(made(second()), disk, ground, to, &why) == End::Failed);
        CHECK(why.find("Close the application") != std::string::npos);
        CHECK(tree(to) == before);
        REQUIRE(remove(disk, ground, to) == End::Failed);
        CHECK(tree(to) == before);
        CHECK(ground.shown.size() == 1);

        disk.locked.clear();
        disk.oldInUse = true;
        REQUIRE(install(made(second()), disk, ground, to) == End::Restart); // it runs: the new one is in place
        UPDRAFT_COMPARE(tree(to)["bin/notes.exe"].size(), std::size_t(200000));
        CHECK_FALSE(disk.later.empty());
        REQUIRE(install(made(second()), disk, ground, to) == End::Restart); // again, before the computer started again
        disk.oldInUse = false;
        REQUIRE(remove(disk, ground, to) == End::Done);
        CHECK_FALSE(fs::exists(Fs::path(to)));
    }

    void problemsAreSaidBeforeAnythingChanges()
    {
        const TempDir folder;
        const std::string to = folder.path() + "/Notes";
        const std::string good = made(first());
        BenchDisk disk;
        BenchGround ground;
        std::string why;

        disk.free = 1000;

        REQUIRE(install(good, disk, ground, to, &why) == End::Failed);
        CHECK(why.find("space") != std::string::npos);
        disk.free = -1;

        std::string bad = good;

        bad[bad.size() - plain::SetupPayload::kTail - 5] ^= 1;

        REQUIRE(install(bad, disk, ground, to, &why) == End::Failed);
        CHECK(why.find("damaged") != std::string::npos);

        ground.problem = "no registry";
        REQUIRE(install(good, disk, ground, to, &why) == End::Failed);
        UPDRAFT_COMPARE(why, std::string("no registry"));
        CHECK_FALSE(fs::exists(Fs::path(to)));

        Layout other = second();

        other.id = "another";

        REQUIRE(install(good, disk, ground, to) == End::Done);
        REQUIRE(install(made(other), disk, ground, to, &why) == End::Failed);
        CHECK(why.find("Choose another") != std::string::npos);

        BenchSource source(good);
        const auto payload = plain::SetupPayload::find(source, &why);

        const auto log = [](int percent)
        {
            return percent < 20;
        };

        const End end = plain::SetupRun(disk, ground, log).install(*payload, source, to);

        REQUIRE(end == End::Cancelled);
    }

    void aNameOfItsOwnIsRefused()
    {
        for (const char* path : { "uninstall.exe", "Uninstall.JSON", "~setup/x", "a/con.txt", "a:b" })
        {
            const TempDir folder;
            Layout layout = first();

            layout.files.push_back(PackedFile::text(path, ""));
            INFO(path);
            CHECK_FALSE(SetupWriter::write(layout, program(), folder.path() + "/a.exe", {}).empty());
        }
    }

    void theProgramGetsTheApplicationsWordsAndPicture()
    {
        updraft::pictures::Picture red(256, 256);

        for (int i = 0; i < 256 * 256; ++i)
        {
            red.set(i % 256, i / 256, 200, 10, 20, 255);
        }

        Layout layout = first();

        layout.icon = red.toPng();

        const std::string bytes = made(layout);
        const std::string start = bytes.substr(0, program().size());

        CHECK(start.find("@\0@", 0, 3) == std::string::npos);
        CHECK(start.find("G\0r\0\xf6\0", 0, 6) != std::string::npos);
        CHECK(start.find(std::string("\x02\0\x01\0\0\0\0\0", 8)) != std::string::npos); // 1.2.0.0
        CHECK(start.find(std::string("\x14\x0a\xc8\xff", 4)) != std::string::npos);
        CHECK_FALSE(SetupWriter::write(layout, "MZ", "/dev/null", {}).empty()); // no such program
    }
};

UPDRAFT_CASE(TstPlainSetup, itInstallsReplacesAndRemoves)
UPDRAFT_CASE(TstPlainSetup, everyFailureLeavesWhatWasThere)
UPDRAFT_CASE(TstPlainSetup, whatWasCutOffIsPutRight)
UPDRAFT_CASE(TstPlainSetup, filesInUse)
UPDRAFT_CASE(TstPlainSetup, problemsAreSaidBeforeAnythingChanges)
UPDRAFT_CASE(TstPlainSetup, aNameOfItsOwnIsRefused)
UPDRAFT_CASE(TstPlainSetup, theProgramGetsTheApplicationsWordsAndPicture)
