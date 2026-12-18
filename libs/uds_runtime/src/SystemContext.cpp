#include "updraft/uds/SystemContext.h"

#include <QDir>
#include <QStandardPaths>

namespace updraft::uds {

SystemContext SystemContext::host()
{
    SystemContext c;
    c.home = QDir::fromNativeSeparators(QStandardPaths::writableLocation(QStandardPaths::HomeLocation));
    c.temp = QDir::fromNativeSeparators(QDir::tempPath());
#if defined(Q_OS_WIN)
    auto env = [](const char *n, const QString &d) { return QDir::fromNativeSeparators(qEnvironmentVariable(n, d)); };
    c.programFiles = env("ProgramFiles(x86)", QStringLiteral("C:/Program Files (x86)"));
    c.programFiles64 = env("ProgramW6432", env("ProgramFiles", QStringLiteral("C:/Program Files")));
    c.appData = env("APPDATA", c.home + QStringLiteral("/AppData/Roaming"));
    c.localAppData = env("LOCALAPPDATA", c.home + QStringLiteral("/AppData/Local"));
    c.appDirAdmin = c.programFiles64;
    c.appDirUser = c.localAppData + QStringLiteral("/Programs");
    c.startMenuPrograms = c.appData + QStringLiteral("/Microsoft/Windows/Start Menu/Programs");
    c.programData = env("ProgramData", QStringLiteral("C:/ProgramData"));
    c.commonStartMenuPrograms = c.programData + QStringLiteral("/Microsoft/Windows/Start Menu/Programs");
#elif defined(Q_OS_MACOS)
    c.programFiles = c.programFiles64 = QStringLiteral("/Applications");
    c.appData = c.localAppData = c.home + QStringLiteral("/Library/Application Support");
    c.appDirAdmin = QStringLiteral("/Applications");
    c.appDirUser = c.home + QStringLiteral("/Applications");
    c.startMenuPrograms = c.commonStartMenuPrograms = QStringLiteral("/Applications");
    c.programData = QStringLiteral("/Library/Application Support");
#else
    c.programFiles = c.programFiles64 = QStringLiteral("/opt");
    c.appData = c.home + QStringLiteral("/.config");
    c.localAppData = c.home + QStringLiteral("/.local/share");
    c.appDirAdmin = QStringLiteral("/opt");
    c.appDirUser = c.home + QStringLiteral("/.local/opt");
    c.startMenuPrograms = c.localAppData + QStringLiteral("/applications");
    c.commonStartMenuPrograms = QStringLiteral("/usr/local/share/applications");
    c.programData = QStringLiteral("/var/lib");
#endif
    c.desktop = c.home + QStringLiteral("/Desktop");
    return c;
}

SystemContext SystemContext::sandbox(const QString &root)
{
    SystemContext c;
    c.home = root + QStringLiteral("/home");
    c.temp = root + QStringLiteral("/tmp");
    c.programFiles = root + QStringLiteral("/programfiles");
    c.programFiles64 = root + QStringLiteral("/programfiles64");
    c.appData = c.home + QStringLiteral("/appdata");
    c.localAppData = c.home + QStringLiteral("/localappdata");
    c.desktop = c.home + QStringLiteral("/Desktop");
    c.startMenuPrograms = c.home + QStringLiteral("/startmenu");
    c.appDirAdmin = root + QStringLiteral("/appdir-admin");
    c.appDirUser = root + QStringLiteral("/appdir-user");
    c.programData = root + QStringLiteral("/programdata");
    c.commonStartMenuPrograms = c.programData + QStringLiteral("/startmenu");
    c.sysRoot = root + QStringLiteral("/sys");
    return c;
}

} // namespace updraft::uds
