#include "Machine.h"
#include "updraft/base/Platform.h"
#include "updraft/machine_facts/PostureParser.h"
#ifdef _WIN32
#include "updraft/machine_facts/ComApartment.h"
#include "updraft/machine_facts/OsUpdates.h"
#include "updraft/machine_facts/Posture.h"
#include "updraft/machine_facts/PostureCollector.h"
#include "Wmi.h"
#endif

#ifdef _WIN32
#include <chrono>
#include <initializer_list>
#include <string>
#include <netfw.h>
#endif

#ifdef _WIN32
// The Windows part of PostureCollector: native APIs and registry reads, and PowerShell only for Windows Update.
#endif
namespace updraft::agent
{

#ifdef _WIN32
using Microsoft::WRL::ComPtr;
#endif

namespace
{

#ifdef _WIN32
PostureFact comFailure(HRESULT hr)
{
    if (hr == E_ACCESSDENIED || hr == HRESULT(WBEM_E_ACCESS_DENIED))
    {
        return PostureFact::unknown("permission");
    }

    return PostureFact::unknown(
        hr == HRESULT(WBEM_E_INVALID_NAMESPACE) || hr == HRESULT(WBEM_E_INVALID_CLASS) ? "unsupported" : "failed");
}

// "C:", where Windows is.
std::wstring systemDrive()
{
    wchar_t dir[MAX_PATH] = {};
    const UINT n = GetSystemWindowsDirectoryW(dir, MAX_PATH);

    return n >= 2 && n < MAX_PATH && dir[1] == L':' ? std::wstring(dir, 2) : std::wstring();
}

// The first row's ProtectionStatus.
PostureFact protectionStatus(IWbemServices& wmi, const std::wstring& drive)
{
    ComPtr<IEnumWbemClassObject> rows;
    HRESULT hr = Wmi::query(
        wmi, L"SELECT ProtectionStatus FROM Win32_EncryptableVolume WHERE DriveLetter = '" + drive + L"'", &rows);

    if (FAILED(hr))
    {
        return comFailure(hr);
    }

    ComPtr<IWbemClassObject> row;
    ULONG got = 0;

    hr = rows->Next(20000, 1, &row, &got);

    if (hr == HRESULT(WBEM_S_TIMEDOUT))
    {
        return PostureFact::unknown("timeout");
    }

    if (FAILED(hr))
    {
        return comFailure(hr);
    }

    if (got == 0)
    {
        return PostureFact::unknown("unsupported"); // not a volume BitLocker knows
    }

    VARIANT v;

    VariantInit(&v);
    hr = row->Get(L"ProtectionStatus", 0, &v, nullptr, nullptr);

    const std::optional<std::int64_t> status =
        SUCCEEDED(hr) && v.vt == VT_I4 ? std::optional<std::int64_t>(v.lVal) : std::nullopt;

    VariantClear(&v);
    return PostureParser::bitLocker(status);
}

// WMI answers this only for an administrator or SYSTEM, which the system agent is; a per-user agent gets "permission".
PostureFact diskEncryption()
{
    const std::wstring drive = systemDrive();

    if (drive.empty())
    {
        return PostureFact::unknown("failed");
    }

    ComPtr<IWbemServices> wmi;
    const HRESULT hr = Wmi::connect(L"ROOT\\CIMV2\\Security\\MicrosoftVolumeEncryption", &wmi);

    return FAILED(hr) ? comFailure(hr) : protectionStatus(*wmi.Get(), drive);
}

// The COM API gives the local setting; a group policy, when there is one, overrides it (StandardProfile is
// the private profile's older name).
std::optional<bool> profileOn(INetFwPolicy2& policy, NET_FW_PROFILE_TYPE2 profile,
                              std::initializer_list<const wchar_t*> policyKeys)
{
    bool forcedOn = false;

    for (const wchar_t* name : policyKeys)
    {
        const auto forced = Machine::number(
            (std::wstring(L"SOFTWARE\\Policies\\Microsoft\\WindowsFirewall\\") + name).c_str(), L"EnableFirewall");

        if (forced && *forced == 0)
        {
            return false;
        }

        forcedOn = forcedOn || forced;
    }

    if (forcedOn)
    {
        return true;
    }

    VARIANT_BOOL on = VARIANT_FALSE;

    if (FAILED(policy.get_FirewallEnabled(profile, &on)))
    {
        return std::nullopt;
    }

    return on != VARIANT_FALSE;
}

PostureFact firewall()
{
    ComPtr<INetFwPolicy2> policy;

    const HRESULT hr = CoCreateInstance(__uuidof(NetFwPolicy2), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&policy));
    if (FAILED(hr))
    {
        return comFailure(hr);
    }

