// +--------------------------------------------------------------------------------------------------+
// | File:        ExternalInput.h                                                                     |
// | Description: A vendor installer published next to (or instead of) Updraft packages: a local file |
// |              that is hashed here and uploaded with the release, or a pinned https `url` whose    |
// |              `sha256` and `size` the publisher has already measured.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/model/InstallerSpec.h"
#include "updraft/publish/Export.h"

#include <cstdint>
#include <string>

namespace updraft::publish
{

// A vendor installer published next to (or instead of) Updraft packages: a local file that is hashed here and uploaded
// with the release, or a pinned https `url` whose `sha256` and `size` the publisher has already measured.
struct UPDRAFT_PUBLISH_EXPORT ExternalInput
{
    std::string platform;
    std::string file;
    std::string url;
    std::string sha256;
    std::int64_t size = 0;
    InstallerSpec installer;
};

} // namespace updraft::publish
