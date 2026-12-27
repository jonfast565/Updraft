#pragma once
#include "NtSystem.h"
#include "updraft/legacy/Computer.h"

#include <memory>
#include <windows.h>

namespace updraft::win9x
{

class WinRegistry : public legacy::Registry
{
public:
    // `whole`: Windows' own values on a 64-bit Windows, too, which otherwise shows this program a copy for 32-bit ones.
    explicit WinRegistry(bool whole = false)
        : m_whole(whole)
    {}

    std::optional<legacy::RegValue> read(const std::string& key, const std::string& name) const override;
    bool write(const std::string& key, const std::string& name, const legacy::RegValue& value) override;
    bool remove(const std::string& key, const std::string& name) override;
    bool exists(const std::string& key) const override;
    bool create(const std::string& key) override;
    bool removeKey(const std::string& key) override;
    std::vector<std::string> names(const std::string& key) const override;
    std::vector<std::string> keys(const std::string& key) const override;

private:
    unsigned long more() const;
    bool m_whole;
};

// What an Updraft package changes on Windows: files, the registry and shortcuts.
class WinComputer : public legacy::Computer
{
public:
    Kind kind(const std::string& path) const override;

    bool removeFolder(const std::string& path) override { return RemoveDirectoryA(path.c_str()) != 0; }

    std::optional<std::vector<std::string>> list(const std::string& folder) const override;
    std::int64_t freeBytes(const std::string& path) const override;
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

private:
    static bool forDos(const std::string& program);
    static std::string folder(UINT(WINAPI* get)(LPSTR, UINT));
    std::string save(void* link, const legacy::Shortcut& shortcut) const; // `link`: the shell's IShellLinkA
    WinRegistry m_registry;
};

} // namespace updraft::win9x
