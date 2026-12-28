// base::AppPaths against the QStandardPaths-based code it replaced (kept below as the reference), on this platform.
#include "support/Test.h"
#include "updraft/base/AppPaths.h"

#include <QFileInfo>
#include <QScopeGuard>
#include <QTemporaryDir>
#ifndef _WIN32
#include <unistd.h>
#endif
#include <QDir>
#include <QStandardPaths>
#include <QtCore>
#include <QString>

namespace old
{

using Scope = updraft::base::AppPaths::Scope;

namespace
{

QString appName()
{
    return QStringLiteral("Updraft");
}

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

}

QString stateDir(Scope scope)
{
    return scope == Scope::System ? systemBase() : userBase();
}

QString cacheDir(Scope scope)
{
#if defined(Q_OS_LINUX)
    if (scope == Scope::System)
    {
        return QStringLiteral("/var/cache/updraft");
    }
#endif

    if (scope == Scope::User)
    {
        return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + u'/' + appName();
    }

    return stateDir(scope) + QStringLiteral("/cache");
}

QString logDir(Scope scope)
{
#if defined(Q_OS_LINUX)
    if (scope == Scope::System)
    {
        return QStringLiteral("/var/log/updraft");
    }
#elif defined(Q_OS_MACOS)
    if (scope == Scope::System)
    {
        return QStringLiteral("/Library/Logs/") + appName();
    }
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
    {
        return QStringLiteral("/run/updraft.sock");
    }

    const QString rt = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);

    return (rt.isEmpty() ? userBase() : rt) + QStringLiteral("/updraft.sock");
#endif
}

} // namespace old

using updraft::base::AppPaths;

class TstAppPaths : public QObject
{
public:
    void matchesTheQtPathsOnThisPlatform() { check(); }

    // macOS search paths ignore $HOME (a daemon started with another HOME still finds its files).
    void matchesWithAnotherHome()
    {
        const QByteArray saved = qgetenv("HOME");

        qputenv("HOME", "/nonexistent-home");
        check();
        qputenv("HOME", saved);
    }

    // Without a runtime folder Qt makes one with a known name in /tmp; the agent's socket does not go there.
    void withoutARuntimeFolder()
    {
#if !defined(Q_OS_WIN) && !defined(Q_OS_MACOS)
        const QByteArray saved = qgetenv("XDG_RUNTIME_DIR");

        qunsetenv("XDG_RUNTIME_DIR");

        const std::string run = "/run/user/" + std::to_string(::getuid());
        const std::string folder =
            QFileInfo(QString::fromStdString(run)).isDir() ? run : AppPaths::stateDir(AppPaths::Scope::User);

        UPDRAFT_COMPARE(AppPaths::ipcSocketName(AppPaths::Scope::User), folder + "/updraft.sock");

        if (!saved.isNull())
        {
            qputenv("XDG_RUNTIME_DIR", saved);
        }
#endif
    }

private:
    void check()
    {
#if !defined(Q_OS_WIN) && !defined(Q_OS_MACOS)
        const QTemporaryDir runtime; // private to this user, as Qt wants it
        const QByteArray saved = qgetenv("XDG_RUNTIME_DIR");

        qputenv("XDG_RUNTIME_DIR", runtime.path().toUtf8());

        const auto restoreFolder = [&]
        {
            saved.isNull() ? qunsetenv("XDG_RUNTIME_DIR") : qputenv("XDG_RUNTIME_DIR", saved);
        };

        const auto back = qScopeGuard(restoreFolder);
#endif

        for (const auto s : { AppPaths::Scope::System, AppPaths::Scope::User })
        {
            UPDRAFT_COMPARE(QString::fromStdString(AppPaths::stateDir(s)), old::stateDir(s));
            UPDRAFT_COMPARE(QString::fromStdString(AppPaths::cacheDir(s)), old::cacheDir(s));
            UPDRAFT_COMPARE(QString::fromStdString(AppPaths::logDir(s)), old::logDir(s));
            UPDRAFT_COMPARE(QString::fromStdString(AppPaths::databaseFile(s)), old::databaseFile(s));
            UPDRAFT_COMPARE(QString::fromStdString(AppPaths::ipcSocketName(s)), old::ipcSocketName(s));
        }
    }
};

UPDRAFT_CASE(TstAppPaths, matchesTheQtPathsOnThisPlatform)
UPDRAFT_CASE(TstAppPaths, matchesWithAnotherHome)
UPDRAFT_CASE(TstAppPaths, withoutARuntimeFolder)
