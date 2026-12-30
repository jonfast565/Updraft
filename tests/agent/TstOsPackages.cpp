// OS packages: the exact argument list each backend gets, the owner's gate, and a job that judges by what is installed
// afterwards. A fake apt-get, dpkg-query and dpkg in a temporary folder record their arguments and keep a fake state.
#include "FakeApt.h"
#include "Gate.h"
#include "JobRun.h"
#include "OsPackagesRig.h"
#include "support/Dir.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "support/TestLoop.h"
#include "support/TestUtil.h"
#include "support/Wait.h"
#include "Target.h"
#include "updraft/agent/CommandExecutor.h"
#include "updraft/agent/HyperVHost.h"
#include "updraft/agent/PackageHolds.h"
#include "updraft/agent/PackageJob.h"
#include "updraft/agent/PackageProducts.h"
#include "updraft/agent/PackageRunner.h"
#include "updraft/agent/RemovalPreview.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/ScratchDir.h"
#include "updraft/base/Text.h"

#ifdef _WIN32
#include <process.h>
#endif
#include <cstdlib>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::agent;
using fleet::PackageRef;
using fleet::Packages;
using Kind = PackageManager::Kind;
using test::FakeApt;

namespace
{

Packages install(std::vector<PackageRef> refs)
{
    return { Packages::Op::Install, std::move(refs) };
}

JobRun runJob(const FakeApt& apt, const Packages& p, int timeoutMs = 20000)
{
    JobRun run;
    PackageJob::Options options;
    options.kind = Kind::Apt;
    options.dirs = apt.dirs();
    options.timeoutMs = timeoutMs;
    options.output.maxOutput = 1 << 20;

    options.output.onChunk = [&](ScriptChunk c)
    {
        (c.stream == "err" ? run.err : run.out) += c.data;
    };

    run.result = PackageJob::run(p, options);
    return run;
}

Gate gate(std::vector<std::string> granted, bool remove = false)
{
    Gate currentGate;
    currentGate.enabled = true;
    currentGate.manager = "apt";
    currentGate.granted = std::move(granted);
    currentGate.remove = remove;

    return currentGate;
}

}

class TstOsPackages
{
public:
    // Every backend's argument list, built from the names alone: no shell, no option a name could turn into.
    void argumentLists()
    {
        const std::vector<PackageRef> refs =
        {
            {
                "open-vm-tools",
                "2:12.5.0-1"
            },
            {
                "htop",
                ""
            }
        };

        using V = std::vector<std::string>;

        UPDRAFT_COMPARE(
            PackageManager::install(Kind::Apt, refs),
            (V
            {
                "apt-get", "-y", "-q", "-o", "DPkg::Lock::Timeout=300", "-o", "Dpkg::Options::=--force-confdef", "-o",
                "Dpkg::Options::=--force-confold", "install", "open-vm-tools=2:12.5.0-1", "htop"
            }));
        UPDRAFT_COMPARE(PackageManager::install(Kind::Apt, refs, true),
                        (V
                        {
                            "apt-get", "-y", "-q", "-o", "DPkg::Lock::Timeout=300", "-o",
                            "Dpkg::Options::=--force-confdef", "-o", "Dpkg::Options::=--force-confold",
                            "--allow-downgrades", "install", "open-vm-tools=2:12.5.0-1", "htop"
                        }));
        UPDRAFT_COMPARE(PackageManager::install(Kind::Dnf, refs),
                        (V{ "dnf", "-y", "install", "open-vm-tools-2:12.5.0-1", "htop" }));
        UPDRAFT_COMPARE(PackageManager::install(Kind::Dnf, refs, true),
                        (V{ "dnf", "-y", "downgrade", "open-vm-tools-2:12.5.0-1", "htop" }));
        UPDRAFT_COMPARE(PackageManager::install(Kind::Zypper, refs),
                        (V{ "zypper", "-n", "install", "open-vm-tools=2:12.5.0-1", "htop" }));
        UPDRAFT_COMPARE(PackageManager::install(Kind::Brew, { { "cowsay", "" } }), (V{ "brew", "install", "cowsay" }));
        UPDRAFT_COMPARE(PackageManager::install(Kind::Winget, { { "Git.Git", "2.47.0" } }),
                        (V
                        {
                            "winget", "install", "--exact", "--silent", "--disable-interactivity",
                            "--accept-package-agreements", "--accept-source-agreements", "--scope", "machine",
                            "--source", "winget", "--id", "Git.Git", "--version", "2.47.0"
                        }));
        UPDRAFT_COMPARE(
            PackageManager::remove(Kind::Apt, refs),
            (V{ "apt-get", "-y", "-q", "-o", "DPkg::Lock::Timeout=300", "remove", "open-vm-tools", "htop" }));
        UPDRAFT_COMPARE(PackageManager::remove(Kind::Brew, { { "cowsay", "" } }), (V{ "brew", "uninstall", "cowsay" }));
        UPDRAFT_COMPARE(
            PackageManager::remove(Kind::Dnf, refs),
            (V{ "dnf", "-y", "--setopt=clean_requirements_on_remove=False", "remove", "open-vm-tools", "htop" }));
        UPDRAFT_COMPARE(PackageManager::refresh(Kind::Zypper), (V{ "zypper", "-n", "refresh" }));
        UPDRAFT_COMPARE(
            PackageManager::upgrade(Kind::Apt),
            (V
            {
                "apt-get", "-y", "-q", "-o", "DPkg::Lock::Timeout=300", "-o", "Dpkg::Options::=--force-confdef", "-o",
                "Dpkg::Options::=--force-confold", "--with-new-pkgs", "upgrade"
            }));
        UPDRAFT_COMPARE(PackageManager::upgrade(Kind::Dnf), (V{ "dnf", "-y", "upgrade" }));
        UPDRAFT_COMPARE(PackageManager::upgrade(Kind::Zypper), (V{ "zypper", "-n", "update" }));
        UPDRAFT_COMPARE(PackageManager::upgrade(Kind::Winget),
                        (V
                        {
                            "winget", "upgrade", "--silent", "--disable-interactivity", "--accept-package-agreements",
                            "--accept-source-agreements", "--scope", "machine", "--source", "winget", "--all"
                        }));
        UPDRAFT_COMPARE(PackageManager::upgrade(Kind::Winget, { { "Git.Git", "" } }),
                        (V
                        {
                            "winget", "upgrade", "--silent", "--disable-interactivity", "--accept-package-agreements",
                            "--accept-source-agreements", "--scope", "machine", "--source", "winget", "--exact", "--id",
                            "Git.Git"
                        }));

        const std::vector<PackageRef> named =
        {
            {
                "htop",
                ""
            },
            {
                "tmux",
                ""
            }
        };

        UPDRAFT_COMPARE(
            PackageManager::upgrade(Kind::Apt, named),
            (V
            {
                "apt-get", "-y", "-q", "-o", "DPkg::Lock::Timeout=300", "-o", "Dpkg::Options::=--force-confdef", "-o",
                "Dpkg::Options::=--force-confold", "--only-upgrade", "install", "htop", "tmux"
            }));
        UPDRAFT_COMPARE(PackageManager::upgrade(Kind::Dnf, named), (V{ "dnf", "-y", "upgrade", "htop", "tmux" }));
        UPDRAFT_COMPARE(PackageManager::upgrade(Kind::Zypper, named), (V{ "zypper", "-n", "update", "htop", "tmux" }));
        UPDRAFT_COMPARE(PackageManager::upgrade(Kind::Brew, named),
                        (V{ "brew", "upgrade", "--formula", "htop", "tmux" }));
        UPDRAFT_COMPARE(PackageManager::upgrade(Kind::Pkgman, named), (V{ "pkgman", "update", "-y", "htop", "tmux" }));
        UPDRAFT_COMPARE(PackageManager::install(Kind::Pkgman, named), (V{ "pkgman", "install", "-y", "htop", "tmux" }));
        UPDRAFT_COMPARE(PackageManager::remove(Kind::Pkgman, named),
                        (V{ "pkgman", "uninstall", "-y", "htop", "tmux" }));
        REQUIRE(!PackageManager::takesVersions(Kind::Pkgman));
        REQUIRE(PackageManager::wingetSays(-1978335212) == PackageManager::WingetSays::NotInstalled);
        REQUIRE(PackageManager::wingetSays(-1978335189) == PackageManager::WingetSays::Newest);
        REQUIRE(PackageManager::wingetSays(1) == PackageManager::WingetSays::Other);
        REQUIRE(PackageManager::succeeded(Kind::Zypper, 102)); // done, and the machine should restart
        REQUIRE(!PackageManager::succeeded(Kind::Zypper, 104));
        REQUIRE(!PackageManager::succeeded(Kind::Apt, 102));
        UPDRAFT_COMPARE(PackageManager::query(Kind::Dnf, "htop"),
                        (V{ "rpm", "-q", "--qf", "%{EPOCH}:%{VERSION}-%{RELEASE}", "htop" }));
        UPDRAFT_COMPARE(PackageManager::compare(Kind::Apt, "1.0", "1.1"),
                        (V{ "dpkg", "--compare-versions", "1.0", "lt", "1.1" }));
        UPDRAFT_COMPARE(PackageManager::environment(Kind::Apt).value("DEBIAN_FRONTEND"), std::string("noninteractive"));
        UPDRAFT_COMPARE(PackageManager::environment(Kind::Brew).value("HOMEBREW_NO_AUTO_UPDATE"), std::string("1"));
    }

    // What each tool's answer means: installed, not installed, or cannot say.
    void installedVersionsFromEachTool()
    {
        UPDRAFT_COMPARE(PackageManager::versionFrom(Kind::Apt, "install ok installed|2:12.5.0-1", 0),
                        std::optional<std::string>("2:12.5.0-1"));
        UPDRAFT_COMPARE(PackageManager::versionFrom(Kind::Apt, "deinstall ok config-files|1.0", 0),
                        std::optional<std::string>(""));
        UPDRAFT_COMPARE(PackageManager::versionFrom(Kind::Apt, "", 1), std::optional<std::string>(""));
        UPDRAFT_COMPARE(PackageManager::versionFrom(Kind::Apt, "garbage", 0), std::optional<std::string>());
        UPDRAFT_COMPARE(PackageManager::versionFrom(Kind::Dnf, "(none):3.3.0-1.fc41", 0),
                        std::optional<std::string>("3.3.0-1.fc41"));
        UPDRAFT_COMPARE(PackageManager::versionFrom(Kind::Dnf, "2:12.5.0-1", 0),
                        std::optional<std::string>("2:12.5.0-1"));
        UPDRAFT_COMPARE(PackageManager::versionFrom(Kind::Brew, "cowsay 3.04_1", 0),
                        std::optional<std::string>("3.04_1"));
        UPDRAFT_COMPARE(PackageManager::versionFrom(Kind::Brew, "", 1), std::optional<std::string>(""));
        UPDRAFT_COMPARE(PackageManager::versionFrom(Kind::Winget, "", 0), std::optional<std::string>());

        // pkgman lists every package whose name has the word in it, and may list one that is only in a user's own
        // folder
        const std::string listed =
            "Repository  Name           Version    Arch  \n------------------\n<system>    bash           5.3.015-1  x86_64\n"
            "<system>    bash_devel     5.3.016-1  x86_64\n<home>      bash_old       4.0-1      x86_64\n";

        UPDRAFT_COMPARE(PackageManager::versionFrom(Kind::Pkgman, listed, 0, "bash"),
                        std::optional<std::string>("5.3.015-1"));
        UPDRAFT_COMPARE(PackageManager::versionFrom(Kind::Pkgman, listed, 0, "bash_devel"),
                        std::optional<std::string>("5.3.016-1"));
        UPDRAFT_COMPARE(PackageManager::versionFrom(Kind::Pkgman, listed, 0, "bas"), std::optional<std::string>(""));
        UPDRAFT_COMPARE(PackageManager::versionFrom(Kind::Pkgman, listed, 0, "bash_old"),
                        std::optional<std::string>(""));
        UPDRAFT_COMPARE(PackageManager::versionFrom(Kind::Pkgman, "No matching packages found.\n", 0, "doom"),
                        std::optional<std::string>(""));
        UPDRAFT_COMPARE(PackageManager::versionFrom(Kind::Pkgman, "something else", 0, "bash"),
                        std::optional<std::string>());
        REQUIRE(PackageManager::sameVersion("2:12.5.0-1", "12.5.0-1")); // dnf wrote it without the epoch
        REQUIRE(!PackageManager::sameVersion("12.5.0-1", "2:12.5.0-1"));
        UPDRAFT_COMPARE(PackageManager::compareFrom(Kind::Apt, "", 0), std::optional<int>(-1));
        UPDRAFT_COMPARE(PackageManager::compareFrom(Kind::Apt, "", 1), std::optional<int>(1));
        UPDRAFT_COMPARE(PackageManager::compareFrom(Kind::Apt, "", 2), std::optional<int>());
        UPDRAFT_COMPARE(PackageManager::compareFrom(Kind::Dnf, "-1\n", 0), std::optional<int>(-1));
        UPDRAFT_COMPARE(PackageManager::compareFrom(Kind::Dnf, "%{lua: ...}", 0), std::optional<int>());
    }

