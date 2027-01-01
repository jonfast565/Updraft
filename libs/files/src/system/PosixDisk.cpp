#include "PosixDisk.h"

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
#include <unistd.h>
#include <utility>

#ifdef __linux__
#include <sys/vfs.h>
#endif

namespace updraft::files
{

using base::Fs;
using base::Place;
using base::Text;

namespace
{

constexpr auto kCare = Place::Care::Always;
constexpr int kFolder = O_RDONLY | O_DIRECTORY | O_CLOEXEC;

std::int64_t millis(const struct stat& st)
{
#ifdef __APPLE__
    const auto& t = st.st_mtimespec;
#else
    const auto& t = st.st_mtim;
#endif

    return std::int64_t(t.tv_sec) * 1000 + t.tv_nsec / 1'000'000;
}

// What only looks like files: the kernel answers, and some of it acts when it is read.
bool isMadeUp([[maybe_unused]] int fd)
{
#ifdef __linux__
    static constexpr std::array<unsigned long, 10> kKinds{ 0x9fa0,     0x62656572, 0x64626720, 0x74726163, 0x27e0eb,
                                                           0x63677270, 0x73636673, 0xde5e81e4, 0xcafe4a11, 0x6165676c };
    struct statfs fs{};

    return ::fstatfs(fd, &fs) != 0 || std::ranges::find(kKinds, static_cast<unsigned long>(fs.f_type)) != kKinds.end();
#else
    return false;
#endif
}

// An open file, read at any place.
class PosixSource : public Disk::Source
{
public:
    PosixSource(int fd, const struct stat& st)
        : m_fd(fd),
          m_size(std::uint64_t(st.st_size)),
          m_changed(millis(st))
    {}

    ~PosixSource() override { ::close(m_fd); }

    std::uint64_t size() const override { return m_size; }

    std::int64_t changed() const override { return m_changed; }

    bool read(std::uint64_t at, std::size_t most, std::string* out) override
    {
        out->resize(most);

        const ssize_t n = ::pread(m_fd, out->data(), most, off_t(at));

        out->resize(n > 0 ? std::size_t(n) : 0);
        return n >= 0;
    }

private:
    int m_fd;
    std::uint64_t m_size;
    std::int64_t m_changed;
};

// A file that is being filled.
class PosixSink : public Disk::Sink
{
public:
    PosixSink(int fd, std::uint64_t size)
        : m_fd(fd),
          m_size(size)
    {}

    ~PosixSink() override { close(); }

    std::uint64_t size() const override { return m_size; }

    bool write(std::string_view bytes) override
    {
        while (!bytes.empty())
        {
            const ssize_t n = ::write(m_fd, bytes.data(), bytes.size());

            if (n < 0 && errno == EINTR)
            {
                continue;
            }

            if (n <= 0)
            {
                return false;
            }

            m_size += std::uint64_t(n);
            bytes.remove_prefix(std::size_t(n));
        }

        return true;
    }

