#include "updraft/model/SignedDocument.h"
#include "updraft/core/Crypto.h"

namespace updraft {

QString verifySignedDocument(const QByteArray &documentBytes,
                             const QByteArray &signatureFileContents,
                             const QByteArray &publicKeyBase64)
{
    const auto key = crypto::fromBase64(publicKeyBase64, 32);
    if (!key)
        return QStringLiteral("invalid public key");
    const auto sig = crypto::fromBase64(signatureFileContents, 64);
    if (!sig)
        return QStringLiteral("malformed signature file");
    if (!crypto::verify(documentBytes, *sig, *key))
        return QStringLiteral("signature verification failed");
    return {};
}

QByteArray signDocument(const QByteArray &documentBytes, const QByteArray &secretKey)
{
    const QByteArray sig = crypto::sign(documentBytes, secretKey);
    return sig.isEmpty() ? QByteArray() : sig.toBase64() + '\n';
}

} // namespace updraft
