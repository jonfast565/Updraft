#include "MacFacts.h"
#include "../LinuxDisks.h"
#include "../LinuxPosture.h"

#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOBSD.h>
#include <IOKit/IOKitLib.h>
#include <IOKit/network/IOEthernetController.h>
#include <IOKit/network/IOEthernetInterface.h>
#include <SystemConfiguration/SystemConfiguration.h>
#include <algorithm>
#include <memory>
#include <optional>
#include <set>
#include <sys/mount.h>
#include <sys/param.h>
#include <sys/sysctl.h>
#include <sys/time.h>
#include <time.h>
#include <type_traits>
#include <cstdlib>

namespace updraft::agent
{

namespace
{

template <class T> using Ref = std::unique_ptr<std::remove_pointer_t<T>, decltype([](const void *r) { CFRelease(r); })>;

std::string textOf(CFTypeRef r)
{
    char text[256] = {};
    if (r && CFGetTypeID(r) == CFStringGetTypeID())
    {
        return CFStringGetCString(static_cast<CFStringRef>(r), text, sizeof text, kCFStringEncodingUTF8)
                   ? text
                   : std::string();
    }

    if (!r || CFGetTypeID(r) != CFDataGetTypeID())
    {
        return {};
    }

    const auto data = static_cast<CFDataRef>(r);
    const std::string bytes(reinterpret_cast<const char*>(CFDataGetBytePtr(data)), std::size_t(CFDataGetLength(data)));

    return bytes.substr(0, bytes.find('\0'));
}

std::string deviceText(io_registry_entry_t entry, CFStringRef key)
{
    if (!entry)
    {
        return {};
    }

    const Ref<CFTypeRef> value(IORegistryEntryCreateCFProperty(entry, key, nullptr, 0));

    return textOf(value.get());
}

}

std::string MacFacts::kernelText(const char* name)
{
    char text[256] = {};
    std::size_t size = sizeof text - 1;

    return sysctlbyname(name, text, &size, nullptr, 0) == 0 ? std::string(text) : std::string();
}

BootMark MacFacts::boot() const
{
    char id[64] = {};

    std::size_t size = sizeof id - 1;
    if (sysctlbyname("kern.bootsessionuuid", id, &size, nullptr, 0) != 0)
    {
        id[0] = 0;
    }

    return { id, std::int64_t(clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW) / 1000000) };
}

GuestProbe::Facts MacFacts::guest() const
{
    GuestProbe::Facts facts;
    int vmm = 0;
    std::size_t size = sizeof vmm;

    if (sysctlbyname("kern.hv_vmm_present", &vmm, &size, nullptr, 0) != 0)
    {
        return facts;
    }

    char model[128] = {};

    size = sizeof model - 1;

    if (sysctlbyname("hw.model", model, &size, nullptr, 0) != 0)
    {
        model[0] = 0;
    }

    facts.hypervisor = GuestProbe::fromMacModel(vmm != 0, model);
    facts.guestTools = facts.hypervisor == "none" ? "absent" : "unknown"; // macOS guest tools are not looked for yet
    return facts;
}

Posture MacFacts::posture(const PostureCollector::Cancelled& cancelled) const
{
    timeval started{};
    std::size_t size = sizeof started;
    std::optional<base::TimePoint> bootedAt;

    if (sysctlbyname("kern.boottime", &started, &size, nullptr, 0) == 0 && started.tv_sec > 0)
    {
        bootedAt = LinuxPosture::fromUnix(started.tv_sec);
    }

    return PostureCollector::mac(PostureCollector::processExec(cancelled), bootedAt);
}

