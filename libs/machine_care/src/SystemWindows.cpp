#include "updraft/uds/Registry.h"
// What SystemKeeper asks Windows itself: its firewall, who is listening, and whether somebody else manages this
// computer.
#ifdef _WIN32

#include <winsock2.h>
#include <ws2ipdef.h> // before iphlpapi.h: the tables for IPv6 are only there with it
#include <windows.h>
#include <iphlpapi.h>
#include <lm.h>
#include <netfw.h>
#include <winsvc.h>

#include "updraft/machine_facts/ComApartment.h"
#include "updraft/machine_care/Listener.h"
#include "updraft/machine_care/WindowsFirewall.h"
#include "updraft/machine_care/SystemParts.h"
#include "updraft/base/Text.h"
#include <algorithm>

namespace updraft::agent
{

using Microsoft::WRL::ComPtr;
using base::Text;

namespace
{

constexpr NET_FW_PROFILE_TYPE2 kProfiles[] =
{
    NET_FW_PROFILE2_DOMAIN, NET_FW_PROFILE2_PRIVATE, NET_FW_PROFILE2_PUBLIC
};
constexpr long kAnyProtocol = 256;
constexpr const wchar_t* kMark = L"SOFTWARE\\Updraft\\RestartWanted";

std::optional<DWORD> number(const std::wstring& key, const wchar_t* name)
{
    DWORD value = 0;
    DWORD size = sizeof value;

    return RegGetValueW(HKEY_LOCAL_MACHINE, key.c_str(), name, RRF_RT_REG_DWORD | RRF_SUBKEY_WOW6464KEY, nullptr,
                        &value, &size) == ERROR_SUCCESS
               ? std::optional(value)
               : std::nullopt;
}

ComPtr<INetFwPolicy2> policy()
{
    ComPtr<INetFwPolicy2> com;

    CoCreateInstance(__uuidof(NetFwPolicy2), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&com));
    return com;
}

std::string text(BSTR s)
{
    return s ? Text::fromWide(s) : std::string();
}

template <class Get>
std::string field(INetFwRule& r, Get get)
{
    BSTR s = nullptr;
    const std::string out = SUCCEEDED((r.*get)(&s)) ? text(s) : std::string();

    SysFreeString(s);
    return out;
}

// Paths in rules may hold %SystemRoot% and the like.
std::string expanded(const std::string& path)
{
    const std::u16string wide = Text::toUtf16(path);
    wchar_t room[1024];
    const DWORD n = ExpandEnvironmentStringsW(std::wstring(wide.begin(), wide.end()).c_str(), room, 1024);

    return n > 0 && n <= 1024 ? Text::fromWide(room) : path;
}

// One for a single app of the Store: its empty program and port don't mean everything.
bool ofAnApp(INetFwRule& r)
{
    ComPtr<INetFwRule3> r3;
    BSTR package = nullptr;
    const bool is = SUCCEEDED(r.QueryInterface(IID_PPV_ARGS(&r3))) && SUCCEEDED(r3->get_LocalAppPackageId(&package)) &&
                    !text(package).empty();

    SysFreeString(package);
    return is;
}

std::optional<WindowsFirewall::Rule> ruleOf(INetFwRule& r)
{
    VARIANT_BOOL on = VARIANT_FALSE;
    NET_FW_RULE_DIRECTION direction = NET_FW_RULE_DIR_OUT;
    NET_FW_ACTION action = NET_FW_ACTION_BLOCK;
    long protocol = 0;
    long profiles = 0;

    if (FAILED(r.get_Enabled(&on)) || on == VARIANT_FALSE || FAILED(r.get_Direction(&direction)) ||
        direction != NET_FW_RULE_DIR_IN)
    {
        return std::nullopt;
    }

    if (FAILED(r.get_Action(&action)) || FAILED(r.get_Protocol(&protocol)) || FAILED(r.get_Profiles(&profiles)))
    {
        return std::nullopt;
    }

    if (ofAnApp(r))
    {
        return std::nullopt;
    }

    const bool any = protocol == kAnyProtocol;

    if (!any && protocol != NET_FW_IP_PROTOCOL_TCP && protocol != NET_FW_IP_PROTOCOL_UDP)
    {
        return std::nullopt;
    }

    WindowsFirewall::Rule out;
    out.ports = any ? "" : field(r, &INetFwRule::get_LocalPorts);
    out.program = expanded(field(r, &INetFwRule::get_ApplicationName));
    out.service = field(r, &INetFwRule::get_ServiceName);
    out.tcp = any || protocol == NET_FW_IP_PROTOCOL_TCP;
    out.udp = any || protocol == NET_FW_IP_PROTOCOL_UDP;
    out.profiles = int(profiles) & 7;
    out.block = action != NET_FW_ACTION_ALLOW;

    return out;
}

std::optional<std::vector<WindowsFirewall::Rule>> rules()
{
    const auto firewall = policy();
    ComPtr<INetFwRules> all;
    ComPtr<IUnknown> unknown;
    ComPtr<IEnumVARIANT> each;

    if (!firewall || FAILED(firewall->get_Rules(&all)) || FAILED(all->get__NewEnum(&unknown)) ||
        FAILED(unknown.As(&each)))
    {
        return std::nullopt;
    }

    std::vector<WindowsFirewall::Rule> out;

    for (const auto profile : kProfiles)
    {
        // "Block all incoming connections"
        VARIANT_BOOL shut = VARIANT_FALSE;

        if (FAILED(firewall->get_BlockAllInboundTraffic(profile, &shut)))
        {
            return std::nullopt;
        }

        if (shut != VARIANT_FALSE)
        {
            out.push_back({ "", "", "", true, true, int(profile), true });
        }
    }

    for (;;)
    {
        VARIANT item;

        VariantInit(&item);

        if (each->Next(1, &item, nullptr) != S_OK)
        {
            return out;
        }

        ComPtr<INetFwRule> com;
        const bool isRule = item.vt == VT_DISPATCH && SUCCEEDED(item.pdispVal->QueryInterface(IID_PPV_ARGS(&com)));
        if (auto rule = isRule ? ruleOf(*com.Get()) : std::nullopt)
        {
            out.push_back(std::move(*rule));
        }

        VariantClear(&item);
    }
}

std::string programOf(DWORD pid)
{
    const HANDLE handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);

