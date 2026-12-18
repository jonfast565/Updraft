#include "updraft/core/Platform.h"

#include <QCryptographicHash>
#include <QSysInfo>

namespace updraft {

Os currentOs()
{
#if defined(Q_OS_WIN)
    return Os::Windows;
#elif defined(Q_OS_MACOS)
    return Os::MacOS;
#elif defined(Q_OS_LINUX)
    return Os::Linux;
#else
    return Os::Unknown;
#endif
}

Arch currentArch()
{
    const QString a = QSysInfo::currentCpuArchitecture();
    if (a == u"x86_64") return Arch::X64;
    if (a == u"arm64" || a == u"aarch64") return Arch::Arm64;
    if (a == u"i386") return Arch::X86;
    return Arch::Unknown;
}

QString osName(Os os)
{
    switch (os) {
    case Os::Windows: return QStringLiteral("windows");
    case Os::MacOS: return QStringLiteral("macos");
    case Os::Linux: return QStringLiteral("linux");
    case Os::Unknown: break;
    }
    return QStringLiteral("unknown");
}

QString archName(Arch a)
{
    switch (a) {
    case Arch::X64: return QStringLiteral("x64");
    case Arch::Arm64: return QStringLiteral("arm64");
    case Arch::X86: return QStringLiteral("x86");
    case Arch::Unknown: break;
    }
    return QStringLiteral("unknown");
}

QString currentPlatformId()
{
    return osName(currentOs()) + u'-' + archName(currentArch());
}

QString machineId()
{
    QByteArray id = QSysInfo::machineUniqueId();
    if (id.isEmpty())
        id = QSysInfo::machineHostName().toUtf8();
    // Hash so the raw OS identifier is never exposed in logs or policy matching.
    return QString::fromLatin1(QCryptographicHash::hash(id, QCryptographicHash::Sha256).toHex().left(32));
}

} // namespace updraft
