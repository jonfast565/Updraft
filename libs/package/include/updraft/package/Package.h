#pragma once
#include "updraft/package/Export.h"
#include "updraft/base/Result.h"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

// .upkg = POSIX ustar, compressed with zstd, or with gzip for old systems (inspect with `zstd -dc x.upkg | tar t` or `tar tzf x.upkg`):
//   package.json    first entry: {format_version, product, version, platform}
//   install.udsc    compiled install script (UDS IR for `platform`)
//   uninstall.udsc  optional compiled uninstall script
//   payload/...     files and directories; only regular files and directories, exec bit preserved
// The archive is deterministic (sorted entries, fixed mtime/uid/gid, modes normalised to 0755/0644), so
// identical inputs give byte-identical packages. Integrity is the manifest's sha256 over the whole file.
namespace updraft::pkg
{

struct UPDRAFT_PACKAGE_EXPORT PackageInfo
{
    int formatVersion = 1;
    std::string product;
    std::string version;
    std::string platform; // e.g. "linux-x64"
};

struct UPDRAFT_PACKAGE_EXPORT PackageLimits
{
    std::int64_t maxTotalBytes = std::int64_t(8) << 30; // decompressed size of everything
    int maxEntries = 200000;
    std::int64_t maxScriptBytes = 4 << 20; // each .udsc
};

struct UPDRAFT_PACKAGE_EXPORT PackageEntry
{
    std::string path;
    std::int64_t size = 0;
    int mode = 0;
    bool isDir = false;
};

struct UPDRAFT_PACKAGE_EXPORT PackageListing
{
    PackageInfo info;
    std::vector<PackageEntry> entries; // payload entries (paths relative to payload/)
    bool hasUninstallScript = false;
    std::int64_t payloadBytes = 0;
};

struct UPDRAFT_PACKAGE_EXPORT PackageContents
{
    PackageListing listing;
    std::string installScript;
    std::string uninstallScript;
    std::string payloadDir; // <dest>/payload
};

struct UPDRAFT_PACKAGE_EXPORT BuildOptions
{
    enum class Compression
    {
        Zstd,
        Gzip
    };
    int compressionLevel = 9;
    Compression compression = Compression::Zstd; // what is read tells by itself
    std::function<bool(std::int64_t done, std::int64_t total)>
        progress; // how much of the payload is in it; false stops, and nothing is left
};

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
};

} // namespace updraft::pkg
