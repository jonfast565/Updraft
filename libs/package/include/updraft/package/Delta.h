#pragma once
#include "updraft/core/Result.h"
#include "updraft/package/Export.h"

#include <QString>

// Binary deltas between two packages (".udelta"): the new package compressed with zstd using the old one as a
// reference prefix (long-distance matching), preceded by a small header that pins both ends by SHA-256, so a delta
// is never applied to the wrong base and its output is always checked against the hash the signed manifest lists.
//
//   "UDLT" 0x01 | base sha256 (32) | target sha256 (32) | target size (u64 LE) | window log (u8) | zstd frame
namespace updraft::pkg {

struct UPDRAFT_PACKAGE_EXPORT DeltaInfo {
    QString baseSha256;      // lower-case hex
    QString targetSha256;
    qint64 targetSize = 0;
    int windowLog = 0;
};

UPDRAFT_PACKAGE_EXPORT Result<DeltaInfo> makeDelta(const QString &basePath, const QString &targetPath, const QString &outPath, int level = 19);
UPDRAFT_PACKAGE_EXPORT Result<DeltaInfo> readDeltaInfo(const QString &deltaPath);
// Rebuilds the target from base + delta into `outPath` (via outPath + ".part"; only renamed into place when the
// result matches the header's size and SHA-256). Fails with HashMismatch when `basePath` is not the delta's base.
UPDRAFT_PACKAGE_EXPORT Result<DeltaInfo> applyDelta(const QString &basePath, const QString &deltaPath, const QString &outPath);

} // namespace updraft::pkg
