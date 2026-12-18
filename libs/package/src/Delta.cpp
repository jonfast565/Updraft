#include "updraft/package/Delta.h"

#include <QCryptographicHash>
#include <QFile>
#include <QSaveFile>
#include <QtEndian>
#include <algorithm>
#include <zstd.h>

namespace updraft::pkg {

namespace {

constexpr char kMagic[5] = {'U', 'D', 'L', 'T', 1};
constexpr int kHeaderSize = 5 + 32 + 32 + 8 + 1;
constexpr int kMaxWindowLog = 30;   // 1 GiB reference window: larger packages simply get no delta

Error ioError(const QString &m) { return Error(Error::Kind::Io, m); }

bool sha256File(const QString &path, QByteArray *digest, qint64 *size)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return false;
    QCryptographicHash h(QCryptographicHash::Sha256);
    if (!h.addData(&f)) return false;
    *digest = h.result();
    *size = f.size();
    return true;
}

int windowLogFor(qint64 baseSize, qint64 targetSize)
{
    int wl = 10;
    while (wl < kMaxWindowLog && (qint64(1) << wl) < std::max(baseSize, targetSize) + 1) ++wl;
    return wl;
}

QByteArray headerBytes(const QByteArray &baseSha, const QByteArray &targetSha, qint64 targetSize, int windowLog)
{
    QByteArray h(kMagic, sizeof kMagic);
    h += baseSha;
    h += targetSha;
    char sz[8];
    qToLittleEndian<quint64>(quint64(targetSize), sz);
    h.append(sz, 8);
    h.append(char(windowLog));
    return h;
}

Result<DeltaInfo> parseHeader(const QByteArray &h)
{
    if (h.size() < kHeaderSize || memcmp(h.constData(), kMagic, sizeof kMagic) != 0) return Error(Error::Kind::Parse, QStringLiteral("not a package delta"));
    DeltaInfo i;
    i.baseSha256 = QString::fromLatin1(h.mid(5, 32).toHex());
    i.targetSha256 = QString::fromLatin1(h.mid(37, 32).toHex());
    i.targetSize = qint64(qFromLittleEndian<quint64>(h.constData() + 69));
    i.windowLog = uchar(h[77]);
    // targetSize bounds the output written before the final hash check (the agent also verified the delta's own hash
    // from the signed manifest before getting here); 9 GiB covers the largest package the reader accepts.
    if (i.targetSize < 0 || i.targetSize > (qint64(9) << 30) || i.windowLog < 10 || i.windowLog > kMaxWindowLog) return Error(Error::Kind::Parse, QStringLiteral("corrupt delta header"));
    return i;
}

} // namespace

Result<DeltaInfo> readDeltaInfo(const QString &deltaPath)
{
    QFile f(deltaPath);
    if (!f.open(QIODevice::ReadOnly)) return ioError(QStringLiteral("cannot read %1").arg(deltaPath));
    return parseHeader(f.read(kHeaderSize));
}

Result<DeltaInfo> makeDelta(const QString &basePath, const QString &targetPath, const QString &outPath, int level)
{
    QByteArray baseSha, targetSha;
    qint64 baseSize = 0, targetSize = 0;
    if (!sha256File(basePath, &baseSha, &baseSize)) return ioError(QStringLiteral("cannot read %1").arg(basePath));
    if (!sha256File(targetPath, &targetSha, &targetSize)) return ioError(QStringLiteral("cannot read %1").arg(targetPath));
    if (baseSize == 0 || targetSize == 0) return ioError(QStringLiteral("empty package"));
    const int wl = windowLogFor(baseSize, targetSize);

    QFile base(basePath);
    if (!base.open(QIODevice::ReadOnly)) return ioError(QStringLiteral("cannot read %1").arg(basePath));
    const uchar *baseMap = base.map(0, baseSize);
    if (!baseMap) return ioError(QStringLiteral("cannot map %1").arg(basePath));
    QFile target(targetPath);
    if (!target.open(QIODevice::ReadOnly)) return ioError(QStringLiteral("cannot read %1").arg(targetPath));

    ZSTD_CCtx *cctx = ZSTD_createCCtx();
    struct Free { ZSTD_CCtx *c; ~Free() { ZSTD_freeCCtx(c); } } guard{cctx};
    ZSTD_CCtx_setParameter(cctx, ZSTD_c_compressionLevel, level);
    ZSTD_CCtx_setParameter(cctx, ZSTD_c_windowLog, wl);
    ZSTD_CCtx_setParameter(cctx, ZSTD_c_enableLongDistanceMatching, 1);
    ZSTD_CCtx_setParameter(cctx, ZSTD_c_checksumFlag, 1);
    ZSTD_CCtx_setPledgedSrcSize(cctx, quint64(targetSize));
    if (ZSTD_isError(ZSTD_CCtx_refPrefix(cctx, baseMap, size_t(baseSize)))) return Error(Error::Kind::Io, QStringLiteral("zstd: cannot use the base package as reference"));

    QSaveFile out(outPath);
    if (!out.open(QIODevice::WriteOnly)) return ioError(QStringLiteral("cannot write %1").arg(outPath));
    out.write(headerBytes(baseSha, targetSha, targetSize, wl));
    QByteArray in(1 << 20, Qt::Uninitialized), ob(int(ZSTD_CStreamOutSize()), Qt::Uninitialized);
    for (;;) {
        const qint64 n = target.read(in.data(), in.size());
        if (n < 0) return ioError(QStringLiteral("read error on %1").arg(targetPath));
        const bool last = n == 0;
        ZSTD_inBuffer ib{in.constData(), size_t(n), 0};
        for (;;) {
            ZSTD_outBuffer o{ob.data(), size_t(ob.size()), 0};
            const size_t rem = ZSTD_compressStream2(cctx, &o, &ib, last ? ZSTD_e_end : ZSTD_e_continue);
            if (ZSTD_isError(rem)) return Error(Error::Kind::Io, QStringLiteral("zstd: %1").arg(QString::fromLatin1(ZSTD_getErrorName(rem))));
            if (o.pos && out.write(ob.constData(), qint64(o.pos)) != qint64(o.pos)) return ioError(QStringLiteral("write failed for %1").arg(outPath));
            if (last ? rem == 0 : ib.pos == ib.size) break;
        }
        if (last) break;
    }
    if (!out.commit()) return ioError(QStringLiteral("cannot finalize %1").arg(outPath));
    DeltaInfo i;
    i.baseSha256 = QString::fromLatin1(baseSha.toHex());
    i.targetSha256 = QString::fromLatin1(targetSha.toHex());
    i.targetSize = targetSize;
    i.windowLog = wl;
    return i;
}

