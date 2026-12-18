#include "updraft/core/Paths.h"

#include <QDir>
#include <QStandardPaths>

namespace updraft::paths {

namespace {
QString appName() { return QStringLiteral("Updraft"); }

QString systemBase()
{
#if defined(Q_OS_WIN)
    const QString pd = qEnvironmentVariable("ProgramData", QStringLiteral("C:/ProgramData"));
    return QDir::fromNativeSeparators(pd) + u'/' + appName();
#elif defined(Q_OS_MACOS)
    return QStringLiteral("/Library/Application Support/") + appName();
#else
    return QStringLiteral("/var/lib/updraft");
#endif
}

QString userBase()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + u'/' + appName();
}
} // namespace

QString stateDir(Scope scope)
{
    return scope == Scope::System ? systemBase() : userBase();
}

QString cacheDir(Scope scope)
{
#if defined(Q_OS_LINUX)
    if (scope == Scope::System)
        return QStringLiteral("/var/cache/updraft");
#endif
    if (scope == Scope::User)
        return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + u'/' + appName();
    return stateDir(scope) + QStringLiteral("/cache");
}

QString logDir(Scope scope)
{
#if defined(Q_OS_LINUX)
    if (scope == Scope::System)
        return QStringLiteral("/var/log/updraft");
#elif defined(Q_OS_MACOS)
    if (scope == Scope::System)
        return QStringLiteral("/Library/Logs/") + appName();
#endif
    return stateDir(scope) + QStringLiteral("/logs");
}

QString databaseFile(Scope scope)
{
    return stateDir(scope) + QStringLiteral("/state.db");
}

QString ipcSocketName(Scope scope)
{
#if defined(Q_OS_WIN)
    return scope == Scope::System ? QStringLiteral("updraft-system")
                                  : QStringLiteral("updraft-user-") + qEnvironmentVariable("USERNAME");
#elif defined(Q_OS_MACOS)
    return scope == Scope::System ? QStringLiteral("/var/run/updraft.sock")
                                  : userBase() + QStringLiteral("/updraft.sock");
#else
    if (scope == Scope::System)
        return QStringLiteral("/run/updraft.sock");
    const QString rt = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    return (rt.isEmpty() ? userBase() : rt) + QStringLiteral("/updraft.sock");
#endif
}

} // namespace updraft::paths
