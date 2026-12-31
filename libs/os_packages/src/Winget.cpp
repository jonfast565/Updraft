#include "updraft/os_packages/Winget.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <filesystem>

namespace updraft::os_packages
{

using base::Text;
using Argv = PackageManager::Argv;

// The agent runs as SYSTEM, whose profile has no winget alias: the App Installer package's own folder first.
std::vector<std::string> Winget::ownFolders() const
{
#ifdef _WIN32
    std::vector<std::string> dirs;

    const std::string installer = appInstallerDir(base::Environment::system().value("ProgramFiles") + "\\WindowsApps");
    if (!installer.empty())
    {
        dirs.push_back(installer);
    }

    dirs.push_back(base::Environment::system().value("LOCALAPPDATA") + "\\Microsoft\\WindowsApps");
    return dirs;
#else
    return PackageManager::ownFolders();
#endif
}

// The newest Microsoft.DesktopAppInstaller_<version>_<arch>__8wekyb3d8bbwe folder holding winget.exe; "" when none.
std::string Winget::appInstallerDir(const std::string& windowsApps)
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
std::vector<int> Winget::appInstallerVersion(const std::string& folder)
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

// The grant is the consent: unattended winget must accept the package and source agreements. Machine-wide, for every
// user: the agent runs as SYSTEM, whose own profile no one logs on to. The community source only: an id the Microsoft
// Store also lists is otherwise refused as ambiguous.
Argv Winget::install(const Refs& refs, bool) const
{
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

Argv Winget::remove(const Refs& refs) const
{
    return
    {
        "winget", "uninstall", "--exact", "--silent", "--disable-interactivity", "--accept-source-agreements", "--id",
        refs.empty() ? std::string() : refs[0].name
    };
}

Argv Winget::refresh() const
{
    return { "winget", "source", "update", "--disable-interactivity" };
}

// Machine-wide and from the community source, as install does; never --allow-reboot.
Argv Winget::upgrade(const Refs& refs) const
{
    Argv argv =
    {
        "winget", "upgrade", "--silent", "--disable-interactivity", "--accept-package-agreements",
        "--accept-source-agreements", "--scope", "machine", "--source", "winget"
    };

    const Argv what = refs.empty() ? Argv{ "--all" } : Argv{ "--exact", "--id", refs[0].name };

    argv.insert(argv.end(), what.begin(), what.end());
    return argv;
}

PackageManager::UpgradeEnd Winget::upgradeEnd(int exitCode) const
{
    if (exitCode == int(0x8A150014))
    {
        return UpgradeEnd::NotInstalled; // no installed package matches
    }

    return exitCode == int(0x8A15002B) ? UpgradeEnd::Newest : UpgradeEnd::Other; // no applicable update
}

} // namespace updraft::os_packages