    // A root agent's system package managers come only from the root-owned system folders: never Homebrew's, whose
    // owner could put an apt-get there; brew comes from Homebrew's own.
    void systemToolsComeOnlyFromSystemFolders()
    {
#ifdef _WIN32
        // winget only: the App Installer's own folder (SYSTEM has no winget alias), then SYSTEM's WindowsApps
        for (const std::string& d : PackageManager::toolDirs(Kind::Winget))
        {
            REQUIRE_MESSAGE(base::Fs::isAbsolute(d), d);
        }

        UPDRAFT_COMPARE(PackageManager::toolDirs(Kind::Winget, { "C:/x" }), std::vector<std::string>{ "C:/x" });
        return;
#endif

        for (Kind k : { Kind::Apt, Kind::Dnf, Kind::Yum, Kind::Zypper })
        {
            const auto dirs = PackageManager::toolDirs(k);
            for (const std::string& d : dirs)
            {
                REQUIRE_MESSAGE((d == "/usr/bin" || d == "/bin" || d == "/usr/sbin" || d == "/sbin"), d);
            }

            UPDRAFT_COMPARE(PackageManager::environment(k).value("PATH"), std::string("/usr/bin:/bin:/usr/sbin:/sbin"));
        }

        const auto brew = PackageManager::toolDirs(Kind::Brew);

        REQUIRE(std::ranges::find(brew, "/opt/homebrew/bin") != brew.end());
        UPDRAFT_COMPARE(PackageManager::toolDirs(Kind::Apt, { "/x" }), std::vector<std::string>{ "/x" });
    }

    void detectsTheManager()
    {
#ifdef _WIN32
        UPDRAFT_SKIP(
            "the fake apt-get and dpkg are shell scripts, and apt, dnf, zypper and brew do not run on Windows");
#endif

        FakeApt apt;

        UPDRAFT_COMPARE(PackageManager::detect("auto", apt.dirs()), std::optional<Kind>(Kind::Apt));
        UPDRAFT_COMPARE(PackageManager::detect("dnf", apt.dirs()), std::optional<Kind>()); // named, but not installed
        apt.tool("dnf", "exit 0\n");
        UPDRAFT_COMPARE(PackageManager::detect("dnf", apt.dirs()), std::optional<Kind>(Kind::Dnf));
        UPDRAFT_COMPARE(PackageManager::detect("auto", apt.dirs()), std::optional<Kind>(Kind::Apt)); // apt comes first

        const test::TempDir empty;

        UPDRAFT_COMPARE(PackageManager::detect("auto", { empty.path() }), std::optional<Kind>());
    }

    // The result is what is installed afterwards: already there counts, a "success" that installed nothing does not.
    void aJobJudgesByWhatIsInstalled()
    {
#ifdef _WIN32
        UPDRAFT_SKIP(
            "the fake apt-get and dpkg are shell scripts, and apt, dnf, zypper and brew do not run on Windows");
#endif

        FakeApt apt;
        auto result = runJob(apt, install({ { "htop", "" } }));

        UPDRAFT_COMPARE(result.result.outcome, std::string("applied"));
        UPDRAFT_COMPARE(result.result.versions["htop"], std::string("9.9-1"));
        REQUIRE(base::Text::contains(result.out, "--force-confold install htop\n"));
        REQUIRE(base::Text::contains(result.out, "Setting up htop (9.9-1)"));
        REQUIRE(base::Text::contains(result.out, "htop: 9.9-1\n"));
        result = runJob(apt, install({ { "htop", "9.9-1" } })); // already at that version
        UPDRAFT_COMPARE(result.result.outcome, std::string("applied"));
        apt.set("mode", "noop");
        result = runJob(apt, install({ { "tmux", "" } }));
        UPDRAFT_COMPARE(result.result.outcome, std::string("failed"));
        UPDRAFT_COMPARE(result.result.code, std::string("missing"));
        UPDRAFT_COMPARE(result.result.detail, std::string("tmux is not installed"));
        result = runJob(apt, install({ { "htop", "10.0-1" } }));
        UPDRAFT_COMPARE(result.result.code, std::string("missing"));
        UPDRAFT_COMPARE(result.result.detail, std::string("htop is at 9.9-1"));
        apt.set("mode", "ok");
        result = runJob(apt, { Packages::Op::Remove, { { "htop", "" } } });
        UPDRAFT_COMPARE(result.result.outcome, std::string("applied"));
        UPDRAFT_COMPARE(result.result.versions["htop"], std::string(""));
        REQUIRE(base::Text::contains(result.out, "htop: not installed\n"));
        result = runJob(apt, { Packages::Op::Refresh, {} });
        UPDRAFT_COMPARE(result.result.outcome, std::string("applied"));
        REQUIRE(base::Text::contains(apt.log(), "-q -o DPkg::Lock::Timeout=300 update\n"));
    }

    // As real tools say it (Debian 13, Fedora 45). Whatever isn't understood is no answer.
    void whatWouldGoAlong()
    {
        using Names = std::set<std::string>;

        const std::string apt = "The following packages will be REMOVED:\n  curl libcurl4t64\n"
                                "0 upgraded, 0 newly installed, 2 to remove and 0 not upgraded.\n"
                                "Remv curl [8.14.1-2+deb13u7]\nRemv libcurl4t64:i386 [8.14.1-2+deb13u7]\n";
        const std::string rpm =
            "error: Failed dependencies:\n"
            "\tlibcurl(aarch-64) >= 7.52.0 is needed by (installed) librepo-1.21.2-2.fc45.aarch64\n"
            "\tlibcurl.so.4()(64bit) is needed by (installed) dnf5-plugins-5.4.6.0-3.fc45.aarch64\n";

        const auto also = [](Kind k, const std::string& text, const std::vector<std::string>& named)
        {
            return RemovalPreview::alongside(k, text, text, named);
        };

        REQUIRE(also(Kind::Apt, apt, { "libcurl4t64" }) == Names{ "curl" });
        REQUIRE(also(Kind::Apt, apt, { "libcurl4t64", "curl" }) == Names{});
        REQUIRE(also(Kind::Dnf, rpm, { "libcurl" }) == Names{ "librepo", "dnf5-plugins" });
        REQUIRE(also(Kind::Zypper, "", { "tree" }) == Names{});

        for (const std::string& odd :
             {
                 std::string(), std::string("Remv curl [8.14]\n"), apt + "Remv -x [1]\n", apt + "Remv more [1]\n",
                 std::string("0 upgraded, 0 newly installed, x to remove and 0 not upgraded.\n")
             })
        {
            REQUIRE_MESSAGE(!also(Kind::Apt, odd, { "libcurl4t64" }), odd);
        }

        for (const char* odd :
             { "error: package nosuch is not installed", "\tx is needed by (installed) odd", "warning: rpmdb" })
        {
            REQUIRE_MESSAGE(!also(Kind::Dnf, odd, { "x" }), odd);
        }

        REQUIRE(RemovalPreview::ask(Kind::Winget, { "x" }).empty());
        REQUIRE((RemovalPreview::answered(Kind::Dnf, 1) && !RemovalPreview::answered(Kind::Apt, 1) &&
                 !RemovalPreview::answered(Kind::Dnf, 2)));
    }

    // Nothing goes that nobody named.
    void aRemovalTakesNothingAlong()
    {
#ifdef _WIN32
        UPDRAFT_SKIP("the fake tools are shell scripts");
#endif

        FakeApt apt;

        apt.set("state.libcurl", "8-1\n");
        apt.set("state.curl", "8-1\n");
        apt.set("needs.libcurl", "curl\n");

        auto result = runJob(apt, { Packages::Op::Remove, { { "libcurl", "" } } });

        UPDRAFT_COMPARE(result.result.outcome, std::string("failed"));
        UPDRAFT_COMPARE(result.result.code, std::string("takes-along"));
        UPDRAFT_COMPARE(result.result.detail, std::string("curl"));
        REQUIRE(!base::Text::contains(apt.log(), "-y -q"));
        UPDRAFT_COMPARE(PackageJob::installed(Kind::Apt, "libcurl", apt.dirs()), std::optional<std::string>("8-1"));

        apt.set("mode", "odd");
        UPDRAFT_COMPARE(runJob(apt, { Packages::Op::Remove, { { "libcurl", "" } } }).result.code,
                        std::string("output"));
        apt.set("mode", "ok");
        result = runJob(apt, { Packages::Op::Remove, { { "libcurl", "" }, { "curl", "" } } });
        UPDRAFT_COMPARE(result.result.outcome, std::string("applied"));
        UPDRAFT_COMPARE(runJob(apt, { Packages::Op::Remove, { { "nothing", "" } } }).result.outcome,
                        std::string("applied")); // isn't here: nothing to ask
    }

    // Refresh, upgrade, then what is still waiting: counted, never guessed.
    void anUpgradeSaysWhatIsLeft()
    {
#ifdef _WIN32
        UPDRAFT_SKIP(
            "the fake apt-get and dpkg are shell scripts, and apt, dnf, zypper and brew do not run on Windows");
#endif

        FakeApt apt;

        const Packages all
        {
            Packages::Op::Upgrade,
            {}
        };

        auto result = runJob(apt, all);

        UPDRAFT_COMPARE(result.result.outcome, std::string("applied"));
        UPDRAFT_COMPARE(result.result.detail, std::string("updates still waiting: 0"));

        const std::string log = apt.log();

        REQUIRE(log.find(" update\n") < log.find("--with-new-pkgs upgrade\n"));
        REQUIRE(log.find("--with-new-pkgs upgrade\n") < log.find("dist-upgrade\n"));
        apt.set("waiting", "3");
        result = runJob(apt, all);
        UPDRAFT_COMPARE(result.result.outcome, std::string("applied"));
        UPDRAFT_COMPARE(result.result.detail, std::string("updates still waiting: 3"));
        REQUIRE(base::Text::contains(result.out, "updates still waiting: 3\n"));
        apt.set("mode", "odd");
        UPDRAFT_COMPARE(runJob(apt, all).result.detail, std::string("updates still waiting: not known"));
        apt.set("mode", "lock");
        result = runJob(apt, all);
        UPDRAFT_COMPARE(result.result.outcome, std::string("failed"));
        UPDRAFT_COMPARE(result.result.code, std::string("locked"));
    }

