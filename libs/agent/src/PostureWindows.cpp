// The Windows part of PostureCollector: native APIs and registry reads, and PowerShell only for Windows Update.
#ifdef _WIN32

#include "updraft/agent/HyperVHost.h"
#include "updraft/agent/OsUpdates.h"
#include "updraft/agent/PostureCollector.h"

#include <chrono>
#include <initializer_list>
#include <string>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#include <netfw.h>
#include <oleauto.h>
#include <wbemidl.h>
#include <wrl/client.h>

namespace updraft::agent {

using Microsoft::WRL::ComPtr;

namespace {

// COM for the worker thread this runs on.
class ComApartment {
public:
    ComApartment() : m_mine(SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) {}
    ~ComApartment() { if (m_mine) CoUninitialize(); }
    ComApartment(const ComApartment &) = delete;
    ComApartment &operator=(const ComApartment &) = delete;

private:
    bool m_mine;
};

class Bstr {
public:
    explicit Bstr(const std::wstring &s) : m_s(SysAllocStringLen(s.data(), UINT(s.size()))) {}
    ~Bstr() { SysFreeString(m_s); }
    Bstr(const Bstr &) = delete;
    Bstr &operator=(const Bstr &) = delete;
    BSTR get() const { return m_s; }

private:
    BSTR m_s;
};

class Machine {   // HKEY_LOCAL_MACHINE, the 64-bit view
public:
    static std::optional<std::int64_t> number(const wchar_t *key, const wchar_t *name)
    {
        DWORD value = 0, size = sizeof value;
        const LSTATUS r = RegGetValueW(HKEY_LOCAL_MACHINE, key, name, RRF_RT_REG_DWORD | RRF_SUBKEY_WOW6464KEY, nullptr, &value, &size);
        return r == ERROR_SUCCESS ? std::optional<std::int64_t>(value) : std::nullopt;
    }
    static std::string text(const wchar_t *key, const wchar_t *name)   // short plain text, "" for anything else
    {
        wchar_t value[64] = {};
        DWORD size = sizeof value;
        if (RegGetValueW(HKEY_LOCAL_MACHINE, key, name, RRF_RT_REG_SZ | RRF_SUBKEY_WOW6464KEY, nullptr, value, &size) != ERROR_SUCCESS) return {};
        std::string out;
        for (const wchar_t *c = value; *c; ++c) out += *c < 0x80 ? char(*c) : '?';
        return out;
    }
    static LSTATUS keyStatus(const wchar_t *key)
    {
        HKEY h = nullptr;
        const LSTATUS r = RegOpenKeyExW(HKEY_LOCAL_MACHINE, key, 0, KEY_QUERY_VALUE | KEY_WOW64_64KEY, &h);
        if (r == ERROR_SUCCESS) RegCloseKey(h);
        return r;
    }
    static LSTATUS valueStatus(const wchar_t *key, const wchar_t *name)
    {
        DWORD size = 0;
        return RegGetValueW(HKEY_LOCAL_MACHINE, key, name, RRF_RT_ANY | RRF_SUBKEY_WOW6464KEY, nullptr, nullptr, &size);
    }
};

PostureFact comFailure(HRESULT hr)
{
    if (hr == E_ACCESSDENIED || hr == HRESULT(WBEM_E_ACCESS_DENIED)) return PostureFact::unknown("permission");
    return PostureFact::unknown(hr == HRESULT(WBEM_E_INVALID_NAMESPACE) || hr == HRESULT(WBEM_E_INVALID_CLASS) ? "unsupported" : "failed");
}

// "C:", where Windows is.
std::wstring systemDrive()
{
    wchar_t dir[MAX_PATH] = {};
    const UINT n = GetSystemWindowsDirectoryW(dir, MAX_PATH);
    return n >= 2 && n < MAX_PATH && dir[1] == L':' ? std::wstring(dir, 2) : std::wstring();
}

// The first row's ProtectionStatus.
PostureFact protectionStatus(IWbemServices &wmi, const std::wstring &drive)
{
    const Bstr language(L"WQL"), query(L"SELECT ProtectionStatus FROM Win32_EncryptableVolume WHERE DriveLetter = '" + drive + L"'");
    ComPtr<IEnumWbemClassObject> rows;
    HRESULT hr = wmi.ExecQuery(language.get(), query.get(), WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY, nullptr, &rows);
    if (FAILED(hr)) return comFailure(hr);
    hr = CoSetProxyBlanket(rows.Get(), RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, nullptr, RPC_C_AUTHN_LEVEL_PKT_PRIVACY, RPC_C_IMP_LEVEL_IMPERSONATE, nullptr, EOAC_NONE);
    if (FAILED(hr)) return comFailure(hr);
    ComPtr<IWbemClassObject> row;
    ULONG got = 0;
    hr = rows->Next(20000, 1, &row, &got);
    if (hr == HRESULT(WBEM_S_TIMEDOUT)) return PostureFact::unknown("timeout");
    if (FAILED(hr)) return comFailure(hr);
    if (got == 0) return PostureFact::unknown("unsupported");   // not a volume BitLocker knows
    VARIANT v;
    VariantInit(&v);
    hr = row->Get(L"ProtectionStatus", 0, &v, nullptr, nullptr);
    const std::optional<std::int64_t> status = SUCCEEDED(hr) && v.vt == VT_I4 ? std::optional<std::int64_t>(v.lVal) : std::nullopt;
    VariantClear(&v);
    return PostureParser::bitLocker(status);
}

// WMI answers this only for an administrator or SYSTEM, which the system agent is; a per-user agent gets "permission".
PostureFact diskEncryption()
{
    const std::wstring drive = systemDrive();
    if (drive.empty()) return PostureFact::unknown("failed");
    ComPtr<IWbemLocator> locator;
    HRESULT hr = CoCreateInstance(CLSID_WbemLocator, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&locator));
    if (FAILED(hr)) return comFailure(hr);
    const Bstr space(L"ROOT\\CIMV2\\Security\\MicrosoftVolumeEncryption");
    ComPtr<IWbemServices> wmi;
    hr = locator->ConnectServer(space.get(), nullptr, nullptr, nullptr, WBEM_FLAG_CONNECT_USE_MAX_WAIT, nullptr, nullptr, &wmi);
    if (FAILED(hr)) return comFailure(hr);
    hr = CoSetProxyBlanket(wmi.Get(), RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, nullptr, RPC_C_AUTHN_LEVEL_PKT_PRIVACY, RPC_C_IMP_LEVEL_IMPERSONATE, nullptr, EOAC_NONE);
    return FAILED(hr) ? comFailure(hr) : protectionStatus(*wmi.Get(), drive);
}

// The COM API gives the local setting; a group policy, when there is one, overrides it (StandardProfile is
// the private profile's older name).
std::optional<bool> profileOn(INetFwPolicy2 &policy, NET_FW_PROFILE_TYPE2 profile, std::initializer_list<const wchar_t *> policyKeys)
{
    bool forcedOn = false;
    for (const wchar_t *name : policyKeys) {
        const auto forced = Machine::number((std::wstring(L"SOFTWARE\\Policies\\Microsoft\\WindowsFirewall\\") + name).c_str(), L"EnableFirewall");
        if (forced && *forced == 0) return false;
        forcedOn = forcedOn || forced;
    }
    if (forcedOn) return true;
    VARIANT_BOOL on = VARIANT_FALSE;
    if (FAILED(policy.get_FirewallEnabled(profile, &on))) return std::nullopt;
    return on != VARIANT_FALSE;
}

PostureFact firewall()
{
    ComPtr<INetFwPolicy2> policy;
    const HRESULT hr = CoCreateInstance(__uuidof(NetFwPolicy2), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&policy));
    if (FAILED(hr)) return comFailure(hr);
    return PostureParser::windowsFirewall(profileOn(*policy.Get(), NET_FW_PROFILE2_DOMAIN, {L"DomainProfile"}),
                                          profileOn(*policy.Get(), NET_FW_PROFILE2_PRIVATE, {L"PrivateProfile", L"StandardProfile"}),
                                          profileOn(*policy.Get(), NET_FW_PROFILE2_PUBLIC, {L"PublicProfile"}));
}