Result<DeltaInfo> applyDelta(const QString &basePath, const QString &deltaPath, const QString &outPath)
{
    QFile df(deltaPath);
    if (!df.open(QIODevice::ReadOnly)) return ioError(QStringLiteral("cannot read %1").arg(deltaPath));
    auto info = parseHeader(df.read(kHeaderSize));
    if (!info) return info.error();
    QByteArray baseSha;
    qint64 baseSize = 0;
    if (!sha256File(basePath, &baseSha, &baseSize)) return ioError(QStringLiteral("cannot read %1").arg(basePath));
    if (QString::fromLatin1(baseSha.toHex()) != info->baseSha256) return Error(Error::Kind::HashMismatch, QStringLiteral("the delta was built for a different base package"));

    QFile base(basePath);
    if (!base.open(QIODevice::ReadOnly)) return ioError(QStringLiteral("cannot read %1").arg(basePath));
    const uchar *baseMap = base.map(0, baseSize);
    if (!baseMap) return ioError(QStringLiteral("cannot map %1").arg(basePath));

    ZSTD_DCtx *dctx = ZSTD_createDCtx();
    struct Free { ZSTD_DCtx *c; ~Free() { ZSTD_freeDCtx(c); } } guard{dctx};
    ZSTD_DCtx_setParameter(dctx, ZSTD_d_windowLogMax, info->windowLog);
    if (ZSTD_isError(ZSTD_DCtx_refPrefix(dctx, baseMap, size_t(baseSize)))) return Error(Error::Kind::Io, QStringLiteral("zstd: cannot use the base package as reference"));

    const QString part = outPath + QStringLiteral(".part");
    QFile::remove(part);   // never write through something that was left (or planted) under this name
    QFile out(part);
    if (!out.open(QIODevice::WriteOnly | QIODevice::NewOnly)) return ioError(QStringLiteral("cannot write %1").arg(part));
    QCryptographicHash h(QCryptographicHash::Sha256);
    QByteArray in(1 << 20, Qt::Uninitialized), ob(int(ZSTD_DStreamOutSize()), Qt::Uninitialized);
    qint64 written = 0;
    bool frameDone = false;
    auto fail = [&](const Error &e) -> Result<DeltaInfo> { out.close(); QFile::remove(part); return e; };
    while (!frameDone) {
        const qint64 n = df.read(in.data(), in.size());
        if (n < 0) return fail(ioError(QStringLiteral("read error on %1").arg(deltaPath)));
        if (n == 0) return fail(Error(Error::Kind::Parse, QStringLiteral("truncated delta")));
        ZSTD_inBuffer ib{in.constData(), size_t(n), 0};
        while (ib.pos < ib.size) {
            ZSTD_outBuffer o{ob.data(), size_t(ob.size()), 0};
            const size_t r = ZSTD_decompressStream(dctx, &o, &ib);
            if (ZSTD_isError(r)) return fail(Error(Error::Kind::Parse, QStringLiteral("corrupt delta: %1").arg(QString::fromLatin1(ZSTD_getErrorName(r)))));
            written += qint64(o.pos);
            if (written > info->targetSize) return fail(Error(Error::Kind::SizeMismatch, QStringLiteral("delta expands beyond the declared size")));
            if (o.pos) { h.addData(QByteArrayView(ob.constData(), qsizetype(o.pos))); if (out.write(ob.constData(), qint64(o.pos)) != qint64(o.pos)) return fail(ioError(QStringLiteral("write failed for %1").arg(part))); }
            if (r == 0) { frameDone = true; break; }
        }
    }
    out.close();
    if (written != info->targetSize) return fail(Error(Error::Kind::SizeMismatch, QStringLiteral("delta produced %1 bytes, expected %2").arg(written).arg(info->targetSize)));
    if (QString::fromLatin1(h.result().toHex()) != info->targetSha256) return fail(Error(Error::Kind::HashMismatch, QStringLiteral("rebuilt package does not match the delta's target hash")));
    QFile::remove(outPath);
    if (!QFile::rename(part, outPath)) return fail(ioError(QStringLiteral("cannot move %1 into place").arg(outPath)));
    return *info;
}

} // namespace updraft::pkg
