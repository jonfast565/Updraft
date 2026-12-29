// .deb and .rpm from plain files. bsdtar reads both back where it is; UPDRAFT_KEEP_INSTALLERS=FOLDER keeps them, to be
// installed on a real system by hand.
#include "support/TempDir.h"
#include "support/Test.h"
#include "updraft/base/Environment.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/installers/DebWriter.h"
#include "updraft/installers/LinuxLayout.h"
#include "updraft/installers/RpmWriter.h"

#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

using namespace updraft::installers;
using updraft::base::Fs;
using updraft::base::Process;
using updraft::base::Text;

namespace
{

const std::string kProgram = "#!/bin/sh\necho \"Notes $1\"\n";

}

class TstLinuxInstallers
{
public:
    static Layout notes(const std::string& big, const std::string& version = "1.2.0")
    {
        Layout layout;
        layout.id = "acme-notes";
        layout.name = "Acme Notes";
        layout.version = version;
        layout.publisher = "Acme";
        layout.platform = "linux-arm64";
        layout.folder = "/opt/Acme Notes";
        layout.offer = Layout::Offer::Terminal;
        layout.starts = "bin/notes";

        layout.files =
        {
            PackedFile::folder("bin"),
            PackedFile::text("bin/notes", kProgram, 0755),
            PackedFile::folder("share"),
            PackedFile::onDisk("share/big.bin", big,
                               std::int64_t(std::filesystem::file_size(Fs::path(big)))),
            PackedFile::text("share/empty", ""),
            PackedFile::text("share/Größe.txt", "Größe\n"),
            PackedFile::link("share/now", "big.bin")
        };

        return layout;
    }

    static std::string bigFile(const std::string& folder)
    {
        std::string bytes;

        for (int i = 0; i < 200000; ++i)
        {
            bytes += char(i * i % 251);
        }

        REQUIRE(Fs::writeFileAtomic(folder + "/big", bytes));
        return folder + "/big";
    }

    static std::string write(const LinuxContents& contents, bool isRpm, const std::string& file, const Job& job = {})
    {
        return isRpm ? RpmWriter::write(contents, file, job) : DebWriter::write(contents, file, job);
    }

    static LinuxContents contents(const Layout& layout, bool isRpm)
    {
        return LinuxLayout::of(layout, isRpm ? LinuxLayout::Kind::Rpm : LinuxLayout::Kind::Deb);
    }

    static std::string bsdtar()
    {
        for (const char* place : { "/usr/bin/bsdtar", "/usr/bin/tar" })
        {
            const auto said = Process::run(place, { "--version" });
            if (Text::contains(said.output, "bsdtar"))
            {
                return place;
            }
        }

        return {};
    }

    static void unpack(const std::string& file, const std::string& to, const std::string& tar)
    {
        REQUIRE(Fs::makeDirs(to));

        const auto done = Process::run(tar, { "-xf", file, "-C", to });

        REQUIRE_MESSAGE(done.exitCode == 0, done.error.c_str());
    }

    void anotherProgramReadsThemBack()
    {
        const std::string tar = bsdtar();

        if (tar.empty())
        {
            UPDRAFT_SKIP("no bsdtar here");
        }

        const updraft::test::TempDir work;
        const std::string big = bigFile(work.path());
        for (const bool isRpm : { false, true })
        {
            const std::string file = work.path() + (isRpm ? "/a.rpm" : "/a.deb");
            std::string root = work.path() + (isRpm ? "/rpm" : "/deb");

            UPDRAFT_COMPARE(write(contents(notes(big), isRpm), isRpm, file), std::string());
            unpack(file, root, tar);

            if (!isRpm)
            {
                unpack(root + "/data.tar.gz", root + "/data", tar);
                unpack(root + "/control.tar.gz", root + "/control", tar);

                const std::string control = Fs::readFile(root + "/control/control", 9999).value_or("");

                CHECK(Text::contains(control, "Package: acme-notes\nVersion: 1.2.0\nArchitecture: arm64\n"));
                CHECK(!Fs::existsAny(root + "/control/postinst")); // it runs nothing
                CHECK(!Fs::existsAny(root + "/control/prerm"));
                root += "/data";
            }

            const std::string at = root + "/opt/Acme Notes/";

            UPDRAFT_COMPARE(Fs::readFile(at + "bin/notes", 9999).value_or(""), kProgram);
            CHECK(Fs::readFile(at + "share/big.bin", 1 << 20) == Fs::readFile(big, 1 << 20));
            UPDRAFT_COMPARE(Fs::readFile(at + "share/Größe.txt", 99).value_or(""), std::string("Größe\n"));
            UPDRAFT_COMPARE(Fs::readFile(at + "share/empty", 99).value_or("none"), std::string());
            UPDRAFT_COMPARE(Fs::utf8(std::filesystem::read_symlink(Fs::path(at + "share/now"))),
                            std::string("big.bin"));
            UPDRAFT_COMPARE(Fs::utf8(std::filesystem::read_symlink(Fs::path(root + "/usr/bin/notes"))),
                            std::string("/opt/Acme Notes/bin/notes"));

            const auto rights = std::filesystem::status(Fs::path(at + "bin/notes")).permissions();

            CHECK((rights & std::filesystem::perms::owner_exec) != std::filesystem::perms::none);
        }
    }