// All volumes of an APFS container share its space, so a container is one volume here: "/" when it holds the system.
DiskReport MacFacts::disks(const DiskCollector::Cancelled& cancelled) const
{
    DiskReport out;

    struct statfs* mounted = nullptr;
    const int n = getmntinfo_r_np(&mounted, MNT_NOWAIT); // what the kernel knows: nobody is asked
    std::set<std::string> seen;

    const auto add = [&](const struct statfs& m, bool system)
    {
        const std::string type = m.f_fstypename;
        const std::string from = m.f_mntfromname;
        const auto slice = from.find('s', from.find("disk") == std::string::npos ? 0 : from.find("disk") + 4);
        if (!seen.insert(type == "apfs" ? from.substr(0, slice) : from).second)
        {
            return;
        }

        out.add(m.f_mntonname, system, double(m.f_blocks) * m.f_bsize / LinuxDisks::kGib,
                double(m.f_blocks - std::min(m.f_bfree, m.f_blocks)) * m.f_bsize / LinuxDisks::kGib);
    };

    for (int i = 0; i < n; ++i)
    {
        if (std::string(mounted[i].f_mntonname) == "/")
        {
            add(mounted[i], true);
        }
    }

    for (int i = 0; i < n; ++i)
    {
        const std::string type = mounted[i].f_fstypename;
        const bool stores = type == "apfs" || type == "hfs" || type == "msdos" || type == "exfat" || type == "ntfs";

        // the system hides its own helpers, and what can't be written to is a disk image
        if (stores && (mounted[i].f_flags & MNT_LOCAL) && !(mounted[i].f_flags & (MNT_DONTBROWSE | MNT_RDONLY)))
        {
            add(mounted[i], false);
        }
    }

    std::free(mounted);
    out.disks = DiskCollector::mac(PostureCollector::processExec(cancelled));

    return out;
}

void MacFacts::board(ComputerDetails* d) const
{
    const io_service_t machine =
        IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("IOPlatformExpertDevice"));
    const io_registry_entry_t product = IORegistryEntryFromPath(kIOMainPortDefault, "IODeviceTree:/product");
    const std::string called = deviceText(product, CFSTR("product-name"));
    const std::string model = kernelText("hw.model");

    d->maker = "Apple";
    d->model = called.empty() ? model : called + " (" + model + ")";
    d->serial = ComputerDetails::serialNumber(deviceText(machine, CFSTR(kIOPlatformSerialNumberKey)));
    d->processor = kernelText("machdep.cpu.brand_string");

    if (machine)
    {
        IOObjectRelease(machine);
    }

    if (product)
    {
        IOObjectRelease(product);
    }
}

std::string MacFacts::signedIn() const
{
    const Ref<CFStringRef> user(SCDynamicStoreCopyConsoleUser(nullptr, nullptr, nullptr));
    const std::string name = textOf(user.get());

    return name == "loginwindow" ? std::string() : name; // nobody is signed in
}

bool MacFacts::isCard(const std::string& name) const
{
    const auto matches = [](char c)
    {
        return c >= '0' && c <= '9';
    };

    return name.starts_with("en") && name.size() > 2 && std::all_of(name.begin() + 2, name.end(), matches);
}

void MacFacts::addHardware(std::map<std::string, NetworkCard>* cards) const
{
    for (const auto& [name, mac] : hardwareAddresses())
    {
        if (const auto found = cards->find(name); found != cards->end())
        {
            found->second.mac = mac;
        }
    }
}

std::map<std::string, std::string> MacFacts::hardwareAddresses()
{
    std::map<std::string, std::string> out;
    io_iterator_t it = 0;

    if (IOServiceGetMatchingServices(kIOMainPortDefault, IOServiceMatching(kIOEthernetInterfaceClass), &it) !=
        KERN_SUCCESS)
    {
        return out;
    }

    for (io_object_t card; (card = IOIteratorNext(it)); IOObjectRelease(card))
    {
        const Ref<CFTypeRef> name(IORegistryEntryCreateCFProperty(card, CFSTR(kIOBSDNameKey), nullptr, 0));
        const Ref<CFTypeRef> mac(
            IORegistryEntrySearchCFProperty(card, kIOServicePlane, CFSTR(kIOMACAddress), nullptr,
                                            kIORegistryIterateRecursively | kIORegistryIterateParents));
        char text[64] = {};

        if (!name || !mac || CFGetTypeID(name.get()) != CFStringGetTypeID() ||
            CFGetTypeID(mac.get()) != CFDataGetTypeID())
        {
            continue;
        }

        const auto data = static_cast<CFDataRef>(mac.get());
        if (CFStringGetCString(static_cast<CFStringRef>(name.get()), text, sizeof text, kCFStringEncodingUTF8) &&
            CFDataGetLength(data) == 6)
        {
            out[text] = macText(CFDataGetBytePtr(data));
        }
    }

    IOObjectRelease(it);
    return out;
}

} // namespace updraft::agent
