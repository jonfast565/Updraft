// +--------------------------------------------------------------------------------------------------+
// | File:        ProgramGroup.h                                                                      |
// | Description: Updraft's group in the Program Manager of Windows 3.1 and NT 3.x, which is told     |
// |              over DDE.                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>
#include <windows.h>

#include <ddeml.h>

namespace updraft::win9x
{

// Updraft's group in the Program Manager of Windows 3.1 and NT 3.x, which is told over DDE.
class ProgramGroup
{
public:
    static std::string make(const std::string& folder, bool starts); // "" or why not
    static void remove();

private:
    ProgramGroup();
    ~ProgramGroup();
    ProgramGroup(const ProgramGroup&) = delete;
    ProgramGroup& operator=(const ProgramGroup&) = delete;

    bool tell(const std::string& command) const; // "[CreateGroup(...)]"
    bool leaveStart() const;
    static std::string startGroup();

    static HDDEDATA CALLBACK heard(UINT, UINT, HCONV, HSZ, HSZ, HDDEDATA, ULONG_PTR, ULONG_PTR) { return nullptr; }

    DWORD m_dde = 0;
    HCONV m_talk = nullptr;
};

} // namespace updraft::win9x