    // Named updates touch only what is installed; the others are never put there.
    void aNamedUpdateInstallsNothingNew()
    {
#ifdef _WIN32
        UPDRAFT_SKIP("the fake tools are shell scripts");
#endif

        FakeApt apt;

        apt.set("state.htop", "3.0-1\n");

        auto result = runJob(apt, { Packages::Op::Upgrade, { { "htop", "" }, { "curl", "" } } });

        UPDRAFT_COMPARE(result.result.outcome, std::string("applied"));
        UPDRAFT_COMPARE(result.result.versions["htop"], std::string("9.9-1"));
        UPDRAFT_COMPARE(result.result.versions["curl"], std::string());
        REQUIRE(base::Text::contains(result.out, "curl: not installed, so there is nothing to update\n"));
        REQUIRE(base::Text::contains(apt.log(), "--only-upgrade install htop\n"));
        REQUIRE(!base::Text::contains(apt.log(), "curl"));

        const std::string log = apt.log();

        result = runJob(apt, { Packages::Op::Upgrade, { { "curl", "" } } }); // nothing of it is here: no tool runs
        UPDRAFT_COMPARE(result.result.outcome, std::string("applied"));
        UPDRAFT_COMPARE(apt.log(), log);
    }

    // winget updates one name at a time; "not installed" and "already the newest" are not failures.
    void wingetUpdatesOneByOne()
    {
#ifdef _WIN32
        UPDRAFT_SKIP("the fake tools are shell scripts");
#endif

        FakeApt apt;

        apt.tool("winget", "echo \"$@\" >> " + apt.path("log") + "\ncase \"$*\" in *Bad.One*) exit 5;; esac\n");

        PackageJob::Options options;
        options.kind = Kind::Winget;
        options.dirs = apt.dirs();
        options.timeoutMs = 20000;

        UPDRAFT_COMPARE(
            PackageJob::run({ Packages::Op::Upgrade, { { "Git.Git", "" }, { "Python.Launcher", "" } } }, options)
                .outcome,
            std::string("applied"));
        REQUIRE(base::Text::contains(apt.log(), "--exact --id Git.Git\n"));
        REQUIRE(base::Text::contains(apt.log(), "--exact --id Python.Launcher\n"));

        const auto result =
            PackageJob::run({ Packages::Op::Upgrade, { { "Bad.One", "" }, { "Never.Reached", "" } } }, options);

        UPDRAFT_COMPARE(result.code, std::string("exit"));
        REQUIRE(!base::Text::contains(apt.log(), "Never.Reached"));
        REQUIRE(PackageJob::run({ Packages::Op::Upgrade, {} }, options).outcome == "applied");
        REQUIRE(base::Text::contains(apt.log(), "--source winget --all\n"));
    }

    void whatSoftwareupdateSays()
    {
        const std::string two =
            "Software Update Tool\n\nFinding available software\nSoftware Update found the following new or updated software:\n"
            "* Label: Command Line Tools for Xcode-27.3\n\tTitle: Command Line Tools for Xcode, Version: 27.3, Size: 886083KiB, Recommended: YES, \n"
            "* Label: macOS Golden Gate 27.3.1-26D55\n\tTitle: macOS Golden Gate 27.3.1, Version: 27.3.1, Size: 3211908KiB, Recommended: YES, Action: restart, \n";
        const auto items = OsUpdates::macList(two);

        REQUIRE(items);
        REQUIRE(items->size() == 2);
        UPDRAFT_COMPARE((*items)[0].label, std::string("Command Line Tools for Xcode-27.3"));
        REQUIRE(!(*items)[0].restart);
        UPDRAFT_COMPARE((*items)[1].title, std::string("macOS Golden Gate 27.3.1"));
        REQUIRE((*items)[1].restart);
        REQUIRE(OsUpdates::macList("Finding available software\nNo new software available.\n")->empty());

        for (const char* odd :
        {
            "", "Finding available software\n", "* Label: A\n* Label: B\n\tTitle: B, Version: 1\n", "* Label: A\n",
            "* Label: --all\n\tTitle: A, Version: 1\n", "\tTitle: A, Version: 1\n",
            "No new software available.\n* Label: A\n\tTitle: A, Version: 1\n"
        })
        {
            REQUIRE_MESSAGE(!OsUpdates::macList(odd), odd);
        }
    }

    // What needs no restart is installed; macOS itself is left, and said to be left.
    void aMacInstallsWhatNeedsNoRestart()
    {
#ifdef _WIN32
        UPDRAFT_SKIP("the fake tools are shell scripts");
#endif

        FakeApt mac;
        const std::string safari =
            "* Label: Safari27.3-27.3\n\tTitle: Safari, Version: 27.3, Size: 1KiB, Recommended: YES, \n";
        const std::string system =
            "* Label: macOS 27.3.1-26D55\n\tTitle: macOS 27.3.1, Version: 27.3.1, Size: 1KiB, Recommended: YES, Action: restart, \n";

        mac.tool("softwareupdate",
                 "echo \"$@\" >> " + mac.path("log") + "\n[ \"$1\" = --list ] && { cat " + mac.path("list") +
                     "; exit 0; }\n"
                     "[ -f " +
                     mac.path("after") + " ] && cp " + mac.path("after") + " " + mac.path("list") + "\nexit 0\n");

        PackageJob::Options options;
        options.os = OsUpdates::Os::Mac;
        options.dirs = mac.dirs();
        options.timeoutMs = 20000;

        const auto run = [&](const std::string& list, const std::string& after)
        {
            mac.set("list", list);
            mac.set("after", after);
            return PackageJob::run({ Packages::Op::SystemUpdate, {} }, options);
        };

        const std::string none = "No new software available.\n";
        auto result = run(safari, none);

        UPDRAFT_COMPARE(result.outcome, std::string("applied"));
        UPDRAFT_COMPARE(result.detail, std::string("installed 1 update(s)"));
        REQUIRE(base::Text::contains(mac.log(), "--install Safari27.3-27.3\n"));
        result = run(safari + system, system);
        UPDRAFT_COMPARE(result.code, std::string("restart-needed"));
        REQUIRE(base::Text::contains(result.detail,
                                     "installed 1 update(s); somebody at this Mac has to install: macOS 27.3.1"));
        REQUIRE(!base::Text::contains(mac.log(), "26D55"));
        result = run(safari, safari); // it said it was fine, and it is still waiting
        UPDRAFT_COMPARE(result.code, std::string("missing"));
        UPDRAFT_COMPARE(run(none, none).outcome, std::string("applied"));
        UPDRAFT_COMPARE(run("something new\n", none).code, std::string("output"));

        for (const char* never : { "--restart", "--agree-to-license", "--all" })
        {
            REQUIRE_MESSAGE(!base::Text::contains(mac.log(), never), never);
        }
    }

    void whatWindowsUpdateSays()
    {
        const auto windowsResult = OsUpdates::windowsResult(
            "downloading: KB1\r\ninstalled: KB1\r\nupdraft-updates installed=1 failed=0 left=2 missing=0 restart=1\r\n");

        REQUIRE(windowsResult);
        REQUIRE((windowsResult->installed == 1 && windowsResult->failed == 0 && windowsResult->left == 2 &&
                 windowsResult->restart));

        for (const char* odd :
             {
                 "", "updraft-updates", "updraft-updates installed=x failed=0 left=0 missing=0 restart=0",
                 "updraft-updates installed=1 failed=0 left=0 missing=0 restart=2",
                 "updraft-updates installed=-1 failed=0 left=0 missing=0 restart=0",
                 "updraft-updates installed=1 failed=0 left=0 missing=0 restart=0\nmore"
             })
        {
            REQUIRE_MESSAGE(!OsUpdates::windowsResult(odd), odd);
        }

        UPDRAFT_COMPARE(OsUpdates::windowsWaiting(0, "updraft-waiting 4\r\n").value.asNumber(), 4.0);
        UPDRAFT_COMPARE(OsUpdates::windowsWaiting(0, "updraft-stale\r\n").reason, std::string("stale"));
        UPDRAFT_COMPARE(OsUpdates::windowsWaiting(0, "").reason, std::string("output"));
        UPDRAFT_COMPARE(OsUpdates::windowsWaiting(1, "updraft-waiting 0").reason, std::string("failed"));

        for (const char* script : { OsUpdates::kWindowsInstall, OsUpdates::kWindowsWaiting, OsUpdates::kWindowsHolds })
        {
            REQUIRE(std::string(script).find('"') == std::string::npos); // one argument, whole
        }
    }

    void aWindowsUpdateIsJudgedByItsLastLine()
    {
#ifdef _WIN32
        UPDRAFT_SKIP("the fake tools are shell scripts");
#endif

        FakeApt win;
        PackageJob::Options options;
        options.os = OsUpdates::Os::Windows;
        options.dirs = win.dirs();
        options.timeoutMs = 20000;

        const auto run = [&](const std::string& said, int code = 0)
        {
            win.tool("powershell", "echo '" + said + "'\nexit " + std::to_string(code) + "\n");
            return PackageJob::run({ Packages::Op::SystemUpdate, {} }, options);
        };

        auto result = run("updraft-updates installed=2 failed=0 left=1 missing=0 restart=1");

        UPDRAFT_COMPARE(result.outcome, std::string("applied"));
        UPDRAFT_COMPARE(result.detail,
                        std::string("installed 2, failed 0, left 1; Windows finishes at its next restart"));
        UPDRAFT_COMPARE(run("updraft-updates installed=1 failed=1 left=0 missing=0 restart=0").code,
                        std::string("exit"));
        UPDRAFT_COMPARE(run("updraft-busy").code, std::string("locked"));
        UPDRAFT_COMPARE(run("updraft-restart-first").code, std::string("restart-needed"));
        UPDRAFT_COMPARE(run("hello").code, std::string("output"));
        UPDRAFT_COMPARE(run("updraft-updates installed=0 failed=0 left=0 missing=0 restart=0", 1).code,
                        std::string("exit"));
    }

#ifdef _WIN32
    // PowerShell itself reads both scripts; nothing runs.
    void powerShellAcceptsTheScripts()
    {
        for (const char* script : { OsUpdates::kWindowsInstall, OsUpdates::kWindowsWaiting, OsUpdates::kWindowsHolds })
        {
            base::Process::Options options;
            base::Environment env = base::Environment::system();

            env.insert("UPDRAFT_TEST_SCRIPT", script);
            options.environment = env;

            const auto result = base::Process::run(
                HyperVHost::defaultPowerShell(),
                OsUpdates::powerShellArgs(
                    "$e = $null; [void][System.Management.Automation.PSParser]::Tokenize($env:UPDRAFT_TEST_SCRIPT, [ref]$e); if ($e.Count) { $e[0].Message; exit 1 }"),
                options);

            REQUIRE_MESSAGE(result.ok(), result.output);
        }
    }

