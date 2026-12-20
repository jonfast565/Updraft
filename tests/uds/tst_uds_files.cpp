#include "updraft/uds/Files.h"

#include "updraft/core/FileModes.h"

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QTemporaryDir>
#include "Test.h"
#include <QtCore>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

// The Qt helpers uds::Files replaced, kept to run the same steps on twin trees.
namespace reference {
using namespace updraft;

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

bool existsAny(const QString &path) { return QFileInfo(path).isSymLink() || QFileInfo::exists(path); }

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

} // namespace reference

using updraft::uds::Files;

namespace {

// Two identical trees, one per implementation, and a snapshot to compare them.
class Twins {
public:
    Twins()
    {
        for (QTemporaryDir *d : {&m_a, &m_b}) build(d->path());
    }
    QString a(const QString &rel) const { return m_a.path() + u'/' + rel; }
    std::string b(const QString &rel) const { return (m_b.path() + u'/' + rel).toStdString(); }

    QStringList stdTree() const { return snapshot(m_b.path()); }
    QString differences() const
    {
        const QStringList x = snapshot(m_a.path()), y = snapshot(m_b.path());
        if (x == y) return {};
        QStringList d;
        for (const QString &l : x) if (!y.contains(l)) d << "qt only: " + l;
        for (const QString &l : y) if (!x.contains(l)) d << "std only: " + l;
        return d.join("\n");
    }

private:
    static void put(const QString &p, const QByteArray &data, int mode)
    {
        QDir().mkpath(QFileInfo(p).path());
        QFile f(p);
        if (!f.open(QIODevice::WriteOnly)) qFatal("cannot build the test tree");
        f.write(data);
        f.close();
        ::chmod(QFile::encodeName(p).constData(), mode_t(mode));
    }
    static void build(const QString &r)
    {
        put(r + "/f.txt", "hello\n", 0644);
        put(r + "/x.sh", "#!/bin/sh\n", 0755);
        put(r + "/ro.txt", "ro", 0444);
        put(r + "/d/one", "1", 0600);
        put(r + "/d/sub/two", "22", 0640);
        put(r + "/d/.hidden", "h", 0644);
        put(r + "/dest/old", "old", 0644);
        put(r + "/existing.txt", "previous", 0600);
        QFile::link("f.txt", r + "/link-file");
        QFile::link("d", r + "/link-dir");
        QFile::link("nowhere", r + "/dangling");
        QFile::link("d/one", r + "/d/link-in");
    }
    static QStringList snapshot(const QString &root)
    {
        QStringList out;
        QDirIterator it(root, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString p = it.next();
            struct stat st {};
            ::lstat(QFile::encodeName(p).constData(), &st);
            QString line = p.mid(root.size()) + QStringLiteral(" mode=%1").arg(st.st_mode & 07777, 0, 8);
            if (S_ISLNK(st.st_mode)) line += " -> " + QFile::symLinkTarget(p).mid(QFileInfo(root).canonicalFilePath().size());
            else if (S_ISREG(st.st_mode)) { QFile f(p); if (f.open(QIODevice::ReadOnly)) line += " " + QString::fromLatin1(f.readAll().toHex()); }
            out << line;
        }
        out.sort();
        return out;
    }
    QTemporaryDir m_a, m_b;
};

} // namespace

class TstUdsFiles : public QObject {
public:
    void sameTreesAndResultsAsTheQtHelpers_data()
    {
        ::updraft::test::Rows::column("op");
        ::updraft::test::Rows::column("from");
        ::updraft::test::Rows::column("to");
        const QStringList paths = {"f.txt", "x.sh", "ro.txt", "d", "d/sub", "link-file", "link-dir", "dangling", "missing", "dest",
                                   "existing.txt", "new/deep/file", "d/link-in"};
        for (const char *op : {"copyFile", "copyTree", "moveTree", "removeTree", "removeFileOrLink", "writeFile", "writeFileKeep",
                               "installFile", "installFileMode", "installFileBadSum", "ensureParent", "makeSymlink"})
            for (const QString &from : paths)
                for (const QString &to : {QStringLiteral("dest"), QStringLiteral("out.txt"), QStringLiteral("existing.txt"), QStringLiteral("new/deep/file"),
                                          QStringLiteral("link-file"), QStringLiteral("dangling")})
                    ::updraft::test::Rows::newRow(qPrintable(QString("%1 %2 %3").arg(op, from, to))) << static_cast<QString>(QString(op)) << static_cast<QString>(from) << static_cast<QString>(to);
    }

