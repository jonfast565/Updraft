// +--------------------------------------------------------------------------------------------------+
// | File:        Permissions.h                                                                       |
// | Description: The list of who may do what, handed on to what is made in the folder later.         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <windows.h>

namespace updraft::win9x
{

// The list of who may do what, handed on to what is made in the folder later.
class Permissions
{
public:
    static constexpr const char* kAdvapi = "advapi32.dll";

    bool build();

    PSID administrators() const { return m_administrators; }

    ACL* list() { return reinterpret_cast<ACL*>(m_bytes); }

private:
    alignas(DWORD) char m_bytes[512] = {};
    PSID m_administrators = nullptr; // these are small leaks, once
    PSID m_system = nullptr;
    PSID m_everyone = nullptr;
};

} // namespace updraft::win9x
