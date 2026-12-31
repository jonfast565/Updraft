#include "MacCalls.h"
#include "updraft/base/OsVersion.h"

#include <mach-o/dyld.h>
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <algorithm>
#include <cstdio>
#include <mach/mach.h>
#include <sys/sysctl.h>
#include <unistd.h>

namespace updraft::base
{

std::string MacCalls::machineId() const
{
    io_service_t expert = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("IOPlatformExpertDevice"));

    if (!expert)
    {
        return {};
    }

    std::string out;

    if (CFTypeRef type = IORegistryEntryCreateCFProperty(expert, CFSTR(kIOPlatformUUIDKey), kCFAllocatorDefault, 0))
    {
        char buf[128] = {};
        if (CFGetTypeID(type) == CFStringGetTypeID() &&
            CFStringGetCString(static_cast<CFStringRef>(type), buf, sizeof buf, kCFStringEncodingUTF8))
        {
            out = buf;
        }

        CFRelease(type);
    }

    IOObjectRelease(expert);
    return out;
}

std::string MacCalls::ownTemp() const
{
    // NSTemporaryDirectory: the per-user folder under /var/folders
    char buf[1024];
    const std::size_t n = ::confstr(_CS_DARWIN_USER_TEMP_DIR, buf, sizeof buf);

    return n > 0 && n <= sizeof buf ? buf : std::string();
}

std::string MacCalls::locale() const
{
    std::string id;

    if (CFLocaleRef loc = CFLocaleCopyCurrent())
    {
        char buf[128];
        if (CFStringGetCString(CFLocaleGetIdentifier(loc), buf, sizeof buf, kCFStringEncodingUTF8))
        {
            id = buf;
        }

        CFRelease(loc);
    }

    return id;
}

std::string MacCalls::prettyName() const
{
    char buf[64] = {};
    std::size_t len = sizeof buf - 1;
    int major = 0;
    int minor = 0;
    int micro = 0;

    if (sysctlbyname("kern.osproductversion", buf, &len, nullptr, 0) == 0)
    {
        std::sscanf(buf, "%d.%d.%d", &major, &minor, &micro);
    }

    return OsVersion::macPrettyName(major, minor, micro);
}

SystemStats::CpuTimes MacCalls::cpuTimes() const
{
    SystemStats::CpuTimes times;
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

    return times;
}

SystemStats::Space MacCalls::memory() const
{
    SystemStats::Space space;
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

    return space;
}

std::filesystem::path MacCalls::programFile() const
{
    std::uint32_t size = 0;

    _NSGetExecutablePath(nullptr, &size);

    std::string buf(size, '\0');

    if (_NSGetExecutablePath(buf.data(), &size) != 0)
    {
        return {};
    }

    return std::filesystem::path(buf.c_str());
}

} // namespace updraft::base
