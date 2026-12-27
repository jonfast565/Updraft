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
    CpuTimes t;
    const std::size_t end = text.find('\n');
    const std::vector<std::string> parts = Text::split(std::string(text.substr(0, end)), ' ');

    if (parts.empty() || parts[0] != "cpu")
    {
        return t;
    }

    std::vector<std::uint64_t> v;

    for (std::size_t i = 1; i < parts.size() && v.size() < 8; ++i)
    {
        if (parts[i].empty())
        {
            continue;
        }

        std::int64_t n = 0;

        if (!Text::toInt64(parts[i], &n) || n < 0 || n > kMaxTicks)
        {
            return t;
        }

        v.push_back(std::uint64_t(n));
    }

    if (v.size() < 4)
    {
        return t;
    }

    for (std::uint64_t x : v)
    {
        t.total += x;
    }

    t.busy = t.total - v[3] - (v.size() > 4 ? v[4] : 0);
    t.valid = t.total > 0;
    return t;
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

    Space s;

    if (!haveTotal || !haveAvailable || total == 0 || available > total)
    {
        return s;
    }

    s.totalBytes = std::int64_t(total) * 1024;
    s.usedBytes = std::int64_t(total - available) * 1024;
    return s;
}

#ifdef _WIN32

SystemStats::CpuTimes SystemStats::cpuTimes()
{
    FILETIME idle{};
    FILETIME kernel{};
    FILETIME user{};
    CpuTimes t;

    if (!GetSystemTimes(&idle, &kernel, &user))
    {
        return t;
    }

    t.total = std::uint64_t(ticks(kernel) + ticks(user)); // kernel time includes the idle time
    t.busy = t.total - std::uint64_t(ticks(idle));
    t.valid = t.total > 0;
    return t;
}

SystemStats::Space SystemStats::memory()
{
    MEMORYSTATUSEX m{};
    m.dwLength = sizeof m;
    Space s;

    if (!GlobalMemoryStatusEx(&m) || m.ullTotalPhys == 0)
    {
        return s;
    }

    s.totalBytes = std::int64_t(m.ullTotalPhys);
    s.usedBytes = std::int64_t(m.ullTotalPhys - std::min(m.ullAvailPhys, m.ullTotalPhys));
    return s;
}

SystemStats::Space SystemStats::disk(const std::string& dir)
{
    Space s;
    std::filesystem::path d = Fs::existingParent(dir);
    ULARGE_INTEGER freeToCaller{};
    ULARGE_INTEGER total{};
    ULARGE_INTEGER totalFree{};

    if (!GetDiskFreeSpaceExW(d.c_str(), &freeToCaller, &total, &totalFree) || total.QuadPart == 0)
    {
        return s;
    }

    s.totalBytes = std::int64_t(total.QuadPart);
    s.usedBytes = std::int64_t(total.QuadPart - std::min(totalFree.QuadPart, total.QuadPart));
    return s;
}

#else

SystemStats::CpuTimes SystemStats::cpuTimes()
{
    CpuTimes t;
#ifdef __APPLE__
    host_cpu_load_info_data_t info{};

    mach_msg_type_number_t count = HOST_CPU_LOAD_INFO_COUNT;
    if (host_statistics(mach_host_self(), HOST_CPU_LOAD_INFO, reinterpret_cast<host_info_t>(&info), &count) !=
        KERN_SUCCESS)
    {
        return t;
    }

    for (unsigned i = 0; i < CPU_STATE_MAX; ++i)
    {
        t.total += info.cpu_ticks[i];
    }

    t.busy = t.total - info.cpu_ticks[CPU_STATE_IDLE];
    t.valid = t.total > 0;
#elif defined(__HAIKU__)
    system_info si{};

    if (get_system_info(&si) != B_OK || si.cpu_count == 0)
    {
        return t;
    }

    std::vector<cpu_info> cpus(si.cpu_count);

    if (get_cpu_info(0, si.cpu_count, cpus.data()) != B_OK)
    {
        return t;
    }

    for (const cpu_info& c : cpus)
    {
        t.busy += std::uint64_t(std::max<bigtime_t>(c.active_time, 0));
    }

    t.total = std::uint64_t(system_time()) * si.cpu_count; // microseconds since the start, for each processor
    t.busy = std::min(t.busy, t.total);
    t.valid = t.total > 0;
#else
    if (const auto text = Fs::readFile("/proc/stat", 1 << 20))
    {
        t = parseProcStat(*text);
    }
#endif

    return t;
}

SystemStats::Space SystemStats::memory()
{
    Space s;
#ifdef __APPLE__
    std::int64_t total = 0;
    std::size_t size = sizeof total;
    vm_statistics64_data_t vm{};
    mach_msg_type_number_t count = HOST_VM_INFO64_COUNT;

    if (sysctlbyname("hw.memsize", &total, &size, nullptr, 0) != 0 || total <= 0)
    {
        return s;
    }

    if (host_statistics64(mach_host_self(), HOST_VM_INFO64, reinterpret_cast<host_info64_t>(&vm), &count) !=
        KERN_SUCCESS)
    {
        return s;
    }

    // what Activity Monitor calls memory used: app memory (without what can be purged), wired and compressed
    const std::int64_t pages = std::int64_t(vm.internal_page_count) - std::int64_t(vm.purgeable_count) +
                               std::int64_t(vm.wire_count) + std::int64_t(vm.compressor_page_count);
    s.totalBytes = total;
    s.usedBytes = std::clamp<std::int64_t>(pages * std::int64_t(sysconf(_SC_PAGESIZE)), 0, total);
#elif defined(__HAIKU__)
    system_info si{};

    if (get_system_info(&si) != B_OK)
    {
        return s;
    }

    s.totalBytes = std::int64_t(si.max_pages) * B_PAGE_SIZE;
    s.usedBytes = std::min<std::int64_t>(std::int64_t(si.used_pages) * B_PAGE_SIZE,
                                         s.totalBytes); // without the cache, which it counts apart
#else
    if (const auto text = Fs::readFile("/proc/meminfo", 1 << 20))
    {
        s = parseMeminfo(*text);
    }
#endif

    return s;
}

SystemStats::Space SystemStats::disk(const std::string& dir)
{
    Space s;
    std::error_code ec;
    const std::filesystem::space_info info = std::filesystem::space(Fs::existingParent(dir), ec);

    if (ec || info.capacity == 0)
    {
        return s;
    }

    s.totalBytes = std::int64_t(info.capacity);
    s.usedBytes = std::int64_t(info.capacity - std::min(info.free, info.capacity));
    return s;
}

#endif

} // namespace updraft::base
