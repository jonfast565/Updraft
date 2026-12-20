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
    QTemporaryDir m_a, m_b;
};

} // namespace

class TstUdsFiles : public QObject {
public:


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

UPDRAFT_CASE(TstUdsFiles, queriesMatch)
