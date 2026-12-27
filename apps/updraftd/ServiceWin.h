// +--------------------------------------------------------------------------------------------------+
// | File:        ServiceWin.h                                                                        |
// | Description: Windows Service Control Manager integration for updraftd (compiled only with        |
// |              -DUPDRAFT_WINDOWS_SUPPORT=ON on Windows).                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <filesystem>
#include <functional>
#include <string>

// Windows Service Control Manager integration for updraftd (compiled only with -DUPDRAFT_WINDOWS_SUPPORT=ON on
// Windows). The event loop stays on the main thread; the SCM dispatcher runs on a helper thread because
// StartServiceCtrlDispatcher blocks until the service stops. STOP / SHUTDOWN controls call `stop`, which must be safe
// from any thread.
class ServiceWin
{
public:
    static bool begin(std::function<void()> stop, std::string* err); // false (with *err) when the SCM did not start us
    static void end(int exitCode);                                   // call after the event loop returned

    // Registers "UpdraftAgent" (automatic start, LocalSystem, restarted when it fails) to run `exe --config config
    // --service`, then starts it. An agent already registered is pointed at these paths and restarted.
    static bool install(const std::string& exe, const std::string& config, std::string* err);
    static bool uninstall(std::string* err); // stops and deletes the service; absent is fine

    // The tray app beside the agent, when there is one: started at every logon (HKLM Run) and listed in the all-users
    // Start menu. The install's first-logon command has a 1024-character limit, so the agent does this, not the
    // command.
    static bool registerTrayApp(const std::string& agentExe, std::string* err);
    static void unregisterTrayApp();

    static constexpr const wchar_t* kName = L"UpdraftAgent"; // ServiceUnit::defaultRestartCommand names it too

private:
    static std::wstring wide(const std::string& utf8);
    static bool fail(std::string* err, const char* what);
    static std::filesystem::path startMenuShortcut();
    static bool writeShortcut(const std::filesystem::path& target, const std::filesystem::path& lnk);
};
