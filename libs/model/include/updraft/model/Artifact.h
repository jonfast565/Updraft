// +--------------------------------------------------------------------------------------------------+
// | File:        Artifact.h                                                                          |
// | Description: One platform's download in a release manifest: a package or a vendor's installer,   |
// |              with its size, hash and deltas.                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Version.h"
#include "updraft/model/DeltaRef.h"
#include "updraft/model/Export.h"
#include "updraft/model/InstallerSpec.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace updraft
{

struct UPDRAFT_MODEL_EXPORT Artifact
{
    std::string platform; // "windows-x64", "macos-arm64", ...
    std::string asset;    // GitHub release asset file name (empty when `url` is used)
    std::string url;      // pinned vendor download (https; http only to this machine), only for `installer` artifacts
    std::optional<InstallerSpec> installer; // set = a vendor installer, not an Updraft package

    bool external() const { return installer.has_value(); }

    std::int64_t size = 0;
    std::string sha256; // lower-case hex
    bool requiresReboot = false;
    std::vector<DeltaRef> deltas; // optional shortcuts from older versions (the full package stays authoritative)

    const DeltaRef* deltaFrom(const base::Version& v) const
    {
        for (const DeltaRef& d : deltas)
        {
            if (d.from == v)
            {
                return &d;
            }
        }

        return nullptr;
    }
};

} // namespace updraft
