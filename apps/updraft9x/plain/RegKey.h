// +--------------------------------------------------------------------------------------------------+
// | File:        RegKey.h                                                                            |
// | Description: An open key of the registry.                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>
#include <windows.h>

namespace updraft::plain_setup
{

// An open key of the registry.
class RegKey
{
public:
    enum class Way
    {
        Open,
        Make
    };

    RegKey(HKEY root, const std::string& path, REGSAM access, Way way = Way::Open);
    ~RegKey();
    RegKey(const RegKey&) = delete;
    RegKey& operator=(const RegKey&) = delete;

    explicit operator bool() const { return m_key != nullptr; }

    std::string text(const std::string& name, DWORD* type = nullptr) const; // "" = none
    bool write(const std::string& name, const std::string& text, DWORD type = REG_SZ) const;
    bool write(const std::string& name, DWORD number) const;
    static bool remove(HKEY root, const std::string& path, REGSAM view); // one without others in it

private:
    HKEY m_key = nullptr;
};

} // namespace updraft::plain_setup
