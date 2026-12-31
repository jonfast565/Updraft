// The packager from end to end: files of every kind are recognised, what is made of them installs, and signed releases
// say so.
#include "Bench.h"
#include "ProgramSamples.h"
#include "support/MacMaker.h"
#include "support/SignedWith.h"
#include "support/Test.h"
#include "support/TestFleet.h"
#include "support/TestUtil.h"
#include "updraft/agent_run/AppImage.h"
#include "updraft/agent_run/ExternalInstaller.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Environment.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/JsonParseOptions.h"
#include "updraft/base/Os.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/github/StaticLayout.h"
#include "updraft/mac_apps/CodeSign.h"
#include "updraft/mac_apps/DiskImage.h"
#include "updraft/mac_apps/SigningIdentity.h"
#include "updraft/model/Artifact.h"
#include "updraft/model/Manifest.h"
#include "updraft/packager/FileName.h"
#include "updraft/packager/Packager.h"

#include <algorithm>
#include <filesystem>
#include <set>
#include <string>
#include <tuple>
#include <vector>

using namespace updraft;
using base::Fs;
using base::Process;
using base::Text;
using packager::FileName;
using packager::Finding;
using packager::Packager;
using packager::Recipe;
using test::MacMaker;
using test::readAll;
using test::writeFile;
namespace fs = std::filesystem;

namespace
{

bool says(const std::vector<std::string>& notes, std::string_view part)
{
    auto matches = [part](const std::string& n)
    {
        return Text::contains(n, part);
    };

    return std::ranges::any_of(notes, std::move(matches));
}

Recipe with(const Finding& f, const std::string& version)
{
    Recipe recipe = Recipe::suggest(f);

    if (recipe.version.empty())
    {
        recipe.version = version;
    }

    return recipe;
}

}

class TstPackager
{
public:
    void namesSayWhatTheyCan()
    {
        for (const auto& [file, name, version, arch] :
             std::vector<std::tuple<std::string, std::string, std::string, std::string>>
             {
                 { "Acme-Notes-2.1.0-x64.msi", "Acme Notes", "2.1.0", "x64" },
                 { "FCC_16_200_OSX_64bit.dmg", "FCC", "16.200", "x64" },
                 { "setup.exe", "", "", "" },
                 { "acme_1.2.3-1_amd64.deb", "acme", "1.2.3", "x64" },
                 { "7-Zip 24.08.tar.gz", "7 Zip", "24.08", "" },
                 { "notes", "notes", "", "" },
                 { "v2.app", "", "2", "" }
             })
        {
            const auto parts = FileName::split(file);

            CHECK_MESSAGE(parts.name == name, file << ": " << parts.name);
            CHECK_MESSAGE(parts.version == version, file << ": " << parts.version);
            CHECK_MESSAGE(parts.arch == arch, file << ": " << parts.arch);
        }

        for (const auto& [text, version, cut] :
             std::vector<std::tuple<std::string, std::string, bool>>
             {
                 { "2.1", "2.1.0", false },
                 { "24.08", "24.8.0", false },
                 { "1.2.3.4", "1.2.3", true },
                 { "1.2.3.0", "1.2.3", false },
                 { "v3", "3.0.0", false },
                 { "2.0b1", "2.0.0-b1", false },
                 { "1.4.0-rc.2", "1.4.0-rc.2", false },
                 { "4.5.6 (build 12)", "4.5.6", false },
                 { "5, 6, 7, 8", "5.0.0", false },
                 { "next", "", false },
                 { "99999999999999.1", "", false }
             })
        {
            const auto otherVersion = FileName::version(text);

            CHECK_MESSAGE(otherVersion.text == version, text << ": " << otherVersion.text);
            CHECK_MESSAGE(otherVersion.cut == cut, text);
        }

        UPDRAFT_COMPARE(FileName::productId("  Acme Notes 2 (Pro)"), std::string("acme-notes-2-pro"));
        UPDRAFT_COMPARE(FileName::plain("..\"A\" $x/b\n."), std::string("A x b"));
    }

