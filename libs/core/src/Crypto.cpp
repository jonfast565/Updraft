#include "updraft/core/Crypto.h"

#include "updraft/base/Crypto.h"

// Qt-typed view over base::Crypto for callers that still hold QByteArray.
namespace updraft::crypto {

namespace {
std::string_view sv(const QByteArray &b) { return {b.constData(), size_t(b.size())}; }
QByteArray qb(const std::string &s) { return QByteArray(s.data(), qsizetype(s.size())); }
}

bool init() { return base::Crypto::init(); }

KeyPair generateKeyPair()
{
    const auto kp = base::Crypto::generateKeyPair();
    return {qb(kp.publicKey), qb(kp.secretKey)};
}

QByteArray sign(const QByteArray &message, const QByteArray &secretKey) { return qb(base::Crypto::sign(sv(message), sv(secretKey))); }

bool verify(const QByteArray &message, const QByteArray &signature, const QByteArray &publicKey)
{
    return base::Crypto::verify(sv(message), sv(signature), sv(publicKey));
}

QString toBase64(const QByteArray &raw) { return QString::fromStdString(base::Crypto::toBase64(sv(raw))); }

std::optional<QByteArray> fromBase64(const QByteArray &text, qsizetype expectedSize)
{
    if (expectedSize < 0) return std::nullopt;
    const auto r = base::Crypto::fromBase64(sv(text), size_t(expectedSize));
    return r ? std::optional<QByteArray>(qb(*r)) : std::nullopt;
}

QByteArray sha256(const QByteArray &data) { return qb(base::Crypto::sha256(sv(data))); }

QString sha256Hex(const QByteArray &data) { return QString::fromStdString(base::Crypto::sha256Hex(sv(data))); }

} // namespace updraft::crypto
