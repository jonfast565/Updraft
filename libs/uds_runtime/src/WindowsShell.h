// +--------------------------------------------------------------------------------------------------+
// | File:        WindowsShell.h                                                                      |
// | Description: Native Windows shell integration (PlatformWin.cpp); elsewhere the shortcut fails    |
// |              with an explanation and the notifications do nothing.                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>

namespace updraft::uds
{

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

} // namespace updraft::uds
