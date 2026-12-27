#include "WinSystem.h"

#include "NtSystem.h"
#include "SystemDll.h"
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

constexpr char kAdvapi[] = "advapi32.dll";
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

std::string descriptorIn(const std::string& rights)
{
    return rights.size() > kAttributes ? rights.substr(kAttributes) : std::string();
}

// SYSTEM may give a file back to its owner, but has to ask for it.
class Restoring
{
public:
    Restoring()
    {
        const auto open = SystemDll::find<decltype(::OpenProcessToken)>(kAdvapi, "OpenProcessToken");
        const auto look = SystemDll::find<decltype(::LookupPrivilegeValueA)>(kAdvapi, "LookupPrivilegeValueA");
        m_adjust = SystemDll::find<decltype(::AdjustTokenPrivileges)>(kAdvapi, "AdjustTokenPrivileges");
        TOKEN_PRIVILEGES want = {};
        want.PrivilegeCount = 1;
        want.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;

        if (!open || !look || !m_adjust || !open(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &m_token))
        {
            return;
        }

        DWORD size = sizeof m_before;
        m_on = look(nullptr, "SeRestorePrivilege", &want.Privileges[0].Luid) &&
               m_adjust(m_token, FALSE, &want, sizeof m_before, &m_before, &size);
    }

    ~Restoring()
    {
        if (m_on)
        {
            m_adjust(m_token, FALSE, &m_before, 0, nullptr, nullptr);
        }

        if (m_token)
        {
            CloseHandle(m_token);
        }
    }

    Restoring(const Restoring&) = delete;
    Restoring& operator=(const Restoring&) = delete;

private:
    decltype(::AdjustTokenPrivileges)* m_adjust = nullptr;
    HANDLE m_token = nullptr;
    TOKEN_PRIVILEGES m_before = {};
    bool m_on = false;
};

struct Calls
{
    static const Calls* get()
    {
        static Calls c;
        static const bool there = NtSystem::version() > 0 && c.load();
        return there ? &c : nullptr;
    }

    decltype(::OpenSCManagerA)* manager = nullptr;
    decltype(::OpenServiceA)* open = nullptr;
    decltype(::QueryServiceStatus)* ask = nullptr;
    decltype(::QueryServiceConfigA)* config = nullptr;
    decltype(::ChangeServiceConfigA)* change = nullptr;
    decltype(::ControlService)* tell = nullptr;
    decltype(::StartServiceA)* start = nullptr;
    decltype(::CloseServiceHandle)* close = nullptr;

private:
    bool load()
    {
        const auto find = [](auto*& f, const char* name)
        {
            return SystemDll::find(f, kAdvapi, name);
        };

        return find(manager, "OpenSCManagerA") && find(open, "OpenServiceA") && find(ask, "QueryServiceStatus") &&
               find(config, "QueryServiceConfigA") && find(change, "ChangeServiceConfigA") &&
               find(tell, "ControlService") && find(start, "StartServiceA") && find(close, "CloseServiceHandle");
    }
};

class Open
{
public:
    Open(const std::string& name, DWORD rights)
        : m_c(Calls::get())
    {
        m_manager = m_c ? m_c->manager(nullptr, nullptr, SC_MANAGER_CONNECT) : nullptr;
        m_service = m_manager ? m_c->open(m_manager, name.c_str(), rights) : nullptr;
        m_error = m_service ? 0 : GetLastError();
    }

    ~Open()
    {
        if (m_service)
        {
            m_c->close(m_service);
        }

        if (m_manager)
        {
            m_c->close(m_manager);
        }
    }

    Open(const Open&) = delete;
    Open& operator=(const Open&) = delete;

    explicit operator bool() const { return m_service != nullptr; }

    operator SC_HANDLE() const { return m_service; }

    const Calls* operator->() const { return m_c; }

    DWORD error() const { return m_error; }

    bool status(SERVICE_STATUS* s) const { return m_c->ask(m_service, s) != 0; }

    bool comesTo(DWORD wanted) const
    {
        constexpr int kPatience = 300; // tenths of a second
        SERVICE_STATUS s = {};
        for (int i = 0; i < kPatience; ++i, Sleep(100))
        {
            if (status(&s) && s.dwCurrentState == wanted)
            {
                return true;
            }
        }

        return false;
    }

private:
    const Calls* m_c;
    SC_HANDLE m_manager = nullptr, m_service = nullptr;
    DWORD m_error = 0;
};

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

} // namespace

