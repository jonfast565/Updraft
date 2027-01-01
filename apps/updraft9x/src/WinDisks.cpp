#include "WinDisks.h"

#include "NtSystem.h"
#include "SystemDll.h"
#include "updraft/base/PathBuilder.h"
#include "WinFile.h"

#include <algorithm>
#include <utility>

namespace updraft::win9x
{

using Kind = files::Entry::Kind;

namespace
{

constexpr std::int64_t k1970 = 116444736000000000; // in FILETIME's tenths of a microsecond
constexpr int kTicks = 10000;                      // of them in a millisecond

} // namespace

std::string WinDisks::code(DWORD error)
{
    switch (error)
    {
    case ERROR_SUCCESS:
        return {};
    case ERROR_FILE_NOT_FOUND:
    case ERROR_PATH_NOT_FOUND:
    case ERROR_NO_MORE_FILES: // Windows 3.1 and a file that isn't there
    case ERROR_NOT_READY:
        return "gone";
    case ERROR_ACCESS_DENIED:
    case ERROR_WRITE_PROTECT:
        return "permission";
    case ERROR_SHARING_VIOLATION:
    case ERROR_LOCK_VIOLATION:
    case ERROR_CURRENT_DIRECTORY:
        return "in-use";
    case ERROR_ALREADY_EXISTS:
    case ERROR_FILE_EXISTS:
        return "exists";
    case ERROR_DIR_NOT_EMPTY:
        return "not-empty";
    case ERROR_NOT_SAME_DEVICE:
        return "volume";
    case ERROR_DISK_FULL:
    case ERROR_HANDLE_DISK_FULL:
        return "full";
    case ERROR_INVALID_NAME:
    case ERROR_BAD_PATHNAME:
    case ERROR_FILENAME_EXCED_RANGE:
        return "name";
    default:
        return "failed";
    }
}

bool WinDisks::isDisk(const std::string& path)
{
    return path.size() == 3 && path[1] == ':' && path[2] == '\\';
}

// A junction on the way there could have been put there by anyone.
std::string WinDisks::barred(const std::string& path)
{
    const auto letter = [](char c)
    {
        return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
    };

    if (path.size() < 3 || path.size() >= MAX_PATH || !letter(path[0]) || path[1] != ':' || path[2] != '\\')
    {
        return "gone";
    }

    for (std::size_t from = 3; from < path.size();)
    {
        const std::size_t end = std::min(path.find('\\', from), path.size());

        if (!base::PathBuilder::of(base::PathStyle::Windows).problemOf(path.substr(from, end - from)).empty())
        {
            return "gone";
        }

        const DWORD how = end < path.size() ? GetFileAttributesA(path.substr(0, end).c_str()) : 0;
        if (how != INVALID_FILE_ATTRIBUTES && (how & FILE_ATTRIBUTE_REPARSE_POINT))
        {
            return "link";
        }

        from = end + 1;
    }

    return {};
}

std::vector<legacy::DiskCalls::Thing> WinDisks::disks() const
{
    std::vector<Thing> out;

    const DWORD drives = GetLogicalDrives();
    for (int i = 0; i < 26; ++i)
    {
        const char root[] = { char('A' + i), ':', '\\', 0 };
        const UINT kind = drives & (1u << i) ? GetDriveTypeA(root) : DRIVE_NO_ROOT_DIR;

        if (kind == DRIVE_NO_ROOT_DIR || kind == DRIVE_UNKNOWN)
        {
            continue;
        }

        Thing disk;
        disk.name = root;
        disk.kind = Kind::Volume;

        if (kind != DRIVE_REMOVABLE) // an empty floppy drive is there, too
        {
            disk.size = std::uint64_t(std::max<std::int64_t>(m_computer.room(root).all, 0));
        }

        out.push_back(std::move(disk));
    }

    return out;
}

legacy::DiskCalls::Thing WinDisks::thing(const WIN32_FIND_DATAA& found)
{
    Thing out;

    out.name = found.cFileName;
    out.same = found.cAlternateFileName;
    out.kind = found.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT ? Kind::Link
               : found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY   ? Kind::Folder
                                                                     : Kind::File;
    out.size = out.kind == Kind::File ? std::uint64_t(found.nFileSizeHigh) << 32 | found.nFileSizeLow : 0;
    out.hidden = found.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN;

    const std::int64_t time =
        std::int64_t(std::uint64_t(found.ftLastWriteTime.dwHighDateTime) << 32 | found.ftLastWriteTime.dwLowDateTime);

    out.changed = time > k1970 ? (time - k1970) / kTicks : 0;

    return out;
}

std::string WinDisks::walk(const std::string& folder, const Each& each) const
{
    if (std::string why = barred(folder); !why.empty())
    {
        return why;
    }

    WIN32_FIND_DATAA found = {};
    const HANDLE handle = FindFirstFileA((isDisk(folder) ? folder + "*" : folder + "\\*").c_str(), &found);

    if (handle == INVALID_HANDLE_VALUE)
    {
        const DWORD error = GetLastError();

        // the top of an empty disk
        return error == ERROR_FILE_NOT_FOUND || error == ERROR_NO_MORE_FILES ? std::string() : code(error);
    }

    bool on = true;

    do
    {
        const std::string name = found.cFileName;

        on = name == "." || name == ".." || each(thing(found));
    } while (on && FindNextFileA(handle, &found));

    const DWORD error = on ? GetLastError() : ERROR_NO_MORE_FILES;

    FindClose(handle);
    return error == ERROR_NO_MORE_FILES || NtSystem::win31() ? std::string() : code(error);
}

std::string WinDisks::look(const std::string& path, Thing* out) const
{
    if (std::string why = barred(path); !why.empty())
    {
        return why;
    }

    if (isDisk(path))
    {
        *out = {};
        out->name = path;
        out->kind = Kind::Volume;

        return GetFileAttributesA(path.c_str()) == INVALID_FILE_ATTRIBUTES && !NtSystem::win31() ? "gone" : "";
    }

    WIN32_FIND_DATAA found = {};
    const HANDLE handle = FindFirstFileA(path.c_str(), &found);

    if (handle == INVALID_HANDLE_VALUE)
    {
        return code(GetLastError());
    }

    FindClose(handle);

    *out = thing(found);

    return {};
}

std::unique_ptr<legacy::Stream> WinDisks::stream(const std::string& path, DWORD access, DWORD how, std::uint64_t from,
                                                 std::string* why)
{
    if (*why = barred(path); !why->empty())
    {
        return nullptr;
    }

    // what others have open can be read, as far as they let anyone
    const DWORD share = access == GENERIC_READ ? FILE_SHARE_READ | FILE_SHARE_WRITE : FILE_SHARE_READ;
    const DWORD itself = NtSystem::version() >= 5 ? FILE_FLAG_OPEN_REPARSE_POINT : 0;
    const HANDLE file = CreateFileA(path.c_str(), access, share, nullptr, how, FILE_ATTRIBUTE_NORMAL | itself, nullptr);

    if (file == INVALID_HANDLE_VALUE)
    {
        *why = code(GetLastError());

        return nullptr;
    }

    LONG high = LONG(from >> 32);

    SetLastError(ERROR_SUCCESS);

    const DWORD at = SetFilePointer(file, LONG(from & 0xffffffff), &high, FILE_BEGIN);
    const bool there = at != INVALID_SET_FILE_POINTER || GetLastError() == ERROR_SUCCESS;
    if (GetFileType(file) != FILE_TYPE_DISK || !there)
    {
        *why = there ? "special" : "failed";

        CloseHandle(file);
        return nullptr;
    }

    return std::make_unique<WinFile>(file);
}

std::unique_ptr<legacy::Stream> WinDisks::read(const std::string& path, std::uint64_t from, std::string* why) const
{
    return stream(path, GENERIC_READ, OPEN_EXISTING, from, why);
}

std::unique_ptr<legacy::Stream> WinDisks::append(const std::string& path, std::string* why)
{
    Thing there;
    const bool exists = look(path, &there).empty();

    return stream(path, GENERIC_WRITE, exists ? OPEN_EXISTING : CREATE_NEW, exists ? there.size : 0, why);
}

std::string WinDisks::makeFolder(const std::string& path)
{
    const std::string why = barred(path);

    return why.empty() ? done(CreateDirectoryA(path.c_str(), nullptr)) : why;
}

// Windows itself would copy a file to another disk, without a word of how far it is.
std::string WinDisks::rename(const std::string& from, const std::string& to)
{
    if (const std::string why = barred(from).empty() ? barred(to) : barred(from); !why.empty())
    {
        return why;
    }

    return (from[0] | 0x20) != (to[0] | 0x20) ? "volume" : done(MoveFileA(from.c_str(), to.c_str()));
}

std::string WinDisks::remove(const std::string& path)
{
    Thing it;

    if (const std::string why = look(path, &it); !why.empty())
    {
        return why;
    }

    const DWORD how = GetFileAttributesA(path.c_str());

    if (how & FILE_ATTRIBUTE_READONLY)
    {
        SetFileAttributesA(path.c_str(), how & ~DWORD(FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_DIRECTORY));
    }

    if (!(how & FILE_ATTRIBUTE_DIRECTORY))
    {
        return done(DeleteFileA(path.c_str()));
    }

    bool empty = it.kind == Kind::Folder; // of a junction this takes away the junction

    const auto any = [&](const Thing&)
    {
        return empty = false;
    };

    if (empty)
    {
        walk(path, any);
    }

    // Windows 95 and DOS say only "access denied"
    return it.kind == Kind::Folder && !empty ? "not-empty" : done(RemoveDirectoryA(path.c_str()));
}

void WinDisks::date(const std::string& path, std::int64_t changed)
{
    const std::uint64_t ticks = std::uint64_t(changed) * kTicks + std::uint64_t(k1970);
    const FILETIME time = { DWORD(ticks), DWORD(ticks >> 32) };
    const HANDLE file = barred(path).empty() ? CreateFileA(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr,
                                                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr)
                                             : INVALID_HANDLE_VALUE;
    if (file != INVALID_HANDLE_VALUE)
    {
        SetFileTime(file, nullptr, nullptr, &time);
        CloseHandle(file);
    }
}

// From NT on. Whoever may not give files to others at least keeps who may read it.
void WinDisks::adopt(const std::string& from, const std::string& to)
{
    SetFileAttributesA(to.c_str(), (GetFileAttributesA(from.c_str()) & FILE_ATTRIBUTE_HIDDEN) | FILE_ATTRIBUTE_ARCHIVE);

    const auto get = SystemDll::find<decltype(::GetFileSecurityA)>("advapi32.dll", "GetFileSecurityA");
    const auto set = SystemDll::find<decltype(::SetFileSecurityA)>("advapi32.dll", "SetFileSecurityA");

    if (NtSystem::version() == 0 || !get || !set)
    {
        return;
    }

    for (const SECURITY_INFORMATION what : { DWORD(DACL_SECURITY_INFORMATION), DWORD(OWNER_SECURITY_INFORMATION) })
    {
        DWORD size = 0;

        get(from.c_str(), what, nullptr, 0, &size);

        std::vector<char> text(size);
        if (size > 0 && get(from.c_str(), what, text.data(), size, &size))
        {
            set(to.c_str(), what, text.data());
        }
    }
}

std::string WinDisks::rights(const std::string& path) const
{
    static constexpr std::pair<DWORD, const char*> kWords[] =
    {
        {
            FILE_ATTRIBUTE_READONLY,
            "read-only"
        },
        {
            FILE_ATTRIBUTE_HIDDEN,
            "hidden"
        },
        {
            FILE_ATTRIBUTE_SYSTEM,
            "system"
        },
        {
            FILE_ATTRIBUTE_ARCHIVE,
            "archive"
        }
    };

    const DWORD how = barred(path).empty() ? GetFileAttributesA(path.c_str()) : INVALID_FILE_ATTRIBUTES;
    std::string out;

    for (const auto& [bit, word] : kWords)
    {
        if (how != INVALID_FILE_ATTRIBUTES && (how & bit))
        {
            out += (out.empty() ? "" : ", ") + std::string(word);
        }
    }

    return out;
}

bool WinDisks::shortNames(const std::string& folder) const
{
    DWORD longest = 0;
    const std::string root = folder.substr(0, 2) + "\\";

    return GetVolumeInformationA(root.c_str(), nullptr, 0, nullptr, &longest, nullptr, nullptr, 0) && longest <= 12;
}

std::vector<std::string> WinDisks::fixed() const
{
    const auto places = m_computer.places(true);
    const std::string windows = WinComputer::folder(GetWindowsDirectoryA);
    const std::string disk = windows.substr(0, 3);
    return
    {
        windows, windows + "\\COMMAND", WinComputer::folder(GetSystemDirectoryA), places.at("PROGRAMFILES"),
        disk + "DOS", disk + "IO.SYS", disk + "MSDOS.SYS", disk + "COMMAND.COM", disk + "ntldr", disk + "ntdetect.com",
        disk + "boot.ini", disk + "Documents and Settings", disk + "Users", disk + "System Volume Information"
    };
}

} // namespace updraft::win9x