    if (!handle)
    {
        return {};
    }

    wchar_t path[1024];
    DWORD n = 1024;
    const bool ok = QueryFullProcessImageNameW(handle, 0, path, &n);

    CloseHandle(handle);
    return ok ? Text::fromWide(path) : std::string();
}

template <class Row>
bool here(const Row& row)
{
    if constexpr (requires { row.dwLocalAddr; })
    {
        return (ntohl(row.dwLocalAddr) >> 24) == 127;
    }
    else
    {
        static const UCHAR loop[16] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1 };

        return std::equal(std::begin(loop), std::end(loop), row.ucLocalAddr);
    }
}

template <class Table, class Get>
bool addAll(std::vector<Listener>* out, bool udp, Get get)
{
    DWORD size = 0;
    std::vector<char> room;
    DWORD r = ERROR_INSUFFICIENT_BUFFER;

    for (int i = 0; i < 5 && r == ERROR_INSUFFICIENT_BUFFER; ++i)
    {
        room.resize(size);
        r = get(room.empty() ? nullptr : room.data(), &size);
    } // it may grow in between

    if (r != NO_ERROR || room.empty())
    {
        return r == NO_ERROR;
    }

    const auto* table = reinterpret_cast<const Table*>(room.data());
    for (DWORD i = 0; i < table->dwNumEntries; ++i)
    {
        const auto& row = table->table[i];

        if (here(row))
        {
            continue;
        }

        Listener listener;
        listener.path = programOf(row.dwOwningPid);
        listener.program = listener.path.substr(listener.path.find_last_of("\\/") + 1);
        listener.port = ntohs(u_short(row.dwLocalPort));
        listener.udp = udp;
        listener.pid = row.dwOwningPid;

        if (listener.program.empty())
        {
            listener.program = "port";
        }

        out->push_back(std::move(listener));
    }

    return true;
}

std::optional<std::vector<Listener>> listeners()
{
    std::vector<Listener> all;

    const auto tcp = [](ULONG family)
    {
        return [family](void* to, DWORD* size)
        {
            return GetExtendedTcpTable(to, size, FALSE, family, TCP_TABLE_OWNER_PID_LISTENER, 0);
        };
    };

    const auto udp = [](ULONG family)
    {
        return [family](void* to, DWORD* size)
        {
            return GetExtendedUdpTable(to, size, FALSE, family, UDP_TABLE_OWNER_PID, 0);
        };
    };

    const bool ok = addAll<MIB_TCPTABLE_OWNER_PID>(&all, false, tcp(AF_INET)) &&
                    addAll<MIB_TCP6TABLE_OWNER_PID>(&all, false, tcp(AF_INET6)) &&
                    addAll<MIB_UDPTABLE_OWNER_PID>(&all, true, udp(AF_INET)) &&
                    addAll<MIB_UDP6TABLE_OWNER_PID>(&all, true, udp(AF_INET6));

    // Remote Desktop may have been given another port; its program is one that many services share.
    const auto desktop =
        number(L"SYSTEM\\CurrentControlSet\\Control\\Terminal Server\\WinStations\\RDP-Tcp", L"PortNumber");
    for (Listener& l : all)
    {
        l.remote = desktop && l.port == int(*desktop);
    }

    return ok ? std::optional(all) : std::nullopt;
}