    void programsSayWhatTheyAre()
    {
        Bench bench;
        const Finding app = bench.look(
            bench.put("notes.exe", ProgramSamples::windows(0x8664, 2, { "Acme Notes", "2.1.0", "Acme Ltd" })));

        REQUIRE(app.in(Finding::Kind::Program));
        UPDRAFT_COMPARE(app.name, std::string("Acme Notes"));
        UPDRAFT_COMPARE(app.version, std::string("2.1.0"));
        UPDRAFT_COMPARE(app.company, std::string("Acme Ltd"));
        UPDRAFT_COMPARE(app.platforms, std::vector<std::string>{ "windows-x64" });
        UPDRAFT_COMPARE(Recipe::offeredIn(app, "windows-x64"), std::string("Start menu"));

        const Finding inno = bench.look(bench.put(
            "tool-setup.exe", ProgramSamples::windows(0x14c, 2, { "Tool", "", "" }, "Inno Setup Setup Data (6.2.0)")));

        REQUIRE(inno.type == InstallerSpec::Type::Inno);
        UPDRAFT_COMPARE(inno.version, std::string("5.6.7")); // only numbers, four of them
        REQUIRE(says(inno.notes, "5.6.7.8"));
        REQUIRE(!Recipe::suggest(inno).attended);

        const Finding unknown =
            bench.look(bench.put("install-thing.exe", ProgramSamples::windows(0x14c, 2, { "Thing", "3.0", "" })));

        REQUIRE((unknown.in(Finding::Kind::Installer) && unknown.type == InstallerSpec::Type::Custom));
        REQUIRE(Recipe::suggest(unknown).attended); // nobody knows how to run it silently
        UPDRAFT_COMPARE(Recipe::ways(unknown, "windows-x64").size(), std::size_t(2));

        const Finding wrapped = bench.look(bench.put(
            "FC8005US.EXE",
            ProgramSamples::windows(0x14c, 2, { "InstallShield (R)", "9.1.0", "InstallShield Software Corporation" })));

        REQUIRE((wrapped.in(Finding::Kind::Installer) && Recipe::suggest(wrapped).attended));
        UPDRAFT_COMPARE(wrapped.name + "|" + wrapped.version, std::string("FC8005US|")); // not what wraps it

        std::string burn = ProgramSamples::windows(0x14c, 2, { "Drivers", "1.4", "" });

        burn.replace(burn.find(".rsrc"), 8, ".wixburn");

        const Recipe quiet = Recipe::suggest(bench.look(bench.put("drivers.exe", burn)));

        REQUIRE((!quiet.attended && quiet.arguments.front() == "/quiet"));

        UPDRAFT_COMPARE(bench.look(bench.put("tool", ProgramSamples::linux(62, true))).platforms,
                        std::vector<std::string>{ "linux-x64" });
        UPDRAFT_COMPARE(bench.look(bench.put("Notes-1.0.AppImage", ProgramSamples::linux(183, true, true))).what,
                        std::string("AppImage"));
        REQUIRE(bench.look(bench.put("libtool.so", ProgramSamples::linux(62, false)))
                    .in(Finding::Kind::File)); // a library is only a file
        REQUIRE(bench.look(bench.put("letter.pdf", "%PDF-1.7")).in(Finding::Kind::File));
        REQUIRE(Text::contains(bench.refusal(bench.put("nothing.txt", "")), "empty"));
        REQUIRE(Text::contains(bench.refusal(bench.root + "/missing"), "nothing at"));
    }

    void aScriptRunsAndItsFailureUndoesThePackage()
    {
        if (base::Platform::currentOs() == base::Os::Windows)
        {
            UPDRAFT_SKIP("runs a shell script");
        }

        Bench bench;
        const std::string mark = bench.root + "/ran";
        const Finding finding =
            bench.look(bench.put("clean up 1.2.sh", "#!/bin/sh\nprintf '%s|' \"$@\" > '" + mark + "'\n"));
        Recipe recipe = Recipe::suggest(finding);

        UPDRAFT_COMPARE(recipe.version, std::string("1.2.0"));
        REQUIRE(finding.guessed);
        recipe.platform = base::Platform::currentPlatformId();
        recipe.arguments = { "two words", "$HOME", "100%", "it's" };

        auto made = Packager().build(finding, recipe, bench.out);

        REQUIRE_MESSAGE(made.ok(), made.error);
        REQUIRE(made.files.front().ends_with("/clean-up-1.2.0-" + recipe.platform + ".upkg"));

        auto ran = bench.install(made.files.front(), "box");

        REQUIRE_MESSAGE(ran.ok(), ran.output);
        UPDRAFT_COMPARE(
            readAll(mark),
            std::string(
                "two words|$HOME|100%|it's|")); // as they were given, whatever a script or a shell would make of them

        REQUIRE(Packager().build(finding, recipe, bench.out).there);
        REQUIRE(Packager().build(finding, recipe, bench.out, true).ok());

        const Finding bad = bench.look(bench.put("bad 1.0.sh", "exit 7\n"));

        recipe = with(bad, "");
        recipe.platform = base::Platform::currentPlatformId();
        made = Packager().build(bad, recipe, bench.out);
        REQUIRE_MESSAGE(made.ok(), made.error);
        ran = bench.install(made.files.front(), "box2");
        REQUIRE(!ran.ok());
        REQUIRE_MESSAGE(Text::contains(ran.output, "bad 1.0.sh ended with code 7"), ran.output);
        REQUIRE(!Fs::existsAny(bench.root + "/box2/programdata/bad/bad 1.0.sh"));
    }

