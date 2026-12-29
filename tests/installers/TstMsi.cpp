// .msi from plain files, read back with msitools. UPDRAFT_KEEP_INSTALLERS=FOLDER keeps them, to be installed on a real
// Windows by hand.
#include "support/TempDir.h"
#include "support/Test.h"
#include "updraft/base/Environment.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/installers/MsiWriter.h"
#include "updraft/pictures/Picture.h"

#include <filesystem>
#include <string>
#include <vector>

using namespace updraft::installers;
using updraft::test::TempDir;
using updraft::base::Fs;
using updraft::base::Process;
using updraft::base::Text;

class TstMsi
{
public:
    static Layout notes(const std::string& version = "1.2.0")
    {
        Layout layout;
        layout.id = "acme-notes";
        layout.name = "Größe 日本";
        layout.version = version;
        layout.publisher = "Müller";
        layout.platform = "windows-arm64";
        layout.folder = "C:\\Program Files\\Größe 日本";
        layout.offer = Layout::Offer::Terminal;
        layout.starts = "bin/notes.exe";

        layout.files =
        {
            PackedFile::folder("bin"), PackedFile::text("bin/notes.exe", "MZ"), PackedFile::folder("empty folder"),
            PackedFile::text("メモ with a long name.text", "one\n"),
            PackedFile::text("version " + version + ".txt", version)
        };

        return layout;
    }

    // One table, as rows of text; without a name, what the file says about itself.
    static std::string table(const std::string& file, const std::string& name)
    {
        Process::Options options;
        options.environment = updraft::base::Environment::system();

        options.environment->insert("LC_ALL", "en_US.UTF-8");
        options.environment->insert("PATH", "/opt/homebrew/bin:/usr/local/bin:/usr/bin:/bin");

        std::vector<std::string> args{ "msiinfo", name.empty() ? "suminfo" : "export", file };

        if (!name.empty())
        {
            args.push_back(name);
        }

        return Process::run("/usr/bin/env", args, options).output;
    }

    static std::string write(const Layout& layout, const std::string& file)
    {
        const std::string keep = updraft::base::Environment::system().value("UPDRAFT_KEEP_INSTALLERS");
        const std::string why = MsiWriter::write(layout, file);

        if (why.empty() && !keep.empty())
        {
            std::filesystem::copy_file(Fs::path(file), Fs::path(keep + "/" + layout.version + ".msi"),
                                       std::filesystem::copy_options::overwrite_existing);
        }

        return why;
    }

    void namesOfEveryLanguageArriveWhole()
    {
        if (!MsiWriter::missing().empty())
        {
            UPDRAFT_SKIP("msitools is not installed");
        }

        const TempDir folder;
        const std::string file = folder.path() + "/a.msi";

        UPDRAFT_COMPARE(write(notes(), file), std::string());

        const std::string properties = table(file, "Property");

        CHECK(Text::contains(properties, "ProductName\tGröße 日本\r\n"));
        CHECK(Text::contains(properties, "Manufacturer\tMüller\r\n"));
        CHECK(Text::contains(properties, "ALLUSERS\t1\r\n"));
        CHECK(Text::contains(properties, "REINSTALLMODE\tamus\r\n")); // an upgrade loses programs otherwise
        CHECK(Text::contains(table(file, "File"), "|メモ with a long name.text\t"));
        CHECK(Text::contains(table(file, "Directory"), "|empty folder\r\n"));
        CHECK(Text::contains(table(file, "CreateFolder"), "\tc"));
        CHECK(Text::contains(table(file, "Environment"), "=-*PATH\t[~];[d"));
        CHECK(Text::contains(table(file, "_ForceCodepage"), "65001"));

        const std::string about = table(file, "");

        CHECK(Text::contains(about, "Arm64;1033"));
        CHECK(Text::contains(about, "Größe 日本"));

        for (const char* name : { "Property", "Directory", "File" })
        {
            CHECK_FALSE(Text::contains(table(file, name), "upd-text-"));
        }
    }

    void versionsBelongTogether()
    {
        if (!MsiWriter::missing().empty())
        {
            UPDRAFT_SKIP("msitools is not installed");
        }

        const TempDir folder;
        const std::string one = folder.path() + "/1.msi";
        const std::string two = folder.path() + "/2.msi";
        Layout newer = notes("1.3.0");

        newer.offer = Layout::Offer::Menu;
        newer.icon = updraft::pictures::Picture(256, 256).toPng();

        UPDRAFT_COMPARE(write(notes(), one), std::string());
        UPDRAFT_COMPARE(write(newer, two), std::string());

        const auto line = [](const std::string& rows, const std::string& start)
        {
            for (const std::string& row : Text::split(rows, '\n'))
            {
                if (row.starts_with(start))
                {
                    return row;
                }
            }

            return std::string();
        };

        const std::string family = line(table(one, "Property"), "UpgradeCode\t");

        CHECK_FALSE(family.empty());
        UPDRAFT_COMPARE(line(table(two, "Property"), "UpgradeCode\t"), family);
        CHECK(line(table(two, "Property"), "ProductCode\t") != line(table(one, "Property"), "ProductCode\t"));
        UPDRAFT_COMPARE(line(table(two, "Component"), "c0\t"), line(table(one, "Component"), "c0\t"));
        CHECK(Text::contains(table(two, "Shortcut"), "|Größe 日本\t"));
        CHECK(Text::contains(table(two, "Shortcut"), "\t[#f"));
        CHECK(Text::contains(table(two, "Property"), "ARPPRODUCTICON\tapp.ico\r\n"));
    }

    void whatWindowsCannotTakeIsRefused()
    {
        UPDRAFT_COMPARE(MsiWriter::versionProblem("1.2.0"), std::string());
        CHECK_FALSE(MsiWriter::versionProblem("2026.1.0").empty());
        CHECK_FALSE(MsiWriter::versionProblem("1.2.0-beta.1").empty());
        CHECK_FALSE(MsiWriter::versionProblem("1.2").empty());

        if (!MsiWriter::missing().empty())
        {
            UPDRAFT_SKIP("msitools is not installed");
        }

        const TempDir folder;

        const std::vector<PackedFile> wrong
        {
            PackedFile::link("now", "bin"), PackedFile::text("a:b", ""), PackedFile::text("nul.txt", ""),
            PackedFile::text("end.", ""), PackedFile::text("BIN/Notes.exe", "")
        };

        for (const PackedFile& file : wrong)
        {
            Layout layout = notes();

            layout.files.push_back(file);
            INFO(file.path);
            CHECK(Text::contains(MsiWriter::write(layout, folder.path() + "/a.msi"), file.path));
        }

        CHECK(std::filesystem::is_empty(Fs::path(folder.path())));
    }
};

UPDRAFT_CASE(TstMsi, namesOfEveryLanguageArriveWhole)
UPDRAFT_CASE(TstMsi, versionsBelongTogether)
UPDRAFT_CASE(TstMsi, whatWindowsCannotTakeIsRefused)
