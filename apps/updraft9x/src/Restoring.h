// +--------------------------------------------------------------------------------------------------+
// | File:        Restoring.h                                                                         |
// | Description: SYSTEM may give a file back to its owner, but has to ask for it.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <windows.h>
#include <winsvc.h>

namespace updraft::win9x
{

// SYSTEM may give a file back to its owner, but has to ask for it.
class Restoring
{
public:
    static constexpr char kAdvapi[] = "advapi32.dll";

public:
    Restoring();

    ~Restoring();

    Restoring(const Restoring&) = delete;
    Restoring& operator=(const Restoring&) = delete;

private:
    decltype(::AdjustTokenPrivileges)* m_adjust = nullptr;
    HANDLE m_token = nullptr;
    TOKEN_PRIVILEGES m_before = {};
    bool m_on = false;
};

} // namespace updraft::win9x