// ---- files ------------------------------------------------------------------------------------------------------------------------------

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
        const DWORD a = GetFileAttributesA(folder.c_str());

        if (a == INVALID_FILE_ATTRIBUTES)
        {
            continue;
        }

        if (a & FILE_ATTRIBUTE_REPARSE_POINT || !NtSystem::distrust(folder, NtSystem::Change::Swap).empty())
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
    const auto get =
        restricts(path) ? SystemDll::find<decltype(::GetFileSecurityA)>(kAdvapi, "GetFileSecurityA") : nullptr;
    constexpr SECURITY_INFORMATION kWhat =
        OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION;
    DWORD size = 0;

    if (!get)
    {
        return plain;
    }

    get(path.c_str(), kWhat, nullptr, 0, &size);
    std::string d(size, '\0');
    return size > 0 && get(path.c_str(), kWhat, d.data(), size, &size) ? plain + d : plain;
}

bool WinSystem::setRights(const std::string& path, const std::string& rights) const
{
    std::string d = descriptorIn(rights);
    if (!d.empty() && restricts(path))
    {
        const auto set = SystemDll::find<decltype(::SetFileSecurityA)>(kAdvapi, "SetFileSecurityA");

        if (!set)
        {
            return false;
        }

        const Restoring may;

        const bool owner =
            NtRights::hasOwner(d) &&
            set(path.c_str(), OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
                d.data());
        if (!owner && !set(path.c_str(), DACL_SECURITY_INFORMATION, d.data()))
        {
            return false;
        }
    }

    const DWORD attributes = attributesIn(rights);
    return SetFileAttributesA(path.c_str(), attributes ? attributes : FILE_ATTRIBUTE_NORMAL) != 0;
}

bool WinSystem::fits(Readers who, const std::string& rights) const
{
    const std::string d = descriptorIn(rights);
    return d.empty() ? who != Readers::Admins : NtRights::fits(who, d);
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

// Windows 95 has no way to put a file in the place of another in one step. When it stops in between, the next run writes it again.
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

// ---- services ---------------------------------------------------------------------------------------------------------------------------

bool WinSystem::services() const
{
    return Calls::get() != nullptr;
}

legacy::SystemAccess::Service WinSystem::service(const std::string& name) const
{
    Service out;
    const Open s(name, SERVICE_QUERY_STATUS | SERVICE_QUERY_CONFIG);

    if (!s)
    {
        if (s.error() != ERROR_SERVICE_DOES_NOT_EXIST)
        {
            out.trouble = reason(s.error());
        }

        return out;
    }

    out.there = true;
    SERVICE_STATUS now = {};
    std::vector<QUERY_SERVICE_CONFIGA> room(8192 / sizeof(QUERY_SERVICE_CONFIGA)); // the most it ever takes

    DWORD needed = 0;
    if (!s.status(&now) || !s->config(s, room.data(), DWORD(room.size() * sizeof room[0]), &needed))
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
    const Open s(name, SERVICE_CHANGE_CONFIG);

    if (!s)
    {
        return reason(s.error());
    }

    return s->change(s, SERVICE_NO_CHANGE, DWORD(start), SERVICE_NO_CHANGE, nullptr, nullptr, nullptr, nullptr, nullptr,
                     nullptr, nullptr)
               ? ""
               : reason(GetLastError());
}

std::string WinSystem::run(const std::string& name, bool up) const
{
    const Open s(name, SERVICE_QUERY_STATUS | (up ? SERVICE_START : SERVICE_STOP));

    if (!s)
    {
        return reason(s.error());
    }

    SERVICE_STATUS now = {};
    const bool ok = up ? s->start(s, 0, nullptr) != 0 : s->tell(s, SERVICE_CONTROL_STOP, &now) != 0;
    const DWORD e = ok ? 0 : GetLastError();
    if (!ok && e != (up ? ERROR_SERVICE_ALREADY_RUNNING : ERROR_SERVICE_NOT_ACTIVE))
    {
        return reason(e);
    }

    return s.comesTo(up ? SERVICE_RUNNING : SERVICE_STOPPED) ? "" : "timeout";
}

} // namespace updraft::win9x
