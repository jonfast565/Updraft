#include "HaikuCalls.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Text.h"

#include <image.h>
#include <FindDirectory.h>
#include <OS.h>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <sys/utsname.h>
#include <vector>

namespace updraft::base
{

// Haiku gives a computer no id, and every new installation has the same host name: a random one is made once and kept.
std::string HaikuCalls::keptId(const std::string& file)
{
    const auto kept = [&file]
    {
        return Text::trimmed(Fs::readFile(file, 256).value_or(""));
    };

    if (const std::string id = kept(); !id.empty())
    {
        return id;
    }

    if (!Fs::makeDirs(Fs::utf8(Fs::path(file).parent_path())))
    {
        return {};
    }

    if (FILE* otherFile = std::fopen(file.c_str(), "wx"))
    {
        // only the first of two programs makes it
        std::fputs((Crypto::sha256Hex(Crypto::randomBytes(32)) + "\n").c_str(), otherFile);
        std::fclose(otherFile);
    }

    return kept();
}

std::string HaikuCalls::machineId() const
{
    return keptId("/boot/system/settings/updraft/machine-id");
}

std::string HaikuCalls::rootCertificates() const
{
    constexpr std::int64_t kMost = 8 * 1024 * 1024;

    return Fs::readFile("/boot/system/data/ssl/CARootCertificates.pem", kMost).value_or("") + "\n" +
           Fs::readFile(Platform::kOwnRoots, kMost).value_or("");
}

std::string HaikuCalls::prettyName() const
{
    struct utsname u{};

    return ::uname(&u) == 0 ? "Haiku " + Text::replaceAll(u.release, "~", "/") : "Haiku"; // R1~beta6 is R1/beta6
}

SystemStats::CpuTimes HaikuCalls::cpuTimes() const
{
    SystemStats::CpuTimes times;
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

    return times;
}

SystemStats::Space HaikuCalls::memory() const
{
    SystemStats::Space space;
    system_info si{};

    if (get_system_info(&si) != B_OK)
    {
        return space;
    }

    space.totalBytes = std::int64_t(si.max_pages) * B_PAGE_SIZE;
    space.usedBytes = std::min<std::int64_t>(std::int64_t(si.used_pages) * B_PAGE_SIZE,
                                             space.totalBytes); // without the cache, which it counts apart

    return space;
}

std::filesystem::path HaikuCalls::programFile() const
{
    char buf[B_PATH_NAME_LENGTH];

    if (find_path(B_APP_IMAGE_SYMBOL, B_FIND_PATH_IMAGE_PATH, nullptr, buf, sizeof buf) != B_OK)
    {
        return {};
    }

    return std::filesystem::path(buf);
}

} // namespace updraft::base
