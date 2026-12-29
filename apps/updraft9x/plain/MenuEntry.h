// +--------------------------------------------------------------------------------------------------+
// | File:        MenuEntry.h                                                                         |
// | Description: A shortcut in everybody's Start menu.                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>
#include <windows.h>

#include <shlobj.h>

namespace updraft::plain_setup
{

// A shortcut in everybody's Start menu.
class MenuEntry
{
public:
    explicit MenuEntry(const std::string& name);

    bool make(const std::string& program, const std::string& folder) const;
    void remove(const std::string& folder) const; // only one that leads into this folder

private:
    static std::string menu();
    template <typename Link>
    static IPersistFile* fileOf(Link* link);
    template <typename Link>
    static Link* open(REFIID id);
    bool save(IPersistFile* file) const;
    std::string target() const;

    std::string m_file; // "" when Windows doesn't say where the menu is
};

} // namespace updraft::plain_setup
