#pragma once
#include "updraft/package/Export.h"
#include "updraft/core/Result.h"

#include <QByteArray>
#include <QList>
#include <QString>

#include <functional>

// .upkg = zstd-compressed POSIX ustar (inspect with `zstd -dc x.upkg | tar t`):
//   package.json    first entry: {format_version, product, version, platform}
//   install.udsc    compiled install script (UDS IR for `platform`)
//   uninstall.udsc  optional compiled uninstall script
//   payload/...     files and directories; only regular files and directories, exec bit preserved
// The archive is deterministic (sorted entries, fixed mtime/uid/gid, modes normalised to 0755/0644), so
// identical inputs give byte-identical packages. Integrity is the manifest's sha256 over the whole file.
namespace updraft::pkg {

struct UPDRAFT_PACKAGE_EXPORT PackageInfo {
    int formatVersion = 1;
    QString product;
    QString version;
    QString platform;     // e.g. "linux-x64"
};

struct UPDRAFT_PACKAGE_EXPORT PackageLimits {
    qint64 maxTotalBytes = qint64(8) << 30;     // decompressed size of everything
    int maxEntries = 200000;
    qint64 maxScriptBytes = 4 << 20;            // each .udsc
};

struct UPDRAFT_PACKAGE_EXPORT PackageEntry {
    QString path;
    qint64 size = 0;
    int mode = 0;
    bool isDir = false;
};

struct UPDRAFT_PACKAGE_EXPORT PackageListing {
    PackageInfo info;
    QList<PackageEntry> entries;                 // payload entries (paths relative to payload/)
    bool hasUninstallScript = false;
    qint64 payloadBytes = 0;
};

struct UPDRAFT_PACKAGE_EXPORT PackageContents {
    PackageListing listing;
    QByteArray installScript;
    QByteArray uninstallScript;
    QString payloadDir;                          // <dest>/payload
};

struct UPDRAFT_PACKAGE_EXPORT BuildOptions {
    int compressionLevel = 9;
};

UPDRAFT_PACKAGE_EXPORT Result<bool> buildPackage(const QString &outPath, const PackageInfo &info, const QByteArray &installScript,
                          const QByteArray &uninstallScript, const QString &payloadDir, const BuildOptions &opt = {});

// Reads the archive without writing anything (headers only; file data is skipped but still hashed through zstd).
UPDRAFT_PACKAGE_EXPORT Result<PackageListing> inspectPackage(const QString &path, const PackageLimits &limits = {});

// Extracts into an empty (or missing) `destDir`. Every rejection is an Error::Kind::Parse with a clear reason.
// `progress` is told how far through the (compressed) package file it is, every 256 KiB and at the end.
using ByteProgress = std::function<void(qint64 done, qint64 total)>;
UPDRAFT_PACKAGE_EXPORT Result<PackageContents> extractPackage(const QString &path, const QString &destDir, const PackageLimits &limits = {},
                                                              const ByteProgress &progress = {});

// Path rules shared by the reader and the tests. Returns an empty string if the path is acceptable.
UPDRAFT_PACKAGE_EXPORT QString validateEntryPath(const QString &path);

} // namespace updraft::pkg
