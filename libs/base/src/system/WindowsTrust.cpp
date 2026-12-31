#include "WindowsTrust.h"
#include "../LocalFreer.h"
#include "updraft/base/Fs.h"

#include <windows.h>
#include <aclapi.h>
#include <sddl.h>
#include <memory>

namespace updraft::base
{

namespace
{

PSID currentUserSid(std::unique_ptr<BYTE[]>& buf)
{
    HANDLE tok = nullptr;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok))
    {
        return nullptr;
    }

    DWORD len = 0;

    GetTokenInformation(tok, TokenUser, nullptr, 0, &len);
    buf = std::make_unique<BYTE[]>(len);

    const BOOL ok = GetTokenInformation(tok, TokenUser, buf.get(), len, &len);

    CloseHandle(tok);
    return ok ? reinterpret_cast<TOKEN_USER*>(buf.get())->User.Sid : nullptr;
}

bool wellKnown(PSID sid, WELL_KNOWN_SID_TYPE t)
{
    return IsWellKnownSid(sid, t) != FALSE;
}

bool trustedOwner(PSID owner)
{
    std::unique_ptr<BYTE[]> ub;
    const PSID me = currentUserSid(ub);

    return wellKnown(owner, WinLocalSystemSid) || wellKnown(owner, WinBuiltinAdministratorsSid) ||
           (me && EqualSid(owner, me));
}

}

std::wstring WindowsTrust::wide(const std::string& path)
{
    return Fs::path(path).make_preferred().wstring();
}

bool WindowsTrust::isTrusted(const std::string& path, std::string* why) const
{
    const std::wstring text = wide(path);
    const DWORD attrs = GetFileAttributesW(text.c_str());

    if (attrs == INVALID_FILE_ATTRIBUTES)
    {
        return fail(why, path + " does not exist");
    }

    if (attrs & FILE_ATTRIBUTE_REPARSE_POINT)
    {
        return fail(why, path + " is a link or reparse point");
    }

    PSID owner = nullptr;
    PACL dacl = nullptr;

    LocalFreer sd;
    if (GetNamedSecurityInfoW(text.c_str(), SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
                              &owner, nullptr, &dacl, nullptr,
                              reinterpret_cast<PSECURITY_DESCRIPTOR*>(&sd.p)) != ERROR_SUCCESS)
    {
        return fail(why, "cannot read the security of " + path);
    }

    if (!trustedOwner(owner))
    {
        return fail(why, path + " is not owned by this user, SYSTEM or Administrators");
    }

    if (!dacl)
    {
        return fail(why, path + " has no access control list (everyone may write it)");
    }

    const DWORD writeish = FILE_WRITE_DATA | FILE_APPEND_DATA | FILE_WRITE_EA | FILE_WRITE_ATTRIBUTES |
                           FILE_DELETE_CHILD | DELETE | WRITE_DAC | WRITE_OWNER | GENERIC_WRITE | GENERIC_ALL;
    for (DWORD i = 0; i < dacl->AceCount; ++i)
    {
        ACE_HEADER* h = nullptr;

        if (!GetAce(dacl, i, reinterpret_cast<void**>(&h)) || h->AceType != ACCESS_ALLOWED_ACE_TYPE)
        {
            continue;
        }

        if (h->AceFlags & INHERIT_ONLY_ACE)
        {
            continue;
        }

        auto* ace = reinterpret_cast<ACCESS_ALLOWED_ACE*>(h);
        const PSID sid = reinterpret_cast<PSID>(&ace->SidStart);
        const bool broad = wellKnown(sid, WinWorldSid) || wellKnown(sid, WinAuthenticatedUserSid) ||
                           wellKnown(sid, WinBuiltinUsersSid) || wellKnown(sid, WinInteractiveSid) ||
                           wellKnown(sid, WinCreatorOwnerSid);
        if (broad && (ace->Mask & writeish))
        {
            return fail(why, path + " can be written by ordinary users");
        }
    }

    return true;
}

bool WindowsTrust::isOwnedByUs(const std::string& path) const
{
    const std::wstring text = wide(path);

    const DWORD attrs = GetFileAttributesW(text.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_REPARSE_POINT))
    {
        return false;
    }

    PSID owner = nullptr;

    LocalFreer sd;
    if (GetNamedSecurityInfoW(text.c_str(), SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION, &owner, nullptr, nullptr,
                              nullptr, reinterpret_cast<PSECURITY_DESCRIPTOR*>(&sd.p)) != ERROR_SUCCESS)
    {
        return false;
    }

    return trustedOwner(owner);
}

bool WindowsTrust::makePrivateDir(const std::string& dir, int, std::string* why) const
{
    if (!createDirs(dir))
    {
        return fail(why, "cannot create " + dir);
    }

    return restrictToOwner(dir, why) && isTrusted(dir, why);
}