    void sameTreesAndResultsAsTheQtHelpers()
    {
        UPDRAFT_FETCH(QString, op);
        UPDRAFT_FETCH(QString, from);
        UPDRAFT_FETCH(QString, to);
        Twins t;
        QString qerr;
        std::string serr;
        bool q = false, s = false;
        // Where the Qt helpers were wrong, std must do what is right instead of what they did.
        const bool fromMissing = !QFileInfo(t.a(from)).isSymLink() && !QFileInfo::exists(t.a(from));
        if ((op == "copyTree" || op == "moveTree") && fromMissing) {
            const QStringList before = t.stdTree();
            REQUIRE((op == "copyTree" ? !Files::copyTree(t.b(from), t.b(to), &serr) : !Files::moveTree(t.b(from), t.b(to), &serr)));
            UPDRAFT_COMPARE(t.stdTree(), before);   // the Qt helpers left an empty mode-0000 folder (or zeroed an existing one)
            return;
        }
        if (op == "moveTree" && to == "dangling" && QFileInfo(t.a(from)).isFile()) {
            QByteArray want;
            REQUIRE(reference::readFileLimited(t.a(from), 1 << 20, &want, &qerr));
            REQUIRE(Files::moveTree(t.b(from), t.b(to), &serr));
            std::string got;
            REQUIRE(Files::readLink(t.b(to)).empty());    // the link is replaced, as copyFile does; Qt wrote through it
            REQUIRE(Files::readFileLimited(t.b(to), 1 << 20, &got, &serr));
            UPDRAFT_COMPARE(QByteArray::fromStdString(got), want);
            REQUIRE(!Files::existsAny(t.b("nowhere")));
            return;
        }
        const QByteArray data = "new contents\n";
        const QString sum = QString::fromLatin1(QCryptographicHash::hash("hello\n", QCryptographicHash::Sha256).toHex());
        if (op == "copyFile") { q = reference::copyFile(t.a(from), t.a(to), &qerr); s = Files::copyFile(t.b(from), t.b(to), &serr); }
        else if (op == "copyTree") { q = reference::copyTree(t.a(from), t.a(to), &qerr); s = Files::copyTree(t.b(from), t.b(to), &serr); }
        else if (op == "moveTree") { q = reference::moveTree(t.a(from), t.a(to), &qerr); s = Files::moveTree(t.b(from), t.b(to), &serr); }
        else if (op == "removeTree") { q = reference::removeTree(t.a(from), &qerr); s = Files::removeTree(t.b(from), &serr); }
        else if (op == "removeFileOrLink") { q = reference::removeFileOrLink(t.a(from)); s = Files::removeFileOrLink(t.b(from)); }
        else if (op == "writeFile") { q = reference::writeFile(t.a(from), data, -1, &qerr); s = Files::writeFile(t.b(from), data.toStdString(), -1, &serr); }
        else if (op == "writeFileKeep") { q = reference::writeFile(t.a(from), data, 0751, &qerr); s = Files::writeFile(t.b(from), data.toStdString(), 0751, &serr); }
        else if (op == "installFile") { q = reference::installFile(t.a(from), t.a(to), {}, -1, &qerr, {}); s = Files::installFile(t.b(from), t.b(to), {}, -1, &serr); }
        else if (op == "installFileMode") { q = reference::installFile(t.a(from), t.a(to), sum, 0700, &qerr, {}); s = Files::installFile(t.b(from), t.b(to), sum.toStdString(), 0700, &serr); }
        else if (op == "installFileBadSum") { q = reference::installFile(t.a(from), t.a(to), "00", -1, &qerr, {}); s = Files::installFile(t.b(from), t.b(to), "00", -1, &serr); }
        else if (op == "ensureParent") { q = reference::ensureParent(t.a(from) + "/x", &qerr); s = Files::ensureParent(t.b(from) + "/x", &serr); }
        else if (op == "makeSymlink") { q = reference::makeSymlink(from, t.a(to), &qerr); s = Files::makeSymlink(from.toStdString(), t.b(to), &serr); }
        REQUIRE_MESSAGE(q == s, qPrintable(QString("qt %1 (%2), std %3 (%4)").arg(q).arg(qerr).arg(s).arg(QString::fromStdString(serr))));
        const QString d = t.differences();
        REQUIRE_MESSAGE(d.isEmpty(), qPrintable(d));
    }

    void queriesMatch()
    {
        Twins t;
        for (const QString &p : {"f.txt", "x.sh", "d", "link-file", "link-dir", "dangling", "missing", "d/sub/two", "missing/a/b", "d/sub/x/y"}) {
            UPDRAFT_COMPARE(Files::modeOf(t.b(p)), reference::modeOf(t.a(p)));
            UPDRAFT_COMPARE(Files::existsAny(t.b(p)), reference::existsAny(t.a(p)));
            UPDRAFT_COMPARE(QString::fromStdString(Files::readLink(t.b(p))), reference::readLink(t.a(p)));
            QStringList rel;
            for (const std::string &m : Files::missingDirs(t.b(p))) rel << QString::fromStdString(m).mid(int(t.b("").size()));
            QStringList want;
            for (const QString &m : reference::missingDirs(t.a(p))) want << m.mid(t.a("").size());
            UPDRAFT_COMPARE(rel, want);
            UPDRAFT_COMPARE(Files::isInside(t.b(p), t.b("d")), reference::isInside(t.a(p), t.a("d")));
            QByteArray qd;
            std::string sd, se;
            QString qe;
            for (qint64 cap : {qint64(1), qint64(1000)}) {
                const bool qr = reference::readFileLimited(t.a(p), cap, &qd, &qe);
                UPDRAFT_COMPARE(Files::readFileLimited(t.b(p), cap, &sd, &se), qr);
                if (qr) UPDRAFT_COMPARE(QByteArray::fromStdString(sd), qd);
            }
        }
    }
};

UPDRAFT_DATA_CASE(TstUdsFiles, sameTreesAndResultsAsTheQtHelpers)
UPDRAFT_CASE(TstUdsFiles, queriesMatch)
