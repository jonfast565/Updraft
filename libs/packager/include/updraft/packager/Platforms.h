// +--------------------------------------------------------------------------------------------------+
// | File:        Platforms.h                                                                         |
// | Description: The systems a package can be made for, by the ids agents report.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/packager/Export.h"

#include <string>
#include <vector>

namespace updraft::packager
{

// The systems a package can be made for, by the ids agents report.
class UPDRAFT_PACKAGER_EXPORT Platforms
{
public:
    static const std::vector<std::string>& current(); // those with the full agent
    static std::vector<std::string>
    of(const std::vector<std::string>&
           systems); // the current ones of these (windows, macos, linux), this computer's first
    static std::string os(const std::string& id); // windows-x64 -> windows
    // Those with a small client, which installs vendors' files and scripts but no Updraft packages.
    static bool old(const std::string& id);
    static std::string title(const std::string& id); // "Windows (Intel, 64-bit)"; the id itself when it is not known
};

} // namespace updraft::packager
