// +--------------------------------------------------------------------------------------------------+
// | File:        Package.h                                                                           |
// | Description: Builds, inspects and extracts .upkg packages: deterministic tar archives that are   |
// |              checked entry by entry.                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Result.h"
#include "updraft/package/BuildOptions.h"
#include "updraft/package/Export.h"
#include "updraft/package/PackageContents.h"
#include "updraft/package/PackageInfo.h"
#include "updraft/package/PackageLimits.h"
#include "updraft/package/PackageListing.h"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

namespace updraft::pkg
{

// .upkg = POSIX ustar, compressed with zstd, or with gzip for old systems (inspect with `zstd -dc x.upkg | tar t` or
// `tar tzf x.upkg`):
//   package.json    first entry: {format_version, product, version, platform}
//   install.udsc    compiled install script (UDS IR for `platform`)
//   uninstall.udsc  optional compiled uninstall script
//   payload/...     files and directories; only regular files and directories, exec bit preserved
// The archive is deterministic (sorted entries, fixed mtime/uid/gid, modes normalised to 0755/0644), so
// identical inputs give byte-identical packages. Integrity is the manifest's sha256 over the whole file.

class UPDRAFT_PACKAGE_EXPORT Package
{
public:
    // Told how far through the (compressed) package file extraction is, every 256 KiB and at the end.
    using ByteProgress = std::function<void(std::int64_t done, std::int64_t total)>;

    static base::Result<bool> build(const std::string& outPath, const PackageInfo& info, std::string_view installScript,
                                    std::string_view uninstallScript, const std::string& payloadDir,
                                    const BuildOptions& opt = {});
    // Reads the archive without writing anything (headers only; file data is skipped but still checked through zstd).
    static base::Result<PackageListing> inspect(const std::string& path, const PackageLimits& limits = {});
    // Extracts into an empty (or missing) `destDir`. Every rejection is a Parse error with a clear reason;
    // a failed extraction leaves nothing behind.
    static base::Result<PackageContents> extract(const std::string& path, const std::string& destDir,
                                                 const PackageLimits& limits = {}, const ByteProgress& progress = {});
    // Path rules shared by the reader and the tests. Returns an empty string if the path is acceptable.
    static std::string validateEntryPath(std::string_view path);

private:
    static void cleanUp(const std::string& destDir, bool preExisting);
};

} // namespace updraft::pkg
