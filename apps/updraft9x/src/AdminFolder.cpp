#include "AdminFolder.h"

#include "NtCalls.h"
#include "Permissions.h"

#include <windows.h>

namespace updraft::win9x
{

std::string AdminFolder::protect(const std::string& folder)
{
    DWORD disk = 0;
    if (!GetVolumeInformationA(folder.substr(0, 3).c_str(), nullptr, 0, nullptr, nullptr, &disk, nullptr, 0) ||
        !(disk & FS_PERSISTENT_ACLS))
    {
        return {};
    }

    const auto begin =
        NtCalls::find<decltype(::InitializeSecurityDescriptor)>(Permissions::kAdvapi, "InitializeSecurityDescriptor");
    const auto give =
        NtCalls::find<decltype(::SetSecurityDescriptorDacl)>(Permissions::kAdvapi, "SetSecurityDescriptorDacl");
    const auto own =
        NtCalls::find<decltype(::SetSecurityDescriptorOwner)>(Permissions::kAdvapi, "SetSecurityDescriptorOwner");
    const auto set = NtCalls::find<decltype(::SetFileSecurityA)>(Permissions::kAdvapi, "SetFileSecurityA");
    Permissions permissions;
    SECURITY_DESCRIPTOR all = {};
    const bool done = begin && give && own && set && permissions.build() && begin(&all, SECURITY_DESCRIPTOR_REVISION) &&
                      give(&all, TRUE, permissions.list(), FALSE) && own(&all, permissions.administrators(), FALSE) &&
                      set(folder.c_str(), DACL_SECURITY_INFORMATION, &all) &&
                      set(folder.c_str(), OWNER_SECURITY_INFORMATION, &all);

    return done ? "" : "Windows doesn't let this folder be changed by administrators only.";
}

} // namespace updraft::win9x