    void aFolderAndAnArchiveKeepTheirFiles()
    {
        Bench bench;

        bench.put("Acme Kit/data/a b.txt", "one");
        bench.put("Acme Kit/data/$price", "two");
        bench.put("Acme Kit/.hidden/x", "three");
        bench.put("Acme Kit/.DS_Store", "litter");
        bench.put("Acme Kit/install.sh",
                  "#!/bin/sh\ncp \"$(dirname \"$0\")/data/a b.txt\" \"$(dirname \"$0\")/installed\"\n");

        const Finding folder = bench.look(bench.root + "/Acme Kit");

        UPDRAFT_COMPARE(folder.starters, std::vector<std::string>{ "install.sh" });

        Recipe recipe = with(folder, "1.0.0");

        UPDRAFT_COMPARE(recipe.start, std::string("install.sh"));

        if (base::Platform::currentOs() == base::Os::Windows)
        {
            return;
        }

        recipe.platform = base::Platform::currentPlatformId();

        const auto made = Packager().build(folder, recipe, bench.out);

        REQUIRE_MESSAGE(made.ok(), made.error);

        const auto ran = bench.install(made.files.front(), "box");

        REQUIRE_MESSAGE(ran.ok(), ran.output);

        const std::string in = bench.root + "/box/appdir-admin/Acme Kit/";

        UPDRAFT_COMPARE(readAll(in + "data/a b.txt") + readAll(in + "data/$price") + readAll(in + ".hidden/x"),
                        std::string("onetwothree"));
        UPDRAFT_COMPARE(readAll(in + "installed"), std::string("one"));
        REQUIRE(!Fs::existsAny(in + ".DS_Store"));

        REQUIRE(
            Process::run("tar", { "-czf", bench.root + "/Acme Kit 3.1.tar.gz", "-C", bench.root, "Acme Kit" }).ok());

        const Finding archive = bench.look(bench.root + "/Acme Kit 3.1.tar.gz");

        REQUIRE(archive.in(Finding::Kind::Folder));
        UPDRAFT_COMPARE(archive.name, std::string("Acme Kit"));
        UPDRAFT_COMPARE(archive.version, std::string("3.1.0"));
        UPDRAFT_COMPARE(archive.starters, folder.starters);
        REQUIRE(Text::contains(bench.refusal(bench.put("broken.zip", "PK\3\4 not really")), "cannot be unpacked"));

        fs::create_symlink("/etc", Fs::path(bench.root + "/Acme Kit/etc")); // out of the folder
        REQUIRE(Process::run("tar", { "-czf", bench.root + "/links.tar.gz", "-C", bench.root, "Acme Kit" }).ok());
        REQUIRE(Text::contains(bench.refusal(bench.root + "/links.tar.gz"), "leads out of it"));
        fs::create_directories(Fs::path(bench.root + "/only"));
        fs::create_symlink(".", Fs::path(bench.root + "/only/round"));
        REQUIRE(Process::run("tar", { "-cf", bench.root + "/round.tar", "-C", bench.root + "/only", "round" }).ok());
        REQUIRE(Text::contains(bench.refusal(bench.root + "/round.tar"), "nothing but a link"));

        // A folder that can't be looked into is not taken for a good one.
        const auto folderInTar = [](const std::string& name, const char* mode)
        {
            std::string otherText(512, '\0');

            const auto put = [&](std::size_t at, const std::string& text)
            {
                otherText.replace(at, text.size(), text);
            };

            put(0, name);
            put(100, mode);
            put(108, "0000000");
            put(116, "0000000");
            put(124, "00000000000");
            put(136, "00000000000");
            put(148, "        ");
            put(156, "5");
            put(257, std::string("ustar\00000", 8));

            unsigned sum = 0;

            for (const unsigned char c : otherText)
            {
                sum += c;
            }

            char text[8];

            std::snprintf(text, sizeof text, "%06o", sum);
            put(148, std::string(text, 7));
            return otherText;
        };

        if (base::Platform::currentOs() != base::Os::Windows && !Process::run("id", { "-u" }).output.starts_with("0\n"))
        {
            REQUIRE(Text::contains(bench.refusal(bench.put("closed.tar", folderInTar("Kit/", "0000755") +
                                                                             folderInTar("Kit/shut/", "0000000") +
                                                                             std::string(1024, '\0'))),
                                   "can't be read"));
        }

        const auto refused = Packager().build(bench.look(bench.root + "/Acme Kit"), recipe, bench.out, true);

        REQUIRE_MESSAGE(Text::contains(refused.error, "a link (etc)"), refused.error);
    }

    void aProgramIsPutWhereItCanBeFound()
    {
        Bench bench;
        const Finding finding =
            bench.look(bench.put("notes.exe", ProgramSamples::windows(0x8664, 2, { "Acme Notes", "2.1.0", "" })));
        Recipe recipe = Recipe::suggest(finding);

        UPDRAFT_COMPARE(recipe.usualFolder(finding), std::string("C:\\Program Files\\Acme Notes"));

        const auto made = Packager().build(finding, recipe, bench.out);

        REQUIRE_MESSAGE(made.ok(), made.error);

        const auto listed = Process::run(UPDRAFTCTL_EXE, { "inspect", made.files.front() });

        REQUIRE_MESSAGE((listed.ok() && Text::contains(listed.output, "notes.exe")), listed.output);
        recipe.folder = "relative/path";
        REQUIRE(recipe.problem(finding)->field == Recipe::Field::Folder);
        recipe.folder = "D:\\Tools\\..\\..\\x";
        REQUIRE(recipe.problem(finding));
        recipe.folder = "D:\\Tools";
        REQUIRE(!recipe.problem(finding));
        recipe.version = "two";
        REQUIRE(recipe.problem(finding)->field == Recipe::Field::Version);
        recipe.version = "2.1.0";
        recipe.platform = "linux-x64";
        REQUIRE(recipe.problem(finding)->field == Recipe::Field::Platform);

        if (base::Platform::currentOs() == base::Os::Windows)
        {
            return;
        }

        const std::string sleeper = bench.root + "/sleep";

        fs::copy_file("/bin/sleep", Fs::path(sleeper));
#ifdef __APPLE__
        REQUIRE(Process::run("/usr/bin/codesign", { "-s", "-", "-f", sleeper })
                    .ok()); // macOS stops copies of its own programs
#endif
        fs::permissions(Fs::path(sleeper), fs::perms::owner_read | fs::perms::owner_write); // as a download leaves it

        const Finding tool = bench.look(sleeper);

        if (!tool.in(Finding::Kind::Program))
        {
            return;
        }

        Recipe one = with(tool, "1.0.0");
        one.platform = base::Platform::currentPlatformId();
        const auto package = Packager().build(tool, one, bench.out);

        REQUIRE_MESSAGE(package.ok(), package.error);

        const auto ran = bench.install(package.files.front(), "box");

        REQUIRE_MESSAGE(ran.ok(), ran.output);

        const auto works = Process::run(bench.root + "/box/appdir-admin/sleep/sleep", { "0" });

        REQUIRE_MESSAGE(works.ok(), works.error << works.output << " " << works.exitCode);
    }

