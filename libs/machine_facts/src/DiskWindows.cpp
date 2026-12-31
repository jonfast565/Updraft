#include "Field.h"
#ifdef _WIN32
#include "updraft/base/Text.h"
#include "updraft/machine_facts/ComApartment.h"
#include "updraft/machine_facts/DiskCollector.h"
#include "Wmi.h"
#endif

#ifdef _WIN32
#include <cstdlib>
#include <optional>
#endif

#ifdef _WIN32
// The Windows part of DiskCollector: its fixed drives, and what its storage service says about the disks.
#endif
namespace updraft::agent
{

#ifdef _WIN32
using Microsoft::WRL::ComPtr;
using Health = DiskReport::Health;
#endif

namespace
{

#ifdef _WIN32
constexpr double kGib = 1024.0 * 1024 * 1024;

// MSFT_PhysicalDisk: 0 healthy, 1 warning, 2 unhealthy, 5 unknown. A warning is what the disk says before it fails.
DiskReport::Disk diskOf(IWbemClassObject& row)
{
    DiskReport::Disk disk
    {
        "disk" + Field(row, L"DeviceId").text(),
        Field(row, L"FriendlyName").text(),
        Field(row, L"Size").number().value_or(0) / kGib,
        Health::Unknown,
        "unsupported"
    };

    constexpr int kVirtual = 14;
    constexpr int kFileBacked = 15;
    const int bus = int(Field(row, L"BusType").number().value_or(0));
    const int health = int(Field(row, L"HealthStatus").number().value_or(5));
    if (bus == kVirtual || bus == kFileBacked || DiskCollector::isVirtual(disk.model))
    {
        disk.reason = "virtual";
    }
    else if (health == 0)
    {
        disk =
        {
            disk.name,
            disk.model,
            disk.sizeGb,
            Health::Good,
            {}
        };
    }
    else if (health == 1 || health == 2)
    {
        disk =
        {
            disk.name,
            disk.model,
            disk.sizeGb,
            Health::Failing,
            {}
        };
    }

    return disk;
}

#endif

}

#ifdef _WIN32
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

        ULARGE_INTEGER total{};
        ULARGE_INTEGER unused{};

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

#endif

} // namespace updraft::agent
