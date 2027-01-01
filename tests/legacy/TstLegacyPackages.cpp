// Updraft packages on an old computer: all of an install or none of it, whatever stops it.
#include "../fuzz/FuzzSupport.h"
#include "FakeComputer.h"
#include "LegacyPackagesMachine.h"
#include "PowerCut.h"
#include "UpdateFolder.h"
#include "updraft/base/BuildVersion.h"
#include "updraft/legacy/Bars.h"
#include "updraft/legacy/Cli.h"
#include "updraft/legacy/Computer.h"
#include "updraft/legacy/Contents.h"
#include "updraft/legacy/ProgressFile.h"
#include "updraft/legacy/Setup.h"
#include "updraft/legacy/Trail.h"
#include "updraft/model/EnrollCode.h"
#include "updraft/package/BuildOptions.h"
#include "updraft/package/Package.h"
#include "updraft/uds/CompileOptions.h"
#include "updraft/uds/Compiler.h"
#include "updraft/uds/Target.h"

#include <algorithm>
#include <filesystem>
#include <map>
#ifndef _WIN32
#include <unistd.h>
#endif

using namespace updraft;
using base::Fs;
using base::Json;
using test::UpdateFolder;
using End = legacy::RunResult::End;

class TstLegacyPackages
{
    static bool contains(const std::string& s, std::string_view part) { return s.find(part) != std::string::npos; }

    struct Computer
    {
        Computer() { settings = u.settings(); }

        void offer(const std::string& version, const std::string& body,
                   const std::map<std::string, std::string>& payload = {})
        {
            const test::TempDir files;

            for (const auto& [name, text] : payload)
            {
                UpdateFolder::put(files.path() + "/" + name, text);
            }

            uds::CompileOptions options;
            options.target = *uds::Target::parse("windows9x-x86");
            options.payloadDir = files.path();
            const auto compiled =
                uds::compileSource("install.uds",
                                   "Product \"" + u.product + "\"\nName \"Fix\"\nVersion \"" + version +
                                       "\"\nInstallDir \"$APPDIR/Fix\"\nRequestExecutionLevel admin\n" + body,
                                   options);

            REQUIRE_MESSAGE(compiled.ok(), (compiled.diagnostics.empty() ? std::string("?")
                                                                         : compiled.diagnostics.front().toString()));

            pkg::BuildOptions buildOptions;
            buildOptions.compression = compression;
            const std::string file = files.path() + "-" + version + ".upkg";

            REQUIRE(pkg::Package::build(file, { 1, u.product, version, "windows9x-x86" }, compiled.program->dump(), {},
                                        files.path(), buildOptions)
                        .ok());

            const std::string bytes = *Fs::readFile(file, 1 << 24);

            std::filesystem::remove(file);

            const auto change = [&](Json& a, Json&)
            {
                a.erase("installer");
                a.set("size", std::int64_t(bytes.size())).set("sha256", base::Crypto::sha256Hex(bytes));
            };

            u.release(version, "FIX.UPKG", change);
            u.put(u.releaseFolder(version) + "/FIX.UPKG", bytes);
            u.policy(++serial, UpdateFolder::channel(version));
        }

        bool run(const std::vector<std::string>& args)
        {
            u.put(u.state() + "/config.jsn", settings.dump());

            legacy::Cli cli(m, u.state());
            const int code = cli.run(args);

            view = legacy::View::fromIni(cli.view().ini());
            why = cli.error();
            return code == legacy::Cli::Ok;
        }

        const legacy::View::Software& fix() const { return view.software.at(0); }

        std::string root() const { return c.root; }

        std::string text(const std::string& name) const
        {
            return Fs::readFile(root() + "/programs/Fix/" + name, 1 << 20).value_or("-");
        }

        // Every file and value outside the client's own folder.
        std::map<std::string, std::string> all() const
        {
            std::map<std::string, std::string> out;

            if (Fs::existsAny(root()))
            {
                for (const auto& e : std::filesystem::recursive_directory_iterator(root()))
                {
                    out[e.path().string()] =
                        e.is_directory() ? "/" : Fs::readFile(e.path().string(), 1 << 20).value_or("?");
                }
            }

            for (const auto& [k, vs] : c.values.all)
            {
                out[k] = "key";

                for (const auto& [n, v] : vs)
                {
                    out[k + "|" + n] = std::to_string(v.type) + v.bytes;
                }
            }

            return out;
        }

        UpdateFolder u;
        FakeComputer c
        {
            Fs::cleanPath(u.root() + "/../computer")
        };
        LegacyPackagesMachine m{ c };
        Json settings;
        legacy::View view;
        std::string why;
        pkg::BuildOptions::Compression compression = pkg::BuildOptions::Compression::Gzip;
        int serial = 0;
    };

    static constexpr const char* kFirst = R"(
Section "Files" FILES /required
  SetOutPath "$INSTDIR"
  File /r "*"
  FileWrite "$INSTDIR/fix.ini" "[a]$\r$\nname=me$\r$\n"
  WriteRegStr HKLM "Software\Fix" "Path" "$INSTDIR"
  WriteRegDWORD HKLM "Software\Fix" "Number" 7
  CreateShortcut "$SMPROGRAMS/Fix" "$INSTDIR/fix.exe" "-x"
  AddUninstallEntry fix "Fix" "$VERSION" "ACME" "$INSTDIR/remove.exe" /machine
SectionEnd
)";
    static constexpr const char* kSecond = R"(
