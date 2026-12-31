#include "updraft/base/Platform.h"

#include "updraft/base/Arch.h"
#include "updraft/base/Os.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

#if defined(_WIN32)
#include <windows.h>
#else
#include <sys/utsname.h>
#include <unistd.h>
#endif
#if defined(__APPLE__)
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#endif

namespace updraft::base
{

namespace
{

#if defined(__APPLE__)
std::string platformUuid()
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
#elif defined(__linux__)
std::string firstLine(const char* path)
{
    std::ifstream f(path);
    std::string line;

    if (f)
    {
        std::getline(f, line);
    }

    return Text::trimmed(line);
}
#elif defined(__HAIKU__)
// Haiku gives a computer no id, and every new installation has the same host name: a random one is made once and kept.
std::string keptId(const std::string& file)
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
#elif defined(_WIN32)
std::string machineGuid()
{
    wchar_t buf[128] = {};

    DWORD size = sizeof buf;
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Cryptography", L"MachineGuid",
                     RRF_RT_REG_SZ | RRF_SUBKEY_WOW6464KEY, nullptr, buf, &size) != ERROR_SUCCESS)
    {
        return {};
    }

    std::u16string text(reinterpret_cast<const char16_t*>(buf));

    return Text::fromUtf16(text);
}
#endif

} // namespace

Os Platform::currentOs()
{
#if defined(_WIN32)
    return Os::Windows;
#elif defined(__APPLE__)
    return Os::MacOS;
#elif defined(__linux__)
    return Os::Linux;
#elif defined(__HAIKU__)
    return Os::Haiku;
#else
    return Os::Unknown;
#endif
}

Arch Platform::currentArch()
{
#if defined(_WIN32)
    SYSTEM_INFO si{};

    GetNativeSystemInfo(&si);

    switch (si.wProcessorArchitecture)
    {
    case PROCESSOR_ARCHITECTURE_AMD64:
        return Arch::X64;
    case PROCESSOR_ARCHITECTURE_ARM64:
        return Arch::Arm64;
    case PROCESSOR_ARCHITECTURE_INTEL:
        return Arch::X86;
    default:
        return Arch::Unknown;
    }
#else
    utsname u{};

    if (::uname(&u) != 0)
    {
        return Arch::Unknown;
    }

    const std::string machine = u.machine;

    if (machine == "x86_64" || machine == "amd64")
    {
        return Arch::X64;
    }

    if (machine == "arm64" || machine == "aarch64")
    {
        return Arch::Arm64;
    }

    if (machine == "i386" || machine == "i486" || machine == "i586" || machine == "i686")
    {
        return Arch::X86;
    }

    return Arch::Unknown;
#endif
}

std::string Platform::osName(Os os)
{
    switch (os)
    {
    case Os::Windows:
        return "windows";
    case Os::MacOS:
        return "macos";
    case Os::Linux:
        return "linux";
    case Os::Haiku:
        return "haiku";
    case Os::Unknown:
        break;
    }

    return "unknown";
}

std::string Platform::archName(Arch a)
{
    switch (a)
    {
    case Arch::X64:
        return "x64";
    case Arch::Arm64:
        return "arm64";
    case Arch::X86:
        return "x86";
    case Arch::Unknown:
        break;
    }

    return "unknown";
}

std::string Platform::currentPlatformId()
{
    return osName(currentOs()) + "-" + archName(currentArch());
}

std::string Platform::rawMachineId()
{
#if defined(__APPLE__)
    return platformUuid();
#elif defined(__linux__)
    const std::string dbus = firstLine("/var/lib/dbus/machine-id");

    return dbus.empty() ? firstLine("/etc/machine-id") : dbus;
#elif defined(_WIN32)
    return machineGuid();
#elif defined(__HAIKU__)
    return keptId("/boot/system/settings/updraft/machine-id");
#else
    return {};
#endif
}

std::string Platform::rootCertificates()
{
#ifdef __HAIKU__
    constexpr std::int64_t kMost = 8 * 1024 * 1024;

    return Fs::readFile("/boot/system/data/ssl/CARootCertificates.pem", kMost).value_or("") + "\n" +
           Fs::readFile(kOwnRoots, kMost).value_or("");
#else
    return {};
#endif
}

std::string Platform::hostName()
{
#if defined(_WIN32)
    wchar_t buf[256] = {};
    DWORD n = 256;

    if (!GetComputerNameExW(ComputerNameDnsHostname, buf, &n))
    {
        return {};
    }

    return Text::fromUtf16(std::u16string(reinterpret_cast<const char16_t*>(buf), n));
#else
    char buf[256] = {};

    if (::gethostname(buf, sizeof buf - 1) != 0)
    {
        return {};
    }

    return buf;
#endif
}

