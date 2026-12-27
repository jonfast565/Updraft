// Updraft packages on an old computer: all of an install or none of it, whatever stops it.
#include "updraft/base/BuildVersion.h"
#include "updraft/legacy/Trail.h"
#include "updraft/legacy/Contents.h"
#include "updraft/legacy/Progress.h"
#include "updraft/legacy/Cli.h"
#include "updraft/legacy/Computer.h"
#include "updraft/legacy/Setup.h"
#include "updraft/package/Package.h"
#include "updraft/uds/Compiler.h"

#include "LegacyFixture.h"
#include "../fuzz/FuzzSupport.h"

#include <filesystem>
#include <map>

using namespace updraft;
using base::Fs;
using base::Json;
using legacy::RegValue;
using test::FakeMachine;
using test::UpdateFolder;
using End = legacy::RunResult::End;

namespace
{

struct PowerCut
{};

class FakeRegistry : public legacy::Registry
{
public:
    using Values = std::map<std::string, RegValue>;
    std::map<std::string, Values> all;
    std::function<void()> changing;

    std::optional<RegValue> read(const std::string& k, const std::string& n) const override
    {
        const auto i = all.find(k);
        return i == all.end() || !i->second.count(n) ? std::nullopt : std::optional<RegValue>(i->second.at(n));
    }

    bool write(const std::string& k, const std::string& n, const RegValue& v) override
    {
        create(k);
        changing();
        all[k][n] = v;
        return true;
    }

    bool remove(const std::string& k, const std::string& n) override
    {
        changing();
        return all[k].erase(n) == 1;
    }

    bool exists(const std::string& k) const override { return k.find('\\') == std::string::npos || all.count(k); }

    bool create(const std::string& k) override
    {
        for (std::size_t at = k.find('\\'); at != std::string::npos; at = k.find('\\', at + 1))
        {
            all[k.substr(0, k.find('\\', at + 1))];
        }

        return true;
    }

    bool removeKey(const std::string& k) override
    {
        changing();
        return names(k).empty() && keys(k).empty() && all.erase(k) == 1;
    }

    std::vector<std::string> names(const std::string& k) const override
    {
        std::vector<std::string> out;

        if (const auto i = all.find(k); i != all.end())
        {
            for (const auto& [n, v] : i->second)
            {
                out.push_back(n);
            }
        }

        return out;
    }

    std::vector<std::string> keys(const std::string& k) const override
    {
        std::vector<std::string> out;

        for (const auto& [name, v] : all)
        {
            if (name.rfind(k + "\\", 0) == 0 && name.find('\\', k.size() + 1) == std::string::npos)
            {
                out.push_back(name.substr(k.size() + 1));
            }
        }

        return out;
    }
};

class FakeComputer : public legacy::Computer
{
public:
    explicit FakeComputer(std::string root)
        : root(std::move(root))
    {
        values.changing = [this]
        {
            change();
        };
    }

    std::string root, version = "4.10.2222";
    FakeRegistry values;
    int changesLeft = -1; // the power goes off when it reaches 0

    void change()
    {
        if (changesLeft == 0)
        {
            throw PowerCut{};
        }

        if (changesLeft > 0)
        {
            --changesLeft;
        }
    }

    Kind kind(const std::string& p) const override
    {
        std::error_code ec;
        const auto s = std::filesystem::symlink_status(p, ec);
        return std::filesystem::is_symlink(s)     ? Kind::Link
               : std::filesystem::is_directory(s) ? Kind::Folder
               : std::filesystem::exists(s)       ? Kind::File
                                                  : Kind::None;
    }

    bool removeFolder(const std::string& p) override
    {
        change();
        std::error_code ec;
        return std::filesystem::is_empty(p, ec) && std::filesystem::remove(p, ec);
    }

    std::optional<std::vector<std::string>> list(const std::string& p) const override
    {
        std::vector<std::string> out;

        for (const auto& e : std::filesystem::directory_iterator(p))
        {
            out.push_back(e.path().filename().string());
        }

        return out;
    }

    std::map<std::string, std::string> places(bool) const override
    {
        return
        {
            { "PROGRAMFILES", root + "/programs" },
            { "APPDIR", root + "/programs" },
            { "SMPROGRAMS", root + "/menu" },
            { "TEMP", root + "/temp" }
        };
    }