Section "Files" FILES /required
  SetOutPath "$INSTDIR"
  File /r "*"
  WriteINIStr "$INSTDIR/fix.ini" "a" "from" "$PREV_VERSION $INSTALL_MODE"
  DeleteRegKey HKLM "Software\Old"
  WriteRegStr HKLM "Software\Fix" "Path" "new"
  RMDir /r "$PROGRAMFILES/Rubbish"
  ExecWait "$\"$INSTDIR/fix.exe$\" /q $\"$INSTDIR/a b$\"" $0
SectionEnd
)";

    static void first(Computer& c)
    {
        c.offer("1.0.0", kFirst, { { "fix.exe", "one" }, { "help/index.txt", "help" }, { "old.dll", "old" } });
    }

    static void second(Computer& c)
    {
        c.offer("2.0.0", kSecond, { { "fix.exe", "two" }, { "help/index.txt", "help" }, { "new/x.dll", "x" } });
    }

    static void clutter(Computer& c)
    {
        UpdateFolder::put(c.root() + "/programs/Rubbish/deep/a.txt", "a");
        c.c.values.write("HKLM\\Software\\Old\\Sub", "v", { 3, std::string("\0\xff", 2) });
    }

public:
    void installsAndUpgrades()
    {
        Computer computer;

        first(computer);
        REQUIRE_MESSAGE(computer.run({ "install", "fix" }), computer.why);
        UPDRAFT_COMPARE(computer.fix().installed, std::string("1.0.0"));
        UPDRAFT_COMPARE(computer.text("fix.exe"), std::string("one"));
        UPDRAFT_COMPARE(computer.c.values.read("HKLM\\Software\\Fix", "Number")->shown(), std::string("7"));
        REQUIRE(Fs::existsAny(computer.root() + "/menu/Fix.lnk"));
        REQUIRE(computer.c.values.exists("HKLM\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\fix"));
        clutter(computer);
        second(computer);
        REQUIRE_MESSAGE(computer.run({ "install", "fix" }), computer.why);
        UPDRAFT_COMPARE(computer.text("fix.exe"), std::string("two"));
        UPDRAFT_COMPARE(computer.text("fix.ini"),
                        std::string("[a]\r\nname=me\r\nfrom=1.0.0 upgrade\r\n")); // a person's file stays
        UPDRAFT_COMPARE(computer.text("old.dll"), std::string("-"));              // the version before had it
        REQUIRE((!Fs::existsAny(computer.root() + "/programs/Rubbish") &&
                 !computer.c.values.exists("HKLM\\Software\\Old")));

        const auto& run = computer.m.installedRuns.back();

        UPDRAFT_COMPARE(run.file, computer.root() + "/programs/Fix/fix.exe");
        REQUIRE((run.args == std::vector<std::string>{ "/q", computer.root() + "/programs/Fix/a b" }));
        UPDRAFT_COMPARE(run.startIn, computer.root() + "/programs/Fix");
    }

    void followsNoPlantedLink()
    {
        using legacy::Trail; // a made-up disk: nothing here is looked up

        const std::map<std::string, Trail::Seen> all
        {
            {
                "/",
                { "", true }
            },
            {
                "/tmp",
                { "private/tmp", true }
            },
            {
                "/private",
                { "", true }
            },
            {
                "/private/tmp",
                { "", true, true, true }
            },
            {
                "/Applications",
                { "", true, true }
            },
            {
                "/Applications/Acme",
                { "/etc", false }
            },
            {
                "/private/tmp/door",
                { "/etc", false }
            },
            {
                "/private/tmp/mine",
                { "/etc", true }
            },
            {
                "/etc",
                { "", true }
            },
            {
                "/loop",
                { "/loop", true }
            },
            {
                "/Applications/ours",
                { "/etc", true }
            }
        };

        const auto look = [&](const std::string& p)
        {
            const auto it = all.find(p);

            return it == all.end() ? std::nullopt : std::optional<Trail::Seen>(it->second);
        };

        for (const char* p :
        {
            "/Applications/Acme/x", "/tmp/door/x", "/private/tmp/door/passwd", "/loop/x", "relative", "",
            "/Applications/ours/x"
        })
        {
            REQUIRE_MESSAGE(Trail::misled(p, look), p);
        }

        for (const char* p : { "/tmp/file", "/tmp/mine/x", "/etc/x", "/Applications/Acme", "/nowhere/x", "/" })
        {
            REQUIRE_MESSAGE(!Trail::misled(p, look), p);
        }

        REQUIRE(Trail::misled("/Applications/Acme", look, Trail::End::Followed));

        Computer computer;

        first(computer);
        computer.c.planted = computer.root() + "/programs/Fix";
        REQUIRE(!computer.run({ "install", "fix" }));
        UPDRAFT_COMPARE(computer.text("fix.exe"), std::string("-"));
        REQUIRE(!computer.c.values.exists("HKLM\\Software\\Fix"));
    }

    void goesOnWithoutShortcuts() // System 6 and Windows 3.1 have none
    {
        Computer computer;
        computer.c.hasShortcuts = false;

        first(computer);
        REQUIRE_MESSAGE(computer.run({ "install", "fix" }), computer.why);
        UPDRAFT_COMPARE(computer.fix().installed, std::string("1.0.0"));
        REQUIRE(!Fs::existsAny(computer.root() + "/menu"));
    }

    void goesBack()
    {
        Computer computer;

        first(computer);
        REQUIRE(computer.run({ "install", "fix" }));
        second(computer);
        REQUIRE(computer.run({ "install", "fix" }));
        REQUIRE_MESSAGE(computer.run({ "rollback", "fix" }), computer.why);
        UPDRAFT_COMPARE(computer.fix().installed, std::string("1.0.0"));
        UPDRAFT_COMPARE(computer.text("fix.exe") + computer.text("old.dll") + computer.text("new/x.dll"),
                        std::string("oneold-"));
        REQUIRE(computer.fix().skipped);
    }

    // As on the agent: what was withdrawn gets no updates, but a person may still undo the last one. The policy may not
    // go back with it.
    void goesBackWithoutAGrant()
    {
        const auto updated = [](Computer& c)
        {
            c.settings.erase("products");
            first(c);
            REQUIRE(c.run({ "check" }));
            REQUIRE_MESSAGE(c.run({ "get", "fix" }), c.why);
            second(c);
            REQUIRE(c.run({ "check" }));
            REQUIRE_MESSAGE(c.run({ "install", "fix" }), c.why);
            UPDRAFT_COMPARE(c.fix().installed, std::string("2.0.0"));
            c.u.withdraw("fix");
        };

        Computer computer;

        updated(computer);
        REQUIRE(computer.run({ "check" }));
        REQUIRE(!computer.run({ "reinstall", "fix" }));
        REQUIRE_MESSAGE(contains(computer.why, "Not allowed for this computer"), computer.why);
        REQUIRE_MESSAGE(computer.run({ "rollback", "fix" }), computer.why);
        UPDRAFT_COMPARE(computer.fix().installed, std::string("1.0.0"));
        UPDRAFT_COMPARE(computer.text("fix.exe"), std::string("one"));

        Computer moved;

        updated(moved);
        moved.u.policy(++moved.serial, UpdateFolder::channel("1.0.0").set("recalled", Json(Json::Array{ "2.0.0" })));
        moved.run({ "check" });
        REQUIRE(!moved.run({ "install", "fix" }));
        UPDRAFT_COMPARE(moved.fix().installed, std::string("2.0.0"));
    }

    void aFailureChangesNothing()
    {
        for (const bool moves : { true, false })
        {
            Computer computer;
            computer.m.moves = moves;

            first(computer);
            REQUIRE_MESSAGE(computer.run({ "install", "fix" }), computer.why);
            clutter(computer);

            const auto before = computer.all();

            computer.offer("2.0.0", std::string(kSecond) + "Section \"More\"\n  Abort \"no more\"\nSectionEnd\n",
                           { { "fix.exe", "two" }, { "new/x.dll", "x" } });
            REQUIRE(!computer.run({ "install", "fix" }));
            REQUIRE(contains(computer.why, "no more (install.uds:"));
            REQUIRE((computer.all() == before));
            UPDRAFT_COMPARE(computer.fix().installed, std::string("1.0.0"));
        }
    }

    void aFailedHealthCheckPutsEverythingBack()
    {
        Computer computer;

        first(computer);
        REQUIRE(computer.run({ "install", "fix" }));
        clutter(computer);

        const auto before = computer.all();

        computer.settings.set(
            "products",
            Json(Json::Array{ Json().set("name", "fix").set("health_check", Json(Json::Array{ "/opt/ok" })) }));

        computer.m.installedResult =
        {
            End::Exited,
            3,
            {}
        };

        second(computer);
        REQUIRE(!computer.run({ "install", "fix" }));
        REQUIRE_MESSAGE(contains(computer.why, "Health check failed (code 3), back to 1.0.0"), computer.why);
        REQUIRE((computer.all() == before));
        UPDRAFT_COMPARE(computer.fix().installed, std::string("1.0.0"));
    }

    // The power goes off at every single change, and again while it is put back.
    void cutOffAnywhere()
    {
        int finished = 0;

        for (int at = 0; finished == 0 && at < 1000; ++at)
        {
            Computer computer;

            first(computer);
            REQUIRE(computer.run({ "install", "fix" }));
            clutter(computer);

            const auto before = computer.all();

            second(computer);
            computer.c.changesLeft = at;

            try
            {
                computer.run({ "install", "fix" });
                ++finished;
            }
            catch (const PowerCut&)
            {}

            for (int again = 1; finished == 0 && again < 4; again += 2)
            {
                computer.c.changesLeft = again;

                try
                {
                    computer.run({ "status" });
                }
                catch (const PowerCut&)
                {}
            }

            computer.c.changesLeft = -1;
            REQUIRE_MESSAGE(computer.run({ "status" }), computer.why);

            const auto now = computer.all();
            const bool whole = computer.text("fix.exe") == "two" && computer.text("old.dll") == "-" &&
                               computer.text("fix.ini").find("from=") != std::string::npos;

            REQUIRE_MESSAGE((now == before || whole), ("cut off at " + std::to_string(at)));

            if (now == before)
            {
                UPDRAFT_COMPARE(computer.fix().installed, std::string("1.0.0"));
            }

            if (computer.fix().installed != "2.0.0")
            {
                REQUIRE_MESSAGE(computer.run({ "install", "fix" }),
                                (std::to_string(at) + ": " + computer.why)); // and it can go on
            }

            UPDRAFT_COMPARE(computer.text("fix.exe"), std::string("two"));
        }

        REQUIRE(finished == 1);
    }

    static constexpr const char* kRemoval = R"(
