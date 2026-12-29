#include "WinDisk.h"

#include "Calls.h"
#include "NewFile.h"
#include "NtSystem.h"
#include "SystemDll.h"
#include "updraft/base/Text.h"
#include "updraft/plain_setup/SetupList.h"

namespace updraft::plain_setup
{

using base::Text;
using win9x::SystemDll;

std::string WinDisk::join(const std::string& folder, const std::string& path) const
{
    return folder + "\\" + Text::replaceAll(path, "/", "\\");
}

SetupDisk::Kind WinDisk::kind(const std::string& path) const
{
    const DWORD what = Calls::one(GetFileAttributesW, GetFileAttributesA, path);

    if (what == INVALID_FILE_ATTRIBUTES)
    {
        const DWORD why = GetLastError();

        return why == ERROR_FILE_NOT_FOUND || why == ERROR_PATH_NOT_FOUND ? Kind::Nothing : Kind::Other;
    }

    if (what & FILE_ATTRIBUTE_REPARSE_POINT)
    {
        return Kind::Other;
    }

    return what & FILE_ATTRIBUTE_DIRECTORY ? Kind::Folder : Kind::File;
}

bool WinDisk::makeFolder(const std::string& path)
{
    return Calls::one(CreateDirectoryW, CreateDirectoryA, path, nullptr) != 0;
}

bool WinDisk::removeFolder(const std::string& path)
{
    return Calls::one(RemoveDirectoryW, RemoveDirectoryA, path) != 0;
}

bool WinDisk::removeFile(const std::string& path)
{
    Calls::one(SetFileAttributesW, SetFileAttributesA, path, DWORD(FILE_ATTRIBUTE_NORMAL)); // one that can't be written
    return Calls::one(DeleteFileW, DeleteFileA, path) != 0;
}

void WinDisk::removeLater(const std::string& path)
{
    if (const auto move = SystemDll::find<decltype(::MoveFileExW)>("kernel32.dll", "MoveFileExW");
        move && Calls::isNt())
    {
        move(Calls::wide(path).c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
        return;
    }

    if (const std::string name = win9x::NtSystem::shortPath(Calls::ansi(path)); !name.empty())
    {
        WritePrivateProfileStringA("Rename", "NUL", name.c_str(), "wininit.ini"); // Windows 95 has one such line
    }
}

bool WinDisk::move(const std::string& from, const std::string& to)
{
    return Calls::isNt() ? MoveFileW(Calls::wide(from).c_str(), Calls::wide(to).c_str()) != 0
                         : MoveFileA(Calls::ansi(from).c_str(), Calls::ansi(to).c_str()) != 0;
}

std::vector<std::string> WinDisk::names(const std::string& folder) const
{
    std::vector<std::string> out;

    const auto add = [&out](const std::string& name)
    {
        if (name != "." && name != "..")
        {
            out.push_back(name);
        }
    };

    if (Calls::isNt())
    {
        WIN32_FIND_DATAW one;
        const HANDLE search = FindFirstFileW(Calls::wide(folder + "\\*").c_str(), &one);

        for (BOOL is = search != INVALID_HANDLE_VALUE; is; is = FindNextFileW(search, &one))
        {
            add(Calls::utf8(one.cFileName));
        }

        FindClose(search);
        return out;
    }

    WIN32_FIND_DATAA one;
    const HANDLE search = FindFirstFileA(Calls::ansi(folder + "\\*").c_str(), &one);

    for (BOOL is = search != INVALID_HANDLE_VALUE; is; is = FindNextFileA(search, &one))
    {
        add(Calls::fromAnsi(one.cFileName));
    }

    FindClose(search);
    return out;
}

std::int64_t WinDisk::freeBytes(const std::string& path) const
{
    // The folder itself may not be there yet
    const std::string disk = path.substr(0, 3);

    ULARGE_INTEGER free = {};
    const auto ask = SystemDll::find<decltype(::GetDiskFreeSpaceExA)>("kernel32.dll", "GetDiskFreeSpaceExA");
    if (ask && ask(disk.c_str(), &free, nullptr, nullptr))
    {
        return std::int64_t(free.QuadPart);
    }

    DWORD sectors = 0;
    DWORD bytes = 0;
    DWORD clusters = 0;
    DWORD all = 0;

    return GetDiskFreeSpaceA(disk.c_str(), &sectors, &bytes, &clusters, &all) ? std::int64_t(sectors) * bytes * clusters
                                                                              : -1;
}

std::unique_ptr<SetupDisk::Output> WinDisk::create(const std::string& path)
{
    const HANDLE file = Calls::one(CreateFileW, CreateFileA, path, DWORD(GENERIC_WRITE), DWORD(0), nullptr,
                                   DWORD(CREATE_ALWAYS), DWORD(FILE_ATTRIBUTE_NORMAL), HANDLE(nullptr));

    return file == INVALID_HANDLE_VALUE ? nullptr : std::make_unique<NewFile>(file);
}

HANDLE WinDisk::open(const std::string& path)
{
    return Calls::one(CreateFileW, CreateFileA, path, DWORD(GENERIC_READ), DWORD(FILE_SHARE_READ), nullptr,
                      DWORD(OPEN_EXISTING), DWORD(0), HANDLE(nullptr));
}

std::optional<std::string> WinDisk::read(const std::string& path, std::size_t longest) const
{
    const HANDLE file = open(path);

    if (file == INVALID_HANDLE_VALUE)
    {
        return std::nullopt;
    }

    const DWORD size = GetFileSize(file, nullptr);
    std::string out(size <= longest ? size : 0, '\0');
    DWORD got = 0;
    const bool isRead = size <= longest && ReadFile(file, out.data(), size, &got, nullptr) && got == size;

    CloseHandle(file);
    return isRead ? std::optional(out) : std::nullopt;
}

std::string WinDisk::folderProblem(const std::string& folder)
{
    if (folder.size() < 4 || folder[1] != ':' || folder[2] != '\\')
    {
        return "Write the whole path, as in C:\\Tools.";
    }

    if (GetDriveTypeA(folder.substr(0, 3).c_str()) != DRIVE_FIXED)
    {
        return "Choose a folder on a disk of this computer.";
    }

    char windows[MAX_PATH] = "";

    GetWindowsDirectoryA(windows, sizeof windows);

    if (Text::lower(folder + "\\").starts_with(Text::lower(std::string(windows) + "\\")))
    {
        return "Choose a folder that isn't Windows' own.";
    }

    const std::string rest = folder.substr(3);

    if (rest.find('/') != std::string::npos || !Calls::isShown(rest))
    {
        return "Windows doesn't take this name.";
    }

    const std::string why = SetupList::pathProblem(Text::replaceAll(rest, "\\", "/"));

    return why.empty() ? why : "A folder can't have this name.";
}

} // namespace updraft::plain_setup
