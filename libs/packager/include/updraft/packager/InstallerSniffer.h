// +--------------------------------------------------------------------------------------------------+
// | File:        InstallerSniffer.h                                                                  |
// | Description: What kind of vendor's installer a file is, from its name and a look inside.         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/model/InstallerSpec.h"
#include "updraft/packager/Export.h"

#include <optional>
#include <string>

namespace updraft::packager
{

// What kind of vendor's installer a file is, from its name and a look inside.
class UPDRAFT_PACKAGER_EXPORT InstallerSniffer
{
public:
    // `platform` matters for what is installed differently on old systems. Nothing, and why, when it cannot be told.
    static std::optional<InstallerSpec::Type> typeOf(const std::string& file, const std::string& platform,
                                                     std::string* why);

private:
    static std::optional<InstallerSpec::Type> ofDiskImage(const std::string& file, const std::string& platform,
                                                          std::string* why);
    static std::optional<InstallerSpec::Type> ofOldArchive(const std::string& platform, std::string* why);
};

} // namespace updraft::packager
