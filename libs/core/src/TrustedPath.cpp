#include "updraft/core/TrustedPath.h"

#include <QDir>
#include <QFileInfo>
#include <memory>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <aclapi.h>
#include <sddl.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace updraft {

namespace {
bool fail(QString *why, const QString &m) { if (why) *why = m; return false; }
}

#ifndef Q_OS_WIN

bool isTrustedPath(const QString &path, QString *why)
{
    struct stat st{};
    if (::lstat(QFile::encodeName(path).constData(), &st) != 0) return fail(why, QStringLiteral("%1 does not exist").arg(path));
    if (S_ISLNK(st.st_mode)) return fail(why, QStringLiteral("%1 is a symbolic link").arg(path));
    if (st.st_uid != ::geteuid() && st.st_uid != 0)
        return fail(why, QStringLiteral("%1 is owned by uid %2, not by this user or root").arg(path).arg(st.st_uid));
    if (st.st_mode & (S_IWGRP | S_IWOTH))
        return fail(why, QStringLiteral("%1 can be written by other users (mode %2)").arg(path, QString::number(st.st_mode & 07777, 8)));
    return true;
}

bool isOwnedByUs(const QString &path)
{
    struct stat st{};
    return ::lstat(QFile::encodeName(path).constData(), &st) == 0 && !S_ISLNK(st.st_mode) && (st.st_uid == ::geteuid() || st.st_uid == 0);
}

bool makePrivateDir(const QString &dir, int posixMode, QString *why)
{
    if (!QFileInfo::exists(dir) && !QDir().mkpath(dir)) return fail(why, QStringLiteral("cannot create %1").arg(dir));
    struct stat st{};
    if (::lstat(QFile::encodeName(dir).constData(), &st) != 0 || !S_ISDIR(st.st_mode))
        return fail(why, QStringLiteral("%1 is not a directory").arg(dir));
    // only tighten what we own; someone else's directory is refused by the check below
    if (st.st_uid == ::geteuid() && (st.st_mode & 07777) != mode_t(posixMode) && ::chmod(QFile::encodeName(dir).constData(), mode_t(posixMode)) != 0)
        return fail(why, QStringLiteral("cannot restrict %1").arg(dir));
    return isTrustedPath(dir, why);
}

#else

namespace {
struct LocalFreer { void *p = nullptr; ~LocalFreer() { if (p) LocalFree(p); } };

PSID currentUserSid(std::unique_ptr<BYTE[]> &buf)
{
    HANDLE tok = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) return nullptr;
    DWORD len = 0;
    GetTokenInformation(tok, TokenUser, nullptr, 0, &len);
    buf.reset(new BYTE[len]);
    const BOOL ok = GetTokenInformation(tok, TokenUser, buf.get(), len, &len);
    CloseHandle(tok);
    return ok ? reinterpret_cast<TOKEN_USER *>(buf.get())->User.Sid : nullptr;
}

bool wellKnown(PSID sid, WELL_KNOWN_SID_TYPE t) { return IsWellKnownSid(sid, t) != FALSE; }
}

