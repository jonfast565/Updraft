#include "WinComputer.h"

#include "NtSystem.h"
#include "SystemDll.h"
#include "updraft/legacy/Paths.h"

#include <cstdio>
#include <cstring>
#include <objbase.h>
#include <shlobj.h>

namespace updraft::win9x
{

using legacy::Computer;

namespace
{

// Written out: the compiler's library of these would bring in what Windows 95 lacks.
constexpr GUID kShellLink =
{
    0x00021401,
    0,
    0,
    {
        0xc0,
        0,
        0,
        0,
        0,
        0,
        0,
        0x46
    }
};
constexpr GUID kShellLinkA =
{
    0x000214ee,
    0,
    0,
    {
        0xc0,
        0,
        0,
        0,
        0,
        0,
        0,
        0x46
    }
};
constexpr GUID kPersistFile =
{
    0x0000010b,
    0,
    0,
    {
        0xc0,
        0,
        0,
        0,
        0,
        0,
        0,
        0x46
    }
};
const char kExplorer[] = "Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Shell Folders";

// Lets go of a COM object.
class Holder
{
public:
    explicit Holder(IUnknown* o)
        : m_object(o)
    {}

    ~Holder()
    {
        if (m_object)
        {
            m_object->Release();
        }
    }

    Holder(const Holder&) = delete;
    Holder& operator=(const Holder&) = delete;

private:
    IUnknown* m_object;
};

}

Computer::Kind WinComputer::kind(const std::string& path) const
{
    const DWORD a = GetFileAttributesA(path.size() == 2 ? (path + "\\").c_str() : path.c_str());

    if (a == INVALID_FILE_ATTRIBUTES)
    {
        return Kind::None;
    }

    if (a & FILE_ATTRIBUTE_REPARSE_POINT)
    {
        return Kind::Link;
    }

    return a & FILE_ATTRIBUTE_DIRECTORY ? Kind::Folder : Kind::File;
}

std::optional<std::vector<std::string>> WinComputer::list(const std::string& folder) const
{
    std::vector<std::string> out;
    WIN32_FIND_DATAA found = {};
    const HANDLE h = FindFirstFileA((folder + "\\*").c_str(), &found);

    if (h == INVALID_HANDLE_VALUE)
    {
        return GetLastError() == ERROR_FILE_NOT_FOUND ? std::optional(out) : std::nullopt; // the top of an empty disk
    }

    do
    {
        const std::string name = found.cFileName;
        if (name != "." && name != "..")
        {
            out.push_back(name);
        }
    } while (FindNextFileA(h, &found));

    const bool whole = GetLastError() == ERROR_NO_MORE_FILES;
    FindClose(h);
    return whole ? std::optional(out) : std::nullopt;
}

std::int64_t WinComputer::freeBytes(const std::string& path) const
{
    const std::string disk = path.substr(0, 2) + "\\";

    const auto large = SystemDll::find<BOOL WINAPI(LPCSTR, ULARGE_INTEGER*, ULARGE_INTEGER*, ULARGE_INTEGER*)>(
        "kernel32.dll", "GetDiskFreeSpaceExA");
    ULARGE_INTEGER mine = {}, all = {}, free = {};
    if (large && large(disk.c_str(), &mine, &all, &free))
    {
        return std::int64_t(mine.QuadPart);
    }

    DWORD sectors = 0, bytes = 0, clusters = 0, total = 0; // the first Windows 95: disks of at most 2 GB
    return GetDiskFreeSpaceA(disk.c_str(), &sectors, &bytes, &clusters, &total)
               ? std::int64_t(sectors) * bytes * clusters
               : -1;
}

std::string WinComputer::folder(UINT(WINAPI* get)(LPSTR, UINT))
{
    char path[MAX_PATH];
    const UINT n = get(path, sizeof path);
    return n < sizeof path ? std::string(path, n) : std::string();
}

std::map<std::string, std::string> WinComputer::places(bool everyone) const
{
    const auto text = [&](const char* key, const char* name)
    {
        const auto v = m_registry.read(key, name);
        return v ? v->shown() : std::string();
    };

    const std::string mine = std::string("HKCU\\") + kExplorer, all = std::string("HKLM\\") + kExplorer;
    // 95 has no folders for everybody, and no Application Data before Internet Explorer 4
    const auto shell = [&](const char* name, const std::string& otherwise)
    {
        const std::string common =
            everyone ? text(all.c_str(), (std::string("Common ") + name).c_str()) : std::string();
        const std::string own = common.empty() ? text(mine.c_str(), name) : common;
        return own.empty() ? otherwise : own;
    };

    const std::string windows = folder(GetWindowsDirectoryA), disk = windows.substr(0, 2);
    std::string programs = text("HKLM\\Software\\Microsoft\\Windows\\CurrentVersion", "ProgramFilesDir");

    if (programs.empty())
    {
        programs = disk + (NtSystem::win31() ? "\\PROGRAMS" : "\\Program Files");
    }

    std::string temp = []
    {
        char p[MAX_PATH];
        const DWORD n = GetTempPathA(sizeof p, p);
        return n < sizeof p ? std::string(p, n) : std::string();
    }();

    while (temp.size() > 3 && temp.back() == '\\')
    {
        temp.pop_back();
    }

    const std::string data = text(mine.c_str(), "AppData"), local = text(mine.c_str(), "Local AppData");
    const std::string own = !data.empty() ? data : NtSystem::win31() ? windows : windows + "\\Application Data";
    return
    {
        { "PROGRAMFILES", programs },
        { "PROGRAMFILES64", programs },
        { "APPDIR", programs },
        { "TEMP", temp },
        { "HOME", variable("USERPROFILE").value_or(windows) },
        { "APPDATA", own },
        { "LOCALAPPDATA", local.empty() ? own : local },
        { "PROGRAMDATA", shell("AppData", own) },
        { "DESKTOP", shell("Desktop", windows + "\\Desktop") },
        { "SMPROGRAMS", shell("Programs", windows + "\\Start Menu\\Programs") }
    };
}

std::string WinComputer::systemVersion() const
{
    return NtSystem::systemVersion();
}

bool WinComputer::administrator() const
{
    return NtSystem::version() == 0 || NtSystem::administrator();
}

std::optional<std::string> WinComputer::variable(const std::string& name) const
{
    char text[4096];
    const DWORD n = GetEnvironmentVariableA(name.c_str(), text, sizeof text);
    return n > 0 && n < sizeof text ? std::optional(std::string(text, n)) : std::nullopt;
}

// Only in Windows' own folders: what lies elsewhere is named with its folder.
std::string WinComputer::find(const std::string& program) const
{
    const std::string system = folder(GetSystemDirectoryA), windows = folder(GetWindowsDirectoryA);
    const bool complete = !legacy::Paths::extension(program).empty();
    for (const std::string& in : { system, windows, windows + "\\COMMAND" })
    {
        for (const char* ending : { "", ".exe", ".com" })
        {
            if (complete != (*ending == 0))
            {
                continue;
            }

            const std::string path = in + "\\" + program + ending;
            if (kind(path) == Kind::File)
            {
                return path;
            }
        }
    }

    return {};
}

// Windows 95 to Me keep a shortcut to a DOS program or a batch file as .pif, whatever name it is given.
std::string WinComputer::shortcutEnding(const std::string& target) const
{
    return NtSystem::version() == 0 && forDos(target) ? ".pif" : ".lnk";
}

bool WinComputer::forDos(const std::string& program)
{
    const std::string ending = legacy::Paths::extension(program);
    if (ending != ".exe")
    {
        return ending == ".bat" || ending == ".com";
    }

    char head[64] = {}, mark[2] = {};
    std::FILE* f = std::fopen(program.c_str(), "rb");

    if (!f)
    {
        return false;
    }

    const bool whole = std::fread(head, 1, sizeof head, f) == sizeof head;
    long at = 0;
    std::memcpy(&at, head + 60, 4);
    const bool windows = whole && at > 0 && std::fseek(f, at, SEEK_SET) == 0 && std::fread(mark, 1, 2, f) == 2 &&
                         mark[1] == 'E' && (mark[0] == 'N' || mark[0] == 'P');
    std::fclose(f);
    return whole && !windows;
}

std::string WinComputer::makeShortcut(const legacy::Shortcut& shortcut)
{
    const auto begin = SystemDll::find<decltype(::CoInitialize)>("ole32.dll", "CoInitialize");
    const auto end = SystemDll::find<decltype(::CoUninitialize)>("ole32.dll", "CoUninitialize");
    const auto make = SystemDll::find<decltype(::CoCreateInstance)>("ole32.dll", "CoCreateInstance");

    if (!begin || !end || !make || FAILED(begin(nullptr)))
    {
        return "Windows cannot make shortcuts here";
    }

    void* link = nullptr;
    const std::string why = SUCCEEDED(make(kShellLink, nullptr, CLSCTX_INPROC_SERVER, kShellLinkA, &link))
                                ? save(link, shortcut)
                                : "Windows cannot make shortcuts here";
    end();
    return why;
}

std::string WinComputer::save(void* made, const legacy::Shortcut& s) const
{
    auto* link = static_cast<IShellLinkA*>(made);
    const Holder held(link);
    link->SetPath(s.target.c_str());
    link->SetArguments(s.arguments.c_str());
    link->SetDescription(s.description.c_str());
    link->SetWorkingDirectory((s.folder.empty() ? s.target.substr(0, s.target.rfind('\\')) : s.folder).c_str());

    if (!s.icon.empty())
    {
        link->SetIconLocation(s.icon.c_str(), 0);
    }

    void* found = nullptr;

    if (FAILED(link->QueryInterface(kPersistFile, &found)))
    {
        return "Windows cannot save the shortcut";
    }

    auto* file = static_cast<IPersistFile*>(found);
    const Holder also(file);
    WCHAR wide[MAX_PATH];

    if (!MultiByteToWideChar(CP_ACP, 0, s.path.c_str(), -1, wide, MAX_PATH))
    {
        return "The shortcut's path is too long";
    }

    const HRESULT saved = file->Save(wide, TRUE);

    if (SUCCEEDED(saved) && kind(s.path) == Kind::File)
    {
        return {};
    }

    char code[24];
    std::snprintf(code, sizeof code, " (error %08lx)", static_cast<unsigned long>(saved));
    return "cannot write " + s.path + code;
}

std::string WinComputer::lacks(std::string_view command) const
{
    if (command == "Symlink")
    {
        return "this Windows has no links";
    }

    return {};
}

} // namespace updraft::win9x