Function un.onUninstall
  Delete "$INSTDIR/left.txt"
  DeleteRegKey HKLM "Software\Mine"
FunctionEnd
)";

    // Chosen from the catalogue: what the settings name can't be removed.
    static void choose(Computer& c, const std::string& more = {})
    {
        c.settings.erase("products");
        c.offer(
            "1.0.0",
            kFirst +
                ("Section \"More\" MORE /required\n  WriteINIStr \"$INSTDIR/fix.ini\" \"a\" \"more\" \"1\"\nSectionEnd\n" +
                 more),
            { { "fix.exe", "one" }, { "help/index.txt", "help" }, { "old.dll", "old" } });
        UpdateFolder::put(c.root() + "/programs/Other/keep.txt", "keep");
        c.c.values.write("HKLM\\Software\\Other", "v", { 1, "x" });
    }

    void whatCannotBeClearedUpIsNotUndone() // the records stay, and so does the mark that says they are done
    {
        Computer computer;

        first(computer);
        computer.c.unlisted = computer.u.state() + "/undo";
        REQUIRE_MESSAGE(computer.run({ "install", "fix" }), computer.why);
        REQUIRE(Fs::existsAny(computer.c.unlisted + "/u000000"));
        computer.run({ "check" });
        UPDRAFT_COMPARE(computer.text("fix.exe"), std::string("one"));
        computer.c.unlisted.clear();
        computer.run({ "check" });
        UPDRAFT_COMPARE(computer.text("fix.exe"), std::string("one"));
        REQUIRE(!Fs::existsAny(computer.u.state() + "/undo/u000000"));
    }

    void removesAllOfIt()
    {
        Computer computer;

        choose(computer, kRemoval);

        const auto before = computer.all();

        REQUIRE_MESSAGE(computer.run({ "get", "fix" }), computer.why);
        UpdateFolder::put(computer.root() + "/programs/Fix/left.txt", "made while it ran");
        computer.c.values.write("HKLM\\Software\\Mine", "v", { 1, "x" });
        REQUIRE_MESSAGE(computer.run({ "remove", "fix" }), computer.why);
        UPDRAFT_COMPARE(computer.text("fix.exe"), std::string("-"));

        for (const auto& [what, is] : computer.all())
        {
            if (!before.count(what))
            {
                REQUIRE_MESSAGE((is == "/" || is == "key"), what); // folders others may use
            }
        }

        for (const auto& [what, is] : before)
        {
            REQUIRE_MESSAGE(computer.all().count(what), what);
        }

        REQUIRE(
            (!Fs::existsAny(computer.root() + "/programs/Fix") && !Fs::existsAny(computer.root() + "/menu/Fix.lnk")));
        REQUIRE(computer.view.software.empty());
        REQUIRE_MESSAGE(computer.run({ "get", "fix" }), computer.why); // and again from the start
        UPDRAFT_COMPARE(computer.text("fix.exe"), std::string("one"));
    }

    void aPersonsFilesStay()
    {
        Computer computer;

        choose(computer);
        REQUIRE_MESSAGE(computer.run({ "get", "fix" }), computer.why);
        UpdateFolder::put(computer.root() + "/programs/Fix/letter.txt", "Dear");
        REQUIRE_MESSAGE(computer.run({ "remove", "fix" }), computer.why);
        UPDRAFT_COMPARE(computer.text("letter.txt") + computer.text("fix.exe"), std::string("Dear-"));
    }

    void whatAnotherPackageManagerOwnsStays()
    {
        Computer c;

        UpdateFolder::put(c.root() + "/programs/Fix/theirs.txt", "theirs");
        c.c.packaged = c.root() + "/programs/Fix/theirs.txt";

        for (const char* body :
             {
                 "Section \"A\" A\n  SetOutPath \"$INSTDIR\"\n  File \"new.txt\"\n  File \"theirs.txt\"\nSectionEnd\n",
                 "Section \"A\" A\n  Delete \"$INSTDIR/theirs.txt\"\nSectionEnd\n",
                 "Section \"A\" A\n  Rename \"$INSTDIR/theirs.txt\" \"$INSTDIR/ours.txt\"\nSectionEnd\n"
             })
        {
            c.offer("1.2.0", body, { { "new.txt", "new" }, { "theirs.txt", "ours" } });
            CHECK(!c.run({ "install", "fix" }));
            CHECK_MESSAGE(contains(c.why, "belongs to a package"), c.why);
            CHECK(c.text("theirs.txt") == "theirs");
            CHECK(c.text("new.txt") == "-");
            CHECK(c.text("ours.txt") == "-");
        }
    }

    void aRemovalThatFailsChangesNothing()
    {
        Computer computer;

        choose(computer,
               "Function un.onUninstall\n  Delete \"$INSTDIR/old.dll\"\n  Abort \"still open\"\nFunctionEnd\n");
        REQUIRE_MESSAGE(computer.run({ "get", "fix" }), computer.why);

        const auto before = computer.all();

        REQUIRE((!computer.run({ "remove", "fix" }) && contains(computer.why, "still open")));
        REQUIRE((computer.all() == before));
        UPDRAFT_COMPARE(computer.fix().installed, std::string("1.0.0"));
    }

    // The power goes off at every change: all of it is there, or none, and what is said about it is true.
    void aRemovalCutOffAnywhere()
    {
        int finished = 0;

        for (int at = 0; finished == 0 && at < 1000; ++at)
        {
            Computer computer;

            choose(computer, kRemoval);
            REQUIRE(computer.run({ "get", "fix" }));

            const auto before = computer.all();

            computer.c.changesLeft = at;

            try
            {
                computer.run({ "remove", "fix" });
                ++finished;
            }
            catch (const PowerCut&)
            {}

            computer.c.changesLeft = finished ? -1 : 1;

            try
            {
                computer.run({ "status" });
            }
            catch (const PowerCut&)
            {}

            computer.c.changesLeft = -1;
            REQUIRE_MESSAGE(computer.run({ "status" }), computer.why);

            const bool there = computer.all() == before;
            const bool gone = computer.text("fix.exe") == "-" && !Fs::existsAny(computer.root() + "/menu/Fix.lnk") &&
                              !computer.c.values.exists("HKLM\\Software\\Fix");

            REQUIRE_MESSAGE(there != gone, ("cut off at " + std::to_string(at)));
            REQUIRE_MESSAGE(computer.view.software.empty() == gone, ("said wrongly, cut off at " + std::to_string(at)));

            if (there)
            {
                REQUIRE_MESSAGE(computer.run({ "remove", "fix" }), (std::to_string(at) + ": " + computer.why));
            }

            REQUIRE_MESSAGE(computer.run({ "get", "fix" }), (std::to_string(at) + ": " + computer.why));
        }

        REQUIRE(finished == 1);
    }

    // Whatever is damaged: the package is refused and nothing of it is left, or it is installed as it was made.
    void damagedPackages()
    {
        Computer computer;

        computer.offer("1.0.0", kSelf, { { "a.txt", std::string(3000, 'a') }, { "b.txt", "small" } });

        const std::string good = *Fs::readFile(computer.u.releaseFolder("1.0.0") + "/FIX.UPKG", 1 << 24);
        const std::string file = computer.u.state() + "/x.upkg";
        const std::string at = computer.c.root + "/programs/Fix";

        REQUIRE(computer.m.makeFolder(computer.u.state()));

        test::Random rng(0x4e);
        int refused = 0;

        for (int i = 0; i < kBinaryIters; ++i)
        {
            REQUIRE(Fs::writeFileAtomic(file, mutate(rng, good)));

            legacy::Setup setup(computer.m, computer.u.state());
            bool restart = false;
            if (const std::string why = setup.install(file, { "fix", "1.0.0", "", "install" }, &restart); !why.empty())
            {
                ++refused;
            }
            else
            {
                UPDRAFT_COMPARE(Fs::readFile(at + "/a.txt", 10000).value_or(""), std::string(3000, 'a'));
                UPDRAFT_COMPARE(Fs::readFile(at + "/b.txt", 10000).value_or(""), std::string("small"));
                UPDRAFT_COMPARE(setup.putBack(), std::string());
            }

            REQUIRE_MESSAGE(!Fs::existsAny(at), i);
        }

        REQUIRE(refused > kBinaryIters * 8 / 10);
    }

    void theBarSaysHowFarItIs()
    {
        Computer computer;
        std::string noise(800000, 0); // which does not get smaller in a package

        std::uint32_t n = 1;
        for (char& ch : noise)
        {
            ch = char((n = n * 1103515245 + 12345) >> 16);
        }

        computer.offer("1.0.0", kSelf,
                       { { "a", noise.substr(0, 300000) }, { "b", noise.substr(300000) }, { "c", "small" } });
        computer.m.bar.clear();
        REQUIRE_MESSAGE(computer.run({ "install", "fix" }), computer.why);

        std::map<std::string, std::vector<int>> bars;

        for (const auto& [what, percent] : computer.m.bar)
        {
            bars[what].push_back(percent);
        }

        for (const char* what : { "Copying fix 1.0.0", "Checking fix 1.0.0", "Installing fix 1.0.0" })
        {
            const std::vector<int>& bar = bars[what];

            REQUIRE_MESSAGE(bar.size() > 2, what);
            REQUIRE_MESSAGE(bar.front() == -1, what); // nobody knows, until something is counted
            REQUIRE_MESSAGE(std::ranges::is_sorted(bar), what);
            UPDRAFT_COMPARE(bar.back(), 100);
        }

        REQUIRE(bars["Installing fix 1.0.0"].size() > 6); // while it goes on, not only at the end
    }

    void theBarInAFile()
    {
        Computer computer;
        const std::string path = computer.u.state() + "/progress.ini";

        REQUIRE(computer.m.makeFolder(computer.u.state()));

        const auto said = [&]
        {
            const auto bars = legacy::Bars::read(Fs::readFile(path, 1000).value_or(""));

            return bars ? bars->said() : "-";
        };

        {
            legacy::ProgressFile file(computer.m, path);

            file.progress(5);
            UPDRAFT_COMPARE(said(), std::string("-")); // of what?
            file.step({ 2, 3, 50, 100 });
            file.working("Installing fix 1.0.0");
            UPDRAFT_COMPARE(said(), std::string("Installing fix 1.0.0 (2 of 3)..."));
            file.progress(7); // at once: the window can stop guessing
            file.progress(9);
            file.working("");
            UPDRAFT_COMPARE(said(), std::string("Installing fix 1.0.0 (2 of 3)... 7%")); // not again in the same second
            computer.m.uptime += 1;
            file.progress(10);
            UPDRAFT_COMPARE(said(), std::string("Installing fix 1.0.0 (2 of 3)... 10%"));
        }

        UPDRAFT_COMPARE(said(), std::string("-"));
    }

    void aWindowReadsTheBar()
    {
        legacy::Contents contents;

        REQUIRE(!contents.readProgress("8 1 1 0 100 x\n")); // nothing is going on
        contents.busy("Installing");
        UPDRAFT_COMPARE(contents.status(), std::string("Installing..."));
        REQUIRE(contents.readProgress("8 1 1 0 100 Installing fix 1.0.0\n"));
        REQUIRE(!contents.readProgress("8 1 1 0 100 Installing fix 1.0.0\n"));
        UPDRAFT_COMPARE(contents.status(), std::string("Installing fix 1.0.0... 8%"));
        REQUIRE(!contents.bars().several());

        for (const char* bad :
        {
            "", "\n", "9", "9 1 1 0 100 Inst", "x 1 1 0 100 a\n", "9 1 1 0 100 \n", "9 1 1 0 100 a\nb\n",
            "900 1 1 0 100 a\n", "9 3 2 0 100 a\n", "9 0 2 0 100 a\n", "9 1 1 60 50 a\n", "9 1 1 0 999 a\n",
            "9 1 99999999999 0 100 a\n", "9 1 1 0 100\n"
        })
        {
            REQUIRE_MESSAGE(!contents.readProgress(bad), bad);
        }

        REQUIRE(contents.readProgress("50 2 4 50 100 Installing fix 1.0.0\n"));
        REQUIRE(contents.bars().several());
        UPDRAFT_COMPARE(contents.bars().all(), (100 + 75) / 4);
        contents.busy("");
        REQUIRE(!contents.isBusy());
    }

    void aSecondBarForAll()
    {
        Computer computer;

        computer.settings.set("products", Json(Json::Array{ Json().set("name", "fix"), Json().set("name", "two") }));
        computer.offer("1.0.0", kSelf, { { "a", "first" } });
        REQUIRE(computer.run({ "check" }));
        REQUIRE_MESSAGE(computer.run({ "install-all" }), computer.why);
        REQUIRE_MESSAGE(!computer.m.steps.empty(), "no step was told");

        for (const legacy::Step& step : computer.m.steps)
        {
            UPDRAFT_COMPARE(step.of, 1); // one package: one bar
        }

        const auto told = [&computer](int from, int to)
        {
            const auto same = [from, to](const legacy::Step& s)
            {
                return s.from == from && s.to == to;
            };

            return std::ranges::any_of(computer.m.steps, same);
        };

        REQUIRE((told(0, 45) && told(45, 55) && told(55, 100))); // fetched, checked, installed

        legacy::Bars bars; // two: the whole way, never back
        std::vector<int> way;

        for (int number : { 1, 2 })
        {
            for (const legacy::Step part :
            {
                legacy::Step
                {
                    number,
                    2,
                    0,
                    45
                },
                legacy::Step
                {
                    number,
                    2,
                    45,
                    55
                },
                legacy::Step
                {
                    number,
                    2,
                    55,
                    100
                }
            })
            {
                bars.step(part);
                bars.working(std::to_string(number) + std::to_string(part.from));

                for (int p : { -1, 0, 50, 100 })
                {
                    bars.progress(p);
                    way.push_back(bars.all());
                }
            }
        }

        REQUIRE(std::ranges::is_sorted(way));
        UPDRAFT_COMPARE(way.front(), 0);
        UPDRAFT_COMPARE(way.back(), 100);
    }

    // the client itself: it runs as kMine

    static inline const std::string kMine = base::BuildVersion::text();
    static inline const std::string kNext = "1000.0.0";

    struct Itself : Computer
    {
        Itself()
        {
            m.client = file();
            UpdateFolder::put(file(), "old");
            settings.set("products", Json(Json::Array{ Json().set("name", "fix").set("self", true) }));
        }

        std::string file(const std::string& folder = {}) const { return u.state() + folder + "/client"; }

        std::string has(const std::string& folder = {}) const { return Fs::readFile(file(folder), 100).value_or("-"); }

        void publish(const std::string& version) { offer(version, kSelf, { { "client", "new" } }); }
    };

    static constexpr const char* kSelf =
        "Section \"S\" S /required\n  SetOutPath \"$INSTDIR\"\n  File /r \"*\"\nSectionEnd\n";

    void replacesItself()
    {
        Itself itself;

        itself.publish(kNext);
        REQUIRE(itself.run({ "check" }));
        UPDRAFT_COMPARE(itself.fix().installed, kMine); // what runs is what is installed
        REQUIRE_MESSAGE(itself.run({ "install", "fix" }), itself.why);
        UPDRAFT_COMPARE(itself.has(), std::string("new"));
        REQUIRE((itself.m.installedRuns.back().args == std::vector<std::string>{ "is-version", kNext }));
        UPDRAFT_COMPARE(itself.m.installedRuns.back().file, itself.file());
        UPDRAFT_COMPARE(itself.fix().installed, kNext);
        REQUIRE_MESSAGE(contains(itself.fix().text, "open it again"), itself.fix().text);
        REQUIRE(itself.run({ "status" })); // still kMine: it did not work out, and is not hidden
        UPDRAFT_COMPARE(itself.fix().installed, kMine);
    }

    // A client that no settings name: kept up to date as soon as its package is granted, and never by a click of its
    // own.
    struct Unnamed : Itself
    {
        Unnamed()
        {
            u.product = "updraft";
            settings.set("products", Json(Json::Array{}));
        }

        void grant() { u.offer("updraft", test::TestCatalogue::release()); }
    };

    void keepsItselfUpToDateUnasked()
    {
        Unnamed client;

        client.publish(kNext);
        REQUIRE_MESSAGE(client.run({ "check" }), client.why);
        REQUIRE(client.view.software.empty()); // not granted
        client.grant();
        REQUIRE_MESSAGE(client.run({ "check" }), client.why);
        UPDRAFT_COMPARE(client.has(), std::string("new"));
        UPDRAFT_COMPARE(client.fix().installed, kNext);
    }

    void theOwnerSwitchesItOff()
    {
        Unnamed client;

        client.grant();
        client.publish(kNext);
        client.settings.set("self_update", Json().set("enabled", false));
        REQUIRE_MESSAGE(client.run({ "check" }), client.why);
        REQUIRE(client.view.software.empty());
        UPDRAFT_COMPARE(client.has(), std::string("old"));
        client.settings.set("self_update", Json().set("enabled", true)).set("install_mode", "ask");
        REQUIRE_MESSAGE(client.run({ "check" }), client.why);
        UPDRAFT_COMPARE(client.has(), std::string("old")); // it waits for a click
        UPDRAFT_COMPARE(client.fix().installed, kMine);
        REQUIRE_MESSAGE(client.run({ "install", "updraft" }), client.why);
        UPDRAFT_COMPARE(client.has(), std::string("new"));
    }

    // What the settings say of this client counts, under whatever name.
    void theSettingsNameItOtherwise()
    {
        Unnamed client;

        client.grant();
        client.publish(kNext);
        client.settings.set("products", Json(Json::Array{ Json().set("name", "other").set("self", true) }));
        client.run({ "check" });
        UPDRAFT_COMPARE(client.view.software.size(), std::size_t(1));
        UPDRAFT_COMPARE(client.has(), std::string("old"));
    }

    // A release without a file for this system is no problem of this computer.
    void aReleaseThatHasNothingForIt()
    {
        Unnamed client;

        client.grant();

        const auto other = [](Json& artifact, Json&)
        {
            artifact.set("platform", "linux-x64");
        };

        std::int64_t serial = 0;
        for (const std::string version :
             { std::string(kNext), std::string("0.1.0") }) // a newer one, and one from before
        {
            client.u.release(version, "FIX.BAT", other);
            client.u.policy(++serial, UpdateFolder::channel(version));
            REQUIRE_MESSAGE(client.run({ "check" }), client.why);
            UPDRAFT_COMPARE(client.fix().installed, kMine);
            REQUIRE_MESSAGE(client.fix().state.tone < legacy::View::Tone::Warning, client.fix().text);
        }
    }

    void aNewClientThatDoesNotRunIsPutBack()
    {
        Itself itself;

        itself.publish(kNext);
        itself.m.installedResult = { End::NotStarted, -1, "bad program" };
        REQUIRE(!itself.run({ "install", "fix" }));
        REQUIRE_MESSAGE(contains(itself.why, "does not run on this computer"), itself.why);
        UPDRAFT_COMPARE(itself.has(), std::string("old"));
        UPDRAFT_COMPARE(itself.fix().installed, kMine);
    }

    // Windows 95: the new one is set up beside the old one, and takes over when that has ended.
    void handsOverWhereItCannotBeReplaced()
    {
        Itself itself;
        itself.m.way = legacy::Host::OwnWay::Beside;

        itself.publish(kNext);
        REQUIRE_MESSAGE(itself.run({ "install", "fix" }), itself.why);
        UPDRAFT_COMPARE(itself.has() + itself.has("/next"), std::string("oldnew"));

        const auto& runs = itself.m.installedRuns;

        REQUIRE((runs.size() == 2 && runs[0].file == itself.file("/next") && runs[1].file == itself.file("/next") &&
                 runs[1].attended));
        REQUIRE((runs[1].args == std::vector<std::string>{ "take-over", "fix" }));
        itself.publish(kMine); // the one that takes over is this one

        int asked = 0; // and it tells the fleet at once

        itself.m.onConnect = [&asked](const std::string&, int, std::string* why)
        {
            ++asked;

            *why = "no network";

            return nullptr;
        };

        itself.settings
            .set("enroll_code", EnrollCode::from(base::Crypto::randomBytes(EnrollCode::kHalf),
                                                 base::Crypto::generateKeyPair().secretKey)
                                    ->text())
            .set("report", Json().set("url", "http://192.0.2.1:8446"));
        REQUIRE_MESSAGE(itself.run({ "take-over", "fix" }), itself.why);
        REQUIRE(asked > 0);
        UPDRAFT_COMPARE(itself.has(), std::string("new"));
        UPDRAFT_COMPARE(itself.fix().installed, kMine);
        REQUIRE(itself.run({ "status" }));
        REQUIRE(!contains(itself.fix().state.text, "Failed"));
    }

    void aTakeOverThatNeverCame()
    {
        Itself itself;
        itself.m.way = legacy::Host::OwnWay::Beside;

        itself.publish(kNext);
        REQUIRE(itself.run({ "install", "fix" }));
        REQUIRE(itself.run({ "check" }));
        UPDRAFT_COMPARE(itself.has(), std::string("old"));
        UPDRAFT_COMPARE(itself.fix().installed, kMine);
        UPDRAFT_COMPARE(itself.fix().state.text, std::string("Failed"));
        itself.settings.set("install_mode", "auto");

        const auto before = itself.m.installedRuns.size();

        REQUIRE(itself.run({ "check" }));
        UPDRAFT_COMPARE(itself.m.installedRuns.size(), before); // not at every check
    }

    void whatItCannotDoIsRefusedFirst()
    {
        const auto refused =
            [](const std::string& body, const std::map<std::string, std::string>& payload = { { "a.txt", "a" } })
        {
            Computer computer;

            computer.offer("1.0.0", body, payload);
            REQUIRE(!computer.run({ "install", "fix" }));
            REQUIRE(computer.all().empty());
            return computer.why;
        };

        const std::string files = "Section \"F\" F /required\n  SetOutPath \"$INSTDIR\"\n  File /r \"*\"\n";

        REQUIRE(contains(refused(files + "  ServiceInstall a \"b\"\nSectionEnd\n"), "uses ServiceInstall"));
        REQUIRE(contains(refused("Requires os \"windows>=5.0\"\n" + files + "SectionEnd\n"),
                         "It needs windows>=5.0; this is 4.10.2222"));
        REQUIRE(contains(refused("Requires diskspace 2000MB\n" + files + "SectionEnd\n"), "free"));

        Computer computer;
        computer.compression = pkg::BuildOptions::Compression::Zstd;

        computer.offer("1.0.0", files + "SectionEnd\n", { { "a.txt", "a" } });
        REQUIRE(!computer.run({ "install", "fix" }));
        REQUIRE(contains(computer.why, "gzip"));
        computer.m.ground = nullptr;
        REQUIRE(!computer.run({ "install", "fix" }));
        REQUIRE(contains(computer.why, "cannot be installed on this system"));
    }

    void controlFlowAndText()
    {
        Computer computer;

        computer.offer("1.0.0", R"(
Var COUNT
Function Bump
  IntOp $COUNT $COUNT + 1
FunctionEnd
Section "S" S /required
  SetOutPath "$INSTDIR"
  StrCpy $COUNT 0
  ${While} $COUNT < 5
    Call Bump
  ${EndWhile}
  ${If} ${FileExists} "$INSTDIR/none"
    Abort "wrong"
  ${ElseIf} $COUNT == 5
    FileWrite "$INSTDIR/a.txt" "count $COUNT"
  ${EndIf}
  FileWrite /append "$INSTDIR/a.txt" " of $NAME"
  FileReplace "$INSTDIR/a.txt" "count" "Count"
  JsonSet "$INSTDIR/a.jsn" "x.y[0]" "json:3"
  JsonGet $0 "$INSTDIR/a.jsn" "x.y[0]"
  WriteINIStr "$INSTDIR/a.ini" s k "$0"
  CopyFiles "$INSTDIR/a.txt" "$INSTDIR/b.txt"
  Rename "$INSTDIR/b.txt" "$INSTDIR/sub/c.txt"
  Delete "$INSTDIR/a.txt"
  RebootRequired
SectionEnd
)");
        REQUIRE_MESSAGE(computer.run({ "install", "fix" }), computer.why);
        UPDRAFT_COMPARE(computer.text("sub/c.txt"), std::string("Count 5 of Fix"));
        REQUIRE(contains(computer.text("a.ini"), "k=3"));
        UPDRAFT_COMPARE(computer.text("a.txt"), std::string("-"));
        UPDRAFT_COMPARE(computer.fix().state.text, std::string("Restart"));
    }
};

