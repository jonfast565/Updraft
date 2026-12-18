#include "updraft/fleet/CommandSigner.h"
#include "updraft/core/Crypto.h"

#include <QJsonDocument>
#include <QJsonObject>

namespace updraft::fleet {

namespace {
VerifiedCommand refuse(const QString &why) { VerifiedCommand v; v.error = why; return v; }

struct Envelope { QByteArray payload; QByteArray signature; };

std::optional<Envelope> openEnvelope(const QByteArray &bytes)
{
    constexpr qsizetype kMaxEnvelope = CommandCodec::kMaxPayloadBytes * 2;
    if (bytes.size() > kMaxEnvelope) return std::nullopt;
    const QJsonDocument doc = QJsonDocument::fromJson(bytes);
    if (!doc.isObject()) return std::nullopt;
    const auto payload = QByteArray::fromBase64Encoding(doc.object().value(u"payload").toString().toLatin1(),
                                                        QByteArray::AbortOnBase64DecodingErrors);
    const auto sig = crypto::fromBase64(doc.object().value(u"signature").toString().toLatin1(), 64);
    if (!payload || !sig || payload.decoded.size() > CommandCodec::kMaxPayloadBytes) return std::nullopt;
    return Envelope{payload.decoded, *sig};
}

QString policyError(const Command &c, const CommandContext &ctx)
{
    if (ctx.now >= c.expires) return QStringLiteral("command expired");
    if (ctx.now < c.issued.addSecs(-300)) return QStringLiteral("command issued in the future");
    if (c.serial <= ctx.lastSerial) return QStringLiteral("command serial already seen");
    return {};
}
} // namespace

QByteArray CommandSigner::sign(const Command &c, const QByteArray &secretKey)
{
    const QByteArray payload = CommandCodec::encode(c);
    const QByteArray sig = crypto::sign(payload, secretKey);
    if (sig.isEmpty()) return {};
    const QJsonObject o{{"payload", crypto::toBase64(payload)}, {"signature", crypto::toBase64(sig)}};
    return QJsonDocument(o).toJson(QJsonDocument::Compact);
}

VerifiedCommand CommandVerifier::verify(const QByteArray &envelope, const QByteArray &publicKeyBase64, const CommandContext &ctx)
{
    const auto key = crypto::fromBase64(publicKeyBase64, 32);
    if (!key) return refuse(QStringLiteral("invalid public key"));
    const auto env = openEnvelope(envelope);
    if (!env) return refuse(QStringLiteral("malformed command envelope"));
    if (!crypto::verify(env->payload, env->signature, *key)) return refuse(QStringLiteral("signature verification failed"));
    QString why;
    const auto cmd = CommandCodec::decode(env->payload, &why);
    if (!cmd) return refuse(why);
    if (const QString e = policyError(*cmd, ctx); !e.isEmpty()) return refuse(e);
    VerifiedCommand v;
    if (!cmd->targets(ctx.machineId, ctx.hostGroups)) { v.notForThisMachine = true; v.error = QStringLiteral("not addressed to this machine"); return v; }
    v.command = cmd;
    return v;
}

} // namespace updraft::fleet