std::string Platform::machineId()
{
    std::string id = rawMachineId();

    if (id.empty())
    {
        id = hostName();
    }

    // Hash so the raw OS identifier is never exposed in logs or policy matching.
    return Crypto::sha256Hex(id).substr(0, 32);
}

// QDir::cleanPath for an absolute path: no "." or ".." parts, no doubled or trailing '/'.
std::string Platform::withoutTrailingSlash(std::string p)
{
    if (!p.empty())
    {
        p = Fs::utf8(Fs::path(p).lexically_normal());
    }

    while (p.size() > 1 && p.back() == '/' && !(p.size() == 3 && p[1] == ':'))
    {
        p.pop_back();
    }

    return p;
}

std::string Platform::envValue(const char* name)
{
    const char* v = std::getenv(name);

    return v ? std::string(v) : std::string();
}

std::string Platform::homeDir()
{
#ifdef _WIN32
    for (const std::string& h : { envValue("USERPROFILE"), envValue("HOMEDRIVE") + envValue("HOMEPATH") })
    {
        std::error_code ec;
        if (!h.empty() && std::filesystem::exists(Fs::path(h), ec))
        {
            return withoutTrailingSlash(Text::replaceAll(h, "\\", "/"));
        }
    }

    return "C:";
#else
    const std::string h = envValue("HOME");
#ifdef __HAIKU__
    const char* none = "/boot/home"; // the one user's; launch_daemon gives a job no HOME
#else
    const char* none = "/";
#endif

    return h.empty() ? none : withoutTrailingSlash(h);
#endif
}

std::string Platform::tempDir()
{
#ifdef _WIN32
    std::error_code ec;
    const auto t = std::filesystem::temp_directory_path(ec); // GetTempPath2W / GetTempPathW

    return ec ? std::string("C:/Windows/Temp") : withoutTrailingSlash(Text::replaceAll(Fs::utf8(t), "\\", "/"));
#else
    std::string t = envValue("TMPDIR");

#if defined(__APPLE__)
    if (t.empty())
    {
        // NSTemporaryDirectory: the per-user folder under /var/folders
        char buf[1024];
        if (const std::size_t n = ::confstr(_CS_DARWIN_USER_TEMP_DIR, buf, sizeof buf); n > 0 && n <= sizeof buf)
        {
            t = buf;
        }
    }
#endif

    if (t.empty())
    {
        return "/tmp";
    }

    if (t[0] != '/')
    {
        std::error_code ec;

        t = Fs::utf8(std::filesystem::absolute(Fs::path(t), ec));
    }

    return withoutTrailingSlash(t);
#endif
}

std::string Platform::powerShell()
{
    std::string root;

    if (!envVar("SystemRoot", &root) || root.empty())
    {
        root = "C:\\Windows";
    }

    return root + "\\System32\\WindowsPowerShell\\v1.0\\powershell.exe";
}

std::string Platform::localeName()
{
    std::string id;

#if defined(__APPLE__)
    if (CFLocaleRef loc = CFLocaleCopyCurrent())
    {
        char buf[128];
        if (CFStringGetCString(CFLocaleGetIdentifier(loc), buf, sizeof buf, kCFStringEncodingUTF8))
        {
            id = buf;
        }

        CFRelease(loc);
    }
#elif defined(_WIN32)
    wchar_t buf[LOCALE_NAME_MAX_LENGTH];
    if (GetUserDefaultLocaleName(buf, LOCALE_NAME_MAX_LENGTH) > 0)
    {
        id = Text::fromWide(buf);
    }
#endif

    for (const char* var : { "LC_ALL", "LC_MESSAGES", "LANG" })
    {
        if (id.empty())
        {
            id = envValue(var);
        }
    }

    id = id.substr(0, id.find_first_of(".@")); // "de_DE.UTF-8", "en_US@rg=gbzzzz"
    std::replace(id.begin(), id.end(), '-', '_');

    // a script subtag between language and territory ("zh_Hans_CN") is not part of the name
    const std::vector<std::string> parts = Text::split(id, '_');
    if (parts.size() == 3 && parts[1].size() == 4)
    {
        id = parts[0] + "_" + parts[2];
    }

    return id.empty() || id == "POSIX" ? std::string("C") : id;
}

bool Platform::envVar(const std::string& name, std::string* value)
{
#ifdef _WIN32
    const wchar_t* v = _wgetenv(Fs::path(name).wstring().c_str());

    if (!v)
    {
        return false;
    }

    *value = Text::fromWide(v);
#else
    const char* v = std::getenv(name.c_str());

    if (!v)
    {
        return false;
    }

    *value = v;
#endif

    return true;
}

} // namespace updraft::base
