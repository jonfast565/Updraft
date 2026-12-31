#include "updraft/base/SystemStats.h"

#include "system/SystemCalls.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <cmath>
#include <filesystem>

namespace updraft::base
{

namespace
{

constexpr double kGiB = 1024.0 * 1024.0 * 1024.0;
constexpr std::int64_t kMaxTicks = std::int64_t(1) << 50; // far beyond any real counter; keeps sums from wrapping
constexpr std::int64_t kMaxKib = std::int64_t(1) << 40;   // a pebibyte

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

SystemStats::CpuTimes SystemStats::cpuTimes()
{
    return SystemCalls::here().cpuTimes();
}

SystemStats::Space SystemStats::memory()
{
    return SystemCalls::here().memory();
}

SystemStats::Space SystemStats::disk(const std::string& dir)
{
    return SystemCalls::here().disk(dir);
}

} // namespace updraft::base
