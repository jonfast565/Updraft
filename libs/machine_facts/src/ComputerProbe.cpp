#include "updraft/machine_facts/ComputerProbe.h"

#include "updraft/base/Fs.h"
#include "updraft/base/OsVersion.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Text.h"
#include "updraft/machine_facts/NetworkCard.h"

#ifdef _WIN32
#include <windows.h>
#include <wtsapi32.h>
#include <algorithm>
#include <vector>
#elif defined(__APPLE__)
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <SystemConfiguration/SystemConfiguration.h>
#include <sys/sysctl.h>
#include <type_traits>
#include <memory>
#elif defined(__HAIKU__)
#include <OS.h>
#include <pwd.h>
#include <unistd.h>
#else
#include <cstring>
#include <utmpx.h>
#endif

namespace updraft::agent
{

using base::Text;

ComputerDetails ComputerProbe::read()
{
    ComputerDetails details;
    details.name = base::Platform::hostName();
    details.system = base::OsVersion::prettyName();
    details.user = signedIn();

    board(&details);

    for (const NetworkCard& c : NetworkCard::all())
    {
        details.macs.push_back(c.mac);

        if (!c.address.empty())
        {
            details.addresses.push_back(c.address);
        }
    }

    return details;
}

#ifdef _WIN32

namespace
{

std::string utf8(const wchar_t* w)
{
    const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    std::string out(std::size_t(n > 0 ? n - 1 : 0), '\0');

    if (n > 1)
    {
        WideCharToMultiByte(CP_UTF8, 0, w, -1, out.data(), n, nullptr, nullptr);
    }

    return out;
}

std::string hardware(const wchar_t* key, const wchar_t* name)
{
    wchar_t text[256] = {};
    DWORD size = sizeof text;

    return RegGetValueW(HKEY_LOCAL_MACHINE, key, name, RRF_RT_REG_SZ, nullptr, text, &size) == ERROR_SUCCESS
               ? utf8(text)
               : std::string();
}

// The system's serial number: the 4th text of the firmware table's record 1.
std::string firmwareSerial()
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

} // namespace

void ComputerProbe::board(ComputerDetails* d)
{
    constexpr const wchar_t* kBios = L"HARDWARE\\DESCRIPTION\\System\\BIOS";

    d->maker = hardware(kBios, L"SystemManufacturer");
    d->model = hardware(kBios, L"SystemProductName");
    d->processor = hardware(L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"ProcessorNameString");
    d->serial = ComputerDetails::serialNumber(firmwareSerial());
}

std::string ComputerProbe::signedIn()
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

#elif defined(__APPLE__)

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

std::string kernelText(const char* name)
{
    char text[256] = {};
    std::size_t size = sizeof text - 1;

    return sysctlbyname(name, text, &size, nullptr, 0) == 0 ? std::string(text) : std::string();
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

} // namespace

void ComputerProbe::board(ComputerDetails* d)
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

std::string ComputerProbe::signedIn()
{
    const Ref<CFStringRef> user(SCDynamicStoreCopyConsoleUser(nullptr, nullptr, nullptr));
    const std::string name = textOf(user.get());

    return name == "loginwindow" ? std::string() : name; // nobody is signed in
}

#elif defined(__HAIKU__)

void ComputerProbe::board(ComputerDetails*) {} // its kernel does not say

std::string ComputerProbe::signedIn()
{
    const passwd* otherPasswd = getpwuid(getuid());

    return otherPasswd ? otherPasswd->pw_name : std::string();
}

#else

namespace
{

std::string firstLine(const std::string& path)
{
    const auto text = base::Fs::readFile(path, 4096);

    return text ? Text::trimmed(text->substr(0, text->find_first_of(std::string("\n\0", 2)))) : std::string();
}

} // namespace

// The firmware's tables; small ARM boards have a device tree instead.
void ComputerProbe::board(ComputerDetails* d)
{
    const std::string dmi = "/sys/class/dmi/id/";
    const std::string tree = "/proc/device-tree/";

    d->maker = firstLine(dmi + "sys_vendor");
    d->model = firstLine(dmi + "product_name");
    d->serial = ComputerDetails::serialNumber(firstLine(dmi + "product_serial")); // root only

    if (d->model.empty())
    {
        d->model = firstLine(tree + "model");
    }

    if (d->serial.empty())
    {
        d->serial = ComputerDetails::serialNumber(firstLine(tree + "serial-number"));
    }

    for (const std::string& line :
         Text::split(base::Fs::readFile("/proc/cpuinfo", 1 << 16).value_or(std::string()), '\n'))
    {
        if (line.starts_with("model name") && line.find(':') != std::string::npos)
        {
            d->processor = Text::trimmed(line.substr(line.find(':') + 1));
            break;
        }
    }
}

// Whoever is at the screen, else the first on a terminal.
std::string ComputerProbe::signedIn()
{
    std::string any;

    setutxent();

    while (const utmpx* otherUtmpx = getutxent())
    {
        if (otherUtmpx->ut_type != USER_PROCESS)
        {
            continue;
        }

        const auto text = [](const auto& field)
        {
            return std::string(field, strnlen(field, sizeof field));
        };

        const std::string user = text(otherUtmpx->ut_user);
        const std::string line = text(otherUtmpx->ut_line);
        const std::string host = text(otherUtmpx->ut_host);

        if (any.empty())
        {
            any = user;
        }

        if (!line.starts_with("tty") && !line.starts_with(":") && !host.starts_with(":"))
        {
            continue;
        }

        endutxent();
        return user;
    }

    endutxent();
    return any;
}

#endif

} // namespace updraft::agent