    // Read only: what Windows found at its last check, without going online.
    void theRealWaitingCountIsUnderstood()
    {
        base::Process::Options options;
        options.timeoutMs = 60000;
        const auto result = base::Process::run(HyperVHost::defaultPowerShell(),
                                               OsUpdates::powerShellArgs(OsUpdates::kWindowsWaiting), options);
        const PostureFact fact = OsUpdates::windowsWaiting(result.exitCode, result.output);

        REQUIRE_MESSAGE((fact.known() || fact.reason == "stale"), result.output);
    }
#endif

    void whatHoldsSay()
    {
        const auto windowsHolds =
            OsUpdates::windowsHolds("held back: X\r\nupdraft-holds held=1 waiting=2 failed=0 pause=set\r\n");

        REQUIRE(windowsHolds);
        REQUIRE((windowsHolds->held == 1 && windowsHolds->waiting == 2 && windowsHolds->failed == 0 &&
                 windowsHolds->pause == "set"));

        for (const char* odd :
             {
                 "", "updraft-holds", "updraft-holds held=1 waiting=2 failed=0 pause=odd",
                 "updraft-holds held=1 waiting=2 failed=0", "updraft-holds held=1 waiting=x failed=0 pause=set"
             })
        {
            REQUIRE_MESSAGE(!OsUpdates::windowsHolds(odd), odd);
        }

        UPDRAFT_COMPARE(
            OsUpdates::windowsWaitingKbs(
                0, "updraft-kb KB5127690\r\nupdraft-kb KB5127648\r\nupdraft-kb KBx\r\nupdraft-waiting 2\r\n")
                .value.asString(),
            std::string("KB5127648, KB5127690"));
        UPDRAFT_COMPARE(OsUpdates::windowsWaitingKbs(0, "updraft-waiting 0").value.asString(), std::string("none"));
        UPDRAFT_COMPARE(OsUpdates::windowsWaitingKbs(0, "updraft-stale").reason, std::string("stale"));

        const auto now = *base::Time::parseIso("2027-01-20T12:00:00Z");

        const auto paused = [&](std::optional<std::int64_t> status, const char* start, const char* end)
        {
            return OsUpdates::windowsPaused(status, start, end, now).value.asString();
        };

        UPDRAFT_COMPARE(paused({}, "", ""), std::string("no"));
        UPDRAFT_COMPARE(paused(1, "", ""), std::string("yes"));
        UPDRAFT_COMPARE(paused(2, "2027-01-01", ""), std::string("yes"));
        UPDRAFT_COMPARE(paused(0, "2026-12-01", ""), std::string("no")); // more than 35 days ago
        UPDRAFT_COMPARE(paused(0, "", "2027-01-21T00:00:00Z"), std::string("yes"));
        UPDRAFT_COMPARE(paused(0, "", "2027-01-19T00:00:00Z"), std::string("no"));
    }

    // What is held, until when, and what is left to lift.
    void holdsAreKeptAndEnd()
    {
        const auto now = *base::Time::parseIso("2027-01-20T12:00:00Z");

        const auto holding = [](std::vector<fleet::PackageRef> kbs, const std::string& until)
        {
            return Packages
            {
                Packages::Op::HoldUpdates,
                std::move(kbs),
                until
            };
        };

        UPDRAFT_COMPARE(UpdateHolds::refusal(holding({}, "2027-01-20"), 35, now), std::string("hold-ended"));
        UPDRAFT_COMPARE(UpdateHolds::refusal(holding({}, "2027-02-24"), 90, now), std::string());
        UPDRAFT_COMPARE(UpdateHolds::refusal(holding({}, "2027-02-25"), 90, now),
                        std::string("hold-too-long")); // Windows pauses 35 days at most
        UPDRAFT_COMPARE(UpdateHolds::refusal(holding({ { "KB5127648", "" } }, "2027-02-25"), 90, now), std::string());
        UPDRAFT_COMPARE(UpdateHolds::refusal(holding({ { "KB5127648", "" } }, "2027-02-25"), 35, now),
                        std::string("hold-too-long"));

        UpdateHolds holds;

        REQUIRE(holds.empty());
        UPDRAFT_COMPARE(holds.dump(), std::string());
        holds.hold(holding({ { "KB5127648", "" }, { "KB5127690", "" } }, "2027-01-25"));
        holds.settled();
        UPDRAFT_COMPARE(holds.values().at("HIDE"), std::string("KB5127648;KB5127690"));
        holds.release({ { "KB5127690", "" }, { "KB5999999", "" } });
        UPDRAFT_COMPARE(holds.values().at("SHOW"), std::string("KB5127690"));
        holds = UpdateHolds::read(holds.dump()); // a restart in between
        UPDRAFT_COMPARE(holds.values().at("SHOW"), std::string("KB5127690"));
        holds.settled();
        UPDRAFT_COMPARE(holds.values().at("SHOW"), std::string());

        const UpdateHolds before = holds;

        holds.hold(holding({}, "2027-02-01"));
        UPDRAFT_COMPARE(holds.values().at("PAUSE"), std::string("2026-12-28")); // 35 days before
        UPDRAFT_COMPARE(holds.values().at("OURS"), std::string("2026-12-28"));

        UpdateHolds failed = holds;

        failed.undo(before);
        UPDRAFT_COMPARE(failed.values().at("PAUSE"), std::string());
        UPDRAFT_COMPARE(failed.values().at("OURS"),
                        std::string("2026-12-28")); // may have been written: to be taken away
        UPDRAFT_COMPARE(failed.values().at("HIDE"), std::string("KB5127648"));
        holds.expire(*base::Time::parseIso("2027-01-25T00:00:01Z"));
        UPDRAFT_COMPARE(holds.values().at("SHOW"), std::string("KB5127648"));
        REQUIRE(holds.paused());
        holds.expire(*base::Time::parseIso("2027-02-01T00:00:01Z"));
        REQUIRE(!holds.paused());
        holds.settled();
        REQUIRE(holds.empty());

        for (const char* odd :
             {
                 "", "[]", R"({"kbs":{"x":""},"until":"","written":[]})", R"({"kbs":{},"until":"soon","written":[]})",
                 R"({"kbs":{},"until":"","written":["x;y"]})"
             })
        {
            REQUIRE_MESSAGE(UpdateHolds::read(odd).empty(), odd);
        }
    }

    // The gates, and a hold's way through the queue, against a stand-in that says what it was given.
    void windowsUpdatesAreHeldAndLetGo()
    {
#ifdef _WIN32
        UPDRAFT_SKIP("the fake tools are shell scripts");
#endif

        FakeApt win;

        const auto say = [&](const std::string& line)
        {
            win.tool(
                "powershell",
                "echo \"hide=$UPDRAFT_WU_HIDE show=$UPDRAFT_WU_SHOW pause=$UPDRAFT_WU_PAUSE ours=$UPDRAFT_WU_OURS only=$UPDRAFT_WU_ONLY skip=$UPDRAFT_WU_SKIP online=$UPDRAFT_WU_ONLINE key=$UPDRAFT_WU_POLICY\" >> " +
                    win.path("log") + "\necho '" + line + "'\n");
        };

        std::string saved;
        std::map<std::string, PackageJob::Result> results;
        PackageRunner::Host host;

        host.saveHolds = [&](const std::string& s)
        {
            saved = s;
        };

        host.result = [&](const std::string& id, const PackageJob::Result& r)
        {
            results[id] = r;
        };

        PackageRunner::Options options;
        options.updates.enabled = options.updates.hold = true;
        options.os = OsUpdates::Os::Windows;
        options.root = true;
        options.dirs = win.dirs();
        const std::string soon = UpdateHolds::plusDays(base::Time::toIso(base::Time::now()).substr(0, 10), 10);
        const std::string start = UpdateHolds::plusDays(soon, -35);

        const Packages one
        {
            Packages::Op::HoldUpdates,
            { { "KB5127648", "" } },
            soon
        };

        const Packages all
        {
            Packages::Op::HoldUpdates,
            {},
            soon
        };

        const Packages letGo
        {
            Packages::Op::ReleaseUpdates,
            {}
        };

        const Packages everything
        {
            Packages::Op::SystemUpdate,
            {}
        };

        const Packages force
        {
            Packages::Op::SystemUpdate,
            { { "KB5127648", "" } }
        };

        const auto refusal = [&](PackageRunner::Options with, const Packages& p)
        {
            return PackageRunner(test::TestLoop::loop(), with, {}).refusal(p);
        };

        auto off = options;
        off.updates.hold = false;

        UPDRAFT_COMPARE(refusal(off, one), std::string("hold-off"));
        UPDRAFT_COMPARE(refusal(off, letGo), std::string("hold-off"));
        UPDRAFT_COMPARE(refusal(off, force), std::string());

        auto mac = options;
        mac.os = OsUpdates::Os::Mac;

        for (const auto& p : { one, letGo, force })
        {
            UPDRAFT_COMPARE(refusal(mac, p), std::string("windows-only"));
        }

        UPDRAFT_COMPARE(refusal(options, { Packages::Op::HoldUpdates, {}, "2020-01-01" }), std::string("hold-ended"));

        auto runner = std::make_unique<PackageRunner>(test::TestLoop::loop(), options, host);

        const auto run = [&](const std::string& id, const Packages& p)
        {
            REQUIRE(runner->start(id, p));

            const auto done = [&]
            {
                return results.count(id) && runner->idle();
            };

            REQUIRE(test::Wait::waitFor(done));

            const std::string log = win.log();

            return log.substr(log.rfind("hide="));
        };

        say("updraft-holds held=0 waiting=1 failed=0 pause=none");

        std::string given = run("c1", one);

        UPDRAFT_COMPARE(results["c1"].outcome, std::string("applied"));
        REQUIRE_MESSAGE(base::Text::contains(given, "hide=KB5127648 show= pause= ours= "), given);
        REQUIRE_MESSAGE(base::Text::contains(given, "online=1 key=HKLM:"), given);
        say("updraft-holds held=1 waiting=0 failed=0 pause=managed");
        run("c2", all);
        UPDRAFT_COMPARE(results["c2"].code, std::string("managed"));
        REQUIRE(!runner->holds().paused());
        say("updraft-holds held=1 waiting=0 failed=0 pause=set");
        given = run("c3", all);
        REQUIRE_MESSAGE(base::Text::contains(given, "pause=" + start + " ours=" + start), given);
        UPDRAFT_COMPARE(runner->refusal(everything), std::string("updates-held"));

        base::Json facts = base::Json::Object{};

        facts.set("os.updates_on_hold", "unknown").set("os.updates_on_hold.reason", "x");
        runner->holds().addFacts(&facts);
        UPDRAFT_COMPARE(facts.dump(), std::string(R"({"os.updates_held":"all","os.updates_on_hold":"yes"})"));

        // forced: named, so the hold does not count, and it is over once it is in
        say("updraft-updates installed=1 failed=0 left=0 missing=0 restart=0");
        given = run("c4", force);
        REQUIRE_MESSAGE(base::Text::contains(given, "only=KB5127648 "), given);
        REQUIRE(runner->holds().held().empty());
        say("updraft-updates installed=0 failed=0 left=0 missing=1 restart=0");
        run("c5", force);
        UPDRAFT_COMPARE(results["c5"].code, std::string("not-offered"));

        // the owner takes the yes back: the next start lifts what is left, by itself
        runner.reset();
        off.holds = saved;
        runner = std::make_unique<PackageRunner>(test::TestLoop::loop(), off, host);
        REQUIRE(runner->holds().paused());
        say("updraft-holds held=0 waiting=0 failed=0 pause=cleared");
        runner->upkeep(base::Time::now());

        const auto isIdle = [&]
        {
            return runner->idle();
        };

        REQUIRE(test::Wait::waitFor(isIdle));
        given = win.log();
        given = given.substr(given.rfind("hide="));
        REQUIRE_MESSAGE(base::Text::contains(given, "pause= ours=" + start), given);
        REQUIRE(base::Text::contains(given, "online=0"));
        UPDRAFT_COMPARE(saved, std::string());
    }

#ifdef _WIN32
    // The pause for real, in a key of this test's own under the current user: Windows Update's own settings are not
    // touched.
    void thePauseLeavesOtherPeoplesSettingsAlone()
    {
        const std::string key = "HKCU:\\Software\\UpdraftTest" + std::to_string(_getpid());

        const auto powerShell = [&](const std::string& script, const std::string& pause, const std::string& ours)
        {
            base::Process::Options options;
            options.timeoutMs = 60000;
            base::Environment env = base::Environment::system();

            for (const auto& [n, v] : std::map<std::string, std::string>
            {
                { "HIDE", "" },
                { "SHOW", "" },
                { "PAUSE", pause },
                { "OURS", ours },
                { "POLICY", key }
            })
            {
                env.insert("UPDRAFT_WU_" + n, v);
            }

            options.environment = env;
            return base::Process::run(HyperVHost::defaultPowerShell(), OsUpdates::powerShellArgs(script), options)
                .output;
        };

        const auto pauseSays = [&](const std::string& pause, const std::string& ours)
        {
            const std::string said = powerShell(OsUpdates::kWindowsHolds, pause, ours);
            const auto windowsHolds = OsUpdates::windowsHolds(said);

            REQUIRE_MESSAGE(windowsHolds, said);
            return windowsHolds->pause;
        };

        const std::string show =
            "$k = Get-Item -LiteralPath $env:UPDRAFT_WU_POLICY; foreach ($n in $k.GetValueNames() | Sort-Object) { $n + '=' + $k.GetValue($n) + ' ' + $k.GetValueKind($n) }";

        UPDRAFT_COMPARE(pauseSays("", ""), std::string("none"));
        UPDRAFT_COMPARE(pauseSays("2026-12-28", "2026-12-28"), std::string("set"));
        UPDRAFT_COMPARE(
            base::Text::replaceAll(powerShell(show, "", ""), "\r", ""),
            std::string(
                "DeferFeatureUpdates=1 DWord\nDeferQualityUpdates=1 DWord\nPauseFeatureUpdatesStartTime=2026-12-28 String\nPauseQualityUpdatesStartTime=2026-12-28 String\n"));
        UPDRAFT_COMPARE(pauseSays("2027-01-02", "2026-12-28;2027-01-02"), std::string("set")); // extended
        UPDRAFT_COMPARE(pauseSays("2027-01-02", "2025-01-01"), std::string("managed"));        // not ours: left
        UPDRAFT_COMPARE(pauseSays("", "2025-01-01"), std::string("managed"));
        UPDRAFT_COMPARE(pauseSays("", "2027-01-02"), std::string("cleared"));
        UPDRAFT_COMPARE(powerShell(show, "", ""), std::string());
        powerShell(
            "New-ItemProperty -LiteralPath $env:UPDRAFT_WU_POLICY -Name DeferQualityUpdates -Value 1 -PropertyType DWord",
            "", "");
        UPDRAFT_COMPARE(pauseSays("2027-01-02", "2027-01-02"), std::string("managed")); // somebody defers them already
        powerShell("Remove-Item -LiteralPath $env:UPDRAFT_WU_POLICY", "", "");
    }
#endif

