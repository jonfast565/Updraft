#pragma once
#include "updraft/core/Export.h"
#include <QByteArray>
#include <QString>
#include <optional>

// Thin wrapper over libsodium so the backend can be swapped without touching callers.
// Signatures are *detached* Ed25519 signatures over the exact raw bytes of a document
// (manifest.json, channels.json). Never sign/verify a re-serialized JSON value.
namespace updraft::crypto {

UPDRAFT_CORE_EXPORT bool init(); // idempotent; called implicitly by every function below

struct UPDRAFT_CORE_EXPORT KeyPair {
    QByteArray publicKey; // 32 bytes
    QByteArray secretKey; // 64 bytes
};

UPDRAFT_CORE_EXPORT KeyPair generateKeyPair();
UPDRAFT_CORE_EXPORT QByteArray sign(const QByteArray &message, const QByteArray &secretKey); // 64 bytes, empty on error
UPDRAFT_CORE_EXPORT bool verify(const QByteArray &message, const QByteArray &signature, const QByteArray &publicKey);

// Text encodings used for keys and .sig files: base64, whitespace tolerant.
UPDRAFT_CORE_EXPORT QString toBase64(const QByteArray &raw);
UPDRAFT_CORE_EXPORT std::optional<QByteArray> fromBase64(const QByteArray &text, qsizetype expectedSize);

UPDRAFT_CORE_EXPORT QByteArray sha256(const QByteArray &data);    // raw 32 bytes
UPDRAFT_CORE_EXPORT QString sha256Hex(const QByteArray &data);    // lower-case hex

} // namespace updraft::crypto
