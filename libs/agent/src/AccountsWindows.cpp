// The Windows part of AccountSystem: the local accounts, and who is in Administrators, a group found by its SID because its name is translated.
#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <lm.h>
#include <sddl.h>

#include "updraft/agent/AccountSystem.h"
#include "updraft/base/Text.h"

#include <chrono>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace updraft::agent
{

using Is = AccountReport::Is;
using Op = fleet::AccountChange::Op;
using Fixed = AccountReport::Fixed;

namespace
{

std::string narrow(const wchar_t* s)
{
    return s ? base::Text::fromUtf16(std::u16string(reinterpret_cast<const char16_t*>(s))) : std::string();
}

std::wstring wide(const std::string& s)
{
    const std::u16string u = base::Text::toUtf16(s);
    return std::wstring(u.begin(), u.end());
}

// What a Net function gave, freed with it.
template <class T>
class NetList
{
public:
    ~NetList()
    {
        if (m_data)
        {
            NetApiBufferFree(m_data);
        }
    }

    NetList() = default;
    NetList(const NetList&) = delete;
    NetList& operator=(const NetList&) = delete;

    LPBYTE* into() { return reinterpret_cast<LPBYTE*>(&m_data); }

    const T* begin() const { return m_data; }

    const T* end() const { return m_data ? m_data + count : nullptr; }

    DWORD count = 0;

private:
    T* m_data = nullptr;
};

std::string problemOf(NET_API_STATUS s)
{
    return s == NERR_Success ? std::string() : s == ERROR_ACCESS_DENIED ? "permission" : "failed";
}

std::string sidText(PSID sid)
{
    LPWSTR text = nullptr;

    if (!sid || !ConvertSidToStringSidW(sid, &text))
    {
        return {};
    }

    const std::string out = narrow(text);
    LocalFree(text);
    return out;
}

// The group's name on this computer, "" when it can't be told.
std::wstring administrators()
{
    BYTE sid[SECURITY_MAX_SID_SIZE];
    DWORD size = sizeof sid, name = 256, domain = 256;
    wchar_t called[256], where[256];

    SID_NAME_USE use;
    if (!CreateWellKnownSid(WinBuiltinAdministratorsSid, nullptr, sid, &size) ||
        !LookupAccountSidW(nullptr, sid, called, &name, where, &domain, &use))
    {
        return {};
    }

    return called;
}

std::optional<std::vector<BYTE>> sidOf(const std::wstring& account)
{
    wchar_t computer[MAX_COMPUTERNAME_LENGTH + 1];

    DWORD length = MAX_COMPUTERNAME_LENGTH + 1;
    if (!GetComputerNameW(computer, &length))
    {
        return std::nullopt;
    }

    std::vector<BYTE> sid(SECURITY_MAX_SID_SIZE);

    DWORD size = DWORD(sid.size()), domain = 256;
    wchar_t where[256];
    SID_NAME_USE use;
    // with the computer's name, so that an account of its domain is never meant
    if (!LookupAccountNameW(nullptr, (std::wstring(computer) + L"\\" + account).c_str(), sid.data(), &size, where,
                            &domain, &use) ||
        use != SidTypeUser)
    {
        return std::nullopt;
    }

    return sid;
}

// Who is in it, by SID; null when that can't be told.
std::optional<std::set<std::string>> members()
{
    const std::wstring group = administrators();
    NetList<LOCALGROUP_MEMBERS_INFO_0> list;

    DWORD total = 0;
    if (group.empty() || NetLocalGroupGetMembers(nullptr, group.c_str(), 0, list.into(), MAX_PREFERRED_LENGTH,
                                                 &list.count, &total, nullptr) != NERR_Success)
    {
        return std::nullopt;
    }

    std::set<std::string> out;

    for (const auto& m : list)
    {
        out.insert(sidText(m.lgrmi0_sid));
    }

    return out;
}

// SYSTEM, usually; then no account of the list is the agent's own.
std::string ownSid()
{
    HANDLE token = nullptr;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
    {
        return {};
    }

    alignas(TOKEN_USER) BYTE buffer[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    DWORD size = 0;
    const bool ok = GetTokenInformation(token, TokenUser, buffer, sizeof buffer, &size);
    CloseHandle(token);
    return ok ? sidText(reinterpret_cast<TOKEN_USER*>(buffer)->User.Sid) : std::string();
}

// There the "local" accounts are those of the whole domain: not this machine's to show or change.
bool domainController()
{
    NetList<SERVER_INFO_101> info;

    if (NetServerGetInfo(nullptr, 101, info.into()) != NERR_Success)
    {
        return false;
    }

    info.count = 1;
    return (info.begin()->sv101_type & (SV_TYPE_DOMAIN_CTRL | SV_TYPE_DOMAIN_BAKCTRL)) != 0;
}

class WindowsAccounts : public AccountSystem
{
public:
    AccountReport read() override;
    std::string apply(const Change& c) override;
};

AccountReport WindowsAccounts::read()
{
    AccountReport out;

    if (domainController())
    {
        out.reason = "domain-controller";
        return out;
    }

    NetList<USER_INFO_2> list;

    DWORD total = 0;
    const NET_API_STATUS s =
        NetUserEnum(nullptr, 2, FILTER_NORMAL_ACCOUNT, list.into(), MAX_PREFERRED_LENGTH, &list.count, &total, nullptr);
    if (s != NERR_Success)
    {
        out.reason = problemOf(s);
        return out;
    }

    const auto admins = members();
    const std::string own = ownSid();
    for (const USER_INFO_2& u : list)
    {
        const auto sid = sidOf(u.usri2_name);
        const std::string id = sid ? sidText(PSID(sid->data())) : std::string();

        AccountReport::Account a
        {
            narrow(u.usri2_name),
            u.usri2_flags & UF_ACCOUNTDISABLE ? Is::No : Is::Yes,
            Is::Unknown,
            "never",
            !own.empty() && id == own ? Fixed::Own : Fixed::No
        };

        if (admins && !id.empty())
        {
            a.admin = admins->contains(id) ? Is::Yes : Is::No;
        }

        if (u.usri2_last_logon)
        {
            a.last = base::Time::toIso(base::TimePoint(std::chrono::seconds(u.usri2_last_logon)));
        }

        out.add(std::move(a));
    }

    return out;
}

std::string WindowsAccounts::apply(const Change& c)
{
    const std::wstring name = wide(c.name);

    if (c.op == Op::Admin || c.op == Op::NoAdmin)
    {
        const std::wstring group = administrators();
        auto sid = sidOf(name);

        if (group.empty() || !sid)
        {
            return "failed";
        }

        LOCALGROUP_MEMBERS_INFO_0 one{ sid->data() };
        return problemOf(c.op == Op::Admin
                             ? NetLocalGroupAddMembers(nullptr, group.c_str(), 0, reinterpret_cast<LPBYTE>(&one), 1)
                             : NetLocalGroupDelMembers(nullptr, group.c_str(), 0, reinterpret_cast<LPBYTE>(&one), 1));
    }

    NetList<USER_INFO_1> now;

    if (const NET_API_STATUS s = NetUserGetInfo(nullptr, name.c_str(), 1, now.into()); s != NERR_Success)
    {
        return problemOf(s);
    }

    now.count = 1;

    USER_INFO_1008 flags
    {
        c.op == Op::Lock ? now.begin()->usri1_flags | UF_ACCOUNTDISABLE
                         : now.begin()->usri1_flags & ~DWORD(UF_ACCOUNTDISABLE)
    };

    return problemOf(NetUserSetInfo(nullptr, name.c_str(), 1008, reinterpret_cast<LPBYTE>(&flags), nullptr));
}

} // namespace

std::unique_ptr<AccountSystem> AccountSystem::host(const Cancelled&)
{
    return std::make_unique<WindowsAccounts>();
}

} // namespace updraft::agent

#endif