    void aReleaseGrowsBySystem()
    {
        Bench bench;
        const std::string updates = bench.root + "/updates";
        const std::string& key = bench.keys.secretKey;
        const Finding script = bench.look(bench.put("tidy 1.0.sh", "#!/bin/sh\nexit 0\n"));
        Recipe recipe = Recipe::suggest(script);
        recipe.platform = "linux-x64";
        auto made = Packager().release(script, recipe, updates, key, "First.");

        REQUIRE_MESSAGE(made.ok(), made.error);
        UPDRAFT_COMPARE(made.folder, updates + "/" + StaticLayout::releaseDir("tidy", "v1.0.0"));

        const Finding msi =
            bench.look(bench.put("Tidy-1.0.msi", "\xD0\xCF\x11\xE0\xA1\xB1\x1A\xE1" + std::string(600, 'm')));
        Recipe suggest = Recipe::suggest(msi);

        made = Packager().release(msi, suggest, updates, key);
        REQUIRE_MESSAGE(made.ok(), made.error);

        const std::string json = readAll(made.folder + "/manifest.json");

        REQUIRE(test::SignedWith::key(bench.keys.publicKey, DocumentKind::Release, json,
                                      readAll(made.folder + "/manifest.json.sig")));

        const auto both = Manifest::fromJson(json, &bench.why);

        REQUIRE_MESSAGE(both, bench.why);
        UPDRAFT_COMPARE(both->notesMarkdown, std::string("First."));

        const Artifact* linux = both->artifactFor("linux-x64");
        const Artifact* windows = both->artifactFor("windows-x64");

        REQUIRE((linux && windows && !linux->external() && windows->external()));
        REQUIRE(windows->installer->type == InstallerSpec::Type::Msi);
        UPDRAFT_COMPARE(windows->installer->rebootCodes, std::vector<int>{ 3010 });
        UPDRAFT_COMPARE(base::Crypto::sha256Hex(readAll(made.folder + "/" + windows->asset)), windows->sha256);

        // the same again, a changed one, another publisher, and a file changed behind the signature's back
        made = Packager().release(msi, suggest, updates, key);
        REQUIRE_MESSAGE(made.ok(), made.error);
        UPDRAFT_COMPARE(readAll(made.folder + "/manifest.json"), json);

        const Finding changed =
            bench.look(bench.put("Tidy-1.0.msi", "\xD0\xCF\x11\xE0\xA1\xB1\x1A\xE1" + std::string(700, 'n')));

        made = Packager().release(changed, suggest, updates, key);
        REQUIRE_MESSAGE(Text::contains(made.error, "Give it a new version"), made.error);
        UPDRAFT_COMPARE(readAll(updates + "/" + StaticLayout::releaseDir("tidy", "v1.0.0") + "/manifest.json"), json);
        recipe.platform = "linux-arm64";

        const std::string other = base::Crypto::generateKeyPair().secretKey;

        REQUIRE(Text::contains(Packager().release(script, recipe, updates, other).error, "another key"));
        writeFile(updates + "/" + StaticLayout::releaseDir("tidy", "v1.0.0") + "/" + windows->asset, "changed");
        made = Packager().release(script, recipe, updates,
                                  key); // what is signed again is what was signed, not what lies there
        REQUIRE_MESSAGE(made.ok(), made.error);
        UPDRAFT_COMPARE(Manifest::fromJson(readAll(made.folder + "/manifest.json"))->artifactFor("windows-x64")->sha256,
                        windows->sha256);
        REQUIRE(!Packager().release(script, recipe, updates, "nonsense").ok());
    }

    void whatIsMadeForUpdraftctlCanBeReleasedWithIt()
    {
        Bench bench;
        const Finding msi =
            bench.look(bench.put("Tidy-1.0.msi", "\xD0\xCF\x11\xE0\xA1\xB1\x1A\xE1" + std::string(600, 'm')));
        const auto made = Packager().build(msi, Recipe::suggest(msi), bench.out);

        REQUIRE_MESSAGE(made.ok(), made.error);
        UPDRAFT_COMPARE(made.files.size(), std::size_t(2));

        test::TestFleet fleet; // not the one this computer may know

        fleet.enter("ci", Account::Kind::Service, { Right::kRelease }, {}, bench.keys);

        Process::Options options;
        options.environment = base::Environment::system();

        fleet.tell(bench.root, &*options.environment);

        const auto result =
            Process::run(UPDRAFTCTL_EXE,
                         {
                             "release", "create", "--key", bench.keyFile(), "--product", "tidy", "--version", "1.0.0",
                             "--external", made.files[1], "--to", "dir:" + bench.root + "/up"
                         },
                         options);

        REQUIRE_MESSAGE(result.ok(), result.output);
        REQUIRE(Fs::existsAny(bench.root + "/up/" + StaticLayout::releaseDir("tidy", "v1.0.0") + "/" +
                              "tidy-1.0.0-windows-x64.msi"));
    }

