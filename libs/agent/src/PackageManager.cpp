#include "updraft/agent/PackageManager.h"

#include "Backend.h"
#include "updraft/agent/ExternalInstaller.h"
#include "updraft/agent/PostureFact.h"
#include "updraft/agent/PostureParser.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <filesystem>

namespace updraft::agent
{

using Kind = PackageManager::Kind;
using Argv = PackageManager::Argv;
using base::Text;

namespace
{

const Backend kBackends[] =
{
    {
        Kind::Apt,
        "apt",
        "apt-get",
        true,
        true
    },
    {
        Kind::Dnf,
        "dnf",
        "dnf",
        true,
        true
    },
    {
        Kind::Zypper,
        "zypper",
        "zypper",
        true,
        true
    },
    {
        Kind::Yum,
        "yum",
        "yum",
        true,
        true
    },
    {
        Kind::Brew,
        "brew",
        "brew",
        false,
        false
    },
    {
        Kind::Winget,
        "winget",
        "winget",
        false,
        true
    },
    {
        Kind::Pkgman,
        "pkgman",
        "pkgman",
        true,
        false
    }, // Haiku
};

const Backend& backend(Kind k)
{
    auto hasKind = [k](const Backend& b)
    {
        return b.kind == k;
    };

    return *std::find_if(std::begin(kBackends), std::end(kBackends), std::move(hasKind));
}

const Argv kAptLock = { "-o", "DPkg::Lock::Timeout=300" };
// nobody is there to answer: the owner's edited configuration files stay
const Argv kKeepConfig = { "-o", "Dpkg::Options::=--force-confdef", "-o", "Dpkg::Options::=--force-confold" };

}

bool PackageManager::rpmFamily(Kind k)
{
    return k == Kind::Dnf || k == Kind::Yum || k == Kind::Zypper;
}

// name=version (apt, zypper), name-version (dnf, yum), or the name alone.
std::string PackageManager::spec(Kind k, const fleet::PackageRef& r)
{
    if (r.version.empty())
    {
        return r.name;
    }

    return r.name + (k == Kind::Dnf || k == Kind::Yum ? "-" : "=") + r.version;
}

Argv PackageManager::withRefs(Argv head, Kind k, const std::vector<fleet::PackageRef>& refs)
{
    for (const auto& r : refs)
    {
        head.push_back(k == Kind::Winget ? r.name : spec(k, r));
    }

    return head;
}

// Rows of "<system>    bash  5.3.015-1  x86_64" below a heading, or "No matching packages found."
std::optional<std::string> PackageManager::pkgmanVersion(const std::string& output, const std::string& name)
{
    if (output.starts_with("No matching packages"))
    {
        return std::string();
    }

    if (!output.starts_with("Repository "))
    {
        return std::nullopt;
    }

    for (const std::string& line : Text::split(output, '\n'))
    {
        const Argv words = base::Process::splitCommand(line);
        if (words.size() == 4 && words[0] == "<system>" && words[1] == name)
        {
            return words[2];
        }
    }

    return std::string();
}

std::string PackageManager::name(Kind k)
{
    return backend(k).name;
}

std::optional<Kind> PackageManager::fromName(std::string_view name)
{
    for (const Backend& b : kBackends)
    {
        if (name == b.name)
        {
            return b.kind;
        }
    }

    return std::nullopt;
}

std::vector<std::string> PackageManager::toolDirs(Kind k, const std::vector<std::string>& override)
{
    if (!override.empty())
    {
        return override;
    }

#ifdef _WIN32
    (void)k;

    // The agent runs as SYSTEM, whose profile has no winget alias: the App Installer package's own folder first
    std::vector<std::string> dirs;

    const std::string installer = appInstallerDir(base::Environment::system().value("ProgramFiles") + "\\WindowsApps");
    if (!installer.empty())
    {
        dirs.push_back(installer);
    }

    dirs.push_back(base::Environment::system().value("LOCALAPPDATA") + "\\Microsoft\\WindowsApps");
    return dirs;
#else
    if (k == Kind::Brew)
    {
        return { "/opt/homebrew/bin", "/usr/local/bin", "/home/linuxbrew/.linuxbrew/bin", "/usr/bin", "/bin" };
    }

    return { "/usr/bin", "/bin", "/usr/sbin", "/sbin" };
#endif
}

// The newest Microsoft.DesktopAppInstaller_<version>_<arch>__8wekyb3d8bbwe folder holding winget.exe; "" when none.
std::string PackageManager::appInstallerDir(const std::string& windowsApps)
{
    std::string best;

    std::vector<int> bestVersion;
    std::error_code ec;
    for (std::filesystem::directory_iterator it(base::Fs::path(windowsApps), ec), end; !ec && it != end;
         it.increment(ec))
    {
        const std::string name = base::Fs::utf8(it->path().filename());
        const auto version = appInstallerVersion(name);

        if (version.empty() || !base::Fs::existsAny(base::Fs::utf8(it->path() / "winget.exe")))
        {
            continue;
        }

        if (version > bestVersion)
        {
            bestVersion = version;
            best = base::Fs::utf8(it->path());
        }
    }

    return best;
}

// "Microsoft.DesktopAppInstaller_1.25.390.0_arm64__8wekyb3d8bbwe" -> {1, 25, 390, 0}; empty for any other name
std::vector<int> PackageManager::appInstallerVersion(const std::string& folder)
{
    static const std::string kPrefix = "Microsoft.DesktopAppInstaller_";

    if (!folder.starts_with(kPrefix) || !folder.ends_with("__8wekyb3d8bbwe"))
    {
        return {};
    }

    const std::string rest = folder.substr(kPrefix.size());
    std::vector<int> list;

    for (const std::string& part : Text::split(rest.substr(0, rest.find('_')), '.'))
    {
        const auto matches = [](char c)
        {
            return c >= '0' && c <= '9';
        };

        if (part.empty() || part.size() > 9 || !std::ranges::all_of(part, matches))
        {
            return {};
        }

        list.push_back(std::stoi(part));
    }

    return list;
}

std::string PackageManager::find(const std::string& tool, const std::vector<std::string>& dirs)
{
#ifdef _WIN32
    const std::string exe = tool + ".exe";
#else
    const std::string& exe = tool;
#endif

    for (const std::string& d : dirs)
    {
        const std::string candidate = base::Fs::utf8(base::Fs::path(d) / exe);
        if (!d.empty() && !base::Process::findExecutable(candidate).empty())
        {
            return candidate;
        }
    }

    return {};
}

std::optional<Kind> PackageManager::detect(const std::string& choice, const std::vector<std::string>& dirs)
{
    if (choice != "auto")
    {
        const auto name = fromName(choice);

        return name && !find(backend(*name).tool, toolDirs(*name, dirs)).empty() ? name : std::nullopt;
    }

    for (const Backend& b : kBackends)
    {
        if (!find(b.tool, toolDirs(b.kind, dirs)).empty())
        {
            return b.kind;
        }
    }

    return std::nullopt;
}

bool PackageManager::needsRoot(Kind k)
{
    return backend(k).root;
}

bool PackageManager::refusesRoot(Kind k)
{
    return k == Kind::Brew;
}

bool PackageManager::takesVersions(Kind k)
{
    return backend(k).versions;
}

Argv PackageManager::install(Kind k, const std::vector<fleet::PackageRef>& refs, bool downgrade)
{
    switch (k)
    {
    case Kind::Apt:
    {
        Argv argv = { "apt-get", "-y", "-q" };

        argv.insert(argv.end(), kAptLock.begin(), kAptLock.end());

        argv.insert(argv.end(), kKeepConfig.begin(), kKeepConfig.end());

        if (downgrade)
        {
            argv.push_back("--allow-downgrades");
        }

        argv.push_back("install");
        return withRefs(argv, k, refs);
    }
    case Kind::Dnf:
    case Kind::Yum:
        return withRefs({ backend(k).tool, "-y", downgrade ? "downgrade" : "install" }, k, refs);
    case Kind::Zypper:
        return withRefs(
            downgrade ? Argv{ "zypper", "-n", "install", "--oldpackage" } : Argv{ "zypper", "-n", "install" }, k, refs);
    case Kind::Brew:
        return withRefs({ "brew", "install" }, k, refs);
    case Kind::Pkgman:
        return withRefs({ "pkgman", "install", "-y" }, k, refs);
    case Kind::Winget:
    {
        // the grant is the consent: unattended winget must accept the package and source agreements.
        // Machine-wide, for every user: the agent runs as SYSTEM, whose own profile no one logs on to. The community
        // source only: an id the Microsoft Store also lists is otherwise refused as ambiguous.
        Argv argv =
        {
            "winget", "install", "--exact", "--silent", "--disable-interactivity", "--accept-package-agreements",
            "--accept-source-agreements", "--scope", "machine", "--source", "winget", "--id",
            refs.empty() ? std::string() : refs[0].name
        };

        if (!refs.empty() && !refs[0].version.empty())
        {
            argv.insert(argv.end(), { "--version", refs[0].version });
        }

        return argv;
    }
    }

    return {};
}

Argv PackageManager::remove(Kind k, const std::vector<fleet::PackageRef>& refs)
{
    std::vector<fleet::PackageRef> names;

    for (const auto& r : refs)
    {
        names.push_back({ r.name, {} });
    }

    switch (k)
    {
    case Kind::Apt:
    {
        Argv argv = { "apt-get", "-y", "-q" };

        argv.insert(argv.end(), kAptLock.begin(), kAptLock.end());
        argv.push_back("remove");
        return withRefs(argv, k, names);
    }
    case Kind::Dnf:
    case Kind::Yum:
        // as apt does: what nobody needs any more stays, because nobody saw that it would go
        return withRefs({ backend(k).tool, "-y", "--setopt=clean_requirements_on_remove=False", "remove" }, k, names);
    case Kind::Zypper:
        return withRefs({ "zypper", "-n", "remove" }, k, names);
    case Kind::Brew:
        return withRefs({ "brew", "uninstall" }, k, names);
    case Kind::Pkgman:
        return withRefs({ "pkgman", "uninstall", "-y" }, k, names);
    case Kind::Winget:
        return
        {
            "winget", "uninstall", "--exact", "--silent", "--disable-interactivity", "--accept-source-agreements",
            "--id", names.empty() ? std::string() : names[0].name
        };
    }

    return {};
}

Argv PackageManager::refresh(Kind k)
{
    switch (k)
    {
    case Kind::Apt:
        return { "apt-get", "-q", "-o", "DPkg::Lock::Timeout=300", "update" };
    case Kind::Dnf:
    case Kind::Yum:
        return { backend(k).tool, "-y", "makecache" };
    case Kind::Zypper:
        return { "zypper", "-n", "refresh" };
    case Kind::Brew:
        return { "brew", "update" };
    case Kind::Pkgman:
        return { "pkgman", "refresh" };
    case Kind::Winget:
        return { "winget", "source", "update", "--disable-interactivity" };
    }

    return {};
}

PackageManager::WingetSays PackageManager::wingetSays(int exitCode)
{
    if (exitCode == int(0x8A150014))
    {
        return WingetSays::NotInstalled; // no installed package matches
    }

    return exitCode == int(0x8A15002B) ? WingetSays::Newest : WingetSays::Other; // no applicable update
}

Argv PackageManager::upgrade(Kind k, const std::vector<fleet::PackageRef>& refs)
{
    switch (k)
    {
    case Kind::Apt:
    {
        Argv argv = { "apt-get", "-y", "-q" };

        argv.insert(argv.end(), kAptLock.begin(), kAptLock.end());

        argv.insert(argv.end(), kKeepConfig.begin(), kKeepConfig.end());

        const Argv what = refs.empty() ? Argv{ "--with-new-pkgs", "upgrade" } : Argv{ "--only-upgrade", "install" };

        argv.insert(argv.end(), what.begin(), what.end());
        return withRefs(argv, k, refs);
    }
    case Kind::Dnf:
    case Kind::Yum:
        return withRefs({ backend(k).tool, "-y", "upgrade" }, k, refs);
    case Kind::Zypper:
        return withRefs({ "zypper", "-n", "update" }, k, refs);
    case Kind::Brew:
        return withRefs({ "brew", "upgrade", "--formula" }, k, refs);
    case Kind::Pkgman:
        return withRefs({ "pkgman", "update", "-y" }, k, refs);
    case Kind::Winget:
    {
        // machine-wide and from the community source, as install does; never --allow-reboot
        Argv argv =
        {
            "winget", "upgrade", "--silent", "--disable-interactivity", "--accept-package-agreements",
            "--accept-source-agreements", "--scope", "machine", "--source", "winget"
        };

        const Argv what = refs.empty() ? Argv{ "--all" } : Argv{ "--exact", "--id", refs[0].name };

        argv.insert(argv.end(), what.begin(), what.end());
        return argv;
    }
    }

    return {};
}

Argv PackageManager::waiting(Kind k)
{
    if (k == Kind::Apt)
    {
        return { "apt-get", "-s", "-o", "Debug::NoLocking=1", "dist-upgrade" };
    }

    if (k == Kind::Dnf)
    {
        return { "dnf", "-C", "check-update" };
    }

    return {};
}

std::optional<int> PackageManager::waitingFrom(Kind k, const std::string& output, int exitCode)
{
    if (k != Kind::Dnf && (k != Kind::Apt || exitCode != 0))
    {
        return std::nullopt;
    }

    const PostureFact fact =
        k == Kind::Dnf ? PostureParser::dnfCheckUpdate(exitCode, output) : PostureParser::aptSimulation(output);

    return fact.known() && fact.value.isNumber() ? std::optional(int(fact.value.asNumber())) : std::nullopt;
}

bool PackageManager::succeeded(Kind k, int exitCode)
{
    return exitCode == 0 || (k == Kind::Zypper && (exitCode == 102 || exitCode == 103));
}

Argv PackageManager::query(Kind k, const std::string& name)
{
    if (k == Kind::Apt)
    {
        return { "dpkg-query", "-W", "-f=${Status}|${Version}", name };
    }

    if (rpmFamily(k))
    {
        return { "rpm", "-q", "--qf", "%{EPOCH}:%{VERSION}-%{RELEASE}", name };
    }

    if (k == Kind::Brew)
    {
        return { "brew", "list", "--versions", name };
    }

    if (k == Kind::Pkgman)
    {
        return { "pkgman", "search", "-i", "-D", "-s", "name", name };
    }

    return {};
}

std::optional<std::string> PackageManager::versionFrom(Kind k, const std::string& output, int exitCode,
                                                       const std::string& name)
{
    const std::string out = Text::trimmed(output);

    if (k == Kind::Winget)
    {
        return std::nullopt;
    }

    if (exitCode != 0)
    {
        return std::string(); // not installed (the tools say so with an exit code)
    }

    if (k == Kind::Apt)
    {
        const std::size_t bar = out.find('|');

        if (bar == std::string::npos)
        {
            return std::nullopt;
        }

        return out.substr(0, bar).ends_with(" installed") ? out.substr(bar + 1) : std::string();
    }

    if (rpmFamily(k))
    {
        return out.starts_with("(none):") ? out.substr(7) : out;
    }

    if (k == Kind::Pkgman)
    {
        return pkgmanVersion(out, name);
    }

    const std::size_t space = out.find_last_of(' '); // brew: "cowsay 3.04_1" (the newest last)

    return space == std::string::npos ? std::string() : out.substr(space + 1);
}

bool PackageManager::lacksEpoch(Kind k, const std::string& a, const std::string& b)
{
    return rpmFamily(k) && !Text::contains(a, ":") && Text::contains(b, ":") && !b.starts_with("0:");
}

std::optional<int> PackageManager::compareEpochs(Kind k, const std::string& a, const std::string& b)
{
    if (!rpmFamily(k))
    {
        return std::nullopt;
    }

    std::int64_t x = 0;
    std::int64_t y = 0;

    const auto read = [](const std::string& v, std::int64_t* n)
    {
        const auto colon = v.find(':');

        return colon == std::string::npos || Text::toInt64(v.substr(0, colon), n);
    };

    if (!read(a, &x) || !read(b, &y))
    {
        return std::nullopt;
    }

    return x == y ? 0 : x < y ? -1 : 1;
}

std::string PackageManager::afterEpoch(Kind k, const std::string& version)
{
    const auto colon = rpmFamily(k) ? version.find(':') : std::string::npos;

    return colon == std::string::npos ? version : version.substr(colon + 1);
}

Argv PackageManager::compare(Kind k, const std::string& a, const std::string& b)
{
    if (k == Kind::Apt)
    {
        return { "dpkg", "--compare-versions", a, "lt", b };
    }

    // the versions are plain words (fleet::Packages::validVersion): no quote can end the Lua string
    if (rpmFamily(k))
    {
        return { "rpm", "--eval", "%{lua: print(rpm.vercmp(\"" + a + "\", \"" + b + "\"))}" };
    }

    return {};
}

std::optional<int> PackageManager::compareFrom(Kind k, const std::string& output, int exitCode)
{
    if (k == Kind::Apt)
    {
        return exitCode == 0 ? -1 : exitCode == 1 ? std::optional(1) : std::nullopt; // "a lt b": 1 = not less
    }

    const std::string out = Text::trimmed(output);

    if (exitCode != 0 || (out != "-1" && out != "0" && out != "1"))
    {
        return std::nullopt;
    }

    return std::stoi(out);
}

std::optional<int> PackageManager::compareNumbers(const std::string& a, const std::string& b)
{
    const auto parts = Text::split(a, '.');
    const auto otherParts = Text::split(b, '.');
    for (std::size_t i = 0; i < std::max(parts.size(), otherParts.size()); ++i)
    {
        std::int64_t m = 0;
        std::int64_t n = 0;

        if ((i < parts.size() && !Text::toInt64(parts[i], &m)) ||
            (i < otherParts.size() && !Text::toInt64(otherParts[i], &n)) || m < 0 || n < 0)
        {
            return std::nullopt;
        }

        if (m != n)
        {
            return m < n ? -1 : 1;
        }
    }

    return 0;
}

bool PackageManager::sameVersion(const std::string& installed, const std::string& wanted)
{
    if (installed == wanted)
    {
        return true;
    }

    const std::size_t colon = installed.find(':');

    return colon != std::string::npos && wanted.find(':') == std::string::npos && installed.substr(colon + 1) == wanted;
}

base::Environment PackageManager::environment(Kind k)
{
#ifdef _WIN32
    base::Environment env = ExternalInstaller::cleanEnvironment("windows");

    env.insert("PATH", env.value("PATH") + ";" + toolDirs(k).front());
#else
    base::Environment env = ExternalInstaller::cleanEnvironment("linux");

    env.insert("PATH", base::Text::join(toolDirs(k), ":"));
#endif

    if (k == Kind::Apt)
    {
        env.insert("DEBIAN_FRONTEND", "noninteractive");
    }

    if (k == Kind::Brew)
    {
        env.insert("HOMEBREW_NO_AUTO_UPDATE", "1");
    }

    return env;
}

} // namespace updraft::agent
