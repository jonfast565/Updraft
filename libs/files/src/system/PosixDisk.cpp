#include "PosixDisk.h"

#include "PosixSink.h"
#include "PosixSource.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/files/Names.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstring>
#include <cstdio>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <grp.h>
#include <pwd.h>
#include <unistd.h>

namespace updraft::files
{

using base::Fs;
using base::Place;
using base::Text;

namespace
{

constexpr int kFolder = O_RDONLY | O_DIRECTORY | O_CLOEXEC;

}

std::string PosixDisk::code(int error)
{
    switch (error)
    {
    case ENOENT:
        return "gone";
    case EEXIST:
        return "exists";
    case ENOTEMPTY:
        return "not-empty";
    case ENOTDIR:
        return "not-folder";
    case EACCES:
    case EPERM:
    case EROFS:
        return "permission";
    case ELOOP:
        return "link";
    case EXDEV:
        return "volume";
    case ENOSPC:
    case EDQUOT:
        return "full";
    default:
        return "failed";
    }
}

std::string PosixDisk::placed(const At& at)
{
    if (at.ok())
    {
        return {};
    }

    const int error = at.error();

    return error == ENOENT || error == EACCES || error == EPERM ? code(error) : "link";
}

Entry PosixDisk::entry(int folder, const char* at, const std::string& name, const struct stat& st) const
{
    Entry e;
    e.name = Text::sanitizeUtf8(name);
    e.usable = e.name == name && Names::part(name);
    e.kind = S_ISREG(st.st_mode)   ? Entry::Kind::File
             : S_ISDIR(st.st_mode) ? Entry::Kind::Folder
             : S_ISLNK(st.st_mode) ? Entry::Kind::Link
                                   : Entry::Kind::Other;
    e.size = e.kind == Entry::Kind::File ? std::uint64_t(st.st_size) : 0;
    e.changed = PosixSource::millis(st);
    e.hidden = name.starts_with('.') || isHidden(st);
    e.id = { std::uint64_t(st.st_dev), std::uint64_t(st.st_ino) };

    if (e.kind == Entry::Kind::Link)
    {
        std::array<char, 4096> to{};
        const ssize_t n = ::readlinkat(folder, at, to.data(), to.size());

        e.target = Text::sanitizeUtf8(std::string_view(to.data(), n > 0 ? std::size_t(n) : 0));
    }

    return e;
}

std::string PosixDisk::look(const std::string& path, Entry* out) const
{
    const At at(path, At::Missing::Fail, At::LastLink::Keep, m_care);

    if (const std::string why = placed(at); !why.empty())
    {
        return why;
    }

    struct stat st{};

    if (!at.look(&st))
    {
        return code(errno);
    }

    *out = entry(at.folder(), at.name(), Names::last(path), st);
    out->usable = out->usable || path == "/";

    return {};
}

std::int64_t PosixDisk::madeAt(int, const char*, const struct stat&) const
{
    return 0;
}

std::string PosixDisk::rightsOf(unsigned mode)
{
    static constexpr std::string_view kLetters = "rwxrwxrwx";
    std::string out(kLetters);

    for (std::size_t i = 0; i < out.size(); ++i)
    {
        out[i] = mode & (0400U >> i) ? kLetters[i] : '-';
    }

    // as `ls` shows who it runs as, and that only owners delete in a folder
    out[2] = !(mode & S_ISUID) ? out[2] : mode & S_IXUSR ? 's' : 'S';
    out[5] = !(mode & S_ISGID) ? out[5] : mode & S_IXGRP ? 's' : 'S';
    out[8] = !(mode & S_ISVTX) ? out[8] : mode & S_IXOTH ? 't' : 'T';

    return out;
}

std::string PosixDisk::inspect(const std::string& path, Entry* out, Facts* facts) const
{
    const At at(path, At::Missing::Fail, At::LastLink::Keep, m_care);

    if (const std::string why = placed(at); !why.empty())
    {
        return why;
    }

    struct stat st{};

    if (!at.look(&st))
    {
        return code(errno);
    }

    *out = entry(at.folder(), at.name(), Names::last(path), st);
    out->usable = out->usable || path == "/";

    std::array<char, 16384> room{};
    passwd user{};
    group many{};
    passwd* owner = nullptr;
    group* theirs = nullptr;

    ::getpwuid_r(st.st_uid, &user, room.data(), room.size(), &owner);
    facts->owner = Text::sanitizeUtf8(owner ? owner->pw_name : std::to_string(st.st_uid));
    ::getgrgid_r(st.st_gid, &many, room.data(), room.size(), &theirs);
    facts->group = Text::sanitizeUtf8(theirs ? theirs->gr_name : std::to_string(st.st_gid));
    facts->rights = rightsOf(unsigned(st.st_mode));
    facts->made = madeAt(at.folder(), at.name(), st);
    facts->used = std::int64_t(st.st_atime) * 1000;
    facts->names = std::uint32_t(st.st_nlink);

    return {};
}

std::string PosixDisk::list(const std::string& folder, std::vector<Entry>* out, const Sieve& sieve) const
{
    const At at(folder, At::Missing::Fail, At::LastLink::Follow, m_care);

    if (const std::string why = placed(at); !why.empty())
    {
        return why;
    }

    const int fd = ::openat(at.folder(), at.name(), kFolder | O_NOFOLLOW);
    DIR* dir = fd < 0 ? nullptr : ::fdopendir(fd);

    if (!dir)
    {
        const int error = errno;

        if (fd >= 0)
        {
            ::close(fd);
        }

        return code(error);
    }

    Take take = Take::Keep;
    while (const dirent* one = take != Take::Stop ? ::readdir(dir) : nullptr)
    {
        const std::string name = one->d_name;
        struct stat st{};

        if (name == "." || name == ".." || ::fstatat(fd, name.c_str(), &st, AT_SYMLINK_NOFOLLOW) != 0)
        {
            continue;
        }

        Entry e = entry(fd, name.c_str(), name, st);

        take = sieve ? sieve(e) : Take::Keep;

        if (take == Take::Keep)
        {
            out->push_back(std::move(e));
        }
    }

    ::closedir(dir);
    return {};
}

std::vector<Entry::Id> PosixDisk::way(const std::string& path) const
{
    std::vector<Entry::Id> ids;

    std::size_t slash = 0;
    while (slash != std::string::npos)
    {
        slash = path.find('/', slash + 1);

        const std::string part = slash == std::string::npos ? path : path.substr(0, slash);
        const At at(part, At::Missing::Fail, At::LastLink::Follow, m_care);
        struct stat st{};

        if (!at.look(&st))
        {
            break;
        }

        ids.push_back({ std::uint64_t(st.st_dev), std::uint64_t(st.st_ino) });
    }

    return ids;
}

std::unique_ptr<Disk::Source> PosixDisk::open(const std::string& path, std::string* why) const
{
    const At at(path, At::Missing::Fail, At::LastLink::Keep, m_care);

    if (*why = placed(at); !why->empty())
    {
        return nullptr;
    }

    struct stat st{};
    const int fd = at.openRead();

    if (fd < 0)
    {
        *why = code(errno);

        return nullptr;
    }

    // In somebody else's folder a second name for a file can have been put there, for whoever may read more.
    const bool good = ::fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && !isMadeUp(fd);
    const bool second = Place::guarded() && at.othersCanWrite() && st.st_nlink > 1;
    if (!good || second)
    {
        ::close(fd);

        *why = good ? "link" : "special";

        return nullptr;
    }

    return std::make_unique<PosixSource>(fd, st);
}

std::unique_ptr<Disk::Sink> PosixDisk::fill(const std::string& path, bool goOn, std::string* why)
{
    const At at(path, At::Missing::Fail, At::LastLink::Keep, m_care);

    if (*why = placed(at); !why->empty())
    {
        return nullptr;
    }

    struct stat st{};
    int fd = goOn ? ::openat(at.folder(), at.name(), O_WRONLY | O_APPEND | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK) : -1;
    const bool ours = fd >= 0 && ::fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_uid == ::geteuid() &&
                      st.st_nlink == 1 && (st.st_mode & 077) == 0;

    if (fd >= 0 && !ours)
    {
        ::close(fd);
        fd = -1;
    }

    if (fd < 0)
    {
        ::unlinkat(at.folder(), at.name(), 0);
        fd = ::openat(at.folder(), at.name(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
    }

    if (fd < 0)
    {
        *why = code(errno);

        return nullptr;
    }

    return std::make_unique<PosixSink>(fd, ours ? std::uint64_t(st.st_size) : 0);
}

std::string PosixDisk::take(const At& from, const At& to, bool replace)
{
    if (replace)
    {
        return ::renameat(from.folder(), from.name(), to.folder(), to.name()) == 0 ? "" : code(errno);
    }

    // a second name and then not the first one: nothing that appears there meanwhile is lost
    if (::linkat(from.folder(), from.name(), to.folder(), to.name(), 0) == 0)
    {
        ::unlinkat(from.folder(), from.name(), 0);
        return {};
    }

    const int error = errno;

    struct stat st{};
    if (error == EEXIST || to.look(&st))
    {
        return "exists";
    }

    const bool lacksLinks =
        error == EPERM || error == ENOTSUP || error == EOPNOTSUPP || error == ENOSYS || error == EMLINK;

    return lacksLinks ? take(from, to, true) : code(error);
}

std::string PosixDisk::settle(const std::string& filled, const std::string& path, bool replace, std::int64_t changed,
                              const std::string& like)
{
    const At from(filled, At::Missing::Fail, At::LastLink::Keep, m_care);
    const At to(path, At::Missing::Fail, At::LastLink::Keep, m_care);
    const At model(like.empty() ? path : like, At::Missing::Fail, At::LastLink::Keep, m_care);

    if (const std::string why = placed(from) + placed(to); !why.empty())
    {
        return why;
    }

    const int fd = ::openat(from.folder(), from.name(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);

    if (fd < 0)
    {
        return code(errno);
    }

    struct stat st{};
    const bool there = to.look(&st);

    if (there && !S_ISREG(st.st_mode))
    {
        ::close(fd);
        return "exists";
    }

    const bool known = there || (!like.empty() && model.look(&st));
    const bool owned = !known || st.st_uid == ::geteuid() || ::fchown(fd, st.st_uid, st.st_gid) == 0;

    // never the right to act as its owner, and only its owner's rights where that one could not be kept
    const mode_t mode = !known ? 0644 : st.st_mode & (owned ? 0777 : 0700);
    bool good = ::fchmod(fd, mode) == 0;

    if (changed > 0)
    {
        timespec when{};
        when.tv_sec = time_t(changed / 1000);
        when.tv_nsec = long(changed % 1000) * 1'000'000;

        const std::array<timespec, 2> times{ when, when };

        good = ::futimens(fd, times.data()) == 0 && good;
    }

    ::close(fd);
    return good ? take(from, to, replace) : "failed";
}

std::string PosixDisk::makeFolder(const std::string& path)
{
    const At at(path, At::Missing::Fail, At::LastLink::Keep, m_care);

    if (const std::string why = placed(at); !why.empty())
    {
        return why;
    }

    return ::mkdirat(at.folder(), at.name(), 0755) == 0 ? "" : code(errno);
}

std::string PosixDisk::rename(const std::string& from, const std::string& to)
{
    const At a(from, At::Missing::Fail, At::LastLink::Keep, m_care);
    const At b(to, At::Missing::Fail, At::LastLink::Keep, m_care);

    if (const std::string why = placed(a) + placed(b); !why.empty())
    {
        return why;
    }

    struct stat before{};
    struct stat there{};

    if (!a.look(&before))
    {
        return code(errno);
    }

    // "a" to "A" on a disk where both are one
    const bool same = b.look(&there) && there.st_dev == before.st_dev && there.st_ino == before.st_ino;

    if (!same && b.look(&there))
    {
        return "exists";
    }

    if (!same && S_ISREG(before.st_mode))
    {
        return take(a, b, false);
    }

    const int done = same ? ::renameat(a.folder(), a.name(), b.folder(), b.name())
                          : renameNew(a.folder(), a.name(), b.folder(), b.name());

    return done == 0 ? "" : code(errno);
}

std::string PosixDisk::remove(const std::string& path)
{
    const At at(path, At::Missing::Fail, At::LastLink::Keep, m_care);

    if (const std::string why = placed(at); !why.empty())
    {
        return why;
    }

    struct stat st{};

    if (!at.look(&st))
    {
        return code(errno);
    }

    return ::unlinkat(at.folder(), at.name(), S_ISDIR(st.st_mode) ? AT_REMOVEDIR : 0) == 0 ? "" : code(errno);
}

std::int64_t PosixDisk::freeBytes(const std::string& path) const
{
    return Fs::freeBytes(path);
}

// Where disks are folders in one folder: those that aren't the one it is on itself.
std::vector<std::string> PosixDisk::mountedIn(const std::string& folder) const
{
    std::vector<std::string> paths;
    std::vector<Entry> entries;
    Entry root;

    look("/", &root);
    list(folder, &entries, {});

    for (const Entry& e : entries)
    {
        if (e.kind == Entry::Kind::Folder && e.id.volume != root.id.volume)
        {
            paths.push_back(Names::join(folder, e.name));
        }
    }

    return paths;
}

int PosixDisk::renameNew(int from, const char* name, int to, const char* newName) const
{
    return ::renameat(from, name, to, newName); // over an empty folder at the most
}

std::vector<Entry> PosixDisk::roots() const
{
    std::vector<std::string> paths = volumes();
    std::vector<Entry> out;

    paths.insert(paths.begin(), "/");

    for (const std::string& path : paths)
    {
        struct statvfs fs{};
        Entry e;

        e.name = path;
        e.kind = Entry::Kind::Volume;
        e.usable = Names::absolute(path);
        e.size = ::statvfs(path.c_str(), &fs) == 0 ? std::uint64_t(fs.f_blocks) * fs.f_frsize : 0;

        out.push_back(e);
    }

    return out;
}

} // namespace updraft::files