    void theMenuEntryQuotesWhatItStarts()
    {
        const updraft::test::TempDir work;
        Layout layout = notes(bigFile(work.path()));
        layout.offer = Layout::Offer::Menu;
        layout.folder = "/opt/100% $Notes";
        layout.icon = "png";

        const LinuxContents made = contents(layout, false);

        const auto is = [](const char* path)
        {
            return [path](const PackedFile& file)
            {
                return file.path == path;
            };
        };

        const auto entry = std::ranges::find_if(made.files, is("/usr/share/applications/acme-notes.desktop"));

        REQUIRE(entry != made.files.end());
        CHECK(Text::contains(entry->data, "Name=Acme Notes\n"));
        CHECK(Text::contains(entry->data, "Exec=\"/opt/100%% \\\\$Notes/bin/notes\"\n"));
        CHECK(Text::contains(entry->data, "Icon=acme-notes\n"));
        CHECK(std::ranges::any_of(made.files, is("/usr/share/icons/hicolor/256x256/apps/acme-notes.png")));
        CHECK(!std::ranges::any_of(made.files, is("/usr/bin/notes")));
    }

    void whatChangesOrIsStoppedIsNoPackage()
    {
        const updraft::test::TempDir work;
        Layout layout = notes(bigFile(work.path()));

        layout.files[3].size += 1;

        Job stopped;

        stopped.cancelled = []
        {
            return true;
        };

        for (const bool isRpm : { false, true })
        {
            const std::string file = work.path() + "/a";

            CHECK(Text::contains(write(contents(layout, isRpm), isRpm, file), "changed while it was read"));
            UPDRAFT_COMPARE(write(contents(notes(work.path() + "/big"), isRpm), isRpm, file, stopped),
                            std::string("cancelled"));
        }
    }

    void theSameFilesGiveTheSameBytes()
    {
        const updraft::test::TempDir work;
        const Layout layout = notes(bigFile(work.path()));
        for (const bool isRpm : { false, true })
        {
            UPDRAFT_COMPARE(write(contents(layout, isRpm), isRpm, work.path() + "/a"), std::string());
            UPDRAFT_COMPARE(write(contents(layout, isRpm), isRpm, work.path() + "/b"), std::string());
            CHECK(Fs::readFile(work.path() + "/a", 1 << 22) == Fs::readFile(work.path() + "/b", 1 << 22));
        }
    }

    void keepsSomeToTry()
    {
        const std::string to = updraft::base::Environment::system().value("UPDRAFT_KEEP_INSTALLERS");

        if (to.empty())
        {
            UPDRAFT_SKIP("UPDRAFT_KEEP_INSTALLERS names no folder");
        }

        const updraft::test::TempDir work;
        const std::string big = bigFile(work.path());
        Layout newer = notes(big, "1.3.0");

        const auto hasPath = [](const PackedFile& file)
        {
            return file.path == "share/empty";
        };

        std::erase_if(newer.files, hasPath);

        for (const bool isRpm : { false, true })
        {
            const std::string ending = isRpm ? ".rpm" : ".deb";

            UPDRAFT_COMPARE(write(contents(notes(big), isRpm), isRpm, to + "/notes-1.2.0" + ending), std::string());
            UPDRAFT_COMPARE(write(contents(newer, isRpm), isRpm, to + "/notes-1.3.0" + ending), std::string());
        }
    }
};

UPDRAFT_CASE(TstLinuxInstallers, anotherProgramReadsThemBack)
UPDRAFT_CASE(TstLinuxInstallers, theMenuEntryQuotesWhatItStarts)
UPDRAFT_CASE(TstLinuxInstallers, whatChangesOrIsStoppedIsNoPackage)
UPDRAFT_CASE(TstLinuxInstallers, theSameFilesGiveTheSameBytes)
UPDRAFT_CASE(TstLinuxInstallers, keepsSomeToTry)
