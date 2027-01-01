#include "WindowsDisk.h"

#include "Opened.h"
#include "WindowsSink.h"
#include "WindowsSource.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Place.h"
#include "updraft/base/Text.h"
#include "updraft/files/Names.h"

#include <algorithm>
#include <array>
#include <utility>
#include <windows.h>

namespace updraft::files
{

using base::Fs;
using base::Place;
using base::Text;

namespace
{

constexpr DWORD kShare = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;

}

std::unique_ptr<Disk> Disk::here(bool)
{
    return std::make_unique<WindowsDisk>();
}

std::wstring WindowsDisk::wide(const std::string& path)
{
    return Fs::path(path).make_preferred().wstring();
}

std::string WindowsDisk::code(unsigned long error)
{
    switch (error)
    {
    case ERROR_FILE_NOT_FOUND:
    case ERROR_PATH_NOT_FOUND:
    case ERROR_INVALID_DRIVE:
    case ERROR_NOT_READY:
        return "gone";
    case ERROR_ALREADY_EXISTS:
    case ERROR_FILE_EXISTS:
        return "exists";
    case ERROR_DIR_NOT_EMPTY:
        return "not-empty";
    case ERROR_DIRECTORY:
        return "not-folder";
    case ERROR_ACCESS_DENIED:
    case ERROR_WRITE_PROTECT:
        return "permission";
    case ERROR_SHARING_VIOLATION:
    case ERROR_LOCK_VIOLATION:
    case ERROR_USER_MAPPED_FILE:
        return "in-use";
    case ERROR_NOT_SAME_DEVICE:
        return "volume";
    case ERROR_DISK_FULL:
    case ERROR_HANDLE_DISK_FULL:
        return "full";
    default:
        return "failed";
    }
}

std::string WindowsDisk::barred(const std::string& path)
{
    const std::size_t root = path.size() > 2 && path[1] == ':' ? 3 : 1;
    for (const std::string& part : Text::split(path.substr(std::min(root, path.size())), '/'))
    {
        if (!part.empty() && !Names::windowsPart(part))
        {
            return "name";
        }
    }

    const std::string folder = Names::folderOf(path);

    return folder.empty() || Place::refusal(folder, true).empty() ? "" : "link";
}

std::string WindowsDisk::look(const std::string& path, Entry* out) const
{
    if (const std::string why = barred(path); !why.empty())
    {
        return why;
    }

    const Opened file(CreateFileW(wide(path).c_str(), FILE_READ_ATTRIBUTES, kShare, nullptr, OPEN_EXISTING,
                                  FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    BY_HANDLE_FILE_INFORMATION info{};
    FILE_ATTRIBUTE_TAG_INFO tag{};

    if (!file.ok() || !GetFileInformationByHandle(file.get(), &info))
    {
        return code(GetLastError());
    }

    GetFileInformationByHandleEx(file.get(), FileAttributeTagInfo, &tag, sizeof tag);

    const bool leads =
        (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && IsReparseTagNameSurrogate(tag.ReparseTag);

    out->name = Names::last(path);
    out->kind = leads                                              ? Entry::Kind::Link
                : info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ? Entry::Kind::Folder
                : info.dwFileAttributes & FILE_ATTRIBUTE_DEVICE    ? Entry::Kind::Other
                                                                   : Entry::Kind::File;
    out->size = out->kind == Entry::Kind::File ? WindowsSource::whole(info.nFileSizeHigh, info.nFileSizeLow) : 0;
    out->changed = WindowsSource::millis(info.ftLastWriteTime);
    out->hidden = (info.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN) != 0;
    out->usable = true;
    out->id = { info.dwVolumeSerialNumber, WindowsSource::whole(info.nFileIndexHigh, info.nFileIndexLow) };

    if (leads)
    {
        std::error_code ec;

        out->target = Fs::utf8(std::filesystem::read_symlink(Fs::path(path), ec));
    }

    return {};
}

std::string WindowsDisk::ownerOf(const std::string& path)
{
    std::array<unsigned char, 4096> room{};
    std::array<wchar_t, 256> name{};
    std::array<wchar_t, 256> domain{};
    DWORD needs = 0;
    DWORD names = DWORD(name.size());
    DWORD domains = DWORD(domain.size());
    PSID who = nullptr;
    BOOL usual = FALSE;
    SID_NAME_USE use{};
    const bool known =
        GetFileSecurityW(wide(path).c_str(), OWNER_SECURITY_INFORMATION, room.data(), DWORD(room.size()), &needs) &&
        GetSecurityDescriptorOwner(room.data(), &who, &usual) && who &&
        LookupAccountSidW(nullptr, who, name.data(), &names, domain.data(), &domains, &use);
    const std::string at = known ? Text::fromWide(domain.data()) : "";

    return known ? (at.empty() ? "" : at + "\\") + Text::fromWide(name.data()) : "";
}

std::string WindowsDisk::inspect(const std::string& path, Entry* out, Facts* facts) const
{
    if (const std::string why = look(path, out); !why.empty())
    {
        return why;
    }

    const Opened file(CreateFileW(wide(path).c_str(), FILE_READ_ATTRIBUTES, kShare, nullptr, OPEN_EXISTING,
                                  FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    BY_HANDLE_FILE_INFORMATION info{};

    if (!file.ok() || !GetFileInformationByHandle(file.get(), &info))
    {
        return code(GetLastError());
    }

    static constexpr std::array<std::pair<DWORD, const char*>, 6> kAttributes
    {
        {
            { FILE_ATTRIBUTE_READONLY, "read-only" },
            { FILE_ATTRIBUTE_HIDDEN, "hidden" },
            { FILE_ATTRIBUTE_SYSTEM, "system" },
            { FILE_ATTRIBUTE_ARCHIVE, "archive" },
            { FILE_ATTRIBUTE_COMPRESSED, "compressed" },
            { FILE_ATTRIBUTE_ENCRYPTED, "encrypted" }
        }
    };

    for (const auto& [bit, word] : kAttributes)
    {
        if (info.dwFileAttributes & bit)
        {
            facts->rights += (facts->rights.empty() ? "" : ", ") + std::string(word);
        }
    }

    facts->owner = ownerOf(path);
    facts->made = WindowsSource::millis(info.ftCreationTime);
    facts->used = WindowsSource::millis(info.ftLastAccessTime);
    facts->names = info.nNumberOfLinks;

    return {};
}

std::string WindowsDisk::list(const std::string& folder, std::vector<Entry>* out, const Sieve& sieve) const
{
    Entry itself;

    if (const std::string why = look(folder, &itself); !why.empty())
    {
        return why;
    }

    if (itself.kind != Entry::Kind::Folder)
    {
        return itself.kind == Entry::Kind::Link ? "link" : "not-folder";
    }

    WIN32_FIND_DATAW d;
    const HANDLE h = FindFirstFileExW(wide(Names::join(folder, "*")).c_str(), FindExInfoBasic, &d,
                                      FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);

    if (h == INVALID_HANDLE_VALUE)
    {
        const DWORD error = GetLastError();

        return error == ERROR_FILE_NOT_FOUND ? "" : code(error);
    }

    Take take = Take::Keep;
    do
    {
        const std::wstring name = d.cFileName;

        if (name == L"." || name == L"..")
        {
            continue;
        }

        const bool leads =
            (d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && IsReparseTagNameSurrogate(d.dwReserved0);
        Entry e;

        e.name = Text::fromWide(name.c_str());
        e.usable = Names::windowsPart(e.name);
        e.kind = leads                                           ? Entry::Kind::Link
                 : d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ? Entry::Kind::Folder
                                                                 : Entry::Kind::File;
        e.size = e.kind == Entry::Kind::File ? WindowsSource::whole(d.nFileSizeHigh, d.nFileSizeLow) : 0;
        e.changed = WindowsSource::millis(d.ftLastWriteTime);
        e.hidden = (d.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN) != 0;
        e.id.volume = itself.id.volume;

        Entry known;

        // which file it is only an open one tells, and only what Updraft has itself is asked for that
        if (e.kind == Entry::Kind::Folder && e.usable && look(Names::join(folder, e.name), &known).empty())
        {
            e.id = known.id;
        }

        take = sieve ? sieve(e) : Take::Keep;

        if (take == Take::Keep)
        {
            out->push_back(e);
        }
    } while (take != Take::Stop && FindNextFileW(h, &d));

    FindClose(h);
    return {};
}

std::vector<Entry::Id> WindowsDisk::way(const std::string& path) const
{
    std::vector<Entry::Id> ids;
    std::size_t slash = path.find('/');
    while (true)
    {
        const std::string part = slash == std::string::npos ? path : path.substr(0, slash + (ids.empty() ? 1 : 0));
        Entry e;

        if (!look(part, &e).empty())
        {
            return ids;
        }

        ids.push_back(e.id);

        if (slash == std::string::npos || slash + 1 >= path.size())
        {
            return ids;
        }

        slash = path.find('/', slash + 1);
    }
}

std::unique_ptr<Disk::Source> WindowsDisk::open(const std::string& path, std::string* why) const
{
    if (*why = barred(path); !why->empty())
    {
        return nullptr;
    }

    Opened file(CreateFileW(wide(path).c_str(), GENERIC_READ, kShare, nullptr, OPEN_EXISTING,
                            FILE_FLAG_SEQUENTIAL_SCAN | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    BY_HANDLE_FILE_INFORMATION info{};

    if (!file.ok() || !GetFileInformationByHandle(file.get(), &info))
    {
        *why = code(GetLastError());

        return nullptr;
    }

    FILE_ATTRIBUTE_TAG_INFO tag{};

    GetFileInformationByHandleEx(file.get(), FileAttributeTagInfo, &tag, sizeof tag);

    const bool leads =
        (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && IsReparseTagNameSurrogate(tag.ReparseTag);
    if (GetFileType(file.get()) != FILE_TYPE_DISK || (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || leads)
    {
        *why = leads ? "link" : "special";

        return nullptr;
    }

    HANDLE mine = INVALID_HANDLE_VALUE;

    DuplicateHandle(GetCurrentProcess(), file.get(), GetCurrentProcess(), &mine, 0, FALSE, DUPLICATE_SAME_ACCESS);
    return std::make_unique<WindowsSource>(mine, info);
}

std::unique_ptr<Disk::Sink> WindowsDisk::fill(const std::string& path, bool goOn, std::string* why)
{
    if (*why = barred(path); !why->empty())
    {
        return nullptr;
    }

    Entry there;
    const bool keeps = goOn && look(path, &there).empty() && there.kind == Entry::Kind::File;

    if (!keeps)
    {
        DeleteFileW(wide(path).c_str());
    }

    // whoever goes on reads what is there already, to check it
    const HANDLE h = CreateFileW(wide(path).c_str(), keeps ? FILE_APPEND_DATA | SYNCHRONIZE : GENERIC_WRITE,
                                 FILE_SHARE_READ, nullptr, keeps ? OPEN_EXISTING : CREATE_NEW,
                                 FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);

    if (h == INVALID_HANDLE_VALUE)
    {
        *why = code(GetLastError());

        return nullptr;
    }

    return std::make_unique<WindowsSink>(h, keeps ? there.size : 0);
}

std::string WindowsDisk::settle(const std::string& filled, const std::string& path, bool replace, std::int64_t changed,
                                const std::string& like)
{
    if (const std::string why = barred(filled) + barred(path); !why.empty())
    {
        return why;
    }

    Entry there;
    const bool exists = look(path, &there).empty();

    if (exists && (!replace || there.kind != Entry::Kind::File))
    {
        return "exists";
    }

    if (changed > 0)
    {
        const Opened file(CreateFileW(wide(filled).c_str(), FILE_WRITE_ATTRIBUTES, kShare, nullptr, OPEN_EXISTING,
                                      FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
        const std::uint64_t ticks = std::uint64_t(changed) * 10'000 + WindowsSource::kEpoch;
        const FILETIME when{ DWORD(ticks), DWORD(ticks >> 32) };
        if (!file.ok() || !SetFileTime(file.get(), nullptr, nullptr, &when))
        {
            return code(GetLastError());
        }
    }

    // who may use it: as the one before, as the one it is a copy of, or as its folder says
    if (!exists && !like.empty())
    {
        SetFileAttributesW(wide(filled).c_str(),
                           GetFileAttributesW(wide(like).c_str()) & (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_HIDDEN));
    }

    const bool done = exists ? ReplaceFileW(wide(path).c_str(), wide(filled).c_str(), nullptr,
                                            REPLACEFILE_IGNORE_MERGE_ERRORS, nullptr, nullptr) != 0
                             : MoveFileExW(wide(filled).c_str(), wide(path).c_str(), MOVEFILE_WRITE_THROUGH) != 0;

    return done ? "" : code(GetLastError());
}

std::string WindowsDisk::makeFolder(const std::string& path)
{
    if (const std::string why = barred(path); !why.empty())
    {
        return why;
    }

    return CreateDirectoryW(wide(path).c_str(), nullptr) ? "" : code(GetLastError());
}

std::string WindowsDisk::rename(const std::string& from, const std::string& to)
{
    if (const std::string why = barred(from) + barred(to); !why.empty())
    {
        return why;
    }

    return MoveFileExW(wide(from).c_str(), wide(to).c_str(), MOVEFILE_WRITE_THROUGH) ? "" : code(GetLastError());
}

std::string WindowsDisk::remove(const std::string& path)
{
    Entry e;
    if (const std::string why = look(path, &e); !why.empty())
    {
        return why;
    }

    const std::wstring name = wide(path);
    const DWORD attributes = GetFileAttributesW(name.c_str());

    if (attributes & FILE_ATTRIBUTE_READONLY)
    {
        SetFileAttributesW(name.c_str(), attributes & ~DWORD(FILE_ATTRIBUTE_READONLY));
    }

    // of a junction this takes away the junction
    const bool done =
        attributes & FILE_ATTRIBUTE_DIRECTORY ? RemoveDirectoryW(name.c_str()) : DeleteFileW(name.c_str());

    return done ? "" : code(GetLastError());
}

std::string WindowsDisk::fitting(const std::string& name) const
{
    return Names::windowsPart(name) ? name : Names::tame(name);
}

// As a browser does it: Windows asks before such a program runs.
void WindowsDisk::markForeign(const std::string& path)
{
    const Opened zone(CreateFileW((wide(path) + L":Zone.Identifier").c_str(), GENERIC_WRITE, kShare, nullptr,
                                  CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
    const std::string_view text = "[ZoneTransfer]\r\nZoneId=3\r\n";
    DWORD n = 0;
    if (zone.ok())
    {
        WriteFile(zone.get(), text.data(), DWORD(text.size()), &n, nullptr);
    }
}

std::int64_t WindowsDisk::freeBytes(const std::string& path) const
{
    return Fs::freeBytes(path);
}

std::string WindowsDisk::variable(const wchar_t* name, const char* otherwise)
{
    std::wstring value(1024, L'\0');
    const DWORD n = GetEnvironmentVariableW(name, value.data(), DWORD(value.size()));

    value.resize(n < value.size() ? n : 0);
    return value.empty() ? otherwise : Fs::utf8(std::filesystem::path(value));
}

std::vector<std::string> WindowsDisk::fixed() const
{
    const std::string windows = variable(L"SystemRoot", "C:/Windows");
    const std::string drive = variable(L"SystemDrive", "C:");
    return
    {
        windows, windows + "/System32", windows + "/System32/config", windows + "/SysWOW64", windows + "/WinSxS",
        variable(L"ProgramFiles", "C:/Program Files"), variable(L"ProgramFiles(x86)", "C:/Program Files (x86)"),
        variable(L"ProgramData", "C:/ProgramData"), drive + "/Users", drive + "/Boot", drive + "/bootmgr",
        drive + "/System Volume Information"
    };
}

std::vector<Entry> WindowsDisk::roots() const
{
    std::vector<Entry> out;

    const DWORD drives = GetLogicalDrives();
    for (int i = 0; i < 26; ++i)
    {
        const std::string path = std::string(1, char('A' + i)) + ":/";
        const UINT kind = drives & (1U << i) ? GetDriveTypeW(wide(path).c_str()) : DRIVE_NO_ROOT_DIR;

        if (kind == DRIVE_NO_ROOT_DIR || kind == DRIVE_UNKNOWN)
        {
            continue;
        }

        ULARGE_INTEGER size{};
        Entry e;

        // an empty floppy or CD drive is there, too
        e.size = kind != DRIVE_REMOVABLE && GetDiskFreeSpaceExW(wide(path).c_str(), nullptr, &size, nullptr)
                     ? size.QuadPart
                     : 0;
        e.name = path;
        e.kind = Entry::Kind::Volume;

        out.push_back(e);
    }

    return out;
}

} // namespace updraft::files
