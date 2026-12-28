#include "updraft/ipc/Peer.h"

#include "updraft/base/Text.h"

#ifdef _WIN32
#include <windows.h>
#include <aclapi.h>
#include <sddl.h>

#include <cstdlib>
#include <vector>
#else
#include <pwd.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#endif

namespace updraft::ipc
{

#ifdef _WIN32
namespace
{

// One TOKEN_INFORMATION_CLASS of a token, or an empty buffer.
std::vector<char> tokenInfo(HANDLE token, TOKEN_INFORMATION_CLASS c)
{
    DWORD len = 0;

    GetTokenInformation(token, c, nullptr, 0, &len);

    std::vector<char> list(len);

    if (!len || !GetTokenInformation(token, c, list.data(), len, &len))
    {
        list.clear();
    }

    return list;
}

std::string sidText(PSID sid)
{
    LPSTR text = nullptr;

    if (!ConvertSidToStringSidA(sid, &text))
    {
        return {};
    }

    const std::string out = text;

    LocalFree(text);
    return out;
}

} // namespace

// Whoever made the pipe's first instance owns it, and nobody can give a pipe an owner they
// are not: so an ordinary user's pipe never shows SYSTEM or Administrators.
Peer Peer::server(std::intptr_t handle)
{
    Peer peer;
    PSID owner = nullptr;
    PSECURITY_DESCRIPTOR sd = nullptr;

    if (GetSecurityInfo(reinterpret_cast<HANDLE>(handle), SE_KERNEL_OBJECT, OWNER_SECURITY_INFORMATION, &owner, nullptr,
                        nullptr, nullptr, &sd) != ERROR_SUCCESS)
    {
        return peer;
    }

    HANDLE mine = nullptr;
    if (owner && OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &mine))
    {
        const auto me = tokenInfo(mine, TokenUser);

        CloseHandle(mine);
        peer.known = !me.empty();
        peer.admin = IsWellKnownSid(owner, WinLocalSystemSid) || IsWellKnownSid(owner, WinBuiltinAdministratorsSid);
        peer.sameUser = peer.known && EqualSid(owner, reinterpret_cast<const TOKEN_USER*>(me.data())->User.Sid);
        peer.user = sidText(owner);
    }

    LocalFree(sd);
    return peer;
}

// An account of this computer by its name alone, any other with its domain before it.
std::string Peer::nameOf(const Peer& peer)
{
    PSID sid = nullptr;

    if (!peer.known || peer.user.empty() || !ConvertStringSidToSidA(peer.user.c_str(), &sid))
    {
        return {};
    }

    wchar_t name[256];
    wchar_t domain[256];
    wchar_t here[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD nameSize = 256;
    DWORD domainSize = 256;
    DWORD hereSize = MAX_COMPUTERNAME_LENGTH + 1;
    SID_NAME_USE use{};
    const bool found = LookupAccountSidW(nullptr, sid, name, &nameSize, domain, &domainSize, &use) != FALSE;

    LocalFree(sid);

    if (!found)
    {
        return {};
    }

    const bool local = GetComputerNameW(here, &hereSize) && _wcsicmp(here, domain) == 0;

    return local ? base::Text::fromWide(name) : base::Text::fromWide(domain) + "\\" + base::Text::fromWide(name);
}

std::string Peer::localAccount(const Peer& peer)
{
    const std::string name = nameOf(peer);

    return name.find('\\') == std::string::npos ? name : std::string();
}

bool Peer::stillWrites(std::intptr_t handle, const Peer& peer)
{
    if (!peer.known)
    {
        return true; // nothing is given to it anyway
    }

    if (!ImpersonateNamedPipeClient(reinterpret_cast<HANDLE>(handle)))
    {
        return false;
    }

    HANDLE tok = nullptr;
    const bool open = OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE, &tok) != FALSE;

    if (!RevertToSelf())
    {
        std::abort(); // never go on as somebody else
    }

    const auto user = open ? tokenInfo(tok, TokenUser) : decltype(tokenInfo(tok, TokenUser)){};

    if (tok)
    {
        CloseHandle(tok);
    }

    return !user.empty() && sidText(reinterpret_cast<const TOKEN_USER*>(user.data())->User.Sid) == peer.user;
}

