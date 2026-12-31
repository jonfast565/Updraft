#include "WindowsFacts.h"
#include "WindowsDisks.h"
#include "WindowsPosture.h"
#include "updraft/base/Text.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <windows.h>
#include <wtsapi32.h>
#include <algorithm>
#include <vector>

namespace updraft::agent
{

std::string WindowsFacts::utf8(const wchar_t* w)
{
    const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    std::string out(std::size_t(n > 0 ? n - 1 : 0), '\0');

    if (n > 1)
    {
        WideCharToMultiByte(CP_UTF8, 0, w, -1, out.data(), n, nullptr, nullptr);
    }

    return out;
}

std::string WindowsFacts::hardware(const wchar_t* key, const wchar_t* name)
{
    wchar_t text[256] = {};
    DWORD size = sizeof text;

    return RegGetValueW(HKEY_LOCAL_MACHINE, key, name, RRF_RT_REG_SZ, nullptr, text, &size) == ERROR_SUCCESS
               ? utf8(text)
               : std::string();
}

// The system's serial number: the 4th text of the firmware table's record 1.
std::string WindowsFacts::firmwareSerial()
{
    constexpr DWORD kTable = 0x52534D42; // 'RSMB'
    constexpr std::size_t kHeader = 8;
    std::vector<unsigned char> list(GetSystemFirmwareTable(kTable, 0, nullptr, 0));

    if (list.size() < kHeader || GetSystemFirmwareTable(kTable, 0, list.data(), DWORD(list.size())) != list.size())
    {
        return {};
    }

    for (std::size_t at = kHeader; at + 4 <= list.size() && list[at + 1] >= 4;)
    {
        const std::size_t texts = at + list[at + 1];
        const int wanted = list[at] == 1 && list[at + 1] > 7 && at + 7 < list.size() ? list[at + 7] : 0;
        std::size_t next = texts;
        std::string found;

        for (int n = 1; next < list.size() && list[next] != 0; ++n)
        {
            const auto begin = list.begin() + std::ptrdiff_t(next);
            const auto end = std::find(begin, list.end(), static_cast<unsigned char>(0));

            found = n == wanted ? std::string(begin, end) : found;
            next = std::size_t(end - list.begin()) + 1;
        }

        if (list[at] == 1)
        {
            return found;
        }

        at = next == texts ? next + 2 : next + 1;
    }

    return {};
}

std::string WindowsFacts::biosString(const wchar_t* name)
{
    wchar_t buf[256] = {};

    DWORD size = sizeof buf;
    if (RegGetValueW(HKEY_LOCAL_MACHINE, LR"(HARDWARE\DESCRIPTION\System\BIOS)", name, RRF_RT_REG_SZ, nullptr, buf,
                     &size) != ERROR_SUCCESS)
    {
        return {};
    }

    return base::Text::fromWide(buf);
}

// "running" or "absent" when the service manager answers, "" when it does not.
std::string WindowsFacts::serviceState(const std::string& name)
{
    SC_HANDLE manager = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);

    if (!manager)
    {
        return {};
    }

    std::string state = "absent";

    if (SC_HANDLE service = OpenServiceA(manager, name.c_str(), SERVICE_QUERY_STATUS))
    {
        SERVICE_STATUS status{};
        if (!QueryServiceStatus(service, &status))
        {
            state.clear();
        }
        else if (status.dwCurrentState == SERVICE_RUNNING)
        {
            state = "running";
        }

        CloseServiceHandle(service);
    }
    else if (GetLastError() != ERROR_SERVICE_DOES_NOT_EXIST)
    {
        state.clear();
    }

    CloseServiceHandle(manager);
    return state;
}

BootMark WindowsFacts::boot() const
{
    return { {}, std::int64_t(GetTickCount64()) };
}

std::vector<NetworkCard> WindowsFacts::cards() const
{
    ULONG size = 32 * 1024;
    std::vector<unsigned char> buffer(size);
    const ULONG flags =
        GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER | GAA_FLAG_SKIP_FRIENDLY_NAME;
    ULONG rc =
        GetAdaptersAddresses(AF_INET, flags, nullptr, reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()), &size);

    if (rc == ERROR_BUFFER_OVERFLOW)
    {
        buffer.resize(size);
        rc = GetAdaptersAddresses(AF_INET, flags, nullptr, reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()),
                                  &size);
    }

    if (rc != NO_ERROR)
    {
        return {};
    }

    std::vector<NetworkCard> out;

    for (auto* adapter = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()); adapter; adapter = adapter->Next)
    {
        MIB_IF_ROW2 row{};
        row.InterfaceLuid = adapter->Luid;

        const bool hardware = GetIfEntry2(&row) == NO_ERROR && row.InterfaceAndOperStatusFlags.HardwareInterface;
        if (!hardware || adapter->PhysicalAddressLength != 6 ||
            (adapter->IfType != IF_TYPE_ETHERNET_CSMACD && adapter->IfType != IF_TYPE_IEEE80211))
        {
            continue;
        }

        NetworkCard& card = out.emplace_back();
        card.name = adapter->AdapterName;
        card.mac = macText(adapter->PhysicalAddress);
        const auto* unicast = adapter->FirstUnicastAddress;

        if (!unicast || adapter->OperStatus != IfOperStatusUp)
        {
            continue;
        }

        in_addr address = reinterpret_cast<const sockaddr_in*>(unicast->Address.lpSockaddr)->sin_addr;

        card.address = addressText(&address);

        const unsigned bits = std::min<unsigned>(unicast->OnLinkPrefixLength, 32);
        if (bits < 31)
        {
            // a /31 or /32 has no broadcast address
            address.s_addr |= htonl(bits == 0 ? 0xffffffffu : (1u << (32 - bits)) - 1);
            card.broadcast = addressText(&address);
        }
    }

    return out;
}

// The BIOS strings the registry keeps (the same DMI fields), and the guest tools' service.
GuestProbe::Facts WindowsFacts::guest() const
{
    GuestProbe::Facts facts;
    const std::string vendor = biosString(L"SystemManufacturer");

    if (vendor.empty())
    {
        return facts;
    }

    facts.hypervisor = GuestProbe::fromDmi(vendor, biosString(L"SystemProductName"));

    if (facts.hypervisor.empty())
    {
        facts.hypervisor = "unknown"; // a physical machine's vendor does not say it is one
    }

    const std::string service = GuestProbe::windowsService(facts.hypervisor);
    const std::string state = service.empty() ? std::string() : serviceState(service);

    facts.guestTools = state.empty() ? "unknown" : state;
    return facts;
}

Posture WindowsFacts::posture(const PostureCollector::Cancelled& cancelled) const
{
    return WindowsPosture::read(cancelled);
}

DiskReport WindowsFacts::disks(const DiskCollector::Cancelled& /*cancelled*/) const
{
    return WindowsDisks::read();
}

void WindowsFacts::board(ComputerDetails* d) const
{
    constexpr const wchar_t* kBios = L"HARDWARE\\DESCRIPTION\\System\\BIOS";

    d->maker = hardware(kBios, L"SystemManufacturer");
    d->model = hardware(kBios, L"SystemProductName");
    d->processor = hardware(L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"ProcessorNameString");
    d->serial = ComputerDetails::serialNumber(firmwareSerial());
}

std::string WindowsFacts::signedIn() const
{
    LPWSTR text = nullptr;

    DWORD size = 0;
    if (!WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE, WTSGetActiveConsoleSessionId(), WTSUserName, &text,
                                     &size))
    {
        return {};
    }

    const std::string user = utf8(text);

    WTSFreeMemory(text);
    return user;
}

} // namespace updraft::agent
