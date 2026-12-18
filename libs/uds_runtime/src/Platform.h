#pragma once
// Internal: platform-integration helpers shared by the op modules (shortcuts, services, registry).
#include "updraft/uds/Registry.h"

#include <QJsonObject>
#include <QString>
#include <QStringList>

namespace updraft::uds {

// True only when built with -DUPDRAFT_WINDOWS_SUPPORT=ON on Windows: real registry / .lnk / SCM access.
#if defined(UPDRAFT_WINDOWS_SUPPORT) && defined(Q_OS_WIN)
inline constexpr bool kWindowsNative = true;
#else
inline constexpr bool kWindowsNative = false;
#endif

QJsonObject regValueUndo(const QString &root, const QString &key, const QString &name, const RegValue *old, bool keyExisted);
QJsonObject regTreeUndo(const QString &root, const RegTree &tree);
QString applyServiceRemove(const QJsonObject &action);
// Undo action {k:"os_cmd", cmds:[[program,args...],...]}: runs each command; failures are reported but do not stop the rest.
QString applyOsCommands(const QJsonObject &action);
QJsonObject osCommandsUndo(const QList<QStringList> &cmds);

// Native Windows implementations (PlatformWin.cpp); stubs elsewhere return false with an explanation.
bool writeWindowsShortcut(const QString &lnk, const QString &target, const QString &args, const QString &icon,
                          const QString &description, const QString &workDir, QString *err);
// Runs a service-control command line (sc.exe / systemctl / launchctl); returns false with *err on failure.
// Tells running programs that the environment changed (WM_SETTINGCHANGE on Windows); no-op elsewhere.
void broadcastEnvironmentChange();
bool runServiceControl(const QString &program, const QStringList &args, QString *err);

// Tells Explorer that file associations changed (SHChangeNotify SHCNE_ASSOCCHANGED); no-op elsewhere.
void notifyAssociationsChanged();

// macOS LaunchServices: which app opens files with an extension. `root` empty = the real system (macOS builds
// only); otherwise a sandbox stand-in, <root>/launchservices.json ({"registered":[app paths], "defaults":{".ext": bundle id}}).
namespace launchservices {
bool registerApp(const QString &root, const QString &appPath, QString *err);
QString defaultHandler(const QString &root, const QString &ext);   // bundle id; "" when none or unknown
// *pending: macOS asked the user to confirm the change (macOS 12+ does for some types) and they have not answered yet;
// it takes effect if they confirm. Not an error.
bool setDefaultHandler(const QString &root, const QString &ext, const QString &bundleId, QString *err, bool *pending = nullptr);
// Undo action that puts `previous` back as the handler (nothing to do when there was none: removing the app is enough).
QJsonObject undoDefault(const QString &root, const QString &ext, const QString &previous);
QString applyUndo(const QJsonObject &action);
}

// Native macOS implementations (PlatformMac.mm); elsewhere they fail with an explanation.
bool macRegisterApp(const QString &appPath, QString *err);
QString macDefaultHandler(const QString &ext);
bool macSetDefaultHandler(const QString &ext, const QString &bundleId, QString *err, bool *pending = nullptr);

} // namespace updraft::uds