bool isTrustedPath(const QString &path, QString *why)
{
    const std::wstring p = QDir::toNativeSeparators(path).toStdWString();
    const DWORD attrs = GetFileAttributesW(p.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES) return fail(why, QStringLiteral("%1 does not exist").arg(path));
    if (attrs & FILE_ATTRIBUTE_REPARSE_POINT) return fail(why, QStringLiteral("%1 is a link or reparse point").arg(path));
    PSID owner = nullptr;
    PACL dacl = nullptr;
    LocalFreer sd;
    if (GetNamedSecurityInfoW(p.c_str(), SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION, &owner, nullptr, &dacl, nullptr,
                              reinterpret_cast<PSECURITY_DESCRIPTOR *>(&sd.p)) != ERROR_SUCCESS)
        return fail(why, QStringLiteral("cannot read the security of %1").arg(path));
    std::unique_ptr<BYTE[]> ub;
    const PSID me = currentUserSid(ub);
    if (!(wellKnown(owner, WinLocalSystemSid) || wellKnown(owner, WinBuiltinAdministratorsSid) || (me && EqualSid(owner, me))))
        return fail(why, QStringLiteral("%1 is not owned by this user, SYSTEM or Administrators").arg(path));
    if (!dacl) return fail(why, QStringLiteral("%1 has no access control list (everyone may write it)").arg(path));
    const DWORD writeish = FILE_WRITE_DATA | FILE_APPEND_DATA | FILE_WRITE_EA | FILE_WRITE_ATTRIBUTES | FILE_DELETE_CHILD | DELETE | WRITE_DAC | WRITE_OWNER | GENERIC_WRITE | GENERIC_ALL;
    for (DWORD i = 0; i < dacl->AceCount; ++i) {
        ACE_HEADER *h = nullptr;
        if (!GetAce(dacl, i, reinterpret_cast<void **>(&h)) || h->AceType != ACCESS_ALLOWED_ACE_TYPE) continue;
        if (h->AceFlags & INHERIT_ONLY_ACE) continue;
        auto *ace = reinterpret_cast<ACCESS_ALLOWED_ACE *>(h);
        const PSID sid = reinterpret_cast<PSID>(&ace->SidStart);
        const bool broad = wellKnown(sid, WinWorldSid) || wellKnown(sid, WinAuthenticatedUserSid) || wellKnown(sid, WinBuiltinUsersSid)
                           || wellKnown(sid, WinInteractiveSid) || wellKnown(sid, WinCreatorOwnerSid);
        if (broad && (ace->Mask & writeish)) return fail(why, QStringLiteral("%1 can be written by ordinary users").arg(path));
    }
    return true;
}

bool isOwnedByUs(const QString &path)
{
    const std::wstring p = QDir::toNativeSeparators(path).toStdWString();
    const DWORD attrs = GetFileAttributesW(p.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_REPARSE_POINT)) return false;
    PSID owner = nullptr;
    LocalFreer sd;
    if (GetNamedSecurityInfoW(p.c_str(), SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION, &owner, nullptr, nullptr, nullptr,
                              reinterpret_cast<PSECURITY_DESCRIPTOR *>(&sd.p)) != ERROR_SUCCESS)
        return false;
    std::unique_ptr<BYTE[]> ub;
    const PSID me = currentUserSid(ub);
    return wellKnown(owner, WinLocalSystemSid) || wellKnown(owner, WinBuiltinAdministratorsSid) || (me && EqualSid(owner, me));
}

bool makePrivateDir(const QString &dir, int, QString *why)
{
    if (!QFileInfo::exists(dir) && !QDir().mkpath(dir)) return fail(why, QStringLiteral("cannot create %1").arg(dir));
    // SYSTEM, Administrators and the current user: full control, inherited; nothing inherited from the parent.
    std::unique_ptr<BYTE[]> ub;
    const PSID me = currentUserSid(ub);
    BYTE sysBuf[SECURITY_MAX_SID_SIZE], admBuf[SECURITY_MAX_SID_SIZE];
    DWORD sysLen = sizeof sysBuf, admLen = sizeof admBuf;
    if (!me || !CreateWellKnownSid(WinLocalSystemSid, nullptr, sysBuf, &sysLen) || !CreateWellKnownSid(WinBuiltinAdministratorsSid, nullptr, admBuf, &admLen))
        return fail(why, QStringLiteral("cannot build the access list for %1").arg(dir));
    EXPLICIT_ACCESSW ea[3]{};
    const PSID sids[3] = {sysBuf, admBuf, me};
    for (int i = 0; i < 3; ++i) {
        ea[i].grfAccessPermissions = GENERIC_ALL;
        ea[i].grfAccessMode = SET_ACCESS;
        ea[i].grfInheritance = SUB_CONTAINERS_AND_OBJECTS_INHERIT;
        ea[i].Trustee.TrusteeForm = TRUSTEE_IS_SID;
        ea[i].Trustee.ptstrName = reinterpret_cast<LPWSTR>(sids[i]);
    }
    PACL acl = nullptr;
    if (SetEntriesInAclW(3, ea, nullptr, &acl) != ERROR_SUCCESS) return fail(why, QStringLiteral("cannot build the access list for %1").arg(dir));
    LocalFreer aclFree{acl};
    std::wstring p = QDir::toNativeSeparators(dir).toStdWString();
    if (SetNamedSecurityInfoW(p.data(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION, nullptr, nullptr, acl, nullptr) != ERROR_SUCCESS)
        return fail(why, QStringLiteral("cannot restrict %1").arg(dir));
    return isTrustedPath(dir, why);
}

#endif

} // namespace updraft
