// The packager from end to end: files of every kind are recognised, what is made of them installs, and signed releases say so.
#include "MacMaker.h"
#include "ProgramSamples.h"
#include "Test.h"
#include "TestUtil.h"

#include "updraft/agent/AppImage.h"
#include "updraft/agent/ExternalInstaller.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/github/StaticLayout.h"
#include "SignedWith.h"
#include "TestFleet.h"
#include "updraft/packager/FileName.h"
#include "updraft/packager/Packager.h"
#include "updraft/packager/Recognizer.h"

#include <algorithm>
#include <filesystem>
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
using packager::Recognizer;
using test::MacMaker;
using test::readAll;
using test::writeFile;
namespace fs = std::filesystem;

namespace
{

struct Bench
{
    test::TempDir dir;
    std::string root = Fs::utf8(fs::canonical(Fs::path(dir.path())));
    std::string out = root + "/out", why;
    base::Crypto::KeyPair keys = base::Crypto::generateKeyPair();

    std::string put(const std::string& name, const std::string& bytes) const
    {
        writeFile(root + "/" + name, bytes);
        return root + "/" + name;
    }

    std::string keyFile() const { return put("release.key", base::Crypto::toBase64(keys.secretKey)); }

    Finding look(const std::string& path)
    {
        auto f = Recognizer().look(path, &why);
        REQUIRE_MESSAGE(f, path << ": " << why);
        return *f;
    }

    std::string refusal(const std::string& path)
    {
        why.clear();
        REQUIRE(!Recognizer().look(path, &why));
        return why;
    }

    // As a compiler leaves it: nobody signed it, not even the system whose program it is made from.
    static std::string unsignedApp(const std::string& folder)
    {
        const std::string app = MacMaker::app(folder, "Demo", "org.example.demo", "1", false);
        REQUIRE(Process::run("/usr/bin/codesign", { "--remove-signature", app + "/Contents/MacOS/Demo" }).ok());
        return app;
    }

