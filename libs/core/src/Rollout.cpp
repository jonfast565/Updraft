#include "updraft/core/Rollout.h"
#include "updraft/core/Crypto.h"

namespace updraft {

int rolloutBucket(const QString &machineId, const QString &product, const QString &version)
{
    const QByteArray h = crypto::sha256((machineId + u':' + product + u':' + version).toUtf8());
    const quint32 v = (quint32(quint8(h[0])) << 24) | (quint32(quint8(h[1])) << 16)
                    | (quint32(quint8(h[2])) << 8) | quint32(quint8(h[3]));
    return int(v % 100u);
}

} // namespace updraft