    void oldSystemsGetWhatTheirClientsKnow()
    {
        Bench bench;
        const Finding bat = bench.look(bench.put("fix 1.0.bat", "@echo off\r\n"));
        Recipe recipe = Recipe::suggest(bat);

        REQUIRE(recipe.way == Recipe::Way::Package);
        recipe.platform = "windows9x-x86";
        REQUIRE(recipe.problem(bat)); // there are no packages on Windows 95
        recipe.way = Recipe::ways(bat, recipe.platform).front();
        recipe.start.clear();

        const auto made = Packager().release(bat, recipe, bench.root + "/up", bench.keys.secretKey);

        REQUIRE_MESSAGE(made.ok(), made.error);

        const auto manifest = Manifest::fromJson(readAll(made.folder + "/manifest.json"), &bench.why);

        REQUIRE((manifest && manifest->artifactFor("windows9x-x86")->installer->type == InstallerSpec::Type::Custom));

        const Finding sit = bench.look(bench.put("Old Game 1.0.sit", "SIT!" + std::string(100, 'x')));

        UPDRAFT_COMPARE(sit.platforms.front(), std::string("macos9-ppc"));
        REQUIRE(std::ranges::find(sit.platforms, "macos9-m68k") != sit.platforms.end());
    }

    // Installers of Linux' own kind, for computers without Updraft: from a folder, with one of its files in the menu.
    void aFolderBecomesInstallersThatNeedNoUpdraft()
    {
        Bench bench;

        bench.put("Kit/kit.sh", "#!/bin/sh\necho kit\n");
        bench.put("Kit/data/words.txt", "words");
        bench.put("Kit/.DS_Store", "litter");

        const Finding kit = bench.look(bench.root + "/Kit");
        Recipe recipe = with(kit, "1.2.0");
        recipe.platform = "linux-x64";
        recipe.way = Recipe::Way::Deb;

        REQUIRE(recipe.problem(kit)->field == Recipe::Field::Publisher); // it shows one
        recipe.publisher = "Acme";
        REQUIRE(recipe.problems(kit).empty());
        UPDRAFT_COMPARE(recipe.offered(kit), std::string("PATH"));

        for (const auto way : { Recipe::Way::Deb, Recipe::Way::Rpm })
        {
            recipe.way = way;

            const auto made = Packager().build(kit, recipe, bench.out);

            REQUIRE_MESSAGE(made.ok(), made.error);
            UPDRAFT_COMPARE(made.files.size(), std::size_t(1)); // no description: no agent takes it
            REQUIRE(made.files.front().ends_with("-1.2.0-linux-x64" + recipe.ending()));

            const auto refused = Packager().release(kit, recipe, bench.root + "/up", bench.keys.secretKey);

            REQUIRE(Text::contains(refused.error, "Agents take no " + recipe.ending()));
        }

        recipe.opens = "gone.sh";
        REQUIRE(Text::contains(Packager().build(kit, recipe, bench.root + "/out2").error, "holds no file gone.sh"));

        recipe.platform = "windows-x64";
        REQUIRE(recipe.problem(kit)->field == Recipe::Field::Platform);
    }

    // Windows Installer: what it can't take is said at the field, before anything is made.
    void aFolderBecomesAnInstallerForWindows()
    {
        Bench bench;

        bench.put("Kit/kit.exe", ProgramSamples::windows(0x8664, 2, { "Kit", "1.0", "Acme" }));
        bench.put("Kit/data/words.txt", "words");

        const Finding kit = bench.look(bench.root + "/Kit");
        Recipe recipe = with(kit, "2026.1.0");
        recipe.platform = "windows-x64";
        recipe.way = Recipe::Way::Msi;
        recipe.publisher = "Acme";
        recipe.opens = "kit.exe";

        const auto isAt = [&](Recipe::Field field)
        {
            const auto isIt = [field](const Recipe::Problem& p)
            {
                return p.field == field;
            };

            return std::ranges::any_of(recipe.problems(kit), isIt);
        };

        REQUIRE(isAt(Recipe::Field::Version));
        recipe.version = "1.2.0";
        REQUIRE(!isAt(Recipe::Field::Version));
        UPDRAFT_COMPARE(isAt(Recipe::Field::Make), !Recipe::unavailable(recipe.way).empty());
        UPDRAFT_COMPARE(recipe.offered(kit), std::string("Start menu"));

        if (!Recipe::unavailable(recipe.way).empty())
        {
            UPDRAFT_SKIP("msitools is not installed");
        }

        const auto made = Packager().build(kit, recipe, bench.out);

        REQUIRE_MESSAGE(made.ok(), made.error);
        REQUIRE(made.files.front().ends_with("-1.2.0-windows-x64.msi"));

        const auto released = Packager().release(kit, recipe, bench.root + "/up", bench.keys.secretKey);

        REQUIRE_MESSAGE(released.ok(), released.error);

        const auto manifest = Manifest::fromJson(readAll(released.folder + "/manifest.json"), &bench.why);

        REQUIRE((manifest && manifest->artifactFor("windows-x64")->installer->type == InstallerSpec::Type::Msi));
    }

