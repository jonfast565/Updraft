#include "updraft/agent/StatePrep.h"
#include "updraft/base/Fs.h"
#include "updraft/core/TrustedPath.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>

namespace updraft::agent {

namespace {
QString normalize(const QString &p)
{
    QString s = p;
#ifndef Q_OS_WIN
    s.replace(u'\\', u'/');   // the Windows installer script also runs (in tests) on POSIX
#endif
    return QDir::cleanPath(s);
}

bool existsAny(const QString &p) { return base::Fs::existsAny(p.toStdString()); }

QString stamp() { return QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyyMMddHHmmsszzz")); }

bool moveAside(const QString &path, const QString &destDir, QStringList *done, QString *err)
{
    const QString target = (destDir.isEmpty() ? path : destDir + u'/' + QFileInfo(path).fileName()) + QStringLiteral(".untrusted-") + stamp();
    if (!QDir().rename(path, target)) { *err = QStringLiteral("cannot move the untrusted %1 aside").arg(path); return false; }
    *done << QStringLiteral("moved untrusted %1 to %2").arg(path, target);
    return true;
}
} // namespace

bool prepareStateDir(const QString &stateDirIn, const QString &configIn, const QString &sampleIn, QStringList *done, QString *err)
{
    const QString dir = normalize(stateDirIn), config = configIn.isEmpty() ? QString() : normalize(configIn);
    const QString sample = sampleIn.isEmpty() ? QString() : normalize(sampleIn);
    QString why;
    if (existsAny(dir) && !isTrustedPath(dir, &why)) {
        // ours but too open: keep it and sort out its contents below; anything else is not ours to look inside
        const bool oursButOpen = QFileInfo(dir).isDir() && isOwnedByUs(dir);
        if (!oursButOpen && !moveAside(dir, {}, done, err)) return false;
    }
    if (!makePrivateDir(dir, 0700, &why)) { *err = why; return false; }
    // after the restriction (which on Windows also re-applies inheritance to the children), sort out the contents
    QStringList bad;
    QDirIterator it(dir, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString p = it.next();
        if (!isTrustedPath(p, &why)) bad << p;
    }
    if (!bad.isEmpty()) {
        const QString quarantine = dir + QStringLiteral(".quarantine-") + stamp();
        if (!makePrivateDir(quarantine, 0700, &why)) { *err = why; return false; }
        // deepest first is not needed: moving a directory moves what is below it, so skip entries already gone
        for (const QString &p : std::as_const(bad))
            if (existsAny(p) && !moveAside(p, quarantine, done, err)) return false;
    }
    if (!config.isEmpty()) {
        if (existsAny(config) && !isTrustedPath(config, &why)) {
            if (!moveAside(config, {}, done, err)) return false;
        }
        if (!existsAny(config) && !sample.isEmpty()) {
            if (!QFile::copy(sample, config)) { *err = QStringLiteral("cannot create %1 from %2").arg(config, sample); return false; }
            QFile::setPermissions(config, QFile::ReadOwner | QFile::WriteOwner);
            *done << QStringLiteral("created %1 from the sample").arg(config);
        }
        if (existsAny(config) && !isTrustedPath(config, &why)) { *err = why; return false; }
    }
    return true;
}

} // namespace updraft::agent
