#include "updraft/core/Crypto.h"

#include <QCryptographicHash>
#include <sodium.h>

namespace updraft::crypto {

bool init()
{
    static const bool ok = sodium_init() >= 0;
    return ok;
}

KeyPair generateKeyPair()
{
    init();
    KeyPair kp;
    kp.publicKey.resize(crypto_sign_PUBLICKEYBYTES);
    kp.secretKey.resize(crypto_sign_SECRETKEYBYTES);
    crypto_sign_keypair(reinterpret_cast<unsigned char *>(kp.publicKey.data()),
                        reinterpret_cast<unsigned char *>(kp.secretKey.data()));
    return kp;
}

QByteArray sign(const QByteArray &message, const QByteArray &secretKey)
{
    if (!init() || secretKey.size() != crypto_sign_SECRETKEYBYTES)
        return {};
    QByteArray sig(crypto_sign_BYTES, Qt::Uninitialized);
    crypto_sign_detached(reinterpret_cast<unsigned char *>(sig.data()), nullptr,
                         reinterpret_cast<const unsigned char *>(message.constData()),
                         static_cast<unsigned long long>(message.size()),
                         reinterpret_cast<const unsigned char *>(secretKey.constData()));
    return sig;
}

bool verify(const QByteArray &message, const QByteArray &signature, const QByteArray &publicKey)
{
    if (!init() || signature.size() != crypto_sign_BYTES || publicKey.size() != crypto_sign_PUBLICKEYBYTES)
        return false;
    return crypto_sign_verify_detached(reinterpret_cast<const unsigned char *>(signature.constData()),
                                       reinterpret_cast<const unsigned char *>(message.constData()),
                                       static_cast<unsigned long long>(message.size()),
                                       reinterpret_cast<const unsigned char *>(publicKey.constData())) == 0;
}

QString toBase64(const QByteArray &raw)
{
    return QString::fromLatin1(raw.toBase64());
}

std::optional<QByteArray> fromBase64(const QByteArray &text, qsizetype expectedSize)
{
    const auto r = QByteArray::fromBase64Encoding(text.simplified().replace(' ', ""),
                                                  QByteArray::AbortOnBase64DecodingErrors);
    if (!r || r.decoded.size() != expectedSize)
        return std::nullopt;
    return r.decoded;
}

QByteArray sha256(const QByteArray &data)
{
    return QCryptographicHash::hash(data, QCryptographicHash::Sha256);
}

QString sha256Hex(const QByteArray &data)
{
    return QString::fromLatin1(sha256(data).toHex());
}

} // namespace updraft::crypto