void Peer::readTokens(void* theirs, void* own)
{
    const auto theirUser = tokenInfo(theirs, TokenUser);
    const auto ownUser = tokenInfo(own, TokenUser);
    const auto groups = tokenInfo(theirs, TokenGroups);

    if (theirUser.empty() || ownUser.empty())
    {
        return;
    }

    const PSID sid = reinterpret_cast<const TOKEN_USER*>(theirUser.data())->User.Sid;

    known = true;
    user = sidText(sid);
    sameUser = EqualSid(sid, reinterpret_cast<const TOKEN_USER*>(ownUser.data())->User.Sid) != FALSE;
    admin = IsWellKnownSid(sid, WinLocalSystemSid) != FALSE || hasAdministrators(groups);
}

// `groups`: TOKEN_GROUPS, or nothing. Only a group that is enabled counts.
bool Peer::hasAdministrators(const std::vector<char>& groups)
{
    if (groups.empty())
    {
        return false;
    }

    const auto* list = reinterpret_cast<const TOKEN_GROUPS*>(groups.data());
    for (DWORD i = 0; i < list->GroupCount; ++i)
    {
        if ((list->Groups[i].Attributes & SE_GROUP_ENABLED) &&
            IsWellKnownSid(list->Groups[i].Sid, WinBuiltinAdministratorsSid))
        {
            return true;
        }
    }

    return false;
}

// The pipe's client process -> its token -> user SID and enabled groups.
Peer Peer::of(std::intptr_t handle)
{
    Peer peer;
    ULONG pid = 0;

    if (!GetNamedPipeClientProcessId(reinterpret_cast<HANDLE>(handle), &pid))
    {
        return peer;
    }

    ULONG session = 0;
    if (GetNamedPipeClientSessionId(reinterpret_cast<HANDLE>(handle), &session))
    {
        peer.session = std::int64_t(session);
    }

    HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);

    if (!proc)
    {
        return peer;
    }

    HANDLE tok = nullptr;
    HANDLE mine = nullptr;
    const bool ok =
        OpenProcessToken(proc, TOKEN_QUERY, &tok) && OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &mine);

    CloseHandle(proc);

    if (ok)
    {
        peer.readTokens(tok, mine);
    }

    if (tok)
    {
        CloseHandle(tok);
    }

    if (mine)
    {
        CloseHandle(mine);
    }

    return peer;
}
#else
bool Peer::stillWrites(std::intptr_t, const Peer&)
{
    return true;
} // the kernel names whoever connected

std::string Peer::nameOf(const Peer& peer)
{
    if (!peer.known || peer.uid < 0)
    {
        return {};
    }

    char room[4096];
    passwd entry{};
    passwd* found = nullptr;

    return getpwuid_r(uid_t(peer.uid), &entry, room, sizeof room, &found) == 0 && found ? found->pw_name
                                                                                        : std::string();
}

std::string Peer::localAccount(const Peer& peer)
{
    const std::string name = nameOf(peer);
    char room[4096];
    passwd entry{};
    passwd* found = nullptr;
    const bool back = !name.empty() && getpwnam_r(name.c_str(), &entry, room, sizeof room, &found) == 0 && found &&
                      std::int64_t(found->pw_uid) == peer.uid;

    return back ? name : std::string();
}

Peer Peer::of(std::intptr_t handle)
{
    Peer peer;

    if (handle < 0)
    {
        return peer;
    }

#if defined(__linux__) || defined(__HAIKU__)
    struct ucred cr{};

    socklen_t len = sizeof cr;
    if (::getsockopt(int(handle), SOL_SOCKET, SO_PEERCRED, &cr, &len) != 0)
    {
        return peer; // untested
    }

    peer.uid = cr.uid;
#else
    uid_t uid = 0;

    gid_t gid = 0;
    if (::getpeereid(int(handle), &uid, &gid) != 0)
    {
        return peer;
    }

    peer.uid = uid;
#endif
    peer.known = true;
    peer.user = std::to_string(peer.uid);
    peer.sameUser = peer.uid == std::int64_t(::geteuid());
    peer.admin = peer.uid == 0;
    return peer;
}

// The system keeps the credentials of whoever called listen(), and answers for either end alike.
Peer Peer::server(std::intptr_t handle)
{
    return of(handle);
}
#endif

} // namespace updraft::ipc
