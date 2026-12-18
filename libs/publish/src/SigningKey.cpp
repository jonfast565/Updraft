#include "updraft/publish/SigningKey.h"
#include "updraft/core/Crypto.h"

#include <QFile>

namespace updraft::publish {

SigningKeyResult loadSigningKey(const QString &file)
{
    QByteArray text;
    if (!file.isEmpty()) {
        QFile f(file);
        if (!f.open(QIODevice::ReadOnly)) return {{}, QStringLiteral("Can't read the key file.")};
        text = f.read(4096);
    } else if (qEnvironmentVariableIsSet("UPDRAFT_SIGNING_KEY")) text = qgetenv("UPDRAFT_SIGNING_KEY");
    else return {{}, QStringLiteral("Choose a signing key file (or set UPDRAFT_SIGNING_KEY).")};
    const auto raw = crypto::fromBase64(text.trimmed(), 64);
    if (!raw) return {{}, QStringLiteral("That isn't a base64 Ed25519 secret key (64 bytes).")};
    return {*raw, {}};
}

} // namespace updraft::publish
