#pragma once
#include "updraft/model/Export.h"
#include <QByteArray>
#include <QString>

namespace updraft {

// Verify a detached Ed25519 signature over the *raw bytes* of a document before it
// is parsed. `signatureFileContents` is the base64 text of the .sig file;
// `publicKeyBase64` is the trusted publisher key. Returns an empty string on success,
// or a human-readable error.
UPDRAFT_MODEL_EXPORT QString verifySignedDocument(const QByteArray &documentBytes,
                             const QByteArray &signatureFileContents,
                             const QByteArray &publicKeyBase64);

// Publisher side: produce .sig file contents for raw document bytes.
UPDRAFT_MODEL_EXPORT QByteArray signDocument(const QByteArray &documentBytes, const QByteArray &secretKey);

} // namespace updraft