    // The system's own updates have their own yes: os_packages says nothing about them.
    void systemUpdatesHaveTheirOwnGate()
    {
#ifdef _WIN32
        UPDRAFT_SKIP("the fake tools are shell scripts");
#endif

        FakeApt apt;

        const Packages all
        {
            Packages::Op::SystemUpdate,
            {}
        };

        const auto refusal = [&](OsUpdates::Os os, bool on, bool root)
        {
            PackageRunner::Options options;
            options.config = gate({ "*" });
            options.config.upgrade = true;
            options.updates.enabled = on;
            options.os = os;
            options.root = root;
            options.dirs = apt.dirs();

            return PackageRunner(test::TestLoop::loop(), options, {}).refusal(all);
        };

        for (const auto os : { OsUpdates::Os::Linux, OsUpdates::Os::Mac, OsUpdates::Os::Windows })
        {
            UPDRAFT_COMPARE(refusal(os, false, true), std::string("os-updates-off"));
            UPDRAFT_COMPARE(refusal(os, true, false), std::string("needs-system"));
            UPDRAFT_COMPARE(refusal(os, true, true), std::string());
        }

        Gate named = gate({ "htop" }); // a name with a grant needs no yes to updating everything

        UPDRAFT_COMPARE(OsPackagesRig(named).runner->refusal({ Packages::Op::Upgrade, { { "htop", "" } } }),
                        std::string());
        UPDRAFT_COMPARE(OsPackagesRig(named).runner->refusal({ Packages::Op::Upgrade, { { "curl", "" } } }),
                        std::string("not-granted"));
    }

    // Upgrades this very system: only for a container that is thrown away afterwards.
    void aRealUpgrade()
    {
        const char* wanted = std::getenv("UPDRAFT_TEST_REAL_UPGRADE");
        if (!wanted || std::string(wanted) != "1")
        {
            UPDRAFT_SKIP("set UPDRAFT_TEST_REAL_UPGRADE=1, as root in a throwaway container");
        }

        PackageJob::Options options;
        const auto kind = PackageManager::detect("auto");

        REQUIRE(kind);
        options.kind = *kind;
        options.output.maxOutput = 1 << 22;

        std::string out;

        options.output.onChunk = [&](ScriptChunk c)
        {
            out += c.data;
        };

        const auto result = PackageJob::run({ Packages::Op::Upgrade, {} }, options);

        MESSAGE(out);
        REQUIRE_MESSAGE(result.outcome == "applied", result.code, " ", result.detail);
        UPDRAFT_COMPARE(result.detail, std::string("updates still waiting: 0"));
    }

    // Removes packages from this very system, by its own package manager: "NAME OTHER", where OTHER needs NAME.
    void aRealRemoval()
    {
        const char* wanted = std::getenv("UPDRAFT_TEST_REAL_REMOVAL");
        const auto names = base::Text::split(wanted ? wanted : "", ' ');

        if (names.size() != 2)
        {
            UPDRAFT_SKIP("set UPDRAFT_TEST_REAL_REMOVAL=\"oniguruma jq\", as root on a throwaway system with both");
        }

        PackageJob::Options options;
        const auto kind = PackageManager::detect("auto");

        REQUIRE(kind);
        options.kind = *kind;

        const auto version = [&](const std::string& name)
        {
            return PackageJob::installed(options.kind, name, {}).value_or("?");
        };

        const std::string before = version(names[0]);

        REQUIRE((!before.empty() && !version(names[1]).empty()));

        auto result = PackageJob::run({ Packages::Op::Remove, { { names[0], "" } } }, options);

        UPDRAFT_COMPARE(result.code, std::string("takes-along"));
        REQUIRE_MESSAGE(base::Text::contains(result.detail, names[1]), result.detail);
        UPDRAFT_COMPARE(version(names[0]), before);
        REQUIRE(!version(names[1]).empty());

        result = PackageJob::run({ Packages::Op::Remove, { { names[0], "" }, { names[1], "" } } }, options);
        REQUIRE_MESSAGE(result.outcome == "applied", result.code, " ", result.detail);
        REQUIRE((version(names[0]).empty() && version(names[1]).empty()));
    }

    void aJobNamesTheToolsFailure()
    {
#ifdef _WIN32
        UPDRAFT_SKIP(
            "the fake apt-get and dpkg are shell scripts, and apt, dnf, zypper and brew do not run on Windows");
#endif

        FakeApt apt;

        apt.set("mode", "lock");

        auto result = runJob(apt, install({ { "htop", "" } }));

        UPDRAFT_COMPARE(result.result.code, std::string("locked"));
        REQUIRE(base::Text::contains(result.err, "Could not get lock"));
        REQUIRE(base::Text::contains(result.err, "-- locked: exit 100\n"));
        apt.set("mode", "fail");
        result = runJob(apt, install({ { "htop", "" } }));
        UPDRAFT_COMPARE(result.result.code, std::string("exit"));
        UPDRAFT_COMPARE(result.result.detail, std::string("exit 100"));
        apt.set("mode", "sleep");
        result = runJob(apt, install({ { "htop", "" } }), 500);
        UPDRAFT_COMPARE(result.result.code, std::string("timeout"));

        PackageJob::Options options;
        options.kind = Kind::Dnf; // not in the folder
        options.dirs = apt.dirs();

        UPDRAFT_COMPARE(PackageJob::run(install({ { "htop", "" } }), options).code, std::string("start"));
        UPDRAFT_COMPARE(PackageJob::older(Kind::Apt, "1.0", "1.1", apt.dirs()), std::optional<bool>(true));
        UPDRAFT_COMPARE(PackageJob::older(Kind::Apt, "1.1", "1.0", apt.dirs()), std::optional<bool>(false));
        UPDRAFT_COMPARE(PackageJob::older(Kind::Apt, "1.1", "1.1", apt.dirs()), std::optional<bool>(false));
        UPDRAFT_COMPARE(PackageJob::older(Kind::Brew, "1.1", "1.10", apt.dirs()),
                        std::optional<bool>(true)); // brew has no tool for it, but these are numbers
        UPDRAFT_COMPARE(PackageJob::older(Kind::Brew, "1.1", "1.2_1", apt.dirs()), std::optional<bool>());
    }

    // The owner's gate: nothing it has not allowed, removal only with its own yes, root only for the system tools.
    void theOwnersGate()
    {
#ifdef _WIN32
        UPDRAFT_SKIP(
            "the fake apt-get and dpkg are shell scripts, and apt, dnf, zypper and brew do not run on Windows");
#endif

        Gate off = gate({ "*" });
        off.enabled = false;

        UPDRAFT_COMPARE(OsPackagesRig(off).runner->refusal(install({ { "htop", "" } })), std::string("packages-off"));

        OsPackagesRig rig(gate({ "htop", "open-vm-tools" }));

        UPDRAFT_COMPARE(rig.runner->refusal(install({ { "htop", "" } })), std::string());
        UPDRAFT_COMPARE(rig.runner->refusal(install({ { "htop", "" }, { "curl", "" } })), std::string("not-granted"));
        UPDRAFT_COMPARE(rig.runner->refusal({ Packages::Op::Remove, { { "htop", "" } } }), std::string("remove-off"));
        UPDRAFT_COMPARE(
            OsPackagesRig(gate({ "htop" }, true)).runner->refusal({ Packages::Op::Remove, { { "htop", "" } } }),
            std::string());
        UPDRAFT_COMPARE(OsPackagesRig(gate({ "*" })).runner->refusal(install({ { "curl", "" } })), std::string());
        UPDRAFT_COMPARE(OsPackagesRig(gate({ "*" }, true)).runner->refusal({ Packages::Op::Upgrade, {} }),
                        std::string("upgrade-off"));

        Gate up = gate({});
        up.upgrade = true;

        UPDRAFT_COMPARE(OsPackagesRig(up).runner->refusal({ Packages::Op::Upgrade, {} }), std::string());
        UPDRAFT_COMPARE(OsPackagesRig(up).runner->refusal(install({ { "curl", "" } })), std::string("not-granted"));
        UPDRAFT_COMPARE(OsPackagesRig(gate({ "htop" }), false).runner->refusal(install({ { "htop", "" } })),
                        std::string("needs-system"));

        Gate dnf = gate({ "htop" });
        dnf.manager = "dnf";

        UPDRAFT_COMPARE(OsPackagesRig(dnf).runner->refusal(install({ { "htop", "" } })), std::string("no-manager"));

        OsPackagesRig brew(gate({ "cowsay" }), true);

        brew.apt.tool("brew", "exit 0\n");

        Gate currentGate = gate({ "cowsay" });
        currentGate.manager = "brew";
        PackageRunner::Options options;
        options.config = currentGate;

        options.granted = [](const std::string& name)
        {
            return name == "cowsay";
        };

        options.root = true;
        options.dirs = brew.apt.dirs();
        UPDRAFT_COMPARE(PackageRunner(test::TestLoop::loop(), options, {}).refusal(install({ { "cowsay", "" } })),
                        std::string("needs-user"));
        options.root = false;
        UPDRAFT_COMPARE(PackageRunner(test::TestLoop::loop(), options, {}).refusal(install({ { "cowsay", "" } })),
                        std::string());
        UPDRAFT_COMPARE(PackageRunner(test::TestLoop::loop(), options, {}).refusal(install({ { "cowsay", "3.04" } })),
                        std::string("version"));
    }

