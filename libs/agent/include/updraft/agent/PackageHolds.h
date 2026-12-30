// +--------------------------------------------------------------------------------------------------+
// | File:        PackageHolds.h                                                                      |
// | Description: The package manager's own way to keep a package at its version: apt-mark hold,      |
// |              dnf's versionlock, zypper's locks.                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/agent/PackageManager.h"
#include "updraft/fleet/PackageRef.h"

#include <optional>
#include <set>
#include <string>
#include <vector>

namespace updraft::agent
{

// The package manager's own way to keep a package at its version: apt-mark hold, dnf's versionlock, zypper's locks.
// With it, the system's nightly updates leave alone what the policy pins. Whose hold it is only the agent's own notes
// say (PackageRunner): the tools don't tell.
class UPDRAFT_AGENT_EXPORT PackageHolds
{
public:
    PackageHolds(PackageManager::Kind kind, std::vector<std::string> dirs)
        : m_kind(kind),
          m_dirs(std::move(dirs))
    {}

    static bool can(PackageManager::Kind k); // whether this tool has holds at all

    // The packages that are held now, whoever did it; nothing when the tool doesn't say.
    std::optional<std::set<std::string>> now() const;
    // Holds the version that is installed, or lifts a hold. Neither says whether it worked: ask now().
    void set(const fleet::PackageRef& installed) const;
    void lift(const std::string& name) const;
    // Lifts all of these, for an agent that is being removed.
    static void liftAll(const std::set<std::string>& names, const std::string& manager);

    static PackageManager::Argv list(PackageManager::Kind k);
    static PackageManager::Argv hold(PackageManager::Kind k, const fleet::PackageRef& installed);
    static PackageManager::Argv letGo(PackageManager::Kind k, const std::string& name);
    static std::optional<std::set<std::string>> read(PackageManager::Kind k, const std::string& output);
    // What to install where the tool's holds are a package of their own.
    static std::string needs(PackageManager::Kind k);

private:
    static std::string dnfName(const std::string& line);    // curl of "curl-0:7.76.1-43.el9.*"
    static std::string dnf5Name(const std::string& line);   // of "Package name: curl"
    static std::string zypperName(const std::string& line); // of "1 | curl | package | (any) |"
    std::optional<std::string> ask(const PackageManager::Argv& argv) const;

    PackageManager::Kind m_kind;
    std::vector<std::string> m_dirs;
};

} // namespace updraft::agent
