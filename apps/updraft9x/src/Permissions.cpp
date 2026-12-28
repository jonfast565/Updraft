#include "Permissions.h"

#include "../src/NtCalls.h"
#include "Rule.h"

#include <iterator>
#include <windows.h>
#include <string>

namespace updraft::win9x
{

bool Permissions::build()
{
    const auto make = NtCalls::find<decltype(::AllocateAndInitializeSid)>(kAdvapi, "AllocateAndInitializeSid");
    const auto begin = NtCalls::find<decltype(::InitializeAcl)>(kAdvapi, "InitializeAcl");
    const auto allow = NtCalls::find<decltype(::AddAccessAllowedAce)>(kAdvapi, "AddAccessAllowedAce");
    const auto at = NtCalls::find<decltype(::GetAce)>(kAdvapi, "GetAce");

    SID_IDENTIFIER_AUTHORITY nt = { SECURITY_NT_AUTHORITY };
    SID_IDENTIFIER_AUTHORITY world = { SECURITY_WORLD_SID_AUTHORITY };
    if (!make || !begin || !allow || !at ||
        !make(&nt, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0, &m_administrators) ||
        !make(&nt, 1, SECURITY_LOCAL_SYSTEM_RID, 0, 0, 0, 0, 0, 0, 0, &m_system) ||
        !make(&world, 1, SECURITY_WORLD_RID, 0, 0, 0, 0, 0, 0, 0, &m_everyone) ||
        !begin(list(), sizeof m_bytes, ACL_REVISION))
    {
        return false;
    }

    const Rule rules[] =
    {
        {
            m_administrators,
            FILE_ALL_ACCESS
        },
        {
            m_system,
            FILE_ALL_ACCESS
        },
        {
            m_everyone,
            FILE_GENERIC_READ | FILE_GENERIC_EXECUTE
        }
    };

    for (DWORD i = 0; i < std::size(rules); ++i)
    {
        void* entry = nullptr;

        if (!allow(list(), ACL_REVISION, rules[i].may, rules[i].who) || !at(list(), i, &entry))
        {
            return false;
        }

        static_cast<ACE_HEADER*>(entry)->AceFlags = CONTAINER_INHERIT_ACE | OBJECT_INHERIT_ACE;
    }

    return true;
}

} // namespace updraft::win9x