    // Our own setup program: agents run it silently and go back with its uninstaller, and the packager knows it again.
    void aFolderBecomesASetupProgram()
    {
        Bench bench;

        bench.put("Kit/kit.exe", ProgramSamples::windows(0x8664, 2, { "Kit", "1.0", "Acme" }));

        const Finding kit = bench.look(bench.root + "/Kit");
        Recipe recipe = with(kit, "1.2.0");
        recipe.platform = "windows9x-x86";

        REQUIRE((Recipe::ways(kit, recipe.platform) == std::vector{ Recipe::Way::Setup }));
        recipe.platform = "windows-x64";
        recipe.way = Recipe::Way::Setup;
        recipe.publisher = "Acme";
        recipe.opens = "kit.exe";
        recipe.folder = "D:\\Tools\\Kit";
        UPDRAFT_COMPARE(recipe.installer(kit).uninstall->program, std::string("D:\\Tools\\Kit\\uninstall.exe"));
        recipe.folder.clear();

        if (!Recipe::unavailable(recipe.way).empty())
        {
            UPDRAFT_SKIP("plain-setup.exe is not built");
        }

        const auto made = Packager().build(kit, recipe, bench.out);

        REQUIRE_MESSAGE(made.ok(), made.error);

        const Finding again = bench.look(made.files.front());

        REQUIRE((again.in(Finding::Kind::Installer) && again.type == InstallerSpec::Type::Custom));
        UPDRAFT_COMPARE(again.name + again.version + again.company, std::string("Kit1.2.0Acme"));
        REQUIRE(again.platforms == std::vector<std::string>{ "windows-x64" });

        const auto spec = Recipe::suggest(again).installer(again);

        REQUIRE((!spec.attended && spec.args == std::vector<std::string>{ "/S" }));
        UPDRAFT_COMPARE(spec.uninstall->program, std::string("C:\\Program Files\\Kit\\uninstall.exe"));
        UPDRAFT_COMPARE(recipe.installer(kit).uninstall->program, spec.uninstall->program);
        REQUIRE(Packager().release(kit, recipe, bench.root + "/up", bench.keys.secretKey).ok());
    }

    void aFolderBecomesAnArchiveForOldMacs()
    {
        Bench bench;

        bench.put("Kit/Read me", "words");

        const Finding kit = bench.look(bench.root + "/Kit");
        Recipe recipe = with(kit, "1.0.0");
        recipe.platform = "macos9-ppc";
        recipe.way = Recipe::ways(kit, recipe.platform).front();
        recipe.name = std::string(40, 'x');

        REQUIRE(recipe.problem(kit)->field == Recipe::Field::Name);
        recipe.name = "Kit";
        REQUIRE((recipe.way == Recipe::Way::StuffIt && recipe.problems(kit).empty()));

        const auto made = Packager().build(kit, recipe, bench.out);

        REQUIRE_MESSAGE(made.ok(), made.error);
        REQUIRE(readAll(made.files.front()).starts_with("SIT!"));
        REQUIRE(bench.look(made.files.front()).in(Finding::Kind::OldArchive));
        REQUIRE(Packager().release(kit, recipe, bench.root + "/up", bench.keys.secretKey).ok());
    }

    void whoSignsIsReadFromTheKeychain()
    {
        using mac_apps::SigningIdentity;

        const auto names = SigningIdentity::read("  1) 01AB \"Apple Development: Jo (AAAAAAAAAA)\"\n"
                                                 "  2) 02AB \"Developer ID Installer: Acme (AB12CD34EF)\"\n"
                                                 "  3) 03AB \"Developer ID Application: Acme (AB12CD34EF)\"\n"
                                                 "  4) 02AB \"Developer ID Installer: Acme (AB12CD34EF)\"\n"
                                                 "     4 valid identities found\n");

        UPDRAFT_COMPARE(names.size(), std::size_t(2));
        REQUIRE((SigningIdentity::of(SigningIdentity::For::Package, names) ==
                 std::vector<std::string>{ "Developer ID Installer: Acme (AB12CD34EF)" }));
        UPDRAFT_COMPARE(SigningIdentity::teamOf(names.front()), std::string("AB12CD34EF"));
        UPDRAFT_COMPARE(SigningIdentity::teamOf("Acme"), std::string());
    }

#ifdef __APPLE__
    void aFolderBecomesAMacInstallerAndADiskImage()
    {
        Bench bench;

        bench.put("Kit/kit.sh", "#!/bin/sh\necho kit\n");
        bench.put("Kit/data/words.txt", "words");

        const Finding kit = bench.look(bench.root + "/Kit");
        Recipe recipe = with(kit, "1.2.0");
        recipe.platform = "macos-arm64";
        recipe.way = Recipe::Way::MacPackage;

        REQUIRE_MESSAGE(recipe.problems(kit).empty(), recipe.problem(kit)->text);

        const auto package = Packager().build(kit, recipe, bench.out);
        const std::string open = bench.root + "/open";

        REQUIRE_MESSAGE(package.ok(), package.error);
        UPDRAFT_COMPARE(package.files.size(), std::size_t(2)); // agents take it: with its description
        REQUIRE(Process::run("/usr/sbin/pkgutil", { "--expand-full", package.files.front(), open }).ok());
        UPDRAFT_COMPARE(readAll(open + "/files.pkg/Payload/Applications/Kit/data/words.txt"), std::string("words"));
        UPDRAFT_COMPARE(fs::read_symlink(open + "/files.pkg/Payload/usr/local/bin/kit.sh").string(),
                        std::string("/Applications/Kit/kit.sh"));
        REQUIRE(Text::contains(readAll(open + "/Distribution"), "<title>Kit</title>"));

        recipe.way = Recipe::Way::FilesImage;
        REQUIRE(!recipe.hasFolder(kit));

        const auto image = Packager().build(kit, recipe, bench.out);
        mac_apps::DiskImage disk(bench.root + "/disk");

        REQUIRE_MESSAGE(image.ok(), image.error);
        UPDRAFT_COMPARE(disk.open(image.files.front()), std::string());

        const std::string words = readAll(disk.folder() + "/Kit/data/words.txt");
        const bool hasLink = Fs::existsAny(disk.folder() + "/Applications");

        REQUIRE(disk.close());
        UPDRAFT_COMPARE(words, std::string("words"));
        REQUIRE(!hasLink);
    }