    std::string systemVersion() const override { return version; }

    bool administrator() const override { return true; }

    std::int64_t freeBytes(const std::string&) const override { return free; }

    std::int64_t free = 1'000'000'000;

    legacy::Registry* registry() override { return &values; }

    bool hasShortcuts = true;

    bool shortcuts() const override { return hasShortcuts; }

    std::string shortcutEnding(const std::string&) const override { return ".lnk"; }

    std::string makeShortcut(const legacy::Shortcut& s) override
    {
        change();
        return Fs::writeFileAtomic(s.path, s.target + "|" + s.arguments) ? "" : "no";
    }

    std::string planted; // everything below it is reached over somebody else's link

    bool misled(const std::string& p, bool) const override
    {
        return !planted.empty() && p.rfind(planted + "/", 0) == 0;
    }

    std::string lacks(std::string_view command) const override
    {
        return command == "Symlink" ? "there are no links here" : "";
    }
};

class Machine : public FakeMachine
{
public:
    explicit Machine(FakeComputer& c)
    {
        ground = &c;
        m_c = &c;
    }

    std::unique_ptr<legacy::Stream> open(const std::string& p, bool write) override
    {
        if (write)
        {
            m_c->change();
        }

        return FakeMachine::open(p, write);
    }

    bool remove(const std::string& p) override
    {
        if (Fs::existsAny(p))
        {
            m_c->change();
        }

        return FakeMachine::remove(p);
    }

    bool rename(const std::string& a, const std::string& b) override
    {
        m_c->change();
        return (moves || b.find("/undo/u") != std::string::npos || a.ends_with(".t") ||
                b.find("/state.") != std::string::npos) &&
               FakeMachine::rename(a, b);
    }

