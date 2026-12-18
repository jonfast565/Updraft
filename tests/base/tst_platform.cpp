// base::Platform against QSysInfo, which the old core code used. machineId must not change by a single byte: fleet
// reports and activation seats are keyed by it, so a different hash would make every machine look new.
#include "updraft/base/Platform.h"

#include <QCryptographicHash>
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
