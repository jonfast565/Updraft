#include "MacOSXDisks.h"

#include "DiskFile.h"

#include <cerrno>
#include <climits>
#include <cstdio>
#include <dirent.h>
#include <fcntl.h>
#include <sys/mount.h>
#include <sys/param.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

namespace updraft::macosx
{

using Kind = files::Entry::Kind;

std::string MacOSXDisks::code(int error)
{
    switch (error)
    {
    case 0:
        return {};
    case ENOENT:
        return "gone";
    case ENOTDIR:
        return "not-folder";
    case EEXIST:
        return "exists";
    case ENOTEMPTY:
        return "not-empty";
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
    case EBUSY:
        return "in-use";
    case ENAMETOOLONG:
    case EINVAL:
        return "name";
    default:
        return "failed";
    }
}

legacy::DiskCalls::Thing MacOSXDisks::thing(const struct stat& st, const std::string& path, const std::string& name)
{
    Thing out;

    out.name = name;
    out.kind = S_ISREG(st.st_mode)   ? Kind::File
               : S_ISDIR(st.st_mode) ? Kind::Folder
               : S_ISLNK(st.st_mode) ? Kind::Link
                                     : Kind::Other;
    out.size = out.kind == Kind::File ? std::uint64_t(st.st_size) : 0;
    out.changed = std::int64_t(st.st_mtime) * 1000;
    out.hidden = name.starts_with(".") || (st.st_flags & UF_HIDDEN) != 0;
    out.id = { std::uint64_t(st.st_dev), std::uint64_t(st.st_ino) };

    if (out.kind == Kind::Link)
    {
        char target[PATH_MAX];
        const ssize_t n = readlink(path.c_str(), target, sizeof target);

        out.target = n > 0 ? std::string(target, std::size_t(n)) : std::string();
    }

    return out;
}

legacy::DiskCalls::Thing MacOSXDisks::root()
{
    struct statfs info;
    Thing out;

    out.name = "/";
    out.kind = Kind::Volume;
    out.size = statfs("/", &info) == 0 ? std::uint64_t(info.f_blocks) * info.f_bsize : 0;

    return out;
}

std::string MacOSXDisks::walk(const std::string& folder, const Each& each) const
{
    DIR* dir = opendir(folder.c_str());

    if (!dir)
    {
        return code(errno);
    }

    bool on = true;
    while (const dirent* one = on ? readdir(dir) : nullptr)
    {
        const std::string name = one->d_name;
        const std::string path = (folder == "/" ? folder : folder + "/") + name;
        struct stat st;
        if (name != "." && name != ".." && lstat(path.c_str(), &st) == 0)
        {
            on = each(thing(st, path, name));
        }
    }

    closedir(dir);
    return {};
}

std::string MacOSXDisks::look(const std::string& path, Thing* out) const
{
    struct stat st;

    if (lstat(path.c_str(), &st) != 0)
    {
        return code(errno);
    }

    *out = thing(st, path, path.substr(path.rfind('/') + 1));

    return {};
}

std::unique_ptr<legacy::Stream> MacOSXDisks::stream(int fd, const char* how, std::uint64_t from, std::string* why)
{
    struct stat st;
    std::FILE* const file = fd >= 0 && fstat(fd, &st) == 0 && S_ISREG(st.st_mode) ? fdopen(fd, how) : nullptr;

    if (file && fseeko(file, off_t(from), SEEK_SET) == 0)
    {
        return std::make_unique<DiskFile>(file);
    }

    *why = fd < 0 ? code(errno) : "special";

    if (file)
    {
        std::fclose(file);
    }
    else if (fd >= 0)
    {
        close(fd);
    }

    return nullptr;
}

// Not blocking: a pipe could have taken the file's place since it was looked at.
std::unique_ptr<legacy::Stream> MacOSXDisks::read(const std::string& path, std::uint64_t from, std::string* why) const
{
    return stream(::open(path.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK), "rb", from, why);
}

std::unique_ptr<legacy::Stream> MacOSXDisks::append(const std::string& path, std::string* why)
{
    struct stat st;
    const bool there = lstat(path.c_str(), &st) == 0;
    const int fd = ::open(path.c_str(), O_WRONLY | O_NOFOLLOW | O_NONBLOCK | O_APPEND | (there ? 0 : O_CREAT | O_EXCL),
                          S_IRUSR | S_IWUSR);

    return stream(fd, "ab", there ? std::uint64_t(st.st_size) : 0, why);
}

std::string MacOSXDisks::makeFolder(const std::string& path)
{
    return code(mkdir(path.c_str(), 0755) == 0 ? 0 : errno);
}

std::string MacOSXDisks::rename(const std::string& from, const std::string& to)
{
    return code(::rename(from.c_str(), to.c_str()) == 0 ? 0 : errno);
}

std::string MacOSXDisks::remove(const std::string& path)
{
    struct stat st;

    if (lstat(path.c_str(), &st) != 0)
    {
        return code(errno);
    }

    return code((S_ISDIR(st.st_mode) ? rmdir(path.c_str()) : unlink(path.c_str())) == 0 ? 0 : errno);
}

std::int64_t MacOSXDisks::freeBytes(const std::string& path) const
{
    struct statfs info;

    return statfs(path.c_str(), &info) == 0 ? std::int64_t(info.f_bavail) * std::int64_t(info.f_bsize) : -1;
}

void MacOSXDisks::date(const std::string& path, std::int64_t changed)
{
    timeval times[2];

    times[0].tv_sec = times[1].tv_sec = time_t(changed / 1000);
    times[0].tv_usec = times[1].tv_usec = suseconds_t(changed % 1000 * 1000);

    utimes(path.c_str(), times);
}

// Never the right to act as its owner, and only its owner's rights where that one could not be kept.
void MacOSXDisks::adopt(const std::string& from, const std::string& to)
{
    struct stat st;

    if (lstat(from.c_str(), &st) != 0 || !S_ISREG(st.st_mode))
    {
        return;
    }

    const bool owned = lchown(to.c_str(), st.st_uid, st.st_gid) == 0;

    chmod(to.c_str(), st.st_mode & (owned ? 0777 : 0700));
}

void MacOSXDisks::open(const std::string& path)
{
    chmod(path.c_str(), 0644);
}

std::string MacOSXDisks::rights(const std::string& path) const
{
    struct stat st;

    if (lstat(path.c_str(), &st) != 0)
    {
        return {};
    }

    std::string out;

    for (int bit = 8; bit >= 0; --bit)
    {
        out += (st.st_mode >> bit & 1) != 0 ? "xwr"[bit % 3] : '-';
    }

    return out;
}

std::vector<std::string> MacOSXDisks::fixed() const
{
    return
    {
        "/Applications", "/Library", "/Network", "/System", "/Users", "/Volumes", "/bin", "/cores", "/dev", "/etc",
        "/private", "/private/etc", "/private/tmp", "/private/var", "/sbin", "/tmp", "/usr", "/var"
    };
}

} // namespace updraft::macosx
