#include "updraft/uds/FsUtil.h"
#include "updraft/base/Fs.h"

#include "updraft/core/FileModes.h"

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#ifdef Q_OS_WIN
#include <QtCore/qt_windows.h>
#include <io.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

#ifdef Q_OS_UNIX
#include <unistd.h>
#endif

namespace updraft::uds::fsu {

QFileDevice::Permissions fromMode(int m) { return permissionsFromMode(m); }
int toMode(QFileDevice::Permissions p) { return modeFromPermissions(p); }

int modeOf(const QString &path)
{
    const QFileInfo fi(path);
    return fi.exists() ? toMode(fi.permissions()) : -1;
}

bool isInside(const QString &child, const QString &root)
{
    const QString c = QFileInfo(child).canonicalFilePath();
    const QString r = QFileInfo(root).canonicalFilePath();
    return !c.isEmpty() && !r.isEmpty() && c.startsWith(r + u'/');
}

bool existsAny(const QString &path) { return base::Fs::existsAny(path.toStdString()); }

QStringList missingDirs(const QString &dir)
{
    QStringList chain;
    QString cur = QDir::cleanPath(dir);
    while (!cur.isEmpty() && !QFileInfo::exists(cur)) {
        chain.prepend(cur);
        const QString parent = QFileInfo(cur).path();
        if (parent == cur) break;
        cur = parent;
    }
    return chain;
}

bool ensureParent(const QString &path, QString *err)
{
    const QString parent = QFileInfo(path).absolutePath();
    if (QFileInfo(parent).isDir()) return true;
    if (QDir().mkpath(parent)) return true;
    if (err) *err = QStringLiteral("cannot create directory %1").arg(parent);
    return false;
}

bool removeFileOrLink(const QString &path)
{
    const QFileInfo fi(path);
    if (fi.isSymLink() || fi.isFile()) return QFile::remove(path);
    return false;
}

bool copyFile(const QString &from, const QString &to, QString *err)
{
    if (!ensureParent(to, err)) return false;
    if (QFileInfo(to).isSymLink() || QFileInfo::exists(to)) QFile::remove(to);
    QFile src(from);
    if (!src.copy(to)) {
        if (err) *err = QStringLiteral("cannot copy %1 to %2: %3").arg(from, to, src.errorString());
        return false;
    }
    QFile::setPermissions(to, QFileInfo(from).permissions());
    return true;
}

bool syncFile(const QString &path, QString *err)
{
#ifdef Q_OS_WIN
    QFile f(path);   // untested: lives behind the Windows build; _commit flushes the CRT fd QFile exposes
    if (!f.open(QIODevice::ReadWrite)) { if (err) *err = QStringLiteral("cannot open %1 to sync it").arg(path); return false; }
    const bool ok = f.flush() && _commit(f.handle()) == 0;
    if (!ok && err) *err = QStringLiteral("cannot sync %1").arg(path);
    return ok;
#else
    auto syncFd = [](const QString &p, bool full) {
        const int fd = ::open(QFile::encodeName(p).constData(), O_RDONLY);
        if (fd < 0) return false;
#ifdef Q_OS_MACOS
        // plain fsync() on macOS does not reach the platter/NAND; F_FULLFSYNC does
        bool ok = full ? ::fcntl(fd, F_FULLFSYNC) == 0 || ::fsync(fd) == 0 : ::fsync(fd) == 0;
#else
        Q_UNUSED(full)
        bool ok = ::fsync(fd) == 0;
#endif
        ::close(fd);
        return ok;
    };
    if (!syncFd(path, true)) { if (err) *err = QStringLiteral("cannot sync %1").arg(path); return false; }
    syncFd(QFileInfo(path).absolutePath(), false);   // best effort: make the directory entry durable too
    return true;
#endif
}

bool copyFileDurable(const QString &from, const QString &to, QString *err)
{
    return copyFile(from, to, err) && syncFile(to, err);
}

bool copyTree(const QString &from, const QString &to, QString *err)
{
    const QFileInfo fi(from);
    if (fi.isSymLink() || fi.isFile()) return copyFile(from, to, err);
    if (!QDir().mkpath(to)) {
        if (err) *err = QStringLiteral("cannot create %1").arg(to);
        return false;
    }
    QDirIterator it(from, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
    while (it.hasNext()) {
        it.next();
        if (!copyTree(it.filePath(), to + u'/' + it.fileName(), err)) return false;
    }
    QFile::setPermissions(to, fi.permissions());
    return true;
}

bool removeTree(const QString &path, QString *err)
{
    const QFileInfo fi(path);
    if (fi.isSymLink() || fi.isFile()) {
        if (!QFile::remove(path)) { if (err) *err = QStringLiteral("cannot remove %1").arg(path); return false; }
        return true;
    }
    if (!fi.exists()) return true;
    // Make sure read-only directories can be emptied (restored from backup with their old mode afterwards).
    QFile::setPermissions(path, fi.permissions() | QFileDevice::WriteOwner | QFileDevice::ExeOwner | QFileDevice::ReadOwner);
    if (!QDir(path).removeRecursively()) {
        if (err) *err = QStringLiteral("cannot remove directory %1").arg(path);
        return false;
    }
    return true;
}

bool moveTree(const QString &from, const QString &to, QString *err)
{
    if (!ensureParent(to, err)) return false;
    const QFileInfo fi(from);
    if (fi.isDir() && !fi.isSymLink()) {
        if (QDir().rename(from, to)) return true;
    } else if (QFile::rename(from, to)) {
        return true;
    }
    // Different volumes (backup dir vs. install dir): copy, then remove the source.
    if (!copyTree(from, to, err)) return false;
    return removeTree(from, err);
}

bool installFile(const QString &src, const QString &dest, const QString &expectedSha256, int mode, QString *err,
                 const std::function<void(qint64)> &onChunk)
{
    QFile in(src);
    if (!in.open(QIODevice::ReadOnly)) {
        if (err) *err = QStringLiteral("cannot read %1: %2").arg(src, in.errorString());
        return false;
    }
    if (!ensureParent(dest, err)) return false;
    QSaveFile out(dest);
    if (!out.open(QIODevice::WriteOnly)) {
        if (err) *err = QStringLiteral("cannot write %1: %2").arg(dest, out.errorString());
        return false;
    }
    QCryptographicHash h(QCryptographicHash::Sha256);
    QByteArray buf(1 << 20, Qt::Uninitialized);
    qint64 n;
    while ((n = in.read(buf.data(), buf.size())) > 0) {
        h.addData(QByteArrayView(buf.constData(), n));
        if (out.write(buf.constData(), n) != n) {
            out.cancelWriting();
            if (err) *err = QStringLiteral("write failed for %1: %2").arg(dest, out.errorString());
            return false;
        }
        if (onChunk) onChunk(n);
    }
    if (n < 0) {
        out.cancelWriting();
        if (err) *err = QStringLiteral("read failed for %1").arg(src);
        return false;
    }
    if (!expectedSha256.isEmpty() && QString::fromLatin1(h.result().toHex()) != expectedSha256) {
        out.cancelWriting();
        if (err) *err = QStringLiteral("payload file %1 does not match its recorded checksum").arg(src);
        return false;
    }
    if (mode >= 0) out.setPermissions(fromMode(mode));
    else out.setPermissions(QFileInfo(src).permissions() | QFileDevice::WriteOwner);
    if (!out.commit()) {
        if (err) *err = QStringLiteral("cannot finalize %1: %2").arg(dest, out.errorString());
        return false;
    }
    return true;
}

bool deleteAtReboot(const QString &path)
{
#ifdef Q_OS_WIN
    return MoveFileExW(reinterpret_cast<LPCWSTR>(QDir::toNativeSeparators(path).utf16()), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT) != 0;
#else
    Q_UNUSED(path);
    return false;
#endif
}

QString readLink(const QString &path)
{
#ifdef Q_OS_UNIX
    QByteArray buf(4096, Qt::Uninitialized);
    const ssize_t n = ::readlink(QFile::encodeName(path).constData(), buf.data(), size_t(buf.size()));
    return n > 0 ? QFile::decodeName(buf.left(int(n))) : QString();
#else
    return QFileInfo(path).symLinkTarget();
#endif
}

bool makeSymlink(const QString &target, const QString &linkPath, QString *err)
{
#ifdef Q_OS_UNIX
    if (::symlink(QFile::encodeName(target).constData(), QFile::encodeName(linkPath).constData()) == 0) return true;
    if (err) *err = QStringLiteral("cannot create symlink %1 -> %2").arg(linkPath, target);
    return false;
#else
    Q_UNUSED(target); Q_UNUSED(linkPath);
    if (err) *err = QStringLiteral("symlinks are not supported on this platform");
    return false;
#endif
}

bool writeFile(const QString &path, const QByteArray &data, int keepMode, QString *err)
{
    if (!ensureParent(path, err)) return false;
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        if (err) *err = QStringLiteral("cannot write %1: %2").arg(path, f.errorString());
        return false;
    }
    if (f.write(data) != data.size() || !f.commit()) {
        if (err) *err = QStringLiteral("cannot write %1: %2").arg(path, f.errorString());
        return false;
    }
    if (keepMode >= 0) QFile::setPermissions(path, fromMode(keepMode));
    return true;
}

bool readFileLimited(const QString &path, qint64 maxBytes, QByteArray *out, QString *err)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (err) *err = QStringLiteral("cannot read %1: %2").arg(path, f.errorString());
        return false;
    }
    if (f.size() > maxBytes) {
        if (err) *err = QStringLiteral("%1 is larger than %2 bytes").arg(path).arg(maxBytes);
        return false;
    }
    *out = f.readAll();
    return true;
}

} // namespace updraft::uds::fsu
