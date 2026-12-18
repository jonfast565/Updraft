#include "updraft/package/PackageSignature.h"
#include "updraft/core/Crypto.h"

#include <QJsonDocument>
#include <QJsonObject>

namespace updraft::pkg {

namespace {
constexpr auto kType = "updraft-package";
}

QByteArray signPackageHash(const QString &sha256Hex, qint64 size, const QByteArray &secretKey)
{
    const QByteArray statement = QJsonDocument(QJsonObject{{"type", kType}, {"sha256", sha256Hex.toLower()}, {"size", double(size)}}).toJson(QJsonDocument::Compact);
    const QByteArray sig = crypto::sign(statement, secretKey);
    if (sig.isEmpty()) return {};
    return QJsonDocument(QJsonObject{{"statement", QString::fromUtf8(statement)}, {"signature", crypto::toBase64(sig)}}).toJson(QJsonDocument::Compact) + '\n';
}

QString verifyPackageSignature(const QByteArray &sigFile, const QString &sha256Hex, qint64 size, const QByteArray &publicKeyBase64)
{
    const auto key = crypto::fromBase64(publicKeyBase64, 32);
    if (!key) return QStringLiteral("the publisher key is not a base64 Ed25519 public key");
    if (sigFile.size() > 64 * 1024) return QStringLiteral("the signature file is too large");
    const QJsonObject o = QJsonDocument::fromJson(sigFile).object();
    const QByteArray statement = o.value("statement").toString().toUtf8();
    const auto sig = crypto::fromBase64(o.value("signature").toString().toUtf8(), 64);
    if (statement.isEmpty() || !sig) return QStringLiteral("not a package signature file");
    if (!crypto::verify(statement, *sig, *key)) return QStringLiteral("the signature is not valid for the publisher key");
    // only now is the statement trusted enough to parse
    const QJsonObject s = QJsonDocument::fromJson(statement).object();
    if (s.value("type").toString() != QLatin1String(kType)) return QStringLiteral("the signature is not for a package");
    if (s.value("sha256").toString() != sha256Hex.toLower() || qint64(s.value("size").toDouble(-1)) != size)
        return QStringLiteral("the signature is for a different package");
    return {};
}

} // namespace updraft::pkg