    bool close() override
    {
        if (m_fd < 0)
        {
            return true;
        }

        const bool kept = ::fsync(m_fd) == 0;

        return ::close(std::exchange(m_fd, -1)) == 0 && kept;
    }

private:
    int m_fd;
    std::uint64_t m_size;
};

} // namespace

std::unique_ptr<Disk> Disk::here()
{
    return std::make_unique<PosixDisk>();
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

Entry PosixDisk::entry(int folder, const std::string& name, const struct stat& st)
{
    Entry e;
    e.name = Text::sanitizeUtf8(name);
    e.usable = e.name == name && Names::part(name);
    e.kind = S_ISREG(st.st_mode)   ? Entry::Kind::File
             : S_ISDIR(st.st_mode) ? Entry::Kind::Folder
             : S_ISLNK(st.st_mode) ? Entry::Kind::Link
                                   : Entry::Kind::Other;
    e.size = e.kind == Entry::Kind::File ? std::uint64_t(st.st_size) : 0;
    e.changed = millis(st);
    e.hidden = name.starts_with('.');
    e.id = { std::uint64_t(st.st_dev), std::uint64_t(st.st_ino) };
#ifdef __APPLE__
    e.hidden = e.hidden || (st.st_flags & UF_HIDDEN) != 0;
#endif

    if (e.kind == Entry::Kind::Link)
    {
        std::array<char, 4096> to{};
        const ssize_t n = ::readlinkat(folder, name.c_str(), to.data(), to.size());

        e.target = Text::sanitizeUtf8(std::string_view(to.data(), n > 0 ? std::size_t(n) : 0));
    }

    return e;
}

std::string PosixDisk::look(const std::string& path, Entry* out) const
{
    const At at(path, At::Missing::Fail, At::LastLink::Keep, kCare);

    if (const std::string why = placed(at); !why.empty())
    {
        return why;
    }

    struct stat st{};

    if (!at.look(&st))
    {
        return code(errno);
    }

    *out = entry(at.folder(), at.name(), st);
    out->name = Names::last(path);
    return {};
}

std::string PosixDisk::list(const std::string& folder, std::vector<Entry>* out) const
{
    const At at(folder, At::Missing::Fail, At::LastLink::Follow, kCare);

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

    while (const dirent* one = ::readdir(dir))
    {
        const std::string name = one->d_name;
        struct stat st{};

        if (name != "." && name != ".." && ::fstatat(fd, name.c_str(), &st, AT_SYMLINK_NOFOLLOW) == 0)
        {
            out->push_back(entry(fd, name, st));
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
        const At at(part, At::Missing::Fail, At::LastLink::Follow, kCare);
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
    const At at(path, At::Missing::Fail, At::LastLink::Keep, kCare);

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
    const At at(path, At::Missing::Fail, At::LastLink::Keep, kCare);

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

    const bool lacksLinks = error == EPERM || error == ENOTSUP || error == EOPNOTSUPP || error == ENOSYS || error == EMLINK;

    return lacksLinks ? take(from, to, true) : code(error);
}

std::string PosixDisk::settle(const std::string& filled, const std::string& path, bool replace, std::int64_t changed,
                              const std::string& like)
{
    const At from(filled, At::Missing::Fail, At::LastLink::Keep, kCare);
    const At to(path, At::Missing::Fail, At::LastLink::Keep, kCare);
    const At model(like.empty() ? path : like, At::Missing::Fail, At::LastLink::Keep, kCare);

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
    const At at(path, At::Missing::Fail, At::LastLink::Keep, kCare);

    if (const std::string why = placed(at); !why.empty())
    {
        return why;
    }

    return ::mkdirat(at.folder(), at.name(), 0755) == 0 ? "" : code(errno);
}

std::string PosixDisk::rename(const std::string& from, const std::string& to)
{
    const At a(from, At::Missing::Fail, At::LastLink::Keep, kCare);
    const At b(to, At::Missing::Fail, At::LastLink::Keep, kCare);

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

#ifdef __APPLE__
    const int done = same ? ::renameat(a.folder(), a.name(), b.folder(), b.name())
                          : ::renameatx_np(a.folder(), a.name(), b.folder(), b.name(), RENAME_EXCL);
#else
    const int done = ::renameat(a.folder(), a.name(), b.folder(), b.name()); // over an empty folder at the most
#endif

    return done == 0 ? "" : code(errno);
}

std::string PosixDisk::remove(const std::string& path)
{
    const At at(path, At::Missing::Fail, At::LastLink::Keep, kCare);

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

std::vector<std::string> PosixDisk::fixed() const
{
#ifdef __APPLE__
    return { "/Applications", "/Library", "/System", "/Users", "/Volumes", "/bin", "/dev", "/private/etc",
             "/private/tmp", "/private/var", "/sbin", "/usr/bin", "/usr/lib", "/usr/libexec", "/usr/local", "/usr/sbin",
             "/usr/share", "/Library/LaunchDaemons", "/Library/Preferences", "/etc", "/var", "/tmp" };
#elif defined(__HAIKU__)
    return { "/boot/home", "/boot/system", "/boot/trash" };
#else
    return { "/bin", "/boot", "/dev", "/etc", "/home", "/lib", "/lib64", "/media", "/mnt", "/opt", "/proc", "/root",
             "/run", "/sbin", "/srv", "/sys", "/tmp", "/usr/bin", "/usr/lib", "/usr/lib64", "/usr/libexec",
             "/usr/local", "/usr/sbin", "/usr/share", "/var/lib", "/var/log", "/var/tmp" };
#endif
}

bool PosixDisk::sameLetters() const
{
#ifdef __APPLE__
    return true;
#else
    return false;
#endif
}

std::vector<std::string> PosixDisk::volumes()
{
    std::vector<std::string> paths;

#ifdef __linux__
    // real disks only, and none twice: a container or a snap shows the same one in many places
    const std::string mounts = Fs::readFile("/proc/self/mounts", 1024 * 1024).value_or("");
    std::vector<std::string> devices;

    for (const std::string& line : Text::split(mounts, '\n'))
    {
        const auto parts = Text::split(line, ' ');
        const bool real = parts.size() > 2 && (parts[0].starts_with("/dev/") || parts[2].starts_with("nfs") ||
                                               parts[2] == "cifs" || parts[2] == "zfs" || parts[2] == "btrfs");

        if (real && parts[1] != "/" && parts[2] != "squashfs" &&
            std::ranges::find(devices, parts[0]) == devices.end())
        {
            devices.push_back(parts[0]);
            paths.push_back(Text::replaceAll(parts[1], "\\040", " "));
        }
    }
#else
#ifdef __HAIKU__
    const std::string folder = "/";
#else
    const std::string folder = "/Volumes";
#endif

    std::vector<Entry> entries;
    Entry root;

    PosixDisk().look("/", &root);
    PosixDisk().list(folder, &entries);

    for (const Entry& e : entries)
    {
        if (e.kind == Entry::Kind::Folder && e.id.volume != root.id.volume)
        {
            paths.push_back(Names::join(folder, e.name));
        }
    }
#endif

    return paths;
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
