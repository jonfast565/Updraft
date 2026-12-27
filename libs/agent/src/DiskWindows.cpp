// The Windows part of DiskCollector: its fixed drives, and what its storage service says about the disks.
#ifdef _WIN32

#include "Wmi.h"

#include "updraft/agent/DiskCollector.h"
#include "updraft/base/Text.h"

#include <cstdlib>
#include <optional>

namespace updraft::agent
{

using Microsoft::WRL::ComPtr;
using Health = DiskReport::Health;

namespace
{

constexpr double kGib = 1024.0 * 1024 * 1024;

// One value of a row: numbers of 64 bits come as text.
class Field
{
public:
    Field(IWbemClassObject& row, const wchar_t* name)
    {
        VariantInit(&m_v);

        if (FAILED(row.Get(name, 0, &m_v, nullptr, nullptr)))
        {
            VariantInit(&m_v);
        }
    }

    ~Field() { VariantClear(&m_v); }

    Field(const Field&) = delete;
    Field& operator=(const Field&) = delete;

    std::string text() const
    {
        return m_v.vt == VT_BSTR && m_v.bstrVal
                   ? base::Text::fromUtf16(
                         std::u16string(reinterpret_cast<const char16_t*>(m_v.bstrVal), SysStringLen(m_v.bstrVal)))
                   : std::string();
    }

    std::optional<double> number() const
    {
        if (m_v.vt == VT_BSTR)
        {
            return std::strtod(text().c_str(), nullptr);
        }

        if (m_v.vt == VT_I4 || m_v.vt == VT_UI4)
        {
            return double(m_v.ulVal);
        }

        if (m_v.vt == VT_I2 || m_v.vt == VT_UI2)
        {
            return double(m_v.uiVal);
        }

        return std::nullopt;
    }

private:
    VARIANT m_v;
};

// MSFT_PhysicalDisk: 0 healthy, 1 warning, 2 unhealthy, 5 unknown. A warning is what the disk says before it fails.
DiskReport::Disk diskOf(IWbemClassObject& row)
{
    DiskReport::Disk d
    {
        "disk" + Field(row, L"DeviceId").text(),
        Field(row, L"FriendlyName").text(),
        Field(row, L"Size").number().value_or(0) / kGib,
        Health::Unknown,
        "unsupported"
    };

    constexpr int kVirtual = 14, kFileBacked = 15;
    const int bus = int(Field(row, L"BusType").number().value_or(0)),
              health = int(Field(row, L"HealthStatus").number().value_or(5));
    if (bus == kVirtual || bus == kFileBacked || DiskCollector::isVirtual(d.model))
    {
        d.reason = "virtual";
    }
    else if (health == 0)
    {
        d =
        {
            d.name,
            d.model,
            d.sizeGb,
            Health::Good,
            {}
        };
    }
    else if (health == 1 || health == 2)
    {
        d =
        {
            d.name,
            d.model,
            d.sizeGb,
            Health::Failing,
            {}
        };
    }

    return d;
}

} // namespace

void DiskCollector::systemVolumes(DiskReport* out)
{
    wchar_t windows[MAX_PATH] = {};
    const wchar_t system = GetSystemWindowsDirectoryW(windows, MAX_PATH) > 0 ? windows[0] : L'C';
    const DWORD drives = GetLogicalDrives();
    for (int i = 0; i < 26; ++i)
    {
        const wchar_t root[] = { wchar_t(L'A' + i), L':', L'\\', 0 };

        if (!(drives & (1u << i)) || GetDriveTypeW(root) != DRIVE_FIXED)
        {
            continue; // not the network's: they may not answer
        }

        ULARGE_INTEGER total{}, unused{};

        if (!GetDiskFreeSpaceExW(root, nullptr, &total, &unused) || total.QuadPart == 0)
        {
            continue;
        }

        out->add(std::string(1, char('A' + i)) + ":", root[0] == system, double(total.QuadPart) / kGib,
                 double(total.QuadPart - unused.QuadPart) / kGib);
    }
}

std::vector<DiskCollector::Disk> DiskCollector::windows()
{
    const ComApartment com;
    std::vector<Disk> out;
    ComPtr<IWbemServices> wmi;
    ComPtr<IEnumWbemClassObject> rows;

    if (FAILED(Wmi::connect(L"ROOT\\Microsoft\\Windows\\Storage", &wmi)))
    {
        return out;
    }

    if (FAILED(Wmi::query(*wmi.Get(),
                          L"SELECT DeviceId, FriendlyName, Size, BusType, HealthStatus FROM MSFT_PhysicalDisk", &rows)))
    {
        return out;
    }

    for (;;)
    {
        ComPtr<IWbemClassObject> row;

        ULONG got = 0;
        if (rows->Next(20000, 1, &row, &got) != WBEM_S_NO_ERROR || got == 0)
        {
            return out;
        }

        out.push_back(diskOf(*row.Get()));
    }
}

} // namespace updraft::agent

#endif
