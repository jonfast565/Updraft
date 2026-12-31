#include "updraft/base/Platform.h"

#include "system/SystemCalls.h"

#include "updraft/base/Arch.h"
#include "updraft/base/Os.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <vector>

namespace updraft::base
{

Os Platform::currentOs()
{
    return SystemCalls::here().os();
}

Arch Platform::currentArch()
{
    return SystemCalls::here().arch();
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
    return SystemCalls::here().machineId();
}

std::string Platform::rootCertificates()
{
    return SystemCalls::here().rootCertificates();
}

std::string Platform::hostName()
{
    return SystemCalls::here().hostName();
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

std::int64_t Platform::userId()
{
    return SystemCalls::here().userId();
}

std::string Platform::homeDir()
{
    return SystemCalls::here().homeDir();
}

std::string Platform::tempDir()
{
    return SystemCalls::here().tempDir();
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
    std::string id = SystemCalls::here().locale();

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
    return SystemCalls::here().variable(name, value);
}

} // namespace updraft::base