    // Installer looks for an application it knows by its identifier and would replace that one, wherever it is.
    void anApplicationIsInstalledWhereItBelongs()
    {
        Bench bench;
        const Finding app = bench.look(Bench::unsignedApp(bench.root));
        Recipe recipe = with(app, "1.0.0");
        recipe.way = Recipe::Way::MacPackage;

        REQUIRE(!recipe.hasFolder(app));

        const auto made = Packager().build(app, recipe, bench.out);
        const std::string open = bench.root + "/open";

        REQUIRE_MESSAGE(made.ok(), made.error);
        REQUIRE(Process::run("/usr/sbin/pkgutil", { "--expand-full", made.files.front(), open }).ok());
        UPDRAFT_COMPARE(mac_apps::CodeSign::unchanged(open + "/files.pkg/Payload/Applications/Demo.app"),
                        std::string());

        const std::string about = readAll(open + "/files.pkg/PackageInfo");

        REQUIRE((Text::contains(about, "<relocate/>") && !Text::contains(about, "org.example.demo")));
    }
#endif

    void aLinkThatLeadsOutIsRefused()
    {
#ifndef _WIN32
        Bench bench;

        bench.put("Kit/data.txt", "words");
        fs::create_symlink("data.txt", base::Fs::path(bench.root + "/Kit/same.txt"));

        const Finding kit = bench.look(bench.root + "/Kit");
        Recipe recipe = with(kit, "1.0.0");
        recipe.platform = "linux-x64";
        recipe.way = Recipe::Way::Deb;
        recipe.publisher = "Acme";

        REQUIRE(Packager().build(kit, recipe, bench.out).ok());

        fs::create_symlink("../../secret", base::Fs::path(bench.root + "/Kit/out.txt"));
        REQUIRE(Text::contains(Packager().build(kit, recipe, bench.out, true).error, "leads out of it: out.txt"));
#endif
    }

    // What a form asks while it is filled in, and what is told while a package is made.
    void aFormHearsEveryProblemAndHowFarItIs()
    {
        Bench bench;

        bench.put("Kit/data.bin", std::string(3 << 20, 'x') + "end");

        const Finding finding = bench.look(bench.root + "/Kit");
        Recipe recipe = with(finding, "1.0.0");

        REQUIRE(recipe.problems(finding).empty());
        recipe.name.clear();
        recipe.product = "two words";
        recipe.version = "1";
        recipe.folder = "somewhere";

        std::vector<Recipe::Field> wrong;

        for (const auto& p : recipe.problems(finding))
        {
            wrong.push_back(p.field);
        }

        REQUIRE((wrong == std::vector
        {
            Recipe::Field::Name, Recipe::Field::Product, Recipe::Field::Version, Recipe::Field::Folder
        }));
        REQUIRE(recipe.problem(finding)->field == Recipe::Field::Name);

        REQUIRE((Recipe::readArguments("--deep \"two words\"") == std::vector<std::string>{ "--deep", "two words" }));
        REQUIRE(Recipe::readArguments("  ")->empty());
        REQUIRE((!Recipe::readArguments("--deep \"two words") && !Recipe::readArguments("a\"")));

        UPDRAFT_COMPARE(Packager::folderProblem(bench.root + "/not/there/yet"), std::string());
        REQUIRE((!Packager::folderProblem("").empty() && !Packager::folderProblem("out").empty()));
        REQUIRE(Text::contains(Packager::folderProblem(bench.root + "/Kit/data.bin/in"), "data.bin is a file"));
        REQUIRE(!Packager().build(finding, with(finding, "1.0.0"), "out").ok());

        std::vector<double> parts;

        const auto keepPart = [&](double p)
        {
            parts.push_back(p);
        };

        REQUIRE(Packager({ {}, {}, keepPart }).build(finding, with(finding, "1.0.0"), bench.out).ok());
        REQUIRE((parts.size() > 2 && std::ranges::is_sorted(parts) && parts.back() == 1.0));
        parts.clear(); // stopped in the middle of compressing: nothing is left of it

        const auto isStarted = [&]
        {
            return !parts.empty();
        };

        const auto keepPartNow = [&](double p)
        {
            parts.push_back(p);
        };

        const auto stopped = Packager({ {}, isStarted, keepPartNow }).build(finding, with(finding, "2.0.0"), bench.out);

        UPDRAFT_COMPARE(stopped.error, std::string("cancelled"));
        UPDRAFT_COMPARE(parts.size(), std::size_t(1));

        // after the last piece was compressed, but before the package is in its place
        const auto isCompressed = [&]
        {
            return !parts.empty() && parts.back() == 1.0;
        };

        const auto late = Packager({ {}, isCompressed, keepPartNow }).build(finding, with(finding, "2.0.0"), bench.out);

        UPDRAFT_COMPARE(late.error, std::string("cancelled"));

        for (const auto& e : fs::directory_iterator(Fs::path(bench.out)))
        {
            REQUIRE(!Text::contains(Fs::utf8(e.path().filename()), "2.0.0"));
        }
    }

#ifdef __APPLE__
    void anApplicationGoesFromFolderToAgent()
    {
        Bench bench;
        const MacMaker make(bench.root);
        const std::string app = Bench::unsignedApp(make.folder("apps"));
        const Finding finding = bench.look(app);

        REQUIRE((finding.in(Finding::Kind::MacApp) && finding.platforms.front() == "macos-arm64"));
        REQUIRE(says(finding.notes, "It is unsigned"));

        const Recipe recipe = with(finding, "1.0.0");
        const auto made = Packager().build(finding, recipe, bench.out);

        REQUIRE_MESSAGE(made.ok(), made.error);
        REQUIRE(mac_apps::CodeSign::unsealed(app)); // the original stays as it is

        const auto put = [&](const std::string& image)
        {
            agent::ExternalInstaller::Host host;
            host.apps = { bench.root + "/Applications", bench.root + "/area", true };
            const std::string bytes = readAll(image);

            return agent::ExternalInstaller::run(recipe.installer(finding), image, base::Crypto::sha256Hex(bytes),
                                                 std::ssize(bytes), "macos", host);
        };

        const auto installed = put(made.files.front());

        REQUIRE_MESSAGE(installed.ok, installed.error);
        UPDRAFT_COMPARE(readAll(bench.root + "/Applications/Demo.app/Contents/Resources/version"), std::string("1"));

        // the image it made is recognised again, and so is the application in an archive
        const Finding image = bench.look(made.files.front());

        REQUIRE((image.in(Finding::Kind::DiskImage) && image.type == InstallerSpec::Type::Dmg &&
                 image.path == made.files.front()));
        REQUIRE(Process::run("/usr/bin/ditto", { "-c", "-k", "--keepParent", app, bench.root + "/Demo-2.0.zip" }).ok());

        const Finding zipped = bench.look(bench.root + "/Demo-2.0.zip");

        REQUIRE((zipped.in(Finding::Kind::MacApp) && Fs::existsAny(zipped.path + "/Contents/Info.plist")));
        UPDRAFT_COMPARE(zipped.version, std::string("2.0.0"));
    }

