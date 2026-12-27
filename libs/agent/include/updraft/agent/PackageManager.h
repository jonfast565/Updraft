// +--------------------------------------------------------------------------------------------------+
// | File:        PackageManager.h                                                                    |
// | Description: A table of the system package managers with the exact arguments each takes, never   |
// |              through a shell.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// The machine's OS package manager: one table of backends (apt, dnf, yum, zypper, brew, winget, pkgman), each giving
// the exact argument list for an install, a removal, a refresh, an installed-version query and a version comparison.
// Names and versions reach it already checked (fleet::Packages) and are passed as arguments, never through a shell.

#include "updraft/agent/Export.h"
#include "updraft/base/Environment.h"
#include "updraft/fleet/PackageRef.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::agent
{

class UPDRAFT_AGENT_EXPORT PackageManager
{
public:
    enum class Kind
    {
        Apt,
        Dnf,
        Yum,
        Zypper,
        Brew,
        Winget,
        Pkgman
    };
    using Argv = std::vector<std::string>; // [0] is the tool's name, found in `dirs`

    static std::string name(Kind k);
    static std::optional<Kind> fromName(std::string_view name);
    // The owner's choice when its tool is installed; with "auto" the first found of apt, dnf, zypper, yum, brew,
    // winget, pkgman.
    // `dirs` replaces every backend's own folders (tests); empty = toolDirs.
    static std::optional<Kind> detect(const std::string& choice, const std::vector<std::string>& dirs = {});
    // Where a backend's tools (and so its PATH) come from: the system's root-owned folders for apt, dnf, yum and
    // zypper, never Homebrew's, which its owner can write to; Homebrew's prefixes for brew. `override` wins when set.
    static std::vector<std::string> toolDirs(Kind k, const std::vector<std::string>& override = {});
    static std::string appInstallerDir(const std::string& windowsApps); // winget's folder for SYSTEM
    static std::vector<int> appInstallerVersion(const std::string& folder);
    static std::string find(const std::string& tool, const std::vector<std::string>& dirs);
    static bool needsRoot(Kind k);     // apt, dnf, yum, zypper
    static bool refusesRoot(Kind k);   // brew
    static bool takesVersions(Kind k); // brew and pkgman install only the newest

    static Argv install(Kind k, const std::vector<fleet::PackageRef>& refs, bool downgrade = false);
    static Argv remove(Kind k, const std::vector<fleet::PackageRef>& refs);
    static Argv refresh(Kind k);
    // Everything with a newer version, or only `refs` (packages that are installed: some tools would install the
    // others). Nothing is removed where the tool can be told so, and changed configuration files stay. winget takes one
    // name at a time.
    static Argv upgrade(Kind k, const std::vector<fleet::PackageRef>& refs = {});
    enum class WingetSays
    {
        Other,
        NotInstalled,
        Newest
    };
    static WingetSays wingetSays(int exitCode); // the two endings of an upgrade that are not failures
    // How to ask what an upgrade would still do; empty when the tool has no way that is read here.
    static Argv waiting(Kind k);
    static std::optional<int> waitingFrom(Kind k, const std::string& output, int exitCode);
    static bool succeeded(Kind k, int exitCode); // zypper has codes that say "done, and a restart is needed"
    static Argv query(Kind k, const std::string& name);
    // The installed version from a query's output: "" when it is not installed, nullopt when the tool cannot say.
    // `name`: the package asked about; pkgman lists every one whose name has it in it.
    static std::optional<std::string> versionFrom(Kind k, const std::string& output, int exitCode,
                                                  const std::string& name = {});
    // How to ask the tool whether a < b; empty when it has no way (then only equal versions compare).
    // rpm before 4.16 compares no epochs, so they are compared here. One written without an epoch, against an installed
    // one that has one: a package manager takes whichever it finds, so which is newer can't be told. Where the second
    // has none, it counts as 0, as in rpm.
    static bool lacksEpoch(Kind k, const std::string& a, const std::string& b);
    static std::optional<int> compareEpochs(Kind k, const std::string& a,
                                            const std::string& b); // nothing: not rpm's, or no numbers
    static std::string afterEpoch(Kind k, const std::string& version);
    static Argv compare(Kind k, const std::string& a, const std::string& b);
    // From a comparison's outcome: <0 when a is older than b, >=0 when it is not (apt cannot tell equal from newer:
    // use sameVersion for that); nullopt when it failed.
    static std::optional<int> compareFrom(Kind k, const std::string& output, int exitCode);
    // Without a tool for it: only versions that are nothing but numbers and dots.
    static std::optional<int> compareNumbers(const std::string& a, const std::string& b);
    // Whether `installed` is the version a command or policy asked for (dnf may be given V-R without the epoch).
    static bool sameVersion(const std::string& installed, const std::string& wanted);
    static base::Environment environment(Kind k); // PATH = toolDirs(k) and nothing else

private:
    static bool rpmFamily(PackageManager::Kind k);
    static std::string spec(PackageManager::Kind k, const fleet::PackageRef& r);
    static PackageManager::Argv withRefs(PackageManager::Argv head, PackageManager::Kind k,
                                         const std::vector<fleet::PackageRef>& refs);
    static std::optional<std::string> pkgmanVersion(const std::string& output, const std::string& name);
};

} // namespace updraft::agent
