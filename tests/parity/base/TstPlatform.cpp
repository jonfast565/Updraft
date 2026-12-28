// base::Platform against QSysInfo, which the old core code used. machineId must not change by a single byte: fleet
// reports and activation seats are keyed by it, so a different hash would make every machine look new.
#include "support/Test.h"
#include "updraft/base/Platform.h"

#include <QCryptographicHash>
#include <QDir>
#include <QLocale>
#include <QSysInfo>
#include <QtCore>

using updraft::base::Platform;

class TstPlatform : public QObject
{
public:
    void homeAndTempFollowQDir()
    {
        const QByteArray home = qgetenv("HOME");
        const QByteArray tmp = qgetenv("TMPDIR");
        const bool hadTmp = qEnvironmentVariableIsSet("TMPDIR");

#ifndef _WIN32
        for (const char* h : { "/Users/a", "/home/b/", "/x//y/./z/../w", "/" })
        {
            qputenv("HOME", h);
            UPDRAFT_COMPARE(QString::fromStdString(updraft::base::Platform::homeDir()), QDir::homePath());
        }

        qunsetenv("HOME");
        UPDRAFT_COMPARE(QString::fromStdString(updraft::base::Platform::homeDir()), QDir::homePath());

        for (const char* t : { "/usr/share/", "/tmp", "/usr//lib/../share/", "/" })
        {
            qputenv("TMPDIR", t);
            UPDRAFT_COMPARE(QString::fromStdString(updraft::base::Platform::tempDir()), QDir::tempPath());
        }

        qputenv("TMPDIR", "/no-such//b/../c/"); // Qt on Linux says "" for one that is not there
        UPDRAFT_COMPARE(updraft::base::Platform::tempDir(), std::string("/no-such/c"));
        qunsetenv("TMPDIR");
        UPDRAFT_COMPARE(QString::fromStdString(updraft::base::Platform::tempDir()), QDir::tempPath());
#endif
        qputenv("HOME", home);

        if (hadTmp)
        {
            qputenv("TMPDIR", tmp);
        }
        else
        {
            qunsetenv("TMPDIR");
        }

        UPDRAFT_COMPARE(QString::fromStdString(updraft::base::Platform::homeDir()),
                        QDir::fromNativeSeparators(QDir::homePath()));

#ifdef Q_OS_WIN
        // GetTempPath2W: a service running as SYSTEM gets its own C:\Windows\SystemTemp, where Qt (GetTempPathW) gives
        // the shared C:\Windows\Temp
        const QString mine = QString::fromStdString(updraft::base::Platform::tempDir());
        if (!mine.endsWith("/SystemTemp", Qt::CaseInsensitive))
        {
            UPDRAFT_COMPARE(mine, QDir::fromNativeSeparators(QDir::tempPath()));
        }
#else
        UPDRAFT_COMPARE(QString::fromStdString(updraft::base::Platform::tempDir()),
                        QDir::fromNativeSeparators(QDir::tempPath()));
#endif
    }

    void machineIdIsUnchanged()
    {
        QByteArray id = QSysInfo::machineUniqueId();

        if (id.isEmpty())
        {
            id = QSysInfo::machineHostName().toUtf8();
        }

        const QString old =
            QString::fromLatin1(QCryptographicHash::hash(id, QCryptographicHash::Sha256).toHex().left(32));

        UPDRAFT_COMPARE(QString::fromStdString(Platform::rawMachineId()),
                        QString::fromUtf8(QSysInfo::machineUniqueId()));
        UPDRAFT_COMPARE(QString::fromStdString(Platform::machineId()), old);
        UPDRAFT_COMPARE(Platform::machineId().size(), size_t(32));
    }

    void localeNameIsQLocaleSystemName()
    {
        UPDRAFT_COMPARE(QString::fromStdString(updraft::base::Platform::localeName()), QLocale::system().name());
    }

    void platformIdMatchesQSysInfo()
    {
        const QString cpuArchitecture = QSysInfo::currentCpuArchitecture();
        const QString arch = cpuArchitecture == u"x86_64"                                     ? "x64"
                             : (cpuArchitecture == u"arm64" || cpuArchitecture == u"aarch64") ? "arm64"
                             : cpuArchitecture == u"i386"                                     ? "x86"
                                                                                              : "unknown";

        UPDRAFT_COMPARE(QString::fromStdString(Platform::archName(Platform::currentArch())), arch);
        UPDRAFT_COMPARE(QString::fromStdString(Platform::hostName()), QSysInfo::machineHostName());
#if defined(Q_OS_MACOS)
        UPDRAFT_COMPARE(QString::fromStdString(Platform::currentPlatformId()), "macos-" + arch);
#endif
    }
};

UPDRAFT_CASE(TstPlatform, homeAndTempFollowQDir)
UPDRAFT_CASE(TstPlatform, machineIdIsUnchanged)
UPDRAFT_CASE(TstPlatform, localeNameIsQLocaleSystemName)
UPDRAFT_CASE(TstPlatform, platformIdMatchesQSysInfo)
