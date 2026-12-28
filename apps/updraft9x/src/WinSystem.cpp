#include "WinSystem.h"

#include "NtSystem.h"
#include "Open.h"
#include "Restoring.h"
#include "SystemDll.h"
#include "WinSystemCalls.h"
#include "updraft/base/Text.h"
#include "updraft/legacy/NtRights.h"

#include <winsvc.h>
#include <vector>

namespace updraft::win9x
{

using base::Text;
using legacy::NtRights;

namespace
{

constexpr std::size_t kAttributes = 4;
constexpr DWORD kKept =
    FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_ARCHIVE;

std::string bytesOf(DWORD n)
{
    std::string out;

    for (int i = 0; i < 4; ++i)
    {
        out += char(n >> (8 * i) & 0xff);
    }

    return out;
}

DWORD attributesIn(const std::string& rights)
{
    DWORD n = 0;

    for (std::size_t i = kAttributes; i > 0 && rights.size() >= kAttributes; --i)
    {
        n = n << 8 | static_cast<unsigned char>(rights[i - 1]);
    }

    return n & kKept;
}

std::string reason(DWORD e)
{
    if (e == ERROR_ACCESS_DENIED)
    {
        return "permission";
    }

    if (e == ERROR_SERVICE_DOES_NOT_EXIST)
    {
        return "no-service";
    }

    if (e == ERROR_DEPENDENT_SERVICES_RUNNING)
    {
        return "others-need-it";
    }

    return "failed";
}

}

std::string WinSystem::descriptorIn(const std::string& rights)
{
    return rights.size() > kAttributes ? rights.substr(kAttributes) : std::string();
}

// A 64-bit Windows shows this program another System32; from Vista on the real one has a name of its own.
std::string WinSystem::real(const std::string& path) const
{
    char windows[MAX_PATH] = {};

    if (!NtSystem::on64Bit() || NtSystem::version() < 6 || GetWindowsDirectoryA(windows, sizeof windows) == 0)
    {
        return path;
    }

    const std::string folder = std::string(windows) + "\\system32\\";

    return Text::lower(path).rfind(Text::lower(folder), 0) == 0
               ? std::string(windows) + "\\Sysnative\\" + path.substr(folder.size())
               : path;
}

// The top of a disk isn't looked at: on Windows 2000 everybody may change it.
bool WinSystem::guarded(const std::string& path) const
{
    for (std::size_t cut = path.find_last_of("/\\"); cut != std::string::npos && cut > 2;
         cut = path.find_last_of("/\\", cut - 1))
    {
        const std::string folder = path.substr(0, cut);
        const DWORD fileAttributesA = GetFileAttributesA(folder.c_str());

        if (fileAttributesA == INVALID_FILE_ATTRIBUTES)
        {
            continue;
        }

        if (fileAttributesA & FILE_ATTRIBUTE_REPARSE_POINT ||
            !NtSystem::distrust(folder, NtSystem::Change::Swap).empty())
        {
            return false;
        }
    }

    return true;
}

bool WinSystem::restricts(const std::string& path) const
{
    DWORD disk = 0;

    return NtSystem::version() > 0 &&
           GetVolumeInformationA(path.substr(0, 3).c_str(), nullptr, 0, nullptr, nullptr, &disk, nullptr, 0) &&
           (disk & FS_PERSISTENT_ACLS);
}

std::string WinSystem::rights(const std::string& path) const
{
    const DWORD attributes = GetFileAttributesA(path.c_str());

    if (attributes == INVALID_FILE_ATTRIBUTES)
    {
        return {};
    }

    const std::string plain = bytesOf(attributes & kKept);
    const auto get = restricts(path)
                         ? SystemDll::find<decltype(::GetFileSecurityA)>(Restoring::kAdvapi, "GetFileSecurityA")
                         : nullptr;
    constexpr SECURITY_INFORMATION kWhat =
        OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION;
    DWORD size = 0;

    if (!get)
    {
        return plain;
    }

    get(path.c_str(), kWhat, nullptr, 0, &size);

    std::string text(size, '\0');

    return size > 0 && get(path.c_str(), kWhat, text.data(), size, &size) ? plain + text : plain;
}

bool WinSystem::setRights(const std::string& path, const std::string& rights) const
{
    std::string descriptor = descriptorIn(rights);
    if (!descriptor.empty() && restricts(path))
    {
        const auto set = SystemDll::find<decltype(::SetFileSecurityA)>(Restoring::kAdvapi, "SetFileSecurityA");

        if (!set)
        {
            return false;
        }

        const Restoring may;

        const bool owner =
            NtRights::hasOwner(descriptor) &&
            set(path.c_str(), OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
                descriptor.data());
        if (!owner && !set(path.c_str(), DACL_SECURITY_INFORMATION, descriptor.data()))
        {
            return false;
        }
    }

    const DWORD attributes = attributesIn(rights);

    return SetFileAttributesA(path.c_str(), attributes ? attributes : FILE_ATTRIBUTE_NORMAL) != 0;
}

bool WinSystem::fits(Readers who, const std::string& rights) const
{
    const std::string descriptor = descriptorIn(rights);

    return descriptor.empty() ? who != Readers::Admins : NtRights::fits(who, descriptor);
}

std::string WinSystem::rightsFor(Readers who, const std::string& rights) const
{
    if (!rights.empty() && (who == Readers::AsItIs || fits(who, rights)))
    {
        return rights;
    }

    const std::string attributes = rights.empty() ? bytesOf(FILE_ATTRIBUTE_ARCHIVE) : rights.substr(0, kAttributes);

    return NtSystem::version() > 0 ? attributes + NtRights::make(who, NtSystem::version() >= 5) : attributes;
}

// Windows 95 has no way to put a file in the place of another in one step. When it stops in between, the next run
// writes it again.
bool WinSystem::put(const std::string& from, const std::string& to) const
{
    const DWORD there = GetFileAttributesA(to.c_str());

    if (there != INVALID_FILE_ATTRIBUTES)
    {
        SetFileAttributesA(to.c_str(), FILE_ATTRIBUTE_NORMAL);
    }

    const auto move =
        NtSystem::version() > 0 ? SystemDll::find<decltype(::MoveFileExA)>("kernel32.dll", "MoveFileExA") : nullptr;
    const bool ok =
        move ? move(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0
             : (there == INVALID_FILE_ATTRIBUTES || DeleteFileA(to.c_str())) && MoveFileA(from.c_str(), to.c_str());

    if (!ok && there != INVALID_FILE_ATTRIBUTES)
    {
        SetFileAttributesA(to.c_str(), there);
    }

    return ok;
}

bool WinSystem::services() const
{
    return WinSystemCalls::get() != nullptr;
}

legacy::SystemAccess::Service WinSystem::service(const std::string& name) const
{
    Service out;
    const Open open(name, SERVICE_QUERY_STATUS | SERVICE_QUERY_CONFIG);

    if (!open)
    {
        if (open.error() != ERROR_SERVICE_DOES_NOT_EXIST)
        {
            out.trouble = reason(open.error());
        }

        return out;
    }

    out.there = true;

    SERVICE_STATUS now = {};
    std::vector<QUERY_SERVICE_CONFIGA> room(8192 / sizeof(QUERY_SERVICE_CONFIGA)); // the most it ever takes

    DWORD needed = 0;
    if (!open.status(&now) || !open->config(open, room.data(), DWORD(room.size() * sizeof room[0]), &needed))
    {
        return out.trouble = "failed", out;
    }

    out.up = now.dwCurrentState == SERVICE_RUNNING;
    out.busy = !out.up && now.dwCurrentState != SERVICE_STOPPED;
    out.start = int(room[0].dwStartType);

    if (out.up && !(now.dwControlsAccepted & SERVICE_ACCEPT_STOP))
    {
        out.fixed = "system-service";
    }

    if (Text::lower(name).rfind("updraft", 0) == 0)
    {
        out.fixed = "own-service";
    }

    return out;
}

std::string WinSystem::setStart(const std::string& name, int start) const
{
    const Open open(name, SERVICE_CHANGE_CONFIG);

    if (!open)
    {
        return reason(open.error());
    }

    return open->change(open, SERVICE_NO_CHANGE, DWORD(start), SERVICE_NO_CHANGE, nullptr, nullptr, nullptr, nullptr,
                        nullptr, nullptr, nullptr)
               ? ""
               : reason(GetLastError());
}

std::string WinSystem::run(const std::string& name, bool up) const
{
    const Open open(name, SERVICE_QUERY_STATUS | (up ? SERVICE_START : SERVICE_STOP));

    if (!open)
    {
        return reason(open.error());
    }

    SERVICE_STATUS now = {};
    const bool ok = up ? open->start(open, 0, nullptr) != 0 : open->tell(open, SERVICE_CONTROL_STOP, &now) != 0;
    const DWORD e = ok ? 0 : GetLastError();
    if (!ok && e != (up ? ERROR_SERVICE_ALREADY_RUNNING : ERROR_SERVICE_NOT_ACTIVE))
    {
        return reason(e);
    }

    return open.comesTo(up ? SERVICE_RUNNING : SERVICE_STOPPED) ? "" : "timeout";
}

} // namespace updraft::win9x