bool WindowsTrust::restrictToOwner(const std::string& dir, std::string* why) const
{
    // SYSTEM, Administrators and the current user: full control, inherited; nothing inherited from the parent.
    std::unique_ptr<BYTE[]> ub;
    const PSID me = currentUserSid(ub);
    BYTE sysBuf[SECURITY_MAX_SID_SIZE];
    BYTE admBuf[SECURITY_MAX_SID_SIZE];

    DWORD sysLen = sizeof sysBuf;
    DWORD admLen = sizeof admBuf;
    if (!me || !CreateWellKnownSid(WinLocalSystemSid, nullptr, sysBuf, &sysLen) ||
        !CreateWellKnownSid(WinBuiltinAdministratorsSid, nullptr, admBuf, &admLen))
    {
        return fail(why, "cannot build the access list for " + dir);
    }

    EXPLICIT_ACCESSW ea[3]{};

    const PSID sids[3] = { sysBuf, admBuf, me };
    for (int i = 0; i < 3; ++i)
    {
        ea[i].grfAccessPermissions = GENERIC_ALL;
        ea[i].grfAccessMode = SET_ACCESS;
        ea[i].grfInheritance = SUB_CONTAINERS_AND_OBJECTS_INHERIT;
        ea[i].Trustee.TrusteeForm = TRUSTEE_IS_SID;
        ea[i].Trustee.ptstrName = reinterpret_cast<LPWSTR>(sids[i]);
    }

    PACL acl = nullptr;

    if (SetEntriesInAclW(3, ea, nullptr, &acl) != ERROR_SUCCESS)
    {
        return fail(why, "cannot build the access list for " + dir);
    }

    LocalFreer aclFree
    {
        acl
    };

    std::wstring text = wide(dir);
    if (SetNamedSecurityInfoW(text.data(), SE_FILE_OBJECT,
                              DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION, nullptr, nullptr, acl,
                              nullptr) != ERROR_SUCCESS)
    {
        return fail(why, "cannot restrict " + dir);
    }

    return true;
}

bool WindowsTrust::shareReadOnly(const std::string& path, std::string* why) const
{
    LocalFreer sd;
    PACL dacl = nullptr;
    PSID owner = nullptr;

    BOOL present = FALSE;
    BOOL defaulted = FALSE;
    const wchar_t* const list = L"O:BAD:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FRFX;;;BU)";
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(
            list, SDDL_REVISION_1, reinterpret_cast<PSECURITY_DESCRIPTOR*>(&sd.p), nullptr) ||
        !GetSecurityDescriptorDacl(sd.p, &present, &dacl, &defaulted) ||
        !GetSecurityDescriptorOwner(sd.p, &owner, &defaulted))
    {
        return fail(why, "cannot build the access list for " + path);
    }

    std::wstring text = wide(path);
    if (SetNamedSecurityInfoW(text.data(), SE_FILE_OBJECT,
                              OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION |
                                  PROTECTED_DACL_SECURITY_INFORMATION,
                              owner, nullptr, dacl, nullptr) != ERROR_SUCCESS)
    {
        return fail(why, "cannot set the permissions of " + path);
    }

    return true;
}

bool WindowsTrust::isPrivate(const std::string& path) const
{
    PACL dacl = nullptr;
    LocalFreer sd;

    if (GetNamedSecurityInfoW(wide(path).c_str(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr, &dacl,
                              nullptr, reinterpret_cast<PSECURITY_DESCRIPTOR*>(&sd.p)) != ERROR_SUCCESS ||
        !dacl)
    {
        return false;
    }

    SECURITY_DESCRIPTOR_CONTROL control = 0;
    DWORD revision = 0;
    if (!GetSecurityDescriptorControl(sd.p, &control, &revision) || !(control & SE_DACL_PROTECTED))
    {
        return false; // the parent's rights flow in
    }

    std::unique_ptr<BYTE[]> ub;
    const PSID me = currentUserSid(ub);
    for (DWORD i = 0; i < dacl->AceCount; ++i)
    {
        ACE_HEADER* h = nullptr;

        if (!GetAce(dacl, i, reinterpret_cast<void**>(&h)))
        {
            return false;
        }

        if (h->AceType != ACCESS_ALLOWED_ACE_TYPE)
        {
            continue;
        }

        const PSID sid = reinterpret_cast<PSID>(&reinterpret_cast<ACCESS_ALLOWED_ACE*>(h)->SidStart);
        if (!wellKnown(sid, WinLocalSystemSid) && !wellKnown(sid, WinBuiltinAdministratorsSid) &&
            !(me && EqualSid(sid, me)))
        {
            return false;
        }
    }

    return true;
}

bool WindowsTrust::onlyAdministratorsChange(const std::string&) const
{
    return true;
}

} // namespace updraft::base
