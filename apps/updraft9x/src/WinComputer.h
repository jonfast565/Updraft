// +--------------------------------------------------------------------------------------------------+
// | File:        WinComputer.h                                                                       |
// | Description: What an Updraft package changes on Windows: files, the registry and shortcuts.      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "NtSystem.h"
#include "WinRegistry.h"
#include "updraft/legacy/Computer.h"
#include "updraft/legacy/Registry.h"
#include "updraft/legacy/Shortcut.h"

#include <windows.h>

namespace updraft::win9x
{

// What an Updraft package changes on Windows: files, the registry and shortcuts.
class WinComputer : public legacy::Computer
{
public:
    Kind kind(const std::string& path) const override;

    bool removeFolder(const std::string& path) override { return RemoveDirectoryA(path.c_str()) != 0; }

    std::optional<std::vector<std::string>> list(const std::string& folder) const override;

    std::int64_t freeBytes(const std::string& path) const override { return room(path).mine; }

    std::map<std::string, std::string> places(bool everyone) const override;
    std::string systemVersion() const override;
    bool administrator() const override;
    std::optional<std::string> variable(const std::string& name) const override;

    void wait(int ms) override { Sleep(DWORD(ms)); }

    std::string find(const std::string& program) const override;

    legacy::Registry* registry() override { return &m_registry; }

    bool shortcuts() const override { return NtSystem::shell95(); }

    std::string makeShortcut(const legacy::Shortcut& shortcut) override;
    std::string shortcutEnding(const std::string& target) const override;
    std::string lacks(std::string_view command) const override;

    struct Room
    {
        std::int64_t mine = -1; // what this person may still use
        std::int64_t free = -1;
        std::int64_t all = -1;
    };

    static Room room(const std::string& path); // of the disk it is on
    static std::string folder(UINT(WINAPI* get)(LPSTR, UINT));

private:
    static bool forDos(const std::string& program);
    std::string findIn(const std::string& in, const std::string& program) const; // "" = not in this folder
    std::string save(void* link, const legacy::Shortcut& shortcut) const;        // `link`: the shell's IShellLinkA
    WinRegistry m_registry;
};

} // namespace updraft::win9x