UPDRAFT_CASE(TstLegacyPackages, installsAndUpgrades)
UPDRAFT_CASE(TstLegacyPackages, followsNoPlantedLink)
UPDRAFT_CASE(TstLegacyPackages, goesOnWithoutShortcuts)
UPDRAFT_CASE(TstLegacyPackages, goesBack)
UPDRAFT_CASE(TstLegacyPackages, goesBackWithoutAGrant)
UPDRAFT_CASE(TstLegacyPackages, aFailureChangesNothing)
UPDRAFT_CASE(TstLegacyPackages, aFailedHealthCheckPutsEverythingBack)
UPDRAFT_CASE(TstLegacyPackages, cutOffAnywhere)
UPDRAFT_CASE(TstLegacyPackages, whatCannotBeClearedUpIsNotUndone)
UPDRAFT_CASE(TstLegacyPackages, whatItCannotDoIsRefusedFirst)
UPDRAFT_CASE(TstLegacyPackages, controlFlowAndText)
UPDRAFT_CASE(TstLegacyPackages, replacesItself)
UPDRAFT_CASE(TstLegacyPackages, keepsItselfUpToDateUnasked)
UPDRAFT_CASE(TstLegacyPackages, theOwnerSwitchesItOff)
UPDRAFT_CASE(TstLegacyPackages, theSettingsNameItOtherwise)
UPDRAFT_CASE(TstLegacyPackages, aReleaseThatHasNothingForIt)
UPDRAFT_CASE(TstLegacyPackages, aNewClientThatDoesNotRunIsPutBack)
UPDRAFT_CASE(TstLegacyPackages, handsOverWhereItCannotBeReplaced)
UPDRAFT_CASE(TstLegacyPackages, aTakeOverThatNeverCame)
UPDRAFT_CASE(TstLegacyPackages, theBarSaysHowFarItIs)
UPDRAFT_CASE(TstLegacyPackages, theBarInAFile)
UPDRAFT_CASE(TstLegacyPackages, aWindowReadsTheBar)
UPDRAFT_CASE(TstLegacyPackages, aSecondBarForAll)
UPDRAFT_CASE(TstLegacyPackages, damagedPackages)
UPDRAFT_CASE(TstLegacyPackages, removesAllOfIt)
UPDRAFT_CASE(TstLegacyPackages, aPersonsFilesStay)
UPDRAFT_CASE(TstLegacyPackages, whatAnotherPackageManagerOwnsStays)
UPDRAFT_CASE(TstLegacyPackages, aRemovalThatFailsChangesNothing)
UPDRAFT_CASE(TstLegacyPackages, aRemovalCutOffAnywhere)
