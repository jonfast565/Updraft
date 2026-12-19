#pragma once
// Internal: platform-integration helpers shared by the op modules (shortcuts, services, registry). UTF-8 std strings.
#include "updraft/uds/Registry.h"
#include "updraft/uds/SystemRules.h"

#include "updraft/base/Json.h"

#include <string>
#include <vector>

namespace updraft::uds {

// True only when built with -DUPDRAFT_WINDOWS_SUPPORT=ON on Windows: real registry / .lnk / SCM access.
#if defined(UPDRAFT_WINDOWS_SUPPORT) && defined(_WIN32)
inline constexpr bool kWindowsNative = true;
#else
inline constexpr bool kWindowsNative = false;
#endif

// Command lines run on the system (sc.exe, systemctl, launchctl, lsregister, update-mime-database ...).
class SystemCommand {
public:
    // Runs to completion (one minute at most); false with *err (the command and what it printed) on failure.
    static bool run(const std::string &program, const std::vector<std::string> &args, std::string *err);
    // Undo action {k:"os_cmd", cmds:[[program,args...],...]}: runs each command; failures are reported but do not stop the rest.
    static base::Json undo(const SystemRules::Commands &cmds);
    static std::string applyUndo(const base::Json &action);
    // Undo action {k:"service_remove", root, name}: deletes a Windows service (its registry key in a sandbox).
    static std::string applyServiceRemove(const base::Json &action);
};

// Native Windows shell integration (PlatformWin.cpp); elsewhere the shortcut fails with an explanation and the
// notifications do nothing.
class WindowsShell {
public:
    static bool writeShortcut(const std::string &lnk, const std::string &target, const std::string &args, const std::string &icon,
                              const std::string &description, const std::string &workDir, std::string *err);
    static void broadcastEnvironmentChange();   // WM_SETTINGCHANGE "Environment"
    static void notifyAssociationsChanged();    // SHChangeNotify SHCNE_ASSOCCHANGED
};

// macOS LaunchServices: which app opens files with an extension. `root` empty = the real system (macOS builds
// only); otherwise a sandbox stand-in, <root>/launchservices.json ({"registered":[app paths], "defaults":{".ext": bundle id}}).
class LaunchServices {
public:
    static bool registerApp(const std::string &root, const std::string &appPath, std::string *err);
    static std::string defaultHandler(const std::string &root, const std::string &ext);   // bundle id; "" when none or unknown
    // *pending: macOS asked the user to confirm the change (macOS 12+ does for some types) and they have not answered
    // yet; it takes effect if they confirm. Not an error.
    static bool setDefaultHandler(const std::string &root, const std::string &ext, const std::string &bundleId, std::string *err,
                                  bool *pending = nullptr);
    // Undo action that puts `previous` back as the handler (nothing to do when there was none: removing the app is enough).
    static base::Json undoDefault(const std::string &root, const std::string &ext, const std::string &previous);
    static std::string applyUndo(const base::Json &action);

private:
    // PlatformMac.mm; elsewhere they fail with an explanation
    static bool nativeRegister(const std::string &appPath, std::string *err);
    static std::string nativeDefault(const std::string &ext);
    static bool nativeSetDefault(const std::string &ext, const std::string &bundleId, std::string *err, bool *pending);
};

} // namespace updraft::uds