    return PostureParser::windowsFirewall(
        profileOn(*policy.Get(), NET_FW_PROFILE2_DOMAIN, { L"DomainProfile" }),
        profileOn(*policy.Get(), NET_FW_PROFILE2_PRIVATE, { L"PrivateProfile", L"StandardProfile" }),
        profileOn(*policy.Get(), NET_FW_PROFILE2_PUBLIC, { L"PublicProfile" }));
}

PostureFact secureBoot()
{
    FIRMWARE_TYPE type = FirmwareTypeUnknown;
    const bool bios = GetFirmwareType(&type) && type == FirmwareTypeBios;

    return PostureParser::windowsSecureBoot(
        Machine::number(L"SYSTEM\\CurrentControlSet\\Control\\SecureBoot\\State", L"UEFISecureBootEnabled"), bios);
}

// Any of the marks Windows' servicing, Windows Update and installers leave.
PostureFact rebootPending()
{
    const LSTATUS marks[] =
    {
        Machine::keyStatus(L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Component Based Servicing\\RebootPending"),
        Machine::keyStatus(L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\WindowsUpdate\\Auto Update\\RebootRequired"),
        Machine::valueStatus(L"SYSTEM\\CurrentControlSet\\Control\\Session Manager", L"PendingFileRenameOperations"),
    };

    bool unreadable = false;

    for (const LSTATUS s : marks)
    {
        if (s == ERROR_SUCCESS)
        {
            return PostureFact::yesNo(true);
        }

        unreadable = unreadable || (s != ERROR_FILE_NOT_FOUND && s != ERROR_PATH_NOT_FOUND);
    }

    return unreadable ? PostureFact::unknown("permission") : PostureFact::yesNo(false);
}

#endif

}

#ifdef _WIN32
// From Windows Update's own last check. PowerShell asks, because its API cannot be given a time limit in this process.
static void addWaitingUpdates(std::map<std::string, PostureFact>* facts, const PostureCollector::Cancelled& cancelled)
{
    base::Process::Options options;
    options.timeoutMs = 60000;
    options.maxOutput = 64 * 1024;
    options.cancelled = cancelled;
    options.discardStderr = true;
    options.mergeStderr = false;

    const PostureCollector::Exec exec = [&options](const std::string& program, const std::vector<std::string>& args)
    {
        return base::Process::run(program, args, options);
    };

    PostureFact kbs = PostureFact::unknown("failed");

    const auto prompt = [&kbs](const base::Process::Outcome& x)
    {
        kbs = OsUpdates::windowsWaitingKbs(x.exitCode, x.output);
        return OsUpdates::windowsWaiting(x.exitCode, x.output);
    };

    (*facts)["os.updates_pending"] = PostureCollector::run(
        exec, base::Platform::powerShell(), OsUpdates::powerShellArgs(OsUpdates::kWindowsWaiting), prompt);
    (*facts)["os.updates_waiting"] = kbs;
}

static PostureFact updatesPaused()
{
    return OsUpdates::windowsPaused(
        Machine::number(L"SOFTWARE\\Microsoft\\WindowsUpdate\\UpdatePolicy\\Settings", L"PausedQualityStatus"),
        Machine::text(L"SOFTWARE\\Policies\\Microsoft\\Windows\\WindowsUpdate", L"PauseQualityUpdatesStartTime"),
        Machine::text(L"SOFTWARE\\Microsoft\\WindowsUpdate\\UX\\Settings", L"PauseUpdatesExpiryTime"),
        base::Time::now());
}

Posture PostureCollector::windows(const Cancelled& cancelled)
{
    const ComApartment com;
    Posture posture;

    posture.facts =
    {
        {
            "security.disk_encryption",
            diskEncryption()
        },
        {
            "security.firewall",
            firewall()
        },
        {
            "security.secure_boot",
            secureBoot()
        },
        {
            "os.reboot_pending",
            rebootPending()
        },
        {
            "os.updates_on_hold",
            updatesPaused()
        }
    };

    addWaitingUpdates(&posture.facts, cancelled);
    posture.bootedAt = base::Time::now() - std::chrono::milliseconds(GetTickCount64());
    return posture;
}

#endif

} // namespace updraft::agent