    // Installs a package in a sandbox, the way an agent would run it.
    Process::Outcome install(const std::string& package, const std::string& name) const
    {
        return Process::run(UPDRAFTCTL_EXE, { "run", package, "--sandbox", root + "/" + name });
    }
};

bool says(const std::vector<std::string>& notes, std::string_view part)
{
    return std::ranges::any_of(notes,
                               [part](const std::string& n)
                               {
                                   return Text::contains(n, part);
                               });
}

Recipe with(const Finding& f, const std::string& version)
{
    Recipe r = Recipe::suggest(f);

    if (r.version.empty())
    {
        r.version = version;
    }

    return r;
}

} // namespace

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
            const auto p = FileName::split(file);
            CHECK_MESSAGE(p.name == name, file << ": " << p.name);
            CHECK_MESSAGE(p.version == version, file << ": " << p.version);
            CHECK_MESSAGE(p.arch == arch, file << ": " << p.arch);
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
            const auto v = FileName::version(text);
            CHECK_MESSAGE(v.text == version, text << ": " << v.text);
            CHECK_MESSAGE(v.cut == cut, text);
        }

        UPDRAFT_COMPARE(FileName::productId("  Acme Notes 2 (Pro)"), std::string("acme-notes-2-pro"));
        UPDRAFT_COMPARE(FileName::plain("..\"A\" $x/b\n."), std::string("A x b"));
    }

    void programsSayWhatTheyAre()
    {
        Bench b;
        const Finding app =
            b.look(b.put("notes.exe", ProgramSamples::windows(0x8664, 2, { "Acme Notes", "2.1.0", "Acme Ltd" })));
        REQUIRE(app.in(Finding::Kind::Program));
        UPDRAFT_COMPARE(app.name, std::string("Acme Notes"));
        UPDRAFT_COMPARE(app.version, std::string("2.1.0"));
        UPDRAFT_COMPARE(app.company, std::string("Acme Ltd"));
        UPDRAFT_COMPARE(app.platforms, std::vector<std::string>{ "windows-x64" });
        UPDRAFT_COMPARE(Recipe::offeredIn(app, "windows-x64"), std::string("Start menu"));

        const Finding inno = b.look(b.put(
            "tool-setup.exe", ProgramSamples::windows(0x14c, 2, { "Tool", "", "" }, "Inno Setup Setup Data (6.2.0)")));
        REQUIRE(inno.type == InstallerSpec::Type::Inno);
        UPDRAFT_COMPARE(inno.version, std::string("5.6.7")); // only numbers, four of them
        REQUIRE(says(inno.notes, "5.6.7.8"));
        REQUIRE(!Recipe::suggest(inno).attended);

        const Finding unknown =
            b.look(b.put("install-thing.exe", ProgramSamples::windows(0x14c, 2, { "Thing", "3.0", "" })));
        REQUIRE((unknown.in(Finding::Kind::Installer) && unknown.type == InstallerSpec::Type::Custom));
        REQUIRE(Recipe::suggest(unknown).attended); // nobody knows how to run it silently
        UPDRAFT_COMPARE(Recipe::ways(unknown, "windows-x64").size(), std::size_t(2));

        const Finding wrapped = b.look(b.put(
            "FC8005US.EXE",
            ProgramSamples::windows(0x14c, 2, { "InstallShield (R)", "9.1.0", "InstallShield Software Corporation" })));
        REQUIRE((wrapped.in(Finding::Kind::Installer) && Recipe::suggest(wrapped).attended));
        UPDRAFT_COMPARE(wrapped.name + "|" + wrapped.version, std::string("FC8005US|")); // not what wraps it
        std::string burn = ProgramSamples::windows(0x14c, 2, { "Drivers", "1.4", "" });
        burn.replace(burn.find(".rsrc"), 8, ".wixburn");
        const Recipe quiet = Recipe::suggest(b.look(b.put("drivers.exe", burn)));
        REQUIRE((!quiet.attended && quiet.arguments.front() == "/quiet"));

        UPDRAFT_COMPARE(b.look(b.put("tool", ProgramSamples::linux(62, true))).platforms,
                        std::vector<std::string>{ "linux-x64" });
        UPDRAFT_COMPARE(b.look(b.put("Notes-1.0.AppImage", ProgramSamples::linux(183, true, true))).what,
                        std::string("AppImage"));
        REQUIRE(b.look(b.put("libtool.so", ProgramSamples::linux(62, false)))
                    .in(Finding::Kind::File)); // a library is only a file
        REQUIRE(b.look(b.put("letter.pdf", "%PDF-1.7")).in(Finding::Kind::File));
        REQUIRE(Text::contains(b.refusal(b.put("nothing.txt", "")), "empty"));
        REQUIRE(Text::contains(b.refusal(b.root + "/missing"), "nothing at"));
    }

    void aScriptRunsAndItsFailureUndoesThePackage()
    {
        if (base::Platform::currentOs() == base::Os::Windows)
        {
            UPDRAFT_SKIP("runs a shell script");
        }

        Bench b;
        const std::string mark = b.root + "/ran";
        const Finding f = b.look(b.put("clean up 1.2.sh", "#!/bin/sh\nprintf '%s|' \"$@\" > '" + mark + "'\n"));
        Recipe r = Recipe::suggest(f);
        UPDRAFT_COMPARE(r.version, std::string("1.2.0"));
        REQUIRE(f.guessed);
        r.platform = base::Platform::currentPlatformId();
        r.arguments = { "two words", "$HOME", "100%", "it's" };
        auto made = Packager().build(f, r, b.out);
        REQUIRE_MESSAGE(made.ok(), made.error);
        REQUIRE(made.files.front().ends_with("/clean-up-1.2.0-" + r.platform + ".upkg"));
        auto ran = b.install(made.files.front(), "box");
        REQUIRE_MESSAGE(ran.ok(), ran.output);
        UPDRAFT_COMPARE(
            readAll(mark),
            std::string(
                "two words|$HOME|100%|it's|")); // as they were given, whatever a script or a shell would make of them

        REQUIRE(Packager().build(f, r, b.out).there);
        REQUIRE(Packager().build(f, r, b.out, true).ok());

        const Finding bad = b.look(b.put("bad 1.0.sh", "exit 7\n"));
        r = with(bad, "");
        r.platform = base::Platform::currentPlatformId();
        made = Packager().build(bad, r, b.out);
        REQUIRE_MESSAGE(made.ok(), made.error);
        ran = b.install(made.files.front(), "box2");
        REQUIRE(!ran.ok());
        REQUIRE_MESSAGE(Text::contains(ran.output, "bad 1.0.sh ended with code 7"), ran.output);
        REQUIRE(!Fs::existsAny(b.root + "/box2/programdata/bad/bad 1.0.sh"));
    }

    void aFolderAndAnArchiveKeepTheirFiles()
    {
        Bench b;
        b.put("Acme Kit/data/a b.txt", "one");
        b.put("Acme Kit/data/$price", "two");
        b.put("Acme Kit/.hidden/x", "three");
        b.put("Acme Kit/.DS_Store", "litter");
        b.put("Acme Kit/install.sh",
              "#!/bin/sh\ncp \"$(dirname \"$0\")/data/a b.txt\" \"$(dirname \"$0\")/installed\"\n");
        const Finding folder = b.look(b.root + "/Acme Kit");
        UPDRAFT_COMPARE(folder.starters, std::vector<std::string>{ "install.sh" });
        Recipe r = with(folder, "1.0.0");
        UPDRAFT_COMPARE(r.start, std::string("install.sh"));

        if (base::Platform::currentOs() == base::Os::Windows)
        {
            return;
        }

        r.platform = base::Platform::currentPlatformId();
        const auto made = Packager().build(folder, r, b.out);
        REQUIRE_MESSAGE(made.ok(), made.error);
        const auto ran = b.install(made.files.front(), "box");
        REQUIRE_MESSAGE(ran.ok(), ran.output);
        const std::string in = b.root + "/box/appdir-admin/Acme Kit/";
        UPDRAFT_COMPARE(readAll(in + "data/a b.txt") + readAll(in + "data/$price") + readAll(in + ".hidden/x"),
                        std::string("onetwothree"));
        UPDRAFT_COMPARE(readAll(in + "installed"), std::string("one"));
        REQUIRE(!Fs::existsAny(in + ".DS_Store"));

        REQUIRE(Process::run("tar", { "-czf", b.root + "/Acme Kit 3.1.tar.gz", "-C", b.root, "Acme Kit" }).ok());
        const Finding archive = b.look(b.root + "/Acme Kit 3.1.tar.gz");
        REQUIRE(archive.in(Finding::Kind::Folder));
        UPDRAFT_COMPARE(archive.name, std::string("Acme Kit"));
        UPDRAFT_COMPARE(archive.version, std::string("3.1.0"));
        UPDRAFT_COMPARE(archive.starters, folder.starters);
        REQUIRE(Text::contains(b.refusal(b.put("broken.zip", "PK\3\4 not really")), "cannot be unpacked"));

        fs::create_symlink("/etc", Fs::path(b.root + "/Acme Kit/etc")); // out of the folder
        REQUIRE(Process::run("tar", { "-czf", b.root + "/links.tar.gz", "-C", b.root, "Acme Kit" }).ok());
        REQUIRE(Text::contains(b.refusal(b.root + "/links.tar.gz"), "leads out of it"));
        fs::create_directories(Fs::path(b.root + "/only"));
        fs::create_symlink(".", Fs::path(b.root + "/only/round"));
        REQUIRE(Process::run("tar", { "-cf", b.root + "/round.tar", "-C", b.root + "/only", "round" }).ok());
        REQUIRE(Text::contains(b.refusal(b.root + "/round.tar"), "nothing but a link"));
        // A folder that can't be looked into is not taken for a good one.
        const auto folderInTar = [](const std::string& name, const char* mode)
        {
            std::string h(512, '\0');
            const auto put = [&](std::size_t at, const std::string& text)
            {
                h.replace(at, text.size(), text);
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

            for (const unsigned char c : h)
            {
                sum += c;
            }

            char text[8];
            std::snprintf(text, sizeof text, "%06o", sum);
            put(148, std::string(text, 7));
            return h;
        };

        if (base::Platform::currentOs() != base::Os::Windows && !Process::run("id", { "-u" }).output.starts_with("0\n"))
        {
            REQUIRE(Text::contains(
                b.refusal(b.put("closed.tar", folderInTar("Kit/", "0000755") + folderInTar("Kit/shut/", "0000000") +
                                                  std::string(1024, '\0'))),
                "can't be read"));
        }

        const auto refused = Packager().build(b.look(b.root + "/Acme Kit"), r, b.out, true);
        REQUIRE_MESSAGE(Text::contains(refused.error, "a link (etc)"), refused.error);
    }

    void aProgramIsPutWhereItCanBeFound()
    {
        Bench b;
        const Finding f = b.look(b.put("notes.exe", ProgramSamples::windows(0x8664, 2, { "Acme Notes", "2.1.0", "" })));
        Recipe r = Recipe::suggest(f);
        UPDRAFT_COMPARE(r.usualFolder(f), std::string("C:\\Program Files\\Acme Notes"));
        const auto made = Packager().build(f, r, b.out);
        REQUIRE_MESSAGE(made.ok(), made.error);
        const auto listed = Process::run(UPDRAFTCTL_EXE, { "inspect", made.files.front() });
        REQUIRE_MESSAGE((listed.ok() && Text::contains(listed.output, "notes.exe")), listed.output);
        r.folder = "relative/path";
        REQUIRE(r.problem(f)->field == Recipe::Field::Folder);
        r.folder = "D:\\Tools\\..\\..\\x";
        REQUIRE(r.problem(f));
        r.folder = "D:\\Tools";
        REQUIRE(!r.problem(f));
        r.version = "two";
        REQUIRE(r.problem(f)->field == Recipe::Field::Version);
        r.version = "2.1.0";
        r.platform = "linux-x64";
        REQUIRE(r.problem(f)->field == Recipe::Field::Platform);

        if (base::Platform::currentOs() == base::Os::Windows)
        {
            return;
        }

        const std::string sleeper = b.root + "/sleep";
        fs::copy_file("/bin/sleep", Fs::path(sleeper));
#ifdef __APPLE__
        REQUIRE(Process::run("/usr/bin/codesign", { "-s", "-", "-f", sleeper })
                    .ok()); // macOS stops copies of its own programs
#endif
        fs::permissions(Fs::path(sleeper), fs::perms::owner_read | fs::perms::owner_write); // as a download leaves it
        const Finding tool = b.look(sleeper);

        if (!tool.in(Finding::Kind::Program))
        {
            return;
        }

        Recipe t = with(tool, "1.0.0");
        t.platform = base::Platform::currentPlatformId();
        const auto package = Packager().build(tool, t, b.out);
        REQUIRE_MESSAGE(package.ok(), package.error);
        const auto ran = b.install(package.files.front(), "box");
        REQUIRE_MESSAGE(ran.ok(), ran.output);
        const auto works = Process::run(b.root + "/box/appdir-admin/sleep/sleep", { "0" });
        REQUIRE_MESSAGE(works.ok(), works.error << works.output << " " << works.exitCode);
    }

    void aReleaseGrowsBySystem()
    {
        Bench b;
        const std::string updates = b.root + "/updates", &key = b.keys.secretKey;
        const Finding script = b.look(b.put("tidy 1.0.sh", "#!/bin/sh\nexit 0\n"));
        Recipe r = Recipe::suggest(script);
        r.platform = "linux-x64";
        auto made = Packager().release(script, r, updates, key, "First.");
        REQUIRE_MESSAGE(made.ok(), made.error);
        UPDRAFT_COMPARE(made.folder, updates + "/" + StaticLayout::releaseDir("tidy", "v1.0.0"));

        const Finding msi = b.look(b.put("Tidy-1.0.msi", "\xD0\xCF\x11\xE0\xA1\xB1\x1A\xE1" + std::string(600, 'm')));
        Recipe m = Recipe::suggest(msi);
        made = Packager().release(msi, m, updates, key);
        REQUIRE_MESSAGE(made.ok(), made.error);
        const std::string json = readAll(made.folder + "/manifest.json");
        REQUIRE(test::SignedWith::key(b.keys.publicKey, DocumentKind::Release, json,
                                      readAll(made.folder + "/manifest.json.sig")));
        const auto both = Manifest::fromJson(json, &b.why);
        REQUIRE_MESSAGE(both, b.why);
        UPDRAFT_COMPARE(both->notesMarkdown, std::string("First."));
        const Artifact *linux = both->artifactFor("linux-x64"), *windows = both->artifactFor("windows-x64");
        REQUIRE((linux && windows && !linux->external() && windows->external()));
        REQUIRE(windows->installer->type == InstallerSpec::Type::Msi);
        UPDRAFT_COMPARE(windows->installer->rebootCodes, std::vector<int>{ 3010 });
        UPDRAFT_COMPARE(base::Crypto::sha256Hex(readAll(made.folder + "/" + windows->asset)), windows->sha256);

        // the same again, a changed one, another publisher, and a file changed behind the signature's back
        made = Packager().release(msi, m, updates, key);
        REQUIRE_MESSAGE(made.ok(), made.error);
        UPDRAFT_COMPARE(readAll(made.folder + "/manifest.json"), json);
        const Finding changed =
            b.look(b.put("Tidy-1.0.msi", "\xD0\xCF\x11\xE0\xA1\xB1\x1A\xE1" + std::string(700, 'n')));
        made = Packager().release(changed, m, updates, key);
        REQUIRE_MESSAGE(Text::contains(made.error, "Give it a new version"), made.error);
        UPDRAFT_COMPARE(readAll(updates + "/" + StaticLayout::releaseDir("tidy", "v1.0.0") + "/manifest.json"), json);
        r.platform = "linux-arm64";
        const std::string other = base::Crypto::generateKeyPair().secretKey;
        REQUIRE(Text::contains(Packager().release(script, r, updates, other).error, "another key"));
        writeFile(updates + "/" + StaticLayout::releaseDir("tidy", "v1.0.0") + "/" + windows->asset, "changed");
        made =
            Packager().release(script, r, updates, key); // what is signed again is what was signed, not what lies there
        REQUIRE_MESSAGE(made.ok(), made.error);
        UPDRAFT_COMPARE(Manifest::fromJson(readAll(made.folder + "/manifest.json"))->artifactFor("windows-x64")->sha256,
                        windows->sha256);
        REQUIRE(!Packager().release(script, r, updates, "nonsense").ok());
    }

    void whatIsMadeForUpdraftctlCanBeReleasedWithIt()
    {
        Bench b;
        const Finding msi = b.look(b.put("Tidy-1.0.msi", "\xD0\xCF\x11\xE0\xA1\xB1\x1A\xE1" + std::string(600, 'm')));
        const auto made = Packager().build(msi, Recipe::suggest(msi), b.out);
        REQUIRE_MESSAGE(made.ok(), made.error);
        UPDRAFT_COMPARE(made.files.size(), std::size_t(2));
        test::TestFleet fleet; // not the one this computer may know
        fleet.enter("ci", Account::Kind::Service, { Right::kRelease }, {}, b.keys);
        Process::Options o;
        o.environment = base::Environment::system();
        fleet.tell(b.root, &*o.environment);
        const auto r = Process::run(UPDRAFTCTL_EXE,
                                    {
                                        "release", "create", "--key", b.keyFile(), "--product", "tidy", "--version",
                                        "1.0.0", "--external", made.files[1], "--to", "dir:" + b.root + "/up"
                                    },
                                    o);
        REQUIRE_MESSAGE(r.ok(), r.output);
        REQUIRE(Fs::existsAny(b.root + "/up/" + StaticLayout::releaseDir("tidy", "v1.0.0") + "/" +
                              "tidy-1.0.0-windows-x64.msi"));
    }

    void oldSystemsGetWhatTheirClientsKnow()
    {
        Bench b;
        const Finding bat = b.look(b.put("fix 1.0.bat", "@echo off\r\n"));
        Recipe r = Recipe::suggest(bat);
        REQUIRE(r.way == Recipe::Way::Package);
        r.platform = "windows9x-x86";
        REQUIRE(r.problem(bat)); // there are no packages on Windows 95
        r.way = Recipe::ways(bat, r.platform).front();
        r.start.clear();
        const auto made = Packager().release(bat, r, b.root + "/up", b.keys.secretKey);
        REQUIRE_MESSAGE(made.ok(), made.error);
        const auto m = Manifest::fromJson(readAll(made.folder + "/manifest.json"), &b.why);
        REQUIRE((m && m->artifactFor("windows9x-x86")->installer->type == InstallerSpec::Type::Custom));
        const Finding sit = b.look(b.put("Old Game 1.0.sit", "SIT!" + std::string(100, 'x')));
        UPDRAFT_COMPARE(sit.platforms.front(), std::string("macos9-ppc"));
        REQUIRE(std::ranges::find(sit.platforms, "macos9-m68k") != sit.platforms.end());
    }

    // What a form asks while it is filled in, and what is told while a package is made.
    void aFormHearsEveryProblemAndHowFarItIs()
    {
        Bench b;
        b.put("Kit/data.bin", std::string(3 << 20, 'x') + "end");
        const Finding f = b.look(b.root + "/Kit");
        Recipe r = with(f, "1.0.0");
        REQUIRE(r.problems(f).empty());
        r.name.clear();
        r.product = "two words";
        r.version = "1";
        r.folder = "somewhere";
        std::vector<Recipe::Field> wrong;

        for (const auto& p : r.problems(f))
        {
            wrong.push_back(p.field);
        }

        REQUIRE((wrong == std::vector
        {
            Recipe::Field::Name, Recipe::Field::Product, Recipe::Field::Version, Recipe::Field::Folder
        }));
        REQUIRE(r.problem(f)->field == Recipe::Field::Name);

        REQUIRE((Recipe::readArguments("--deep \"two words\"") == std::vector<std::string>{ "--deep", "two words" }));
        REQUIRE(Recipe::readArguments("  ")->empty());
        REQUIRE((!Recipe::readArguments("--deep \"two words") && !Recipe::readArguments("a\"")));

        UPDRAFT_COMPARE(Packager::folderProblem(b.root + "/not/there/yet"), std::string());
        REQUIRE((!Packager::folderProblem("").empty() && !Packager::folderProblem("out").empty()));
        REQUIRE(Text::contains(Packager::folderProblem(b.root + "/Kit/data.bin/in"), "data.bin is a file"));
        REQUIRE(!Packager().build(f, with(f, "1.0.0"), "out").ok());

        std::vector<double> parts;
        REQUIRE(Packager(
        {
            {},
            {},
            [&](double p)
            {
                parts.push_back(p);
            }
        })
                    .build(f, with(f, "1.0.0"), b.out)
                    .ok());
        REQUIRE((parts.size() > 2 && std::ranges::is_sorted(parts) && parts.back() == 1.0));
        parts.clear(); // stopped in the middle of compressing: nothing is left of it
        const auto stopped = Packager(
        {
            {},
            [&]
            {
                return !parts.empty();
            },
            [&](double p)
            {
                parts.push_back(p);
            }
        })
                                 .build(f, with(f, "2.0.0"), b.out);
        UPDRAFT_COMPARE(stopped.error, std::string("cancelled"));
        UPDRAFT_COMPARE(parts.size(), std::size_t(1));

        for (const auto& e : fs::directory_iterator(Fs::path(b.out)))
        {
            REQUIRE(!Text::contains(Fs::utf8(e.path().filename()), "2.0.0"));
        }
    }

#ifdef __APPLE__
    void anApplicationGoesFromFolderToAgent()
    {
        Bench b;
        const MacMaker make(b.root);
        const std::string app = Bench::unsignedApp(make.folder("apps"));
        const Finding f = b.look(app);
        REQUIRE((f.in(Finding::Kind::MacApp) && f.platforms.front() == "macos-arm64"));
        REQUIRE(says(f.notes, "It is unsigned"));
        const Recipe r = with(f, "1.0.0");
        const auto made = Packager().build(f, r, b.out);
        REQUIRE_MESSAGE(made.ok(), made.error);
        REQUIRE(mac_apps::CodeSign::unsealed(app)); // the original stays as it is

        const auto put = [&](const std::string& image)
        {
            agent::ExternalInstaller::Host host;
            host.apps = { b.root + "/Applications", b.root + "/area", true };
            const std::string bytes = readAll(image);
            return agent::ExternalInstaller::run(r.installer(f), image, base::Crypto::sha256Hex(bytes),
                                                 std::ssize(bytes), "macos", host);
        };

        const auto installed = put(made.files.front());
        REQUIRE_MESSAGE(installed.ok, installed.error);
        UPDRAFT_COMPARE(readAll(b.root + "/Applications/Demo.app/Contents/Resources/version"), std::string("1"));

        // the image it made is recognised again, and so is the application in an archive
        const Finding image = b.look(made.files.front());
        REQUIRE((image.in(Finding::Kind::DiskImage) && image.type == InstallerSpec::Type::Dmg &&
                 image.path == made.files.front()));
        REQUIRE(Process::run("/usr/bin/ditto", { "-c", "-k", "--keepParent", app, b.root + "/Demo-2.0.zip" }).ok());
        const Finding zipped = b.look(b.root + "/Demo-2.0.zip");
        REQUIRE((zipped.in(Finding::Kind::MacApp) && Fs::existsAny(zipped.path + "/Contents/Info.plist")));
        UPDRAFT_COMPARE(zipped.version, std::string("2.0.0"));
    }

    void anUnclearApplicationIsRefused()
    {
        Bench b;
        const MacMaker make(b.root);
        const std::string broken = MacMaker::app(make.folder("broken"), "Demo", "org.example.demo", "1");
        writeFile(broken + "/Contents/Resources/version", "changed after it was signed");
        REQUIRE(Text::contains(b.refusal(broken), "signature is broken"));

        const std::string raw = make.folder("raw");
        Bench::unsignedApp(raw);
        const Finding taken =
            b.look(make.image("raw")); // agents would refuse the image, so the application is packaged anew
        REQUIRE((taken.in(Finding::Kind::MacApp) && !taken.path.starts_with(b.root)));

        const std::string two = make.folder("two");
        MacMaker::app(two, "One", "org.example.one", "1");
        MacMaker::app(two, "Two", "org.example.two", "1");
        REQUIRE(Text::contains(b.refusal(make.image("two")), "more than one"));
    }

    void aPackageOnADiskImageIsUsed()
    {
        Bench b;
        const MacMaker make(b.root);
        const std::string folder = make.folder("kit");
        b.put("payload/etc/kit.txt", "kit");
        REQUIRE(Process::run("/usr/bin/pkgbuild",
        {
            "--quiet", "--root", b.root + "/payload", "--identifier", "org.example.kit", "--version", "4.2",
            folder + "/Kit.pkg"
        })
                    .ok());
        const Finding f = b.look(make.image("kit"));
        REQUIRE((f.type == InstallerSpec::Type::Pkg && Fs::existsAny(f.path)));
        UPDRAFT_COMPARE(f.version, std::string("4.2.0"));
        UPDRAFT_COMPARE(f.name, std::string("Kit"));
        REQUIRE(!f.signer);
        REQUIRE(!Recipe::suggest(f).problem(f));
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
UPDRAFT_CASE(TstPackager, aFormHearsEveryProblemAndHowFarItIs)
#ifdef __APPLE__
UPDRAFT_CASE(TstPackager, anApplicationGoesFromFolderToAgent)
UPDRAFT_CASE(TstPackager, anUnclearApplicationIsRefused)
UPDRAFT_CASE(TstPackager, aPackageOnADiskImageIsUsed)
#endif
