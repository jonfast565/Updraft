#pragma once
#include "updraft/package/Export.h"

#include <QByteArray>
#include <QString>

// Signed packages, for installers run by hand (the agent instead pins the hash from a signed manifest).
// The signature is a detached Ed25519 signature over a small statement, not over the package (which may be gigabytes):
//   statement = {"type":"updraft-package","sha256":"<hex>","size":N}   (compact JSON, exact bytes signed)
//   FILE.upkg.sig = {"statement":"<statement>","signature":"<base64>"}
// The "type" field keeps a manifest or policy signature (same key) from passing as a package signature.
namespace updraft::pkg {

UPDRAFT_PACKAGE_EXPORT QByteArray signPackageHash(const QString &sha256Hex, qint64 size, const QByteArray &secretKey);
// "" when `sigFile` is a valid signature by `publicKeyBase64` for a package with this hash and size, else why not.
UPDRAFT_PACKAGE_EXPORT QString verifyPackageSignature(const QByteArray &sigFile, const QString &sha256Hex, qint64 size, const QByteArray &publicKeyBase64);

} // namespace updraft::pkg
