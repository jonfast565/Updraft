#include "updraft/base/SystemStats.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <cmath>
#include <filesystem>

#ifdef _WIN32
#include <windows.h>
#elif defined(__APPLE__)
#include <mach/mach.h>
#include <sys/sysctl.h>
#include <unistd.h>
#elif defined(__HAIKU__)
#include <OS.h>
#endif

namespace updraft::base
{

namespace
{

constexpr double kGiB = 1024.0 * 1024.0 * 1024.0;
constexpr std::int64_t kMaxTicks = std::int64_t(1) << 50; // far beyond any real counter; keeps sums from wrapping
constexpr std::int64_t kMaxKib = std::int64_t(1) << 40;   // a pebibyte
#ifdef _WIN32
std::int64_t ticks(const FILETIME& t)
{
    return std::int64_t((std::uint64_t(t.dwHighDateTime) << 32) | t.dwLowDateTime);
}
#endif

} // namespace

double SystemStats::gigabytes(std::int64_t bytes, int decimals)
{
    if (bytes < 0)
    {
        return -1;
    }

    const double scale = std::pow(10.0, decimals);

    return std::round(double(bytes) / kGiB * scale) / scale;
}

double SystemStats::cpuPercent(const CpuTimes& before, const CpuTimes& after)
{
    if (!before.valid || !after.valid || after.total <= before.total || after.busy < before.busy)
    {
        return -1;
    }

    const double busy = double(after.busy - before.busy);
    const double total = double(after.total - before.total);

    return std::round(std::min(100.0, busy / total * 100.0) * 10.0) / 10.0;
}

// "cpu  user nice system idle iowait irq softirq steal ...": idle and iowait are not busy.
SystemStats::CpuTimes SystemStats::parseProcStat(std::string_view text)
{
    CpuTimes times;
    const std::size_t end = text.find('\n');
    const std::vector<std::string> parts = Text::split(std::string(text.substr(0, end)), ' ');

    if (parts.empty() || parts[0] != "cpu")
    {
        return times;
    }

    std::vector<std::uint64_t> list;

    for (std::size_t i = 1; i < parts.size() && list.size() < 8; ++i)
    {
        if (parts[i].empty())
        {
            continue;
        }

        std::int64_t n = 0;

        if (!Text::toInt64(parts[i], &n) || n < 0 || n > kMaxTicks)
        {
            return times;
        }

        list.push_back(std::uint64_t(n));
    }

    if (list.size() < 4)
    {
        return times;
    }

    for (std::uint64_t x : list)
    {
        times.total += x;
    }

    times.busy = times.total - list[3] - (list.size() > 4 ? list[4] : 0);
    times.valid = times.total > 0;
    return times;
}

// "Key:      12345 kB"
bool SystemStats::field(std::string_view line, std::string_view key, std::uint64_t* kib)
{
    if (line.substr(0, key.size()) != key || line.size() <= key.size() || line[key.size()] != ':')
    {
        return false;
    }

    std::size_t i = key.size() + 1;

    while (i < line.size() && line[i] == ' ')
    {
        ++i;
    }

    std::int64_t n = 0;
    std::size_t j = i;

    while (j < line.size() && line[j] >= '0' && line[j] <= '9')
    {
        ++j;
    }

    if (j == i || !Text::toInt64(std::string(line.substr(i, j - i)), &n) || n > kMaxKib)
    {
        return false;
    }

    *kib = std::uint64_t(n);

    return true;
}

SystemStats::Space SystemStats::parseMeminfo(std::string_view text)
{
    std::uint64_t total = 0;
    std::uint64_t available = 0;
    bool haveTotal = false;
    bool haveAvailable = false;

    for (const std::string& line : Text::split(std::string(text), '\n'))
    {
        haveTotal = haveTotal || field(line, "MemTotal", &total);
        haveAvailable = haveAvailable || field(line, "MemAvailable", &available);
    }

    Space space;

    if (!haveTotal || !haveAvailable || total == 0 || available > total)
    {
        return space;
    }

    space.totalBytes = std::int64_t(total) * 1024;
    space.usedBytes = std::int64_t(total - available) * 1024;
    return space;
}

#ifdef _WIN32

SystemStats::CpuTimes SystemStats::cpuTimes()
{
    FILETIME idle{};
    FILETIME kernel{};
    FILETIME user{};
    CpuTimes times;

    if (!GetSystemTimes(&idle, &kernel, &user))
    {
        return times;
    }

    times.total = std::uint64_t(ticks(kernel) + ticks(user)); // kernel time includes the idle time
    times.busy = times.total - std::uint64_t(ticks(idle));
    times.valid = times.total > 0;
    return times;
}

SystemStats::Space SystemStats::memory()
{
    MEMORYSTATUSEX m{};
    m.dwLength = sizeof m;
    Space space;

    if (!GlobalMemoryStatusEx(&m) || m.ullTotalPhys == 0)
    {
        return space;
    }

    space.totalBytes = std::int64_t(m.ullTotalPhys);
    space.usedBytes = std::int64_t(m.ullTotalPhys - std::min(m.ullAvailPhys, m.ullTotalPhys));
    return space;
}

SystemStats::Space SystemStats::disk(const std::string& dir)
{
    Space space;
    std::filesystem::path existingParent = Fs::existingParent(dir);
    ULARGE_INTEGER freeToCaller{};
    ULARGE_INTEGER total{};
    ULARGE_INTEGER totalFree{};

    if (!GetDiskFreeSpaceExW(existingParent.c_str(), &freeToCaller, &total, &totalFree) || total.QuadPart == 0)
    {
        return space;
    }

    space.totalBytes = std::int64_t(total.QuadPart);
    space.usedBytes = std::int64_t(total.QuadPart - std::min(totalFree.QuadPart, total.QuadPart));
    return space;
}

#else

SystemStats::CpuTimes SystemStats::cpuTimes()
{
    CpuTimes times;
#ifdef __APPLE__
    host_cpu_load_info_data_t info{};

    mach_msg_type_number_t count = HOST_CPU_LOAD_INFO_COUNT;
    if (host_statistics(mach_host_self(), HOST_CPU_LOAD_INFO, reinterpret_cast<host_info_t>(&info), &count) !=
        KERN_SUCCESS)
    {
        return times;
    }

    for (unsigned i = 0; i < CPU_STATE_MAX; ++i)
    {
        times.total += info.cpu_ticks[i];
    }

    times.busy = times.total - info.cpu_ticks[CPU_STATE_IDLE];
    times.valid = times.total > 0;
#elif defined(__HAIKU__)
    system_info si{};

    if (get_system_info(&si) != B_OK || si.cpu_count == 0)
    {
        return times;
    }

    std::vector<cpu_info> cpus(si.cpu_count);

    if (get_cpu_info(0, si.cpu_count, cpus.data()) != B_OK)
    {
        return times;
    }

    for (const cpu_info& c : cpus)
    {
        times.busy += std::uint64_t(std::max<bigtime_t>(c.active_time, 0));
    }

    times.total = std::uint64_t(system_time()) * si.cpu_count; // microseconds since the start, for each processor
    times.busy = std::min(times.busy, times.total);
    times.valid = times.total > 0;
#else
    if (const auto text = Fs::readFile("/proc/stat", 1 << 20))
    {
        times = parseProcStat(*text);
    }
#endif

    return times;
}

SystemStats::Space SystemStats::memory()
{
    Space space;
#ifdef __APPLE__
    std::int64_t total = 0;
    std::size_t size = sizeof total;
    vm_statistics64_data_t vm{};
    mach_msg_type_number_t count = HOST_VM_INFO64_COUNT;

    if (sysctlbyname("hw.memsize", &total, &size, nullptr, 0) != 0 || total <= 0)
    {
        return space;
    }

    if (host_statistics64(mach_host_self(), HOST_VM_INFO64, reinterpret_cast<host_info64_t>(&vm), &count) !=
        KERN_SUCCESS)
    {
        return space;
    }

    // what Activity Monitor calls memory used: app memory (without what can be purged), wired and compressed
    const std::int64_t pages = std::int64_t(vm.internal_page_count) - std::int64_t(vm.purgeable_count) +
                               std::int64_t(vm.wire_count) + std::int64_t(vm.compressor_page_count);

    space.totalBytes = total;
    space.usedBytes = std::clamp<std::int64_t>(pages * std::int64_t(sysconf(_SC_PAGESIZE)), 0, total);
#elif defined(__HAIKU__)
    system_info si{};

    if (get_system_info(&si) != B_OK)
    {
        return space;
    }

    space.totalBytes = std::int64_t(si.max_pages) * B_PAGE_SIZE;
    space.usedBytes = std::min<std::int64_t>(std::int64_t(si.used_pages) * B_PAGE_SIZE,
                                             space.totalBytes); // without the cache, which it counts apart
#else
    if (const auto text = Fs::readFile("/proc/meminfo", 1 << 20))
    {
        space = parseMeminfo(*text);
    }
#endif

    return space;
}

SystemStats::Space SystemStats::disk(const std::string& dir)
{
    Space space;
    std::error_code ec;
    const std::filesystem::space_info info = std::filesystem::space(Fs::existingParent(dir), ec);

    if (ec || info.capacity == 0)
    {
        return space;
    }

    space.totalBytes = std::int64_t(info.capacity);
    space.usedBytes = std::int64_t(info.capacity - std::min(info.free, info.capacity));
    return space;
}

#endif

} // namespace updraft::base
