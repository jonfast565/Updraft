// +--------------------------------------------------------------------------------------------------+
// | File:        RemovalPreview.h                                                                    |
// | Description: Asks a package manager what a removal would take along, without removing anything,  |
// |              and reads its answer.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/agent/PackageManager.h"

#include <optional>
#include <set>
#include <string>
#include <vector>

namespace updraft::agent
{

// Asks a package manager what a removal would take along, without removing anything, and reads its answer. An answer
// that isn't understood is none: then nothing may be removed.
class UPDRAFT_AGENT_EXPORT RemovalPreview
{
public:
    // The dry run; `installed` are the packages to remove that are here. Empty: this tool has no dry run.
    static PackageManager::Argv ask(PackageManager::Kind k, const std::vector<std::string>& installed);
    // What to answer when it asks: pkgman has no dry run, but it lists the changes and asks before it makes them. It
    // must never be asked without this answer, because its default is yes.
    static std::string answer(PackageManager::Kind k);
    // Whether it ended in a way that has an answer. rpm fails when others need the package, which is an answer, and
    // pkgman always does after a "no".
    static bool answered(PackageManager::Kind k, int exitCode);
    // The packages that would go, or stop working, besides the named ones; nothing when the answer isn't understood.
    static std::optional<std::set<std::string>> alongside(PackageManager::Kind k, const std::string& output,
                                                          const std::string& errors,
                                                          const std::vector<std::string>& named);

private:
    static std::optional<std::set<std::string>> fromApt(const std::string& output);
    static std::optional<std::set<std::string>> fromRpm(const std::string& errors);
    static std::optional<std::set<std::string>> fromPkgman(const std::string& output);
    static std::string rpmName(const std::string& nevra); // curl of curl-8.21.0-8.fc45.aarch64; "" when it is none
};

} // namespace updraft::agent