    // One at a time: the second waits ("queued"), both finish in order, and the saved state is empty at the end.
    void commandsRunOneAtATime()
    {
#ifdef _WIN32
        UPDRAFT_SKIP(
            "the fake apt-get and dpkg are shell scripts, and apt, dnf, zypper and brew do not run on Windows");
#endif

        OsPackagesRig rig(gate({ "htop", "tmux" }));
        Target target(*rig.runner);
        CommandExecutor ex(target);
        fleet::Command command;
        fleet::Command otherCommand;
        fleet::Command nextCommand;
        command.id = "cmd-a";
        command.action = fleet::CommandAction::Packages;
        command.packages = install({ { "htop", "" } });
        otherCommand.id = "cmd-b";
        otherCommand.action = fleet::CommandAction::Packages;
        otherCommand.packages = install({ { "tmux", "3.4-1" } });
        nextCommand.id = "cmd-c";
        nextCommand.action = fleet::CommandAction::Packages;
        nextCommand.packages = install({ { "curl", "" } });

        UPDRAFT_COMPARE(ex.run(command).code, std::string("started"));
        UPDRAFT_COMPARE(ex.run(otherCommand).code, std::string("queued"));
        REQUIRE(base::Text::contains(rig.saved, "cmd-b"));

        const auto refused = ex.run(nextCommand);

        UPDRAFT_COMPARE(refused.outcome, std::string("refused"));
        UPDRAFT_COMPARE(refused.code, std::string("not-granted"));
        UPDRAFT_TRY(rig.results.size() == 2, 20000);
        UPDRAFT_COMPARE(rig.results["cmd-a"].outcome, std::string("applied"));
        UPDRAFT_COMPARE(rig.results["cmd-b"].versions["tmux"], std::string("3.4-1"));
        REQUIRE(base::Text::contains(rig.output["cmd-b"], "queued behind 1 packages command(s)"));
        UPDRAFT_TRY(base::Text::contains(rig.output["cmd-b"], "Setting up tmux (3.4-1)"), 5000);
        REQUIRE(rig.runner->idle());
        UPDRAFT_COMPARE(rig.saved, std::string());

        const std::string log = rig.apt.log();

        REQUIRE(log.find("install htop") < log.find("install tmux=3.4-1"));
    }

    void numbersAreCompared()
    {
        const auto one = [](const char* a, const char* b)
        {
            return PackageManager::compareNumbers(a, b);
        };

        REQUIRE((one("1.9", "1.10") && *one("1.9", "1.10") < 0 && *one("2.0", "1.10") > 0 && *one("1.2", "1.2") == 0));

        for (const char* odd : { "", "1.2-3", "1..2", ".1", "1.", "a", "1.2b", "2:1.0" })
        {
            REQUIRE_MESSAGE((!one(odd, "1.0") && !one("1.0", odd)), odd);
        }
    }