    void anUnclearApplicationIsRefused()
    {
        Bench bench;
        const MacMaker make(bench.root);
        const std::string broken = MacMaker::app(make.folder("broken"), "Demo", "org.example.demo", "1");

        writeFile(broken + "/Contents/Resources/version", "changed after it was signed");
        REQUIRE(Text::contains(bench.refusal(broken), "signature is broken"));

        const std::string raw = make.folder("raw");

        Bench::unsignedApp(raw);

        const Finding taken =
            bench.look(make.image("raw")); // agents would refuse the image, so the application is packaged anew

        REQUIRE((taken.in(Finding::Kind::MacApp) && !taken.path.starts_with(bench.root)));

        const std::string two = make.folder("two");

        MacMaker::app(two, "One", "org.example.one", "1");
        MacMaker::app(two, "Two", "org.example.two", "1");
        REQUIRE(Text::contains(bench.refusal(make.image("two")), "more than one"));
    }

    void aPackageOnADiskImageIsUsed()
    {
        Bench bench;
        const MacMaker make(bench.root);
        const std::string folder = make.folder("kit");

        bench.put("payload/etc/kit.txt", "kit");
        REQUIRE(Process::run("/usr/bin/pkgbuild",
        {
            "--quiet", "--root", bench.root + "/payload", "--identifier", "org.example.kit", "--version", "4.2",
            folder + "/Kit.pkg"
        })
                    .ok());

        const Finding finding = bench.look(make.image("kit"));

        REQUIRE((finding.type == InstallerSpec::Type::Pkg && Fs::existsAny(finding.path)));
        UPDRAFT_COMPARE(finding.version, std::string("4.2.0"));
        UPDRAFT_COMPARE(finding.name, std::string("Kit"));
        REQUIRE(!finding.signer);
        REQUIRE(!Recipe::suggest(finding).problem(finding));
    }
#endif
};

UPDRAFT_CASE(TstPackager, namesSayWhatTheyCan)
UPDRAFT_CASE(TstPackager, programsSayWhatTheyAre)
UPDRAFT_CASE(TstPackager, aScriptRunsAndItsFailureUndoesThePackage)
UPDRAFT_CASE(TstPackager, aFolderAndAnArchiveKeepTheirFiles)
UPDRAFT_CASE(TstPackager, aProgramIsPutWhereItCanBeFound)
UPDRAFT_CASE(TstPackager, aReleaseGrowsBySystem)
UPDRAFT_CASE(TstPackager, whatIsMadeForUpdraftctlCanBeReleasedWithIt)
UPDRAFT_CASE(TstPackager, oldSystemsGetWhatTheirClientsKnow)
UPDRAFT_CASE(TstPackager, aFolderBecomesInstallersThatNeedNoUpdraft)
UPDRAFT_CASE(TstPackager, aFolderBecomesAnInstallerForWindows)
UPDRAFT_CASE(TstPackager, aFolderBecomesASetupProgram)
UPDRAFT_CASE(TstPackager, aFolderBecomesAnArchiveForOldMacs)
UPDRAFT_CASE(TstPackager, whoSignsIsReadFromTheKeychain)
#ifdef __APPLE__
UPDRAFT_CASE(TstPackager, aFolderBecomesAMacInstallerAndADiskImage)
UPDRAFT_CASE(TstPackager, anApplicationIsInstalledWhereItBelongs)
#endif
UPDRAFT_CASE(TstPackager, aLinkThatLeadsOutIsRefused)
UPDRAFT_CASE(TstPackager, aFormHearsEveryProblemAndHowFarItIs)
#ifdef __APPLE__
UPDRAFT_CASE(TstPackager, anApplicationGoesFromFolderToAgent)
UPDRAFT_CASE(TstPackager, anUnclearApplicationIsRefused)
UPDRAFT_CASE(TstPackager, aPackageOnADiskImageIsUsed)
#endif
