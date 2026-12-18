#pragma once
#include "updraft/package/Export.h"
#include "updraft/core/Result.h"

#include <QString>

// Self-extracting installer = <stub executable> <.upkg bytes> <u64 little-endian package size> "UDSFX001", or, with an
// embedded package signature (PackageSignature.h), <stub> <.upkg> <.sig> <u64 package size> <u64 sig size> "UDSFX002".
// Executables ignore data appended after their image, so the stub runs unchanged (code-signing a stub must
// happen after appending, or the signature will not cover the payload). A signed Windows installer carries its
// certificate table after our trailer; findEmbeddedPackage() follows the PE header to find the trailer anyway.
namespace updraft::pkg {

struct UPDRAFT_PACKAGE_EXPORT EmbeddedPackage {
    qint64 offset = 0;
    qint64 size = 0;
    qint64 sigOffset = 0;   // sigSize 0 = no embedded signature (UDSFX001)
    qint64 sigSize = 0;
};

UPDRAFT_PACKAGE_EXPORT Result<bool> writeSfx(const QString &stubPath, const QString &packagePath, const QString &outPath,
                                             const QByteArray &signature = {});
UPDRAFT_PACKAGE_EXPORT Result<QByteArray> readEmbeddedSignature(const QString &exePath);   // empty: none
// nullopt-like: an Error of kind NotFound when the file carries no package.
UPDRAFT_PACKAGE_EXPORT Result<EmbeddedPackage> findEmbeddedPackage(const QString &exePath);
UPDRAFT_PACKAGE_EXPORT Result<bool> copyEmbeddedPackage(const QString &exePath, const QString &destPath);

} // namespace updraft::pkg