    // A package product follows the signed policy: "latest" refreshes first, a named version is installed exactly
    // (going back when it is older), and nothing runs outside the gates.
    void packageProductsFollowThePolicy()
    {
#ifdef _WIN32
        UPDRAFT_SKIP(
            "the fake apt-get and dpkg are shell scripts, and apt, dnf, zypper and brew do not run on Windows");
#endif

        OsPackagesRig rig(gate({ "open-vm-tools" }));
        std::vector<std::string> logs;
        std::map<std::string, std::string> settings;
        PackageProducts::Host host;

        host.log = [&](const std::string& level, const std::string&, const std::string& m)
        {
            logs.push_back(level + ": " + m);
        };

        host.setting = [&](const std::string& k)
        {
            return settings[k];
        };

        host.setSetting = [&](const std::string& k, const std::string& v)
        {
            settings[k] = v;
        };

        bool may = false;

        host.mayGoBack = [&](const ProductConfig& asked, const std::string& had, const std::string& to,
                             const GoingBack::Older& older)
        {
            REQUIRE((asked.name == "vm-tools" && older(to, had).value_or(false)));
            return may;
        };

        ProductConfig pc;
        pc.name = "vm-tools";
        pc.package = "open-vm-tools";
        PackageProducts products(*rig.runner, { pc }, rig.apt.dirs(), host);

        const auto policy = [](const std::string& stable)
        {
            return *Policy::fromJson(R"({"serial":1,"packages":{"vm-tools":{"channels":{"stable":")" + stable +
                                     R"("}}}})");
        };

        const auto ctx = [](const ProductConfig& p)
        {
            ResolveContext context;
            context.product = p.name;
            context.channel = p.channel;
            context.platform = "linux-arm64";

            return context;
        };

        base::TimePoint now = base::Time::now();

        const auto settle = [&]
        {
            UPDRAFT_TRY(!rig.runner->holdsLabel("vm-tools"), 20000);
        };

        products.apply(policy("latest"), ctx, { "outside the maintenance window", now, 240 });
        REQUIRE(rig.apt.log().empty());
        products.apply(policy("latest"), ctx, { "", now, 240 });
        settle();

        std::string log = rig.apt.log();

        REQUIRE(log.find(" update\n") < log.find("install open-vm-tools\n"));
        UPDRAFT_COMPARE(PackageJob::installed(Kind::Apt, "open-vm-tools", rig.apt.dirs()),
                        std::optional<std::string>("9.9-1"));
        products.apply(policy("latest"), ctx,
                       { "", now + std::chrono::minutes(10), 240 }); // refreshed at most every 240 minutes
        REQUIRE(!rig.runner->holdsLabel("vm-tools"));
        UPDRAFT_COMPARE(rig.apt.log(), log);

        for (int i = 0; i < 3; ++i)
        {
            products.apply(policy("9.0-1"), ctx, { "", now, 240 }); // older, and only the server says so
        }

        REQUIRE(!rig.runner->holdsLabel("vm-tools"));
        UPDRAFT_COMPARE(rig.apt.log().find("--allow-downgrades"), std::string::npos);

        const auto matches = [](const std::string& l)
        {
            return base::Text::contains(l, "needs a person");
        };

        UPDRAFT_COMPARE(std::ranges::count_if(logs, matches), std::ptrdiff_t(1));
        may = true;
        products.apply(policy("9.0-1"), ctx, { "", now, 240 }); // older: downgrades allowed
        settle();
        REQUIRE(base::Text::contains(rig.apt.log(), "--allow-downgrades install open-vm-tools=9.0-1\n"));
        UPDRAFT_COMPARE(PackageJob::installed(Kind::Apt, "open-vm-tools", rig.apt.dirs()),
                        std::optional<std::string>("9.0-1"));
        log = rig.apt.log();
        products.apply(policy("9.0-1"), ctx,
                       { "", now + std::chrono::hours(10), 240 }); // already there: at most a hold
        settle();
        UPDRAFT_COMPARE(rig.apt.log(), log);
        REQUIRE(base::Text::contains(base::Text::join(logs, "\n"), "info: open-vm-tools is at 9.0-1 (was 9.9-1)"));
        pc.installSchedule.notBefore = now + std::chrono::hours(1);

        PackageProducts later(*rig.runner, { pc }, rig.apt.dirs(), host);

        later.apply(policy("9.1-1"), ctx, { "", now, 240 });
        REQUIRE(!rig.runner->holdsLabel("vm-tools"));
    }

    // What waits behind somebody's command is asked again when its turn comes, and what was here is remembered whatever
    // the policy says.
    void aWaitingPackageIsAskedAgain()
    {
#ifdef _WIN32
        UPDRAFT_SKIP(
            "the fake apt-get and dpkg are shell scripts, and apt, dnf, zypper and brew do not run on Windows");
#endif

        OsPackagesRig rig(gate({ "open-vm-tools" }));

        rig.apt.set("state.open-vm-tools", "1.0-1\n");

        std::map<std::string, std::string> settings;
        std::vector<std::string> logs;
        PackageProducts::Host host;

        host.log = [&](const std::string&, const std::string&, const std::string& m)
        {
            logs.push_back(m);
        };

        host.setting = [&](const std::string& k)
        {
            return settings[k];
        };

        host.setSetting = [&](const std::string& k, const std::string& v)
        {
            settings[k] = v;
        };

        ProductConfig pc;
        pc.name = "vm-tools";
        pc.package = "open-vm-tools";
        PackageProducts products(*rig.runner, { pc }, rig.apt.dirs(), host);

        const auto ctx = [](const ProductConfig& p)
        {
            ResolveContext context;
            context.product = p.name;
            context.channel = p.channel;

            return context;
        };

        const auto policy = [](const std::string& packages)
        {
            return *Policy::fromJson(R"({"serial":1,"packages":{)" + packages + "}}");
        };

        products.apply(policy(""), ctx, { "outside the maintenance window", base::Time::now(), 240 });
        UPDRAFT_COMPARE(settings[PackageProducts::hadKey("vm-tools")], std::string("1.0-1"));
        rig.apt.set("mode", "hold"); // not done before the policy is looked at
        REQUIRE(rig.runner->start("cmd-1", { fleet::Packages::Op::Install, { { "open-vm-tools", "2.0-1" } } }));
        products.apply(policy(R"("vm-tools":{"channels":{"stable":"1.5-1"}})"), ctx, { "", base::Time::now(), 240 });
        REQUIRE(rig.runner->waits("vm-tools"));
        rig.apt.set("mode", "");
        UPDRAFT_TRY(rig.runner->idle(), 20000);
        UPDRAFT_COMPARE(PackageJob::installed(Kind::Apt, "open-vm-tools", rig.apt.dirs()),
                        std::optional<std::string>("2.0-1"));
        REQUIRE(base::Text::contains(base::Text::join(logs, "\n"), "goes-back"));
        UPDRAFT_COMPARE(settings[PackageProducts::hadKey("vm-tools")], std::string("2.0-1"));
    }

    // As the real tools say it (Debian 13, Fedora 45, Rocky 9, openSUSE Leap 16.1).
    void whatIsHeld()
    {
        using Names = std::set<std::string>;
        using V = std::vector<std::string>;

        const std::string dnf5 =
            "# Added by 'versionlock add' command on 2026-12-30 17:12:21\nPackage name: curl\nevr = 8.21.0-8.fc45\n";
        const std::string dnf4 =
            "curl-minimal-0:7.76.1-43.el9.*\n!bash-0:5.1-1.*\nLast metadata expiration check: 0:00\n";
        const std::string zypper =
            "\n# | Name | Type    | Repository | Comment\n--+------+---------+------------+--------\n"
            "1 | curl | package | (any)      | \n2 | vim* | package | (any)      | \n";

        REQUIRE(PackageHolds::read(Kind::Apt, "curl\nhtop\n") == Names{ "curl", "htop" });
        REQUIRE(PackageHolds::read(Kind::Dnf, dnf5) == Names{ "curl" });
        REQUIRE(PackageHolds::read(Kind::Dnf, dnf4) == Names{ "curl-minimal" });
        REQUIRE(PackageHolds::read(Kind::Zypper, zypper) == Names{ "curl" });
        REQUIRE(PackageHolds::read(Kind::Zypper, "There are no package locks defined.\n") == Names{});
        REQUIRE((!PackageHolds::read(Kind::Winget, "x") && !PackageHolds::can(Kind::Pkgman)));

        // the exact version: with a name alone dnf 4 locks every version it finds
        UPDRAFT_COMPARE(PackageHolds::hold(Kind::Dnf, { "curl", "7.76.1-43.el9" }),
                        (V{ "dnf", "-y", "versionlock", "add", "curl-7.76.1-43.el9" }));
        UPDRAFT_COMPARE(PackageHolds::hold(Kind::Apt, { "curl", "8.14.1-2" }), (V{ "apt-mark", "hold", "curl" }));
        UPDRAFT_COMPARE(PackageHolds::letGo(Kind::Zypper, "curl"), (V{ "zypper", "-n", "removelock", "curl" }));
        REQUIRE(PackageRunner::readPins(R"(["curl","-x",1])") == Names{ "curl" });
        REQUIRE((PackageRunner::readPins("").empty() && PackageRunner::readPins("{").empty()));
    }

    // What the policy pins is held, and only the agent's own holds are ever lifted.
    void aPinnedPackageIsHeld()
    {
#ifdef _WIN32
        UPDRAFT_SKIP("the fake tools are shell scripts");
#endif

        OsPackagesRig rig(gate({ "htop" }, true));

        rig.apt.withHolds();

        std::map<std::string, std::string> settings;
        std::vector<std::string> logs;
        PackageProducts::Host host;

        host.log = [&](const std::string&, const std::string&, const std::string& m)
        {
            logs.push_back(m);
        };

        host.setting = [&](const std::string& k)
        {
            return settings[k];
        };

        host.setSetting = [&](const std::string& k, const std::string& v)
        {
            settings[k] = v;
        };

        ProductConfig pc;
        pc.name = "top";
        pc.package = "htop";
        PackageProducts products(*rig.runner, { pc }, rig.apt.dirs(), host);

        const auto ctx = [](const ProductConfig& p)
        {
            ResolveContext context;
            context.product = p.name;
            context.channel = p.channel;

            return context;
        };

        base::TimePoint now = base::Time::now();

        const auto follow = [&](const std::string& version)
        {
            now += std::chrono::hours(5);
            products.apply(
                *Policy::fromJson(R"({"serial":1,"packages":{"top":{"channels":{"stable":")" + version + R"("}}}})"),
                ctx, { "", now, 240 });
            UPDRAFT_TRY(rig.runner->idle(), 20000);
        };

        follow("1.0-1");
        UPDRAFT_COMPARE(rig.apt.held(), std::string("htop\n"));
        UPDRAFT_COMPARE(rig.pins, std::string(R"(["htop"])"));
        UPDRAFT_COMPARE(rig.runner->refusal(install({ { "htop", "3.0-1" } })), std::string("pinned"));
        UPDRAFT_COMPARE(rig.runner->refusal({ Packages::Op::Remove, { { "htop", "" } } }), std::string("pinned"));

        follow("2.0-1"); // the hold gives way to the policy, and comes back
        UPDRAFT_COMPARE(PackageJob::installed(Kind::Apt, "htop", rig.apt.dirs()), std::optional<std::string>("2.0-1"));
        UPDRAFT_COMPARE(rig.apt.held(), std::string("htop\n"));

        rig.apt.set("held", ""); // somebody lifted it: the policy still decides
        follow("2.0-1");
        UPDRAFT_COMPARE(rig.apt.held(), std::string("htop\n"));

        follow("latest");
        UPDRAFT_COMPARE(rig.apt.held(), std::string());
        UPDRAFT_COMPARE(rig.pins, std::string());

        rig.apt.set("held", "htop\n"); // a person's own
        follow("9.99-1");
        UPDRAFT_COMPARE(rig.apt.held(), std::string("htop\n"));
        UPDRAFT_COMPARE(rig.pins, std::string());
        REQUIRE(base::Text::contains(base::Text::join(logs, "\n"), "held-here"));
        UPDRAFT_COMPARE(PackageJob::installed(Kind::Apt, "htop", rig.apt.dirs()), std::optional<std::string>("9.9-1"));

        rig.apt.set("held", "");
        follow("9.9-1"); // already there: only the hold is set
        UPDRAFT_COMPARE(rig.apt.held(), std::string("htop\n"));
        products.setProducts({});
        follow("9.9-1"); // it isn't the policy's any more
        UPDRAFT_COMPARE(rig.apt.held(), std::string());
    }

    // pkgman has no dry run: it is asked, told no, and only then told to remove. Its default is yes, and at the end of
    // its input it asks without end, as the real one does (Haiku R1/beta6).
    void haikuAsksFirst()
    {
#ifdef _WIN32
        UPDRAFT_SKIP("the fake tools are shell scripts");
#endif

        FakeApt apt;
        const std::string at = apt.dirs().front();

        apt.tool("pkgman",
                 "cd " + at +
                     "\n"
                     "if [ $1 = search ]; then\n"
                     "  [ -f here.$6 ] || { echo 'No matching packages found.'; exit 0; }\n"
                     "  printf 'Repository  Name  Version  Arch\\n-----\\n<system>    %s  1.8-1  x86_64\\n' $6\n"
                     "  exit 0\nfi\n"
                     "[ $2 = -y ] && { shift 2; for a; do rm here.$a; done; exit 0; }\n"
                     "shift; [ -f loop ] && exec yes 'Please select a solution'\n"
                     "echo 'The following changes will be made:'; echo '  in system:'\n"
                     "[ $1 = oniguruma ] && [ -z \"$2\" ] && echo '    uninstall package jq-1.8-1'\n"
                     "for a; do echo \"    uninstall package $a-6.9.8-1\"; done\n"
                     "printf 'Continue? [yes/no] (yes) : '\n"
                     "read said; [ \"$said\" = no ] && exit 1\nrm here.*\n");
        apt.set("here.jq", "");
        apt.set("here.oniguruma", "");

        PackageJob::Options options;
        options.kind = Kind::Pkgman;
        options.dirs = apt.dirs();
        options.timeoutMs = 20000;

        const auto remove = [&](const std::vector<updraft::fleet::PackageRef>& what)
        {
            return PackageJob::run({ Packages::Op::Remove, what }, options);
        };

        const auto isHere = [&](const std::string& name)
        {
            return std::filesystem::exists(at + "/here." + name);
        };

        auto result = remove({ { "oniguruma", "" } });

        UPDRAFT_COMPARE(result.code, std::string("takes-along"));
        UPDRAFT_COMPARE(result.detail, std::string("jq"));
        REQUIRE((isHere("jq") && isHere("oniguruma")));

        apt.set("loop", "");
        result = remove({ { "jq", "" } });
        UPDRAFT_COMPARE(result.code, std::string("output"));
        REQUIRE(isHere("jq"));
        std::filesystem::remove(at + "/loop");

        result = remove({ { "jq", "" } });
        UPDRAFT_COMPARE(result.outcome, std::string("applied"));
        REQUIRE((!isHere("jq") && isHere("oniguruma")));
    }

    // As pkgman of Haiku R1/beta6 says it.
    void whatWouldGoAlongOnHaiku()
    {
        using Names = std::set<std::string>;

        const std::string head = "The following changes will be made:\n  in system:\n";
        const std::string jq = "    uninstall package jq-1.8.1-1\n";
        const std::string ask = "Continue? [yes/no] (yes) : ";
        const std::string both = head + jq + "    uninstall package oniguruma-6.9.8-1\n" + ask;

        const auto also = [](const std::string& text)
        {
            return RemovalPreview::alongside(Kind::Pkgman, text, "", { "oniguruma" });
        };

        REQUIRE(also(both) == Names{ "jq" });
        REQUIRE(also(head + "    uninstall package webpositive-r1~beta6_hrev59866_79-1\n" + ask) ==
                Names{ "webpositive" });

        for (const std::string& odd :
             {
                 std::string(), head + ask, head + jq, jq + ask, both + "\n",
                 head + jq + "    install package jq-1.9-1 from repository HaikuPorts\n" + ask,
                 head + "    uninstall package jq\n" + ask, head + "    uninstall package -1\n" + ask,
                 "The following changes will be made:\n  in home:\n" + jq + ask
             })
        {
            REQUIRE_MESSAGE(!also(odd), odd);
        }

        REQUIRE(RemovalPreview::ask(Kind::Pkgman, { "jq" }) == PackageManager::Argv{ "pkgman", "uninstall", "jq" });
        REQUIRE(RemovalPreview::answer(Kind::Pkgman).starts_with("no\n"));
        REQUIRE(RemovalPreview::answer(Kind::Apt).empty());
        REQUIRE((RemovalPreview::answered(Kind::Pkgman, 1) && !RemovalPreview::answered(Kind::Pkgman, 0)));
    }

    // A removal that comes to nothing leaves the hold; one that succeeds leaves none.
    void aHoldComesBackAfterAFailure()
    {
#ifdef _WIN32
        UPDRAFT_SKIP("the fake tools are shell scripts");
#endif

        FakeApt apt;

        apt.withHolds();
        apt.set("held", "htop\n");
        apt.set("state.htop", "1.0-1\n");

        PackageJob::Options options;
        options.kind = Kind::Apt;
        options.dirs = apt.dirs();
        options.timeoutMs = 20000;

        const Packages remove
        {
            Packages::Op::Remove,
            { { "htop", "" } }
        };

        UPDRAFT_COMPARE(PackageJob::run(remove, options).code, std::string("held-here"));
        options.ours = options.pin = { "htop" };
        apt.set("needs.htop", "other\n");

        auto result = PackageJob::run(remove, options);

        UPDRAFT_COMPARE(result.code, std::string("takes-along"));
        REQUIRE((result.held && result.held->contains("htop")));
        UPDRAFT_COMPARE(apt.held(), std::string("htop\n"));
        apt.set("needs.htop", "");
        result = PackageJob::run(remove, options);
        UPDRAFT_COMPARE(result.outcome, std::string("applied"));
        REQUIRE((result.held && result.held->empty()));
        UPDRAFT_COMPARE(apt.held(), std::string());
    }

    // Whether a person has to allow it depends on the epoch, and an rpm before 4.16 doesn't look at that.
    void epochsAreCompared()
    {
        const auto lacks = [](const char* a, const char* b)
        {
            return PackageManager::lacksEpoch(Kind::Dnf, a, b);
        };

        const auto epochs = [](const char* a, const char* b)
        {
            return PackageManager::compareEpochs(Kind::Dnf, a, b);
        };

        REQUIRE((lacks("23.0.6-1", "3:24.0.7-1") && !lacks("3:23.0.6-1", "3:24.0.7-1") && !lacks("3:1.0-1", "2.0-1") &&
                 !lacks("1.0-1", "0:2.0-1")));
        REQUIRE((!PackageManager::lacksEpoch(Kind::Apt, "1.0-1", "1:1.0-1") &&
                 !PackageManager::compareEpochs(Kind::Apt, "1:1", "2:1")));
        REQUIRE((epochs("10:1.0-1", "9:2.0-1") > 0 && epochs("3:1.0-1", "3:2.0-1") == 0 &&
                 epochs("1.0-1", "2.0-1") == 0 && epochs("1:1.0-1", "2.0-1") > 0 && !epochs("x:1", "1:1")));
        UPDRAFT_COMPARE(PackageManager::afterEpoch(Kind::Dnf, "3:24.0.7-1"), std::string("24.0.7-1"));
        UPDRAFT_COMPARE(PackageManager::afterEpoch(Kind::Apt, "3:24.0.7-1"), std::string("3:24.0.7-1"));
        UPDRAFT_COMPARE(PackageJob::older(Kind::Dnf, "23.0.6-1", "3:24.0.7-1", { "/nowhere" }), std::optional<bool>());
        UPDRAFT_COMPARE(PackageJob::older(Kind::Dnf, "2:9.0-1", "3:1.0-1", { "/nowhere" }), std::optional<bool>(true));
    }

    // A failed health check goes back to the version before and is not tried again; a version the repositories no
    // longer have is reported as rollback-unavailable.
    void aFailedHealthCheckRollsBack()
    {
#ifdef _WIN32
        UPDRAFT_SKIP(
            "the fake apt-get and dpkg are shell scripts, and apt, dnf, zypper and brew do not run on Windows");
#endif

        OsPackagesRig rig(gate({ "open-vm-tools" }));

        rig.apt.set("state.open-vm-tools", "1.0-1\n");
        rig.apt.tool("health", "exit $(cat " + rig.apt.path("healthrc") + " 2>/dev/null || echo 0)\n");
        rig.apt.set("healthrc", "3");

        std::vector<std::string> logs;
        std::map<std::string, std::string> settings;
        PackageProducts::Host host;

        host.log = [&](const std::string& level, const std::string&, const std::string& m)
        {
            logs.push_back(level + ": " + m);
        };

        host.setting = [&](const std::string& k)
        {
            return settings[k];
        };

        host.setSetting = [&](const std::string& k, const std::string& v)
        {
            settings[k] = v;
        };

        ProductConfig pc;
        pc.name = "vm-tools";
        pc.package = "open-vm-tools";
        pc.healthCheck = { rig.apt.path("health") };
        PackageProducts products(*rig.runner, { pc }, rig.apt.dirs(), host);
        const Policy policy =
            *Policy::fromJson(R"({"serial":1,"packages":{"vm-tools":{"channels":{"stable":"2.0-1"}}}})");

        const auto ctx = [](const ProductConfig& p)
        {
            ResolveContext context;
            context.product = p.name;
            context.channel = p.channel;

            return context;
        };

        const base::TimePoint now = base::Time::now();

        products.apply(policy, ctx, { "", now, 240 });
        UPDRAFT_TRY(base::Text::contains(base::Text::join(logs, "\n"), "rolled back open-vm-tools to 1.0-1"), 20000);
        REQUIRE(base::Text::contains(rig.apt.log(), "--allow-downgrades install open-vm-tools=1.0-1\n"));
        UPDRAFT_COMPARE(PackageJob::installed(Kind::Apt, "open-vm-tools", rig.apt.dirs()),
                        std::optional<std::string>("1.0-1"));
        UPDRAFT_COMPARE(settings[PackageProducts::badKey("vm-tools")], std::string("2.0-1"));

        const std::string log = rig.apt.log();

        products.apply(policy, ctx, { "", now + std::chrono::hours(48), 240 }); // the bad target is not tried again
        REQUIRE(!rig.runner->holdsLabel("vm-tools"));
        UPDRAFT_COMPARE(rig.apt.log(), log);

        // the same with the old version gone from the repositories
        const Policy next =
            *Policy::fromJson(R"({"serial":2,"packages":{"vm-tools":{"channels":{"stable":"3.0-1"}}}})");

        rig.apt.set("gone.1.0-1", "");
        logs.clear();
        products.apply(next, ctx, { "", now, 240 });
        UPDRAFT_TRY(
            base::Text::contains(base::Text::join(logs, "\n"), "error: rollback-unavailable: open-vm-tools 1.0-1"),
            20000);
        UPDRAFT_COMPARE(PackageJob::installed(Kind::Apt, "open-vm-tools", rig.apt.dirs()),
                        std::optional<std::string>("3.0-1"));
    }

    // After a restart: what was waiting runs, the one that was running is failed (interrupted), a bad entry is refused.
    void aSavedQueueResumes()
    {
#ifdef _WIN32
        UPDRAFT_SKIP(
            "the fake apt-get and dpkg are shell scripts, and apt, dnf, zypper and brew do not run on Windows");
#endif

        OsPackagesRig rig(gate({ "htop" }));

        rig.runner->resume(
            R"({"running":"cmd-1","waiting":[{"id":"cmd-2","packages":{"op":"install","packages":[{"name":"htop"}]}},)"
            R"({"id":"cmd-3","packages":{"op":"install","packages":[{"name":"-rf"}]}},)"
            R"({"id":"cmd-4","packages":{"op":"install","packages":[{"name":"curl"}]}}]})");
        UPDRAFT_COMPARE(rig.results["cmd-1"].code, std::string("interrupted"));
        UPDRAFT_COMPARE(rig.results["cmd-3"].outcome, std::string("refused"));
        UPDRAFT_COMPARE(rig.results["cmd-4"].code, std::string("not-granted"));
        UPDRAFT_TRY(rig.results.count("cmd-2") == 1, 20000);
        UPDRAFT_COMPARE(rig.results["cmd-2"].outcome, std::string("applied"));

        std::vector<std::string> ids;

        const auto each = [&](const std::string& id)
        {
            ids.push_back(id);
        };

        PackageRunner::abandon(R"({"running":"x","waiting":[{"id":"y"},{"id":""}]})", each);
        UPDRAFT_COMPARE(ids, (std::vector<std::string>{ "x", "y" }));
    }

    // SYSTEM has no winget alias: the newest App Installer folder that holds winget.exe is used
    void wingetIsFoundInTheAppInstallerFolder()
    {
        UPDRAFT_COMPARE(
            PackageManager::appInstallerVersion("Microsoft.DesktopAppInstaller_1.25.390.0_arm64__8wekyb3d8bbwe"),
            (std::vector<int>{ 1, 25, 390, 0 }));
        REQUIRE(
            PackageManager::appInstallerVersion("Microsoft.DesktopAppInstaller_1.x.0_arm64__8wekyb3d8bbwe").empty());
        REQUIRE(PackageManager::appInstallerVersion("Contoso.DesktopAppInstaller_1.2.0_arm64__8wekyb3d8bbwe").empty());
        REQUIRE(
            PackageManager::appInstallerVersion("Microsoft.DesktopAppInstaller_1.2.0_arm64__otherpublisher").empty());

        const base::ScratchDir dir;
        const std::string apps = dir.path();

        REQUIRE(::updraft::test::writeFile(
            apps + "/Microsoft.DesktopAppInstaller_1.9.0.0_arm64__8wekyb3d8bbwe/winget.exe", "old"));
        REQUIRE(::updraft::test::writeFile(
            apps + "/Microsoft.DesktopAppInstaller_1.25.390.0_arm64__8wekyb3d8bbwe/winget.exe", "new"));
        REQUIRE(::updraft::test::Dir().mkpath(
            apps + "/Microsoft.DesktopAppInstaller_1.30.0.0_arm64__8wekyb3d8bbwe")); // no winget.exe
        REQUIRE(PackageManager::appInstallerDir(apps).ends_with(
            "Microsoft.DesktopAppInstaller_1.25.390.0_arm64__8wekyb3d8bbwe"));
        UPDRAFT_COMPARE(PackageManager::appInstallerDir(apps + "/absent"), std::string());
    }
};

