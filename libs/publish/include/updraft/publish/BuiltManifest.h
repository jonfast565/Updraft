// +--------------------------------------------------------------------------------------------------+
// | File:        BuiltManifest.h                                                                     |
// | Description: A release manifest as built: the exact bytes, their signature and the names of the  |
// |              files to upload.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/publish/Export.h"

#include <string>
#include <vector>

namespace updraft::publish
{

struct UPDRAFT_PUBLISH_EXPORT BuiltManifest
{
    std::string product;
    std::string version;
    std::string json;                    // exact bytes that get signed and uploaded
    std::string signature;               // contents of manifest.json.sig
    std::vector<std::string> assetNames; // the .upkg file names the manifest references
    std::vector<std::string> deltaNames; // the .udelta file names (upload them with the packages)
};

} // namespace updraft::publish