PostureFact secureBoot()
{
    FIRMWARE_TYPE type = FirmwareTypeUnknown;
    const bool bios = GetFirmwareType(&type) && type == FirmwareTypeBios;
    return PostureParser::windowsSecureBoot(Machine::number(L"SYSTEM\\CurrentControlSet\\Control\\SecureBoot\\State", L"UEFISecureBootEnabled"), bios);
}

// Any of the marks Windows' servicing, Windows Update and installers leave.
PostureFact rebootPending()
{
    const LSTATUS marks[] = {
        Machine::keyStatus(L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Component Based Servicing\\RebootPending"),
        Machine::keyStatus(L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\WindowsUpdate\\Auto Update\\RebootRequired"),
        Machine::valueStatus(L"SYSTEM\\CurrentControlSet\\Control\\Session Manager", L"PendingFileRenameOperations"),
    };
    bool unreadable = false;
    for (const LSTATUS s : marks) {
        if (s == ERROR_SUCCESS) return PostureFact::yesNo(true);
        unreadable = unreadable || (s != ERROR_FILE_NOT_FOUND && s != ERROR_PATH_NOT_FOUND);
    }
    return unreadable ? PostureFact::unknown("permission") : PostureFact::yesNo(false);
}

} // namespace

// From Windows Update's own last check. PowerShell asks, because its API cannot be given a time limit in this process.
static void addWaitingUpdates(std::map<std::string, PostureFact> *facts, const PostureCollector::Cancelled &cancelled)
{
    base::Process::Options o;
    o.timeoutMs = 60000;
    o.maxOutput = 64 * 1024;
    o.cancelled = cancelled;
    o.discardStderr = true;
    o.mergeStderr = false;
    const PostureCollector::Exec exec = [&o](const std::string &program, const std::vector<std::string> &args) { return base::Process::run(program, args, o); };
    PostureFact kbs = PostureFact::unknown("failed");
    (*facts)["os.updates_pending"] = PostureCollector::run(exec, HyperVHost::defaultPowerShell(), OsUpdates::powerShellArgs(OsUpdates::kWindowsWaiting),
        [&kbs](const base::Process::Outcome &x) {
            kbs = OsUpdates::windowsWaitingKbs(x.exitCode, x.output);
            return OsUpdates::windowsWaiting(x.exitCode, x.output);
        });
    (*facts)["os.updates_waiting"] = kbs;
}

static PostureFact updatesPaused()
{
    return OsUpdates::windowsPaused(Machine::number(L"SOFTWARE\\Microsoft\\WindowsUpdate\\UpdatePolicy\\Settings", L"PausedQualityStatus"),
                                    Machine::text(L"SOFTWARE\\Policies\\Microsoft\\Windows\\WindowsUpdate", L"PauseQualityUpdatesStartTime"),
                                    Machine::text(L"SOFTWARE\\Microsoft\\WindowsUpdate\\UX\\Settings", L"PauseUpdatesExpiryTime"), base::Time::now());
}

Posture PostureCollector::windows(const Cancelled &cancelled)
{
    const ComApartment com;
    Posture p;
    p.facts = {{"security.disk_encryption", diskEncryption()}, {"security.firewall", firewall()}, {"security.secure_boot", secureBoot()},
               {"os.reboot_pending", rebootPending()},
               {"os.updates_on_hold", updatesPaused()}};
    addWaitingUpdates(&p.facts, cancelled);
    p.bootedAt = base::Time::now() - std::chrono::milliseconds(GetTickCount64());
    return p;
}

} // namespace updraft::agent

#endif