std::optional<std::vector<bool>> profiles()
{
    const auto currentPolicy = policy();
    std::vector<bool> out;

    for (const auto profile : kProfiles)
    {
        VARIANT_BOOL on = VARIANT_FALSE;

        if (!currentPolicy || FAILED(currentPolicy->get_FirewallEnabled(profile, &on)))
        {
            return std::nullopt;
        }

        out.push_back(on != VARIANT_FALSE);
    }

    return out;
}

std::string set(const std::vector<bool>& on)
{
    const auto currentPolicy = policy();
    for (std::size_t i = 0; i < std::size(kProfiles); ++i)
    {
        if (!currentPolicy ||
            FAILED(currentPolicy->put_FirewallEnabled(kProfiles[i], on[i] ? VARIANT_TRUE : VARIANT_FALSE)))
        {
            return "failed";
        }
    }

    return {};
}

// Off for one profile is off. On counts only where all of them are forced on.
std::optional<bool> forced()
{
    int on = 0;

    for (const std::vector<const wchar_t*>& names :
         {
             std::vector{ L"DomainProfile" },
             std::vector{ L"PrivateProfile", L"StandardProfile" },
             std::vector{ L"PublicProfile" }
         })
    {
        bool any = false;

        for (const wchar_t* name : names)
        {
            const auto currentNumber =
                number(std::wstring(L"SOFTWARE\\Policies\\Microsoft\\WindowsFirewall\\") + name, L"EnableFirewall");

            if (currentNumber && *currentNumber == 0)
            {
                return false;
            }

            any = any || currentNumber;
        }

        on += any;
    }

    return on == 3 ? std::optional(true) : std::nullopt;
}

bool inDomain()
{
    LPWSTR name = nullptr;
    NETSETUP_JOIN_STATUS s = NetSetupUnknownStatus;

    if (NetGetJoinInformation(nullptr, &name, &s) != NERR_Success)
    {
        return false;
    }

    NetApiBufferFree(name);
    return s == NetSetupDomainName;
}

bool underManagement()
{
    using Ask = HRESULT(WINAPI*)(BOOL*, DWORD, LPWSTR);
    const HMODULE lib = LoadLibraryExW(L"MDMRegistration.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);

    if (!lib)
    {
        return false;
    }

    BOOL is = FALSE;
    const auto ask =
        reinterpret_cast<Ask>(reinterpret_cast<void*>(GetProcAddress(lib, "IsDeviceRegisteredWithManagement")));
    const bool known = ask && SUCCEEDED(ask(&is, 0, nullptr));

    FreeLibrary(lib);
    return known && is;
}

// A key that Windows itself forgets when it shuts down.
bool marked()
{
    HKEY key = nullptr;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, kMark, 0, KEY_QUERY_VALUE | KEY_WOW64_64KEY, &key) != ERROR_SUCCESS)
    {
        return false;
    }

    RegCloseKey(key);
    return true;
}

void mark()
{
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, kMark, 0, nullptr, REG_OPTION_VOLATILE, KEY_SET_VALUE | KEY_WOW64_64KEY,
                        nullptr, &key, nullptr) == ERROR_SUCCESS)
    {
        RegCloseKey(key);
    }
}

} // namespace

std::shared_ptr<SystemPart> WindowsFirewall::here(std::vector<std::string> ours)
{
    const auto com = std::make_shared<ComApartment>(); // for this pass, which is one thread's
    Api api;

    api.profiles = [com]
    {
        return profiles();
    };

    api.set = [com](const std::vector<bool>& on)
    {
        return set(on);
    };

    api.current = [com]
    {
        long now = 0;
        const auto currentPolicy = policy();

        return currentPolicy && SUCCEEDED(currentPolicy->get_CurrentProfileTypes(&now)) ? int(now) & 7 : 7;
    };

    api.rules = [com]
    {
        return rules();
    };

    api.listeners = []
    {
        return listeners();
    };

    api.policy = []
    {
        return forced();
    };

    return std::make_shared<WindowsFirewall>(std::move(api), std::move(ours));
}

WindowsHost SystemParts::windows()
{
    WindowsHost host;
    std::string why;
    host.registry = uds::Registry::open({}, &why);
    host.managed = inDomain() || underManagement();

    host.restartDue = []
    {
        return marked();
    };

    host.wantRestart = []
    {
        mark();
    };

    host.updatesOff = []
    {
        return number(L"SYSTEM\\CurrentControlSet\\Services\\wuauserv", L"Start") == DWORD(SERVICE_DISABLED);
    };

    return host;
}

} // namespace updraft::agent

#endif
