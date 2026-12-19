// base::Platform against QSysInfo, which the old core code used. machineId must not change by a single byte: fleet
// reports and activation seats are keyed by it, so a different hash would make every machine look new.
#include "updraft/base/Platform.h"

#include <QCryptographicHash>
#include <QDir>
#include <QLocale>
#include <QSysInfo>
#include <QtTest>

using updraft::base::Platform;

class TstPlatform : public QObject {
    Q_OBJECT
private slots:
    void machineIdIsUnchanged()
    {
        QByteArray id = QSysInfo::machineUniqueId();
        if (id.isEmpty()) id = QSysInfo::machineHostName().toUtf8();
        const QString old = QString::fromLatin1(QCryptographicHash::hash(id, QCryptographicHash::Sha256).toHex().left(32));
        QCOMPARE(QString::fromStdString(Platform::rawMachineId()), QString::fromUtf8(QSysInfo::machineUniqueId()));
        QCOMPARE(QString::fromStdString(Platform::machineId()), old);
        QCOMPARE(Platform::machineId().size(), size_t(32));
    }

    void homeAndTempFollowQDir()
    {
        const QByteArray home = qgetenv("HOME"), tmp = qgetenv("TMPDIR");
        const bool hadTmp = qEnvironmentVariableIsSet("TMPDIR");
#ifndef _WIN32
        for (const char *h : {"/Users/a", "/home/b/", "/x//y/./z/../w", "/"}) {
            qputenv("HOME", h);
            QCOMPARE(QString::fromStdString(updraft::base::Platform::homeDir()), QDir::homePath());
        }
        qunsetenv("HOME");
        QCOMPARE(QString::fromStdString(updraft::base::Platform::homeDir()), QDir::homePath());
        for (const char *t : {"/var/folders/xy/T/", "/tmp", "/a//b/../c/", "/"}) {
            qputenv("TMPDIR", t);
            QCOMPARE(QString::fromStdString(updraft::base::Platform::tempDir()), QDir::tempPath());
        }
        qunsetenv("TMPDIR");
        QCOMPARE(QString::fromStdString(updraft::base::Platform::tempDir()), QDir::tempPath());
#endif
        qputenv("HOME", home);
        if (hadTmp) qputenv("TMPDIR", tmp);
        else qunsetenv("TMPDIR");
        QCOMPARE(QString::fromStdString(updraft::base::Platform::homeDir()), QDir::fromNativeSeparators(QDir::homePath()));
        QCOMPARE(QString::fromStdString(updraft::base::Platform::tempDir()), QDir::fromNativeSeparators(QDir::tempPath()));
    }

    void localeNameIsQLocaleSystemName()
    {
        QCOMPARE(QString::fromStdString(updraft::base::Platform::localeName()), QLocale::system().name());
    }

    void platformIdMatchesQSysInfo()
    {
        const QString a = QSysInfo::currentCpuArchitecture();
        const QString arch = a == u"x86_64" ? "x64" : (a == u"arm64" || a == u"aarch64") ? "arm64" : a == u"i386" ? "x86" : "unknown";
        QCOMPARE(QString::fromStdString(Platform::archName(Platform::currentArch())), arch);
        QCOMPARE(QString::fromStdString(Platform::hostName()), QSysInfo::machineHostName());
#if defined(Q_OS_MACOS)
        QCOMPARE(QString::fromStdString(Platform::currentPlatformId()), "macos-" + arch);
#endif
    }
};

QTEST_APPLESS_MAIN(TstPlatform)
#include "tst_platform.moc"
