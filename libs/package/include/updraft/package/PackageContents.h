// +--------------------------------------------------------------------------------------------------+
// | File:        PackageContents.h                                                                   |
// | Description: An extracted package: its listing, install and uninstall scripts and payload        |
// |              folder.                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/package/Export.h"
#include "updraft/package/PackageListing.h"

#include <string>

namespace updraft::pkg
{

struct UPDRAFT_PACKAGE_EXPORT PackageContents
{
    PackageListing listing;
    std::string installScript;
    std::string uninstallScript;
    std::string payloadDir; // <dest>/payload
};

} // namespace updraft::pkg
