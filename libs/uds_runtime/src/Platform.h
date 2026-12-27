#pragma once
// Internal: platform-integration helpers shared by the op modules (shortcuts, services, registry). UTF-8 std strings.
#include "updraft/uds/OpApi.h"
#include "updraft/uds/Registry.h"
#include "updraft/uds/SystemRules.h"

#include "updraft/base/Json.h"

#include <string>
#include <vector>

namespace updraft::uds
{

// True only when built with -DUPDRAFT_WINDOWS_SUPPORT=ON on Windows: real registry / .lnk / SCM access.
#if defined(UPDRAFT_WINDOWS_SUPPORT) && defined(_WIN32)
inline constexpr bool kWindowsNative = true;
#else
inline constexpr bool kWindowsNative = false;
#endif

// The registry store an op works on: the SystemContext's stand-in in a sandbox, the real one in native Windows builds.
class Reg
{
public:
    static bool sandboxed(const OpEnv& env) { return !env.sys.sysRoot.empty(); }

    // Why a Windows-targeted op cannot run here ("" when it can): it needs a sandbox or a native Windows build.
    static std::string needNativeOrSandbox(const OpEnv& env);
    // What Windows reads from the registry by itself, such as a command to run at login: it skips one that has $INSTDIR with slashes, and says
    // nothing. So $INSTDIR gets backslashes there on a real system.
    static std::string nativeInstDir(const OpEnv& env, const std::string& text);
    bool open(const OpEnv& env, std::string* err);

    bool get(const std::string& key, const std::string& name, RegValue* v) const { return m_store->get(key, name, v); }

    bool keyExists(const std::string& key) const { return m_store->keyExists(key); }

    bool set(const std::string& key, const std::string& name, const RegValue& v, std::string* err) const
    {
        return m_store->set(key, name, v, err);
    }

    bool removeValue(const std::string& key, const std::string& name, std::string* err) const
    {
        return m_store->removeValue(key, name, err);
    }

    bool removeTree(const std::string& key, std::string* err) const { return m_store->removeTree(key, err); }

    void removeKeyIfEmpty(const std::string& key) const { m_store->removeKeyIfEmpty(key); }

    Undo::List valueUndo(const std::string& key, const std::string& name, const RegValue* old, bool keyExisted) const
    {
        return { Registry::valueUndo(m_root, key, name, old, keyExisted) };
    }

    Undo::List treeUndo(const std::string& key) const { return { Registry::treeUndo(m_root, m_store->snapshot(key)) }; }

    // Journaled single value write. Returns false with `out` set when the op must stop.
    // `owned`: uninstall removes the value only while it still holds what was written here (shared values such as an
    // extension's default ProgId, which another program may have taken over since).
    static bool put(OpEnv& env, const std::string& op, const std::string& key, const std::string& name,
                    const RegValue& v, OpOutcome* out, bool owned = false);

private:
    std::unique_ptr<RegistryStore> m_store;
    std::string m_root;
};

// A generated file (desktop entry, plist, unit, JSON record) written with full journaling and logged for uninstall.
class JournaledFile
{
public:
    static OpOutcome write(OpEnv& env, const std::string& op, const std::string& path, std::string_view data, int mode);
};

// The Windows registry strategy for EnvPath* / EnvSet / EnvDelete (EnvWindows.cpp).
std::unique_ptr<EnvBackend> makeWindowsEnvBackend();

// Command lines run on the system (sc.exe, systemctl, launchctl, lsregister, update-mime-database ...).
class SystemCommand
{
public:
    // Runs to completion (one minute at most); false with *err (the command and what it printed) on failure.
    static bool run(const std::string& program, const std::vector<std::string>& args, std::string* err);
    // Undo action {k:"os_cmd", cmds:[[program,args...],...]}: runs each command; failures are reported but do not stop the rest.
    static base::Json undo(const SystemRules::Commands& cmds);
    static std::string applyUndo(const base::Json& action);
    // Undo action {k:"service_remove", root, name}: deletes a Windows service (its registry key in a sandbox).
    static std::string applyServiceRemove(const base::Json& action);
};

// Native Windows shell integration (PlatformWin.cpp); elsewhere the shortcut fails with an explanation and the
// notifications do nothing.
class WindowsShell
{
public:
    static bool writeShortcut(const std::string& lnk, const std::string& target, const std::string& args,
                              const std::string& icon, const std::string& description, const std::string& workDir,
                              std::string* err);
    static void broadcastEnvironmentChange(); // WM_SETTINGCHANGE "Environment"
    static void notifyAssociationsChanged();  // SHChangeNotify SHCNE_ASSOCCHANGED
};

// macOS LaunchServices: which app opens files with an extension. `root` empty = the real system (macOS builds
// only); otherwise a sandbox stand-in, <root>/launchservices.json ({"registered":[app paths], "defaults":{".ext": bundle id}}).
class LaunchServices
{
public:
    static bool registerApp(const std::string& root, const std::string& appPath, std::string* err);
    static std::string defaultHandler(const std::string& root,
                                      const std::string& ext); // bundle id; "" when none or unknown
    // *pending: macOS asked the user to confirm the change (macOS 12+ does for some types) and they have not answered
    // yet; it takes effect if they confirm. Not an error.
    static bool setDefaultHandler(const std::string& root, const std::string& ext, const std::string& bundleId,
                                  std::string* err, bool* pending = nullptr);
    // Undo action that puts `previous` back as the handler (nothing to do when there was none: removing the app is enough).
    static base::Json undoDefault(const std::string& root, const std::string& ext, const std::string& previous);
    static std::string applyUndo(const base::Json& action);

private:
    // PlatformMac.mm; elsewhere they fail with an explanation
    static bool nativeRegister(const std::string& appPath, std::string* err);
    static std::string nativeDefault(const std::string& ext);
    static bool nativeSetDefault(const std::string& ext, const std::string& bundleId, std::string* err, bool* pending);
};

} // namespace updraft::uds
