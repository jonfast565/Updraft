// base::Platform against QSysInfo, which the old core code used. machineId must not change by a single byte: fleet
// reports and activation seats are keyed by it, so a different hash would make every machine look new.
#include "updraft/base/Platform.h"

#include <QCryptographicHash>
#include <QDir>
#include <QLocale>
#include <QSysInfo>
#include "Test.h"
#include <QtCore>

using updraft::base::Platform;

class TstPlatform : public QObject {
public:
    void machineIdIsUnchanged()
    {
        QByteArray id = QSysInfo::machineUniqueId();
        if (id.isEmpty()) id = QSysInfo::machineHostName().toUtf8();
        const QString old = QString::fromLatin1(QCryptographicHash::hash(id, QCryptographicHash::Sha256).toHex().left(32));
        UPDRAFT_COMPARE(QString::fromStdString(Platform::rawMachineId()), QString::fromUtf8(QSysInfo::machineUniqueId()));
        UPDRAFT_COMPARE(QString::fromStdString(Platform::machineId()), old);
        UPDRAFT_COMPARE(Platform::machineId().size(), size_t(32));
    }


    void localeNameIsQLocaleSystemName()
    {
        UPDRAFT_COMPARE(QString::fromStdString(updraft::base::Platform::localeName()), QLocale::system().name());
    }

    void platformIdMatchesQSysInfo()
    {
        const QString a = QSysInfo::currentCpuArchitecture();
        const QString arch = a == u"x86_64" ? "x64" : (a == u"arm64" || a == u"aarch64") ? "arm64" : a == u"i386" ? "x86" : "unknown";
        UPDRAFT_COMPARE(QString::fromStdString(Platform::archName(Platform::currentArch())), arch);
        UPDRAFT_COMPARE(QString::fromStdString(Platform::hostName()), QSysInfo::machineHostName());
#if defined(Q_OS_MACOS)
        UPDRAFT_COMPARE(QString::fromStdString(Platform::currentPlatformId()), "macos-" + arch);
#endif
    }
};

UPDRAFT_CASE(TstPlatform, machineIdIsUnchanged)
UPDRAFT_CASE(TstPlatform, localeNameIsQLocaleSystemName)
UPDRAFT_CASE(TstPlatform, platformIdMatchesQSysInfo)