UPDRAFT_CASE(TstOsPackages, argumentLists)
UPDRAFT_CASE(TstOsPackages, installedVersionsFromEachTool)
UPDRAFT_CASE(TstOsPackages, systemToolsComeOnlyFromSystemFolders)
UPDRAFT_CASE(TstOsPackages, detectsTheManager)
UPDRAFT_CASE(TstOsPackages, aJobJudgesByWhatIsInstalled)
UPDRAFT_CASE(TstOsPackages, whatWouldGoAlong)
UPDRAFT_CASE(TstOsPackages, aRemovalTakesNothingAlong)
UPDRAFT_CASE(TstOsPackages, anUpgradeSaysWhatIsLeft)
UPDRAFT_CASE(TstOsPackages, aNamedUpdateInstallsNothingNew)
UPDRAFT_CASE(TstOsPackages, wingetUpdatesOneByOne)
UPDRAFT_CASE(TstOsPackages, whatSoftwareupdateSays)
UPDRAFT_CASE(TstOsPackages, aMacInstallsWhatNeedsNoRestart)
UPDRAFT_CASE(TstOsPackages, whatWindowsUpdateSays)
UPDRAFT_CASE(TstOsPackages, aWindowsUpdateIsJudgedByItsLastLine)
UPDRAFT_CASE(TstOsPackages, whatHoldsSay)
UPDRAFT_CASE(TstOsPackages, holdsAreKeptAndEnd)
UPDRAFT_CASE(TstOsPackages, windowsUpdatesAreHeldAndLetGo)
UPDRAFT_CASE(TstOsPackages, systemUpdatesHaveTheirOwnGate)
#ifdef _WIN32
UPDRAFT_CASE(TstOsPackages, powerShellAcceptsTheScripts)
UPDRAFT_CASE(TstOsPackages, theRealWaitingCountIsUnderstood)
UPDRAFT_CASE(TstOsPackages, thePauseLeavesOtherPeoplesSettingsAlone)
#endif
UPDRAFT_CASE(TstOsPackages, aRealUpgrade)
UPDRAFT_CASE(TstOsPackages, aRealRemoval)
UPDRAFT_CASE(TstOsPackages, aJobNamesTheToolsFailure)
UPDRAFT_CASE(TstOsPackages, theOwnersGate)
UPDRAFT_CASE(TstOsPackages, commandsRunOneAtATime)
UPDRAFT_CASE(TstOsPackages, aSavedQueueResumes)
UPDRAFT_CASE(TstOsPackages, wingetIsFoundInTheAppInstallerFolder)
UPDRAFT_CASE(TstOsPackages, packageProductsFollowThePolicy)
UPDRAFT_CASE(TstOsPackages, aWaitingPackageIsAskedAgain)
UPDRAFT_CASE(TstOsPackages, whatIsHeld)
UPDRAFT_CASE(TstOsPackages, aPinnedPackageIsHeld)
UPDRAFT_CASE(TstOsPackages, haikuAsksFirst)
UPDRAFT_CASE(TstOsPackages, whatWouldGoAlongOnHaiku)
UPDRAFT_CASE(TstOsPackages, aHoldComesBackAfterAFailure)
UPDRAFT_CASE(TstOsPackages, epochsAreCompared)
UPDRAFT_CASE(TstOsPackages, aFailedHealthCheckRollsBack)
UPDRAFT_CASE(TstOsPackages, numbersAreCompared)
