#include "updraft/package/Sfx.h"

#include <QFile>
#include <QSaveFile>
#include <QtEndian>

namespace updraft::pkg {

namespace {
constexpr char kMagic[8] = {'U', 'D', 'S', 'F', 'X', '0', '0', '1'};
constexpr char kMagic2[8] = {'U', 'D', 'S', 'F', 'X', '0', '0', '2'};
constexpr qint64 kTrailer = 16, kTrailer2 = 24;
constexpr qint64 kMaxSig = 64 * 1024;

bool copyBytes(QFile &in, qint64 count, QIODevice &out)
{
    QByteArray buf(1 << 20, 0);
    while (count > 0) {
        const qint64 n = in.read(buf.data(), std::min<qint64>(buf.size(), count));
        if (n <= 0 || out.write(buf.constData(), n) != n) return false;
        count -= n;
    }
    return true;
}
} // namespace

Result<bool> writeSfx(const QString &stubPath, const QString &packagePath, const QString &outPath, const QByteArray &signature)
{
    if (signature.size() > kMaxSig) return Error(Error::Kind::Parse, QStringLiteral("the signature is too large"));
    QFile stub(stubPath), pkg(packagePath);
    if (!stub.open(QIODevice::ReadOnly)) return Error(Error::Kind::Io, QStringLiteral("cannot read stub %1: %2").arg(stubPath, stub.errorString()));
    if (!pkg.open(QIODevice::ReadOnly)) return Error(Error::Kind::Io, QStringLiteral("cannot read package %1: %2").arg(packagePath, pkg.errorString()));
    if (findEmbeddedPackage(stubPath).ok()) return Error(Error::Kind::Parse, QStringLiteral("%1 already contains a package").arg(stubPath));
    QSaveFile out(outPath);
    if (!out.open(QIODevice::WriteOnly)) return Error(Error::Kind::Io, QStringLiteral("cannot write %1: %2").arg(outPath, out.errorString()));
    if (!copyBytes(stub, stub.size(), out) || !copyBytes(pkg, pkg.size(), out)) return Error(Error::Kind::Io, QStringLiteral("write failed: %1").arg(out.errorString()));
    char size[8];
    if (signature.isEmpty()) {
        qToLittleEndian<quint64>(quint64(pkg.size()), size);
        out.write(size, 8);
        out.write(kMagic, 8);
    } else {
        out.write(signature);
        qToLittleEndian<quint64>(quint64(pkg.size()), size);
        out.write(size, 8);
        qToLittleEndian<quint64>(quint64(signature.size()), size);
        out.write(size, 8);
        out.write(kMagic2, 8);
    }
    if (!out.commit()) return Error(Error::Kind::Io, QStringLiteral("cannot finish %1: %2").arg(outPath, out.errorString()));
    QFile::setPermissions(outPath, QFile::permissions(stubPath));
    return true;
}

// Authenticode appends its certificate table *after* the overlay, so a signed Windows installer no longer ends with
// our trailer. The PE optional header's certificate-table entry says where the signature starts; the trailer then
// ends there (minus up to 7 bytes of alignment padding).
qint64 certificateTableOffset(QFile &f)
{
    f.seek(0);
    const QByteArray dos = f.read(64);
    if (dos.size() < 64 || dos[0] != 'M' || dos[1] != 'Z') return 0;
    const quint32 pe = qFromLittleEndian<quint32>(dos.constData() + 0x3c);
    if (!f.seek(pe)) return 0;
    const QByteArray h = f.read(24 + 240);       // "PE\0\0", COFF header, optional header incl. data directories (PE32+)
    if (h.size() < 24 + 96 || memcmp(h.constData(), "PE\0\0", 4) != 0) return 0;
    const quint16 magic = qFromLittleEndian<quint16>(h.constData() + 24);
    const int dirs = magic == 0x20b ? 24 + 112 : (magic == 0x10b ? 24 + 96 : -1);
    if (dirs < 0 || h.size() < dirs + 5 * 8) return 0;
    const quint32 off = qFromLittleEndian<quint32>(h.constData() + dirs + 4 * 8);
    const quint32 len = qFromLittleEndian<quint32>(h.constData() + dirs + 4 * 8 + 4);
    return off && len && qint64(off) + len <= f.size() ? qint64(off) : 0;
}

Result<EmbeddedPackage> findEmbeddedPackage(const QString &exePath)
{
    QFile f(exePath);
    if (!f.open(QIODevice::ReadOnly)) return Error(Error::Kind::Io, QStringLiteral("cannot read %1: %2").arg(exePath, f.errorString()));
    qint64 end = f.size();
    if (const qint64 cert = certificateTableOffset(f); cert > 0) end = cert;
    if (end < kTrailer) return Error(Error::Kind::NotFound, QStringLiteral("no embedded package"));
    const auto corrupt = [] { return Error(Error::Kind::Parse, QStringLiteral("corrupt installer trailer")); };
    // end itself, or (signed files) up to 7 zero bytes of padding before it
    for (int pad = 0; pad < (end == f.size() ? 1 : 8); ++pad) {
        if (end - pad < kTrailer) break;
        f.seek(end - pad - 8);
        const QByteArray magic = f.read(8);
        if (magic.size() != 8) continue;
        if (memcmp(magic.constData(), kMagic, 8) == 0) {
            const qint64 at = end - pad - kTrailer;
            f.seek(at);
            const QByteArray t = f.read(8);
            const quint64 size = qFromLittleEndian<quint64>(t.constData());
            // compare unsigned: a size >= 2^63 must not turn negative
            if (t.size() != 8 || size == 0 || size > quint64(at)) return corrupt();
            return EmbeddedPackage{at - qint64(size), qint64(size), 0, 0};
        }
        if (memcmp(magic.constData(), kMagic2, 8) == 0) {
            const qint64 at = end - pad - kTrailer2;
            if (at < 0) return corrupt();
            f.seek(at);
            const QByteArray t = f.read(16);
            if (t.size() != 16) return corrupt();
            const quint64 size = qFromLittleEndian<quint64>(t.constData()), sig = qFromLittleEndian<quint64>(t.constData() + 8);
            if (size == 0 || sig == 0 || sig > quint64(kMaxSig) || sig > quint64(at) || size > quint64(at) - sig) return corrupt();
            const qint64 sigAt = at - qint64(sig);
            return EmbeddedPackage{sigAt - qint64(size), qint64(size), sigAt, qint64(sig)};
        }
    }
    return Error(Error::Kind::NotFound, QStringLiteral("no embedded package"));
}

Result<QByteArray> readEmbeddedSignature(const QString &exePath)
{
    const auto e = findEmbeddedPackage(exePath);
    if (!e.ok()) return e.error();
    if (e->sigSize == 0) return QByteArray();
    QFile in(exePath);
    if (!in.open(QIODevice::ReadOnly) || !in.seek(e->sigOffset)) return Error(Error::Kind::Io, QStringLiteral("cannot read %1").arg(exePath));
    const QByteArray s = in.read(e->sigSize);
    if (s.size() != e->sigSize) return Error(Error::Kind::Io, QStringLiteral("cannot read %1").arg(exePath));
    return s;
}

Result<bool> copyEmbeddedPackage(const QString &exePath, const QString &destPath)
{
    const auto e = findEmbeddedPackage(exePath);
    if (!e.ok()) return e.error();
    QFile in(exePath);
    if (!in.open(QIODevice::ReadOnly) || !in.seek(e->offset)) return Error(Error::Kind::Io, QStringLiteral("cannot read %1").arg(exePath));
    QSaveFile out(destPath);
    if (!out.open(QIODevice::WriteOnly) || !copyBytes(in, e->size, out) || !out.commit()) return Error(Error::Kind::Io, QStringLiteral("cannot write %1").arg(destPath));
    return true;
}

} // namespace updraft::pkg