    bool moves = true; // false: a drive of its own, where nothing can be renamed across
private:
    FakeComputer* m_c;
};

} // namespace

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

            uds::CompileOptions o;
            o.target = *uds::Target::parse("windows9x-x86");
            o.payloadDir = files.path();
            const auto r =
                uds::compileSource("install.uds",
                                   "Product \"fix\"\nName \"Fix\"\nVersion \"" + version +
                                       "\"\nInstallDir \"$APPDIR/Fix\"\nRequestExecutionLevel admin\n" + body,
                                   o);
            REQUIRE_MESSAGE(r.ok(), (r.diagnostics.empty() ? std::string("?") : r.diagnostics.front().toString()));
            pkg::BuildOptions b;
            b.compression = compression;
            const std::string file = files.path() + "-" + version + ".upkg";
            REQUIRE(pkg::Package::build(file, { 1, "fix", version, "windows9x-x86" }, r.program->dump(), {},
                                        files.path(), b)
                        .ok());
            const std::string bytes = *Fs::readFile(file, 1 << 24);
            std::filesystem::remove(file);
            u.release(version, "FIX.UPKG",
                      [&](Json& a, Json&)
                      {
                          a.erase("installer");
                          a.set("size", std::int64_t(bytes.size())).set("sha256", base::Crypto::sha256Hex(bytes));
                      });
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
        Machine m
        {
            c
        };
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
        Computer c;
        first(c);
        REQUIRE_MESSAGE(c.run({ "install", "fix" }), c.why);
        UPDRAFT_COMPARE(c.fix().installed, std::string("1.0.0"));
        UPDRAFT_COMPARE(c.text("fix.exe"), std::string("one"));
        UPDRAFT_COMPARE(c.c.values.read("HKLM\\Software\\Fix", "Number")->shown(), std::string("7"));
        REQUIRE(Fs::existsAny(c.root() + "/menu/Fix.lnk"));
        REQUIRE(c.c.values.exists("HKLM\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\fix"));
        clutter(c);
        second(c);
        REQUIRE_MESSAGE(c.run({ "install", "fix" }), c.why);
        UPDRAFT_COMPARE(c.text("fix.exe"), std::string("two"));
        UPDRAFT_COMPARE(c.text("fix.ini"),
                        std::string("[a]\r\nname=me\r\nfrom=1.0.0 upgrade\r\n")); // a person's file stays
        UPDRAFT_COMPARE(c.text("old.dll"), std::string("-"));                     // the version before had it
        REQUIRE((!Fs::existsAny(c.root() + "/programs/Rubbish") && !c.c.values.exists("HKLM\\Software\\Old")));
        const auto& run = c.m.installedRuns.back();
        UPDRAFT_COMPARE(run.file, c.root() + "/programs/Fix/fix.exe");
        REQUIRE((run.args == std::vector<std::string>{ "/q", c.root() + "/programs/Fix/a b" }));
        UPDRAFT_COMPARE(run.startIn, c.root() + "/programs/Fix");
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

        Computer c;
        first(c);
        c.c.planted = c.root() + "/programs/Fix";
        REQUIRE(!c.run({ "install", "fix" }));
        UPDRAFT_COMPARE(c.text("fix.exe"), std::string("-"));
        REQUIRE(!c.c.values.exists("HKLM\\Software\\Fix"));
    }

    void goesOnWithoutShortcuts() // System 6 and Windows 3.1 have none
    {
        Computer c;
        c.c.hasShortcuts = false;
        first(c);
        REQUIRE_MESSAGE(c.run({ "install", "fix" }), c.why);
        UPDRAFT_COMPARE(c.fix().installed, std::string("1.0.0"));
        REQUIRE(!Fs::existsAny(c.root() + "/menu"));
    }

    void goesBack()
    {
        Computer c;
        first(c);
        REQUIRE(c.run({ "install", "fix" }));
        second(c);
        REQUIRE(c.run({ "install", "fix" }));
        REQUIRE_MESSAGE(c.run({ "rollback", "fix" }), c.why);
        UPDRAFT_COMPARE(c.fix().installed, std::string("1.0.0"));
        UPDRAFT_COMPARE(c.text("fix.exe") + c.text("old.dll") + c.text("new/x.dll"), std::string("oneold-"));
        REQUIRE(c.fix().skipped);
    }

    // As on the agent: what was withdrawn gets no updates, but a person may still undo the last one. The policy may not go back with it.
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

        Computer c;
        updated(c);
        REQUIRE(c.run({ "check" }));
        REQUIRE(!c.run({ "reinstall", "fix" }));
        REQUIRE_MESSAGE(contains(c.why, "Not allowed for this computer"), c.why);
        REQUIRE_MESSAGE(c.run({ "rollback", "fix" }), c.why);
        UPDRAFT_COMPARE(c.fix().installed, std::string("1.0.0"));
        UPDRAFT_COMPARE(c.text("fix.exe"), std::string("one"));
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
            Computer c;
            c.m.moves = moves;
            first(c);
            REQUIRE_MESSAGE(c.run({ "install", "fix" }), c.why);
            clutter(c);
            const auto before = c.all();
            c.offer("2.0.0", std::string(kSecond) + "Section \"More\"\n  Abort \"no more\"\nSectionEnd\n",
                    { { "fix.exe", "two" }, { "new/x.dll", "x" } });
            REQUIRE(!c.run({ "install", "fix" }));
            REQUIRE(contains(c.why, "no more (install.uds:"));
            REQUIRE((c.all() == before));
            UPDRAFT_COMPARE(c.fix().installed, std::string("1.0.0"));
        }
    }

    void aFailedHealthCheckPutsEverythingBack()
    {
        Computer c;
        first(c);
        REQUIRE(c.run({ "install", "fix" }));
        clutter(c);
        const auto before = c.all();
        c.settings.set(
            "products",
            Json(Json::Array{ Json().set("name", "fix").set("health_check", Json(Json::Array{ "/opt/ok" })) }));

        c.m.installedResult =
        {
            End::Exited,
            3,
            {}
        };

        second(c);
        REQUIRE(!c.run({ "install", "fix" }));
        REQUIRE_MESSAGE(contains(c.why, "Health check failed (code 3), back to 1.0.0"), c.why);
        REQUIRE((c.all() == before));
        UPDRAFT_COMPARE(c.fix().installed, std::string("1.0.0"));
    }

    // The power goes off at every single change, and again while it is put back.
    void cutOffAnywhere()
    {
        int finished = 0;

        for (int at = 0; finished == 0 && at < 1000; ++at)
        {
            Computer c;
            first(c);
            REQUIRE(c.run({ "install", "fix" }));
            clutter(c);
            const auto before = c.all();
            second(c);
            c.c.changesLeft = at;

            try
            {
                c.run({ "install", "fix" });
                ++finished;
            }
            catch (const PowerCut&)
            {}

            for (int again = 1; finished == 0 && again < 4; again += 2)
            {
                c.c.changesLeft = again;

                try
                {
                    c.run({ "status" });
                }
                catch (const PowerCut&)
                {}
            }

            c.c.changesLeft = -1;
            REQUIRE_MESSAGE(c.run({ "status" }), c.why);
            const auto now = c.all();
            const bool whole = c.text("fix.exe") == "two" && c.text("old.dll") == "-" &&
                               c.text("fix.ini").find("from=") != std::string::npos;
            REQUIRE_MESSAGE((now == before || whole), ("cut off at " + std::to_string(at)));

            if (now == before)
            {
                UPDRAFT_COMPARE(c.fix().installed, std::string("1.0.0"));
            }

            if (c.fix().installed != "2.0.0")
            {
                REQUIRE_MESSAGE(c.run({ "install", "fix" }), (std::to_string(at) + ": " + c.why)); // and it can go on
            }

            UPDRAFT_COMPARE(c.text("fix.exe"), std::string("two"));
        }

        REQUIRE(finished == 1);
    }

    // ---------- removing ----------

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

    void removesAllOfIt()
    {
        Computer c;
        choose(c, kRemoval);
        const auto before = c.all();
        REQUIRE_MESSAGE(c.run({ "get", "fix" }), c.why);
        UpdateFolder::put(c.root() + "/programs/Fix/left.txt", "made while it ran");
        c.c.values.write("HKLM\\Software\\Mine", "v", { 1, "x" });
        REQUIRE_MESSAGE(c.run({ "remove", "fix" }), c.why);
        UPDRAFT_COMPARE(c.text("fix.exe"), std::string("-"));

        for (const auto& [what, is] : c.all())
        {
            if (!before.count(what))
            {
                REQUIRE_MESSAGE((is == "/" || is == "key"), what); // folders others may use
            }
        }

        for (const auto& [what, is] : before)
        {
            REQUIRE_MESSAGE(c.all().count(what), what);
        }

        REQUIRE((!Fs::existsAny(c.root() + "/programs/Fix") && !Fs::existsAny(c.root() + "/menu/Fix.lnk")));
        REQUIRE(c.view.software.empty());
        REQUIRE_MESSAGE(c.run({ "get", "fix" }), c.why); // and again from the start
        UPDRAFT_COMPARE(c.text("fix.exe"), std::string("one"));
    }

    void aPersonsFilesStay()
    {
        Computer c;
        choose(c);
        REQUIRE_MESSAGE(c.run({ "get", "fix" }), c.why);
        UpdateFolder::put(c.root() + "/programs/Fix/letter.txt", "Dear");
        REQUIRE_MESSAGE(c.run({ "remove", "fix" }), c.why);
        UPDRAFT_COMPARE(c.text("letter.txt") + c.text("fix.exe"), std::string("Dear-"));
    }

    void aRemovalThatFailsChangesNothing()
    {
        Computer c;
        choose(c, "Function un.onUninstall\n  Delete \"$INSTDIR/old.dll\"\n  Abort \"still open\"\nFunctionEnd\n");
        REQUIRE_MESSAGE(c.run({ "get", "fix" }), c.why);
        const auto before = c.all();
        REQUIRE((!c.run({ "remove", "fix" }) && contains(c.why, "still open")));
        REQUIRE((c.all() == before));
        UPDRAFT_COMPARE(c.fix().installed, std::string("1.0.0"));
    }

    // The power goes off at every change: all of it is there, or none, and what is said about it is true.
    void aRemovalCutOffAnywhere()
    {
        int finished = 0;

        for (int at = 0; finished == 0 && at < 1000; ++at)
        {
            Computer c;
            choose(c, kRemoval);
            REQUIRE(c.run({ "get", "fix" }));
            const auto before = c.all();
            c.c.changesLeft = at;

            try
            {
                c.run({ "remove", "fix" });
                ++finished;
            }
            catch (const PowerCut&)
            {}

            c.c.changesLeft = finished ? -1 : 1;

            try
            {
                c.run({ "status" });
            }
            catch (const PowerCut&)
            {}

            c.c.changesLeft = -1;
            REQUIRE_MESSAGE(c.run({ "status" }), c.why);
            const bool there = c.all() == before, gone = c.text("fix.exe") == "-" &&
                                                         !Fs::existsAny(c.root() + "/menu/Fix.lnk") &&
                                                         !c.c.values.exists("HKLM\\Software\\Fix");
            REQUIRE_MESSAGE(there != gone, ("cut off at " + std::to_string(at)));
            REQUIRE_MESSAGE(c.view.software.empty() == gone, ("said wrongly, cut off at " + std::to_string(at)));

            if (there)
            {
                REQUIRE_MESSAGE(c.run({ "remove", "fix" }), (std::to_string(at) + ": " + c.why));
            }

            REQUIRE_MESSAGE(c.run({ "get", "fix" }), (std::to_string(at) + ": " + c.why));
        }

        REQUIRE(finished == 1);
    }

    // Whatever is damaged: the package is refused and nothing of it is left, or it is installed as it was made.
    void damagedPackages()
    {
        Computer c;
        c.offer("1.0.0", kSelf, { { "a.txt", std::string(3000, 'a') }, { "b.txt", "small" } });
        const std::string good = *Fs::readFile(c.u.releaseFolder("1.0.0") + "/FIX.UPKG", 1 << 24),
                          file = c.u.state() + "/x.upkg", at = c.c.root + "/programs/Fix";
        REQUIRE(c.m.makeFolder(c.u.state()));
        test::Random rng(0x4e);
        int refused = 0;

        for (int i = 0; i < kBinaryIters; ++i)
        {
            REQUIRE(Fs::writeFileAtomic(file, mutate(rng, good)));

            legacy::Setup setup(c.m, c.u.state());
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

    // ---------- the progress bar ----------

    void theBarSaysHowFarItIs()
    {
        Computer c;
        std::string noise(800000, 0); // which does not get smaller in a package

        std::uint32_t n = 1;
        for (char& ch : noise)
        {
            ch = char((n = n * 1103515245 + 12345) >> 16);
        }

        c.offer("1.0.0", kSelf, { { "a", noise.substr(0, 300000) }, { "b", noise.substr(300000) }, { "c", "small" } });
        c.m.bar.clear();
        REQUIRE_MESSAGE(c.run({ "install", "fix" }), c.why);
        std::map<std::string, std::vector<int>> bars;

        for (const auto& [what, percent] : c.m.bar)
        {
            bars[what].push_back(percent);
        }

        for (const char* what : { "Copying fix 1.0.0", "Checking fix 1.0.0", "Installing fix 1.0.0" })
        {
            const std::vector<int>& bar = bars[what];
            REQUIRE_MESSAGE(bar.size() > 2, what);
            REQUIRE_MESSAGE(bar.front() == -1, what); // nobody knows, until something is counted
            REQUIRE_MESSAGE(std::is_sorted(bar.begin(), bar.end()), what);
            UPDRAFT_COMPARE(bar.back(), 100);
        }

        REQUIRE(bars["Installing fix 1.0.0"].size() > 6); // while it goes on, not only at the end
    }

    void theBarInAFile()
    {
        Computer c;
        const std::string path = c.u.state() + "/progress.ini";
        REQUIRE(c.m.makeFolder(c.u.state()));
        const auto said = [&]
        {
            const auto bars = legacy::Bars::read(Fs::readFile(path, 1000).value_or(""));
            return bars ? bars->said() : "-";
        };

        {
            legacy::ProgressFile file(c.m, path);
            file.progress(5);
            UPDRAFT_COMPARE(said(), std::string("-")); // of what?
            file.step({ 2, 3, 50, 100 });
            file.working("Installing fix 1.0.0");
            UPDRAFT_COMPARE(said(), std::string("Installing fix 1.0.0 (2 of 3)..."));
            file.progress(7); // at once: the window can stop guessing
            file.progress(9);
            file.working("");
            UPDRAFT_COMPARE(said(), std::string("Installing fix 1.0.0 (2 of 3)... 7%")); // not again in the same second
            c.m.uptime += 1;
            file.progress(10);
            UPDRAFT_COMPARE(said(), std::string("Installing fix 1.0.0 (2 of 3)... 10%"));
        }

        UPDRAFT_COMPARE(said(), std::string("-"));
    }

    void aWindowReadsTheBar()
    {
        legacy::Contents w;
        REQUIRE(!w.readProgress("8 1 1 0 100 x\n")); // nothing is going on
        w.busy("Installing");
        UPDRAFT_COMPARE(w.status(), std::string("Installing..."));
        REQUIRE(w.readProgress("8 1 1 0 100 Installing fix 1.0.0\n"));
        REQUIRE(!w.readProgress("8 1 1 0 100 Installing fix 1.0.0\n"));
        UPDRAFT_COMPARE(w.status(), std::string("Installing fix 1.0.0... 8%"));
        REQUIRE(!w.bars().several());

        for (const char* bad :
        {
            "", "\n", "9", "9 1 1 0 100 Inst", "x 1 1 0 100 a\n", "9 1 1 0 100 \n", "9 1 1 0 100 a\nb\n",
            "900 1 1 0 100 a\n", "9 3 2 0 100 a\n", "9 0 2 0 100 a\n", "9 1 1 60 50 a\n", "9 1 1 0 999 a\n",
            "9 1 99999999999 0 100 a\n", "9 1 1 0 100\n"
        })
        {
            REQUIRE_MESSAGE(!w.readProgress(bad), bad);
        }

        REQUIRE(w.readProgress("50 2 4 50 100 Installing fix 1.0.0\n"));
        REQUIRE(w.bars().several());
        UPDRAFT_COMPARE(w.bars().all(), (100 + 75) / 4);
        w.busy("");
        REQUIRE(!w.isBusy());
    }

    void aSecondBarForAll()
    {
        Computer c;
        c.settings.set("products", Json(Json::Array{ Json().set("name", "fix"), Json().set("name", "two") }));
        c.offer("1.0.0", kSelf, { { "a", "first" } });
        REQUIRE(c.run({ "check" }));
        REQUIRE_MESSAGE(c.run({ "install-all" }), c.why);
        REQUIRE_MESSAGE(!c.m.steps.empty(), "no step was told");

        for (const legacy::Step& step : c.m.steps)
        {
            UPDRAFT_COMPARE(step.of, 1); // one package: one bar
        }

        legacy::Bars b; // two: the whole way, never back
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
                b.step(part);
                b.working(std::to_string(number) + std::to_string(part.from));

                for (int p : { -1, 0, 50, 100 })
                {
                    b.progress(p);
                    way.push_back(b.all());
                }
            }
        }

        REQUIRE(std::is_sorted(way.begin(), way.end()));
        UPDRAFT_COMPARE(way.front(), 0);
        UPDRAFT_COMPARE(way.back(), 100);
    }

    // ---------- the client itself: it runs as kMine ----------

    static inline const std::string kMine = base::BuildVersion::text(), kNext = "1000.0.0";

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
        Itself c;
        c.publish(kNext);
        REQUIRE(c.run({ "check" }));
        UPDRAFT_COMPARE(c.fix().installed, kMine); // what runs is what is installed
        REQUIRE_MESSAGE(c.run({ "install", "fix" }), c.why);
        UPDRAFT_COMPARE(c.has(), std::string("new"));
        REQUIRE((c.m.installedRuns.back().args == std::vector<std::string>{ "is-version", kNext }));
        UPDRAFT_COMPARE(c.m.installedRuns.back().file, c.file());
        UPDRAFT_COMPARE(c.fix().installed, kNext);
        REQUIRE_MESSAGE(contains(c.fix().text, "open it again"), c.fix().text);
        REQUIRE(c.run({ "status" })); // still kMine: it did not work out, and is not hidden
        UPDRAFT_COMPARE(c.fix().installed, kMine);
    }

    void aNewClientThatDoesNotRunIsPutBack()
    {
        Itself c;
        c.publish(kNext);
        c.m.installedResult = { End::NotStarted, -1, "bad program" };
        REQUIRE(!c.run({ "install", "fix" }));
        REQUIRE_MESSAGE(contains(c.why, "does not run on this computer"), c.why);
        UPDRAFT_COMPARE(c.has(), std::string("old"));
        UPDRAFT_COMPARE(c.fix().installed, kMine);
    }

    // Windows 95: the new one is set up beside the old one, and takes over when that has ended.
    void handsOverWhereItCannotBeReplaced()
    {
        Itself c;
        c.m.replacesOpen = false;
        c.publish(kNext);
        REQUIRE_MESSAGE(c.run({ "install", "fix" }), c.why);
        UPDRAFT_COMPARE(c.has() + c.has("/next"), std::string("oldnew"));
        const auto& runs = c.m.installedRuns;
        REQUIRE((runs.size() == 2 && runs[0].file == c.file("/next") && runs[1].file == c.file("/next") &&
                 runs[1].attended));
        REQUIRE((runs[1].args == std::vector<std::string>{ "take-over", "fix" }));
        c.publish(kMine); // the one that takes over is this one
        REQUIRE_MESSAGE(c.run({ "take-over", "fix" }), c.why);
        UPDRAFT_COMPARE(c.has(), std::string("new"));
        UPDRAFT_COMPARE(c.fix().installed, kMine);
        REQUIRE(c.run({ "status" }));
        REQUIRE(!contains(c.fix().state.text, "Failed"));
    }

    void aTakeOverThatNeverCame()
    {
        Itself c;
        c.m.replacesOpen = false;
        c.publish(kNext);
        REQUIRE(c.run({ "install", "fix" }));
        REQUIRE(c.run({ "check" }));
        UPDRAFT_COMPARE(c.has(), std::string("old"));
        UPDRAFT_COMPARE(c.fix().installed, kMine);
        UPDRAFT_COMPARE(c.fix().state.text, std::string("Failed"));
        c.settings.set("install_mode", "auto");
        const auto before = c.m.installedRuns.size();
        REQUIRE(c.run({ "check" }));
        UPDRAFT_COMPARE(c.m.installedRuns.size(), before); // not at every check
    }

    void whatItCannotDoIsRefusedFirst()
    {
        const auto refused =
            [](const std::string& body, const std::map<std::string, std::string>& payload = { { "a.txt", "a" } })
        {
            Computer c;
            c.offer("1.0.0", body, payload);
            REQUIRE(!c.run({ "install", "fix" }));
            REQUIRE(c.all().empty());
            return c.why;
        };

        const std::string files = "Section \"F\" F /required\n  SetOutPath \"$INSTDIR\"\n  File /r \"*\"\n";
        REQUIRE(contains(refused(files + "  ServiceInstall a \"b\"\nSectionEnd\n"), "uses ServiceInstall"));
        REQUIRE(contains(refused("Requires os \"windows>=5.0\"\n" + files + "SectionEnd\n"),
                         "It needs windows>=5.0; this is 4.10.2222"));
        REQUIRE(contains(refused("Requires diskspace 2000MB\n" + files + "SectionEnd\n"), "free"));
        Computer c;
        c.compression = pkg::BuildOptions::Compression::Zstd;
        c.offer("1.0.0", files + "SectionEnd\n", { { "a.txt", "a" } });
        REQUIRE(!c.run({ "install", "fix" }));
        REQUIRE(contains(c.why, "gzip"));
        c.m.ground = nullptr;
        REQUIRE(!c.run({ "install", "fix" }));
        REQUIRE(contains(c.why, "cannot be installed on this system"));
    }

    void controlFlowAndText()
    {
        Computer c;
        c.offer("1.0.0", R"(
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
        REQUIRE_MESSAGE(c.run({ "install", "fix" }), c.why);
        UPDRAFT_COMPARE(c.text("sub/c.txt"), std::string("Count 5 of Fix"));
        REQUIRE(contains(c.text("a.ini"), "k=3"));
        UPDRAFT_COMPARE(c.text("a.txt"), std::string("-"));
        UPDRAFT_COMPARE(c.fix().state.text, std::string("Restart"));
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
UPDRAFT_CASE(TstLegacyPackages, whatItCannotDoIsRefusedFirst)
UPDRAFT_CASE(TstLegacyPackages, controlFlowAndText)
UPDRAFT_CASE(TstLegacyPackages, replacesItself)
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
UPDRAFT_CASE(TstLegacyPackages, aRemovalThatFailsChangesNothing)
UPDRAFT_CASE(TstLegacyPackages, aRemovalCutOffAnywhere)
