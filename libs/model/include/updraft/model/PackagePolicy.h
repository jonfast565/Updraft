// +--------------------------------------------------------------------------------------------------+
// | File:        PackagePolicy.h                                                                     |
// | Description: An OS package the agent installs through the machine's package manager (agent       |
// |              config: a product with "package").                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/model/Export.h"

#include <map>
#include <string>
#include <string_view>

namespace updraft
{

// An OS package the agent installs through the machine's package manager (agent config: a product with "package").
// Its versions are the distro's own strings (2:12.5.0-1~deb13u1), never semver, so they are kept raw; the package
// manager compares them. A channel names one version or "latest"; there is no staged rollout, recall or schedule.
struct UPDRAFT_MODEL_EXPORT PackagePolicy
{
    std::map<std::string, std::string> channels;                                 // channel -> version | "latest"
    std::map<std::string, std::string> pins;                                     // "machine:<id>" | "host-group:<g>"
    std::map<std::string, std::map<std::string, std::string>> platformOverrides; // platform -> channel -> version
    // Letters, digits and + . _ - : ~, starting with a letter or digit, at most 128; or "latest".
    static bool validVersion(std::string_view v);
};

} // namespace updraft
