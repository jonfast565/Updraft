// +--------------------------------------------------------------------------------------------------+
// | File:        SystemStats.h                                                                       |
// | Description: Machine load facts for telemetry: processor time, memory and one volume's space.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Export.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace updraft::base
{

// Machine load facts for telemetry: processor time, memory and one volume's space. Plain numbers only; nothing here
// names a process, user, path or mount. macOS (Mach), Linux (/proc, statvfs) and Windows (GetSystemTimes,
// GlobalMemoryStatusEx, GetDiskFreeSpaceExW).
class UPDRAFT_BASE_EXPORT SystemStats
{
public:
    // Cumulative processor time since boot, in any one unit; only differences mean anything.
    struct CpuTimes
    {
        std::uint64_t busy = 0;
        std::uint64_t total = 0;
        bool valid = false;
    };

    struct Space
    {
        // -1 when unknown
        std::int64_t usedBytes = -1;
        std::int64_t totalBytes = -1;

        bool valid() const { return usedBytes >= 0 && totalBytes > 0 && usedBytes <= totalBytes; }
    };

    static CpuTimes cpuTimes();
    // Share of the time between two samples the processors were busy, 0..100 with one decimal; -1 when it cannot be
    // told.
    static double cpuPercent(const CpuTimes& before, const CpuTimes& after);
    static Space memory();
    static Space disk(const std::string& dir); // the volume that holds `dir` (or its nearest existing parent)

    // The text formats Linux reads, for tests.
    static CpuTimes parseProcStat(std::string_view text);
    static Space parseMeminfo(std::string_view text);

    static double gigabytes(std::int64_t bytes, int decimals = 1); // rounded; -1 stays -1

private:
    static bool field(std::string_view line, std::string_view key, std::uint64_t* kib);
};

} // namespace updraft::base
