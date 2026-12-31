// +--------------------------------------------------------------------------------------------------+
// | File:        PackageCache.h                                                                      |
// | Description: The agent's downloaded packages: <dir>/<product>-<version>-<platform>.upkg (paths   |
// |              are UTF-8).                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_install/Export.h"

#include <string>
#include <vector>

namespace updraft::agent
{

// The agent's downloaded packages: <dir>/<product>-<version>-<platform>.upkg (paths are UTF-8).
class UPDRAFT_AGENT_INSTALL_EXPORT PackageCache
{
public:
    PackageCache(std::string dir, std::string platform);

    std::string path(const std::string& product, const std::string& version) const;
    std::vector<std::string> files() const; // every .upkg file, whatever is in it
    // Deletes this product's packages except the versions in `keep` (installed, previous, waiting) and the newest
    // `keepPackages` minus those. Files of other products whose name starts the same ("app" vs "app-helper") and
    // anything not named <product>-<version>-<platform>.upkg are never touched.
    void prune(const std::string& product, const std::vector<std::string>& keep, int keepPackages) const;

private:
    std::string m_dir;
    std::string m_platform;
};

} // namespace updraft::agent
