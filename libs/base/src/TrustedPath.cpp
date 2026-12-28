#include "updraft/base/TrustedPath.h"

#include "LocalFreer.h"
#include "updraft/base/Fs.h"

#include <filesystem>
#include <memory>
#include <system_error>
#ifdef _WIN32
#include <windows.h>
#include <aclapi.h>
#include <sddl.h>
#else
#include <cstdio>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace updraft::base
{

namespace
{

std::filesystem::path native(const std::string& utf8)
{
    return Fs::path(utf8);
}

#ifndef _WIN32
std::string octal(unsigned mode)
{
    char buf[16];

    std::snprintf(buf, sizeof buf, "%o", mode);
    return buf;
}

#endif

}

bool TrustedPath::fail(std::string* why, std::string m)
{
    if (why)
    {
        *why = std::move(m);
    }

    return false;
}

bool TrustedPath::createDirs(const std::string& dir)
{
    std::error_code ec;

    if (std::filesystem::exists(native(dir), ec))
    {
        return true;
    }

    std::filesystem::create_directories(native(dir), ec);
    return !ec;
}

#ifndef _WIN32
bool TrustedPath::onlyAdministratorsChange(const std::string& path)
{
    std::error_code ec;
    for (std::filesystem::path at = std::filesystem::canonical(native(path), ec); !ec; at = at.parent_path())
    {
        struct stat st{};
        if (::stat(at.c_str(), &st) != 0 || st.st_uid != 0 || (st.st_mode & 0022))
        {
            return false;
        }

        if (at == at.root_path())
        {
            return true;
        }
    }

    return false;
}

bool TrustedPath::isTrusted(const std::string& path, std::string* why)
{
    struct stat st{};

    if (::lstat(path.c_str(), &st) != 0)
    {
        return fail(why, path + " does not exist");
    }

    if (S_ISLNK(st.st_mode))
    {
        return fail(why, path + " is a symbolic link");
    }

    if (st.st_uid != ::geteuid() && st.st_uid != 0)
    {
        return fail(why, path + " is owned by uid " + std::to_string(st.st_uid) + ", not by this user or root");
    }

    if (st.st_mode & (S_IWGRP | S_IWOTH))
    {
        return fail(why, path + " can be written by other users (mode " + octal(st.st_mode & 07777) + ")");
    }

    return true;
}

bool TrustedPath::isOwnedByUs(const std::string& path)
{
    struct stat st{};

    return ::lstat(path.c_str(), &st) == 0 && !S_ISLNK(st.st_mode) && (st.st_uid == ::geteuid() || st.st_uid == 0);
}

bool TrustedPath::makePrivateDir(const std::string& dir, int posixMode, std::string* why)
{
    if (!createDirs(dir))
    {
        return fail(why, "cannot create " + dir);
    }

    struct stat st{};

    if (::lstat(dir.c_str(), &st) != 0 || !S_ISDIR(st.st_mode))
    {
        return fail(why, dir + " is not a directory");
    }

    // only tighten what we own; someone else's directory is refused by the check below
    if (st.st_uid == ::geteuid() && (st.st_mode & 07777) != mode_t(posixMode) &&
        ::chmod(dir.c_str(), mode_t(posixMode)) != 0)
    {
        return fail(why, "cannot restrict " + dir);
    }

    return isTrusted(dir, why);
}

bool TrustedPath::restrictToOwner(const std::string& path, std::string* why)
{
    struct stat st{};

    if (::lstat(path.c_str(), &st) != 0 || S_ISLNK(st.st_mode))
    {
        return fail(why, path + " does not exist or is a link");
    }

    return ::chmod(path.c_str(), S_ISDIR(st.st_mode) ? 0700 : 0600) == 0 || fail(why, "cannot restrict " + path);
}

bool TrustedPath::shareReadOnly(const std::string& path, std::string* why)
{
    struct stat st{};

    if (::lstat(path.c_str(), &st) != 0 || S_ISLNK(st.st_mode))
    {
        return fail(why, path + " does not exist or is a link");
    }

    return ::chmod(path.c_str(), S_ISDIR(st.st_mode) ? 0755 : 0644) == 0 ||
           fail(why, "cannot set the permissions of " + path);
}

bool TrustedPath::isPrivate(const std::string& path)
{
    struct stat st{};

    return ::lstat(path.c_str(), &st) == 0 && (st.st_mode & 077) == 0;
}

#endif

namespace
{

#ifdef _WIN32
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

std::wstring wide(const std::string& path)
{
    return native(path).make_preferred().wstring();
}

bool trustedOwner(PSID owner)
{
    std::unique_ptr<BYTE[]> ub;
    const PSID me = currentUserSid(ub);

    return wellKnown(owner, WinLocalSystemSid) || wellKnown(owner, WinBuiltinAdministratorsSid) ||
           (me && EqualSid(owner, me));
}

#endif

}

#ifdef _WIN32
bool TrustedPath::onlyAdministratorsChange(const std::string&)
{
    return true;
}

bool TrustedPath::isTrusted(const std::string& path, std::string* why)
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

bool TrustedPath::isOwnedByUs(const std::string& path)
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

bool TrustedPath::makePrivateDir(const std::string& dir, int, std::string* why)
{
    if (!createDirs(dir))
    {
        return fail(why, "cannot create " + dir);
    }

    return restrictToOwner(dir, why) && isTrusted(dir, why);
}

bool TrustedPath::isPrivate(const std::string& path)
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

bool TrustedPath::restrictToOwner(const std::string& dir, std::string* why)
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

bool TrustedPath::shareReadOnly(const std::string& path, std::string* why)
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

#endif

} // namespace updraft::base
