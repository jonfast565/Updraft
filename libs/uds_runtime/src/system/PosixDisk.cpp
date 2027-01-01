#include "PosixDisk.h"
#include "../AtomicFile.h"
#include "updraft/base/Place.h"
#include "PosixSource.h"
#include "PosixAtomicFile.h"

#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/xattr.h>
#endif

namespace updraft::uds
{

using base::Place;

bool PosixDisk::setMode(const std::string& path, int mode) const
{
    if (!Place::guarded())
    {
        return ::chmod(path.c_str(), mode_t(mode & 07777)) == 0;
    }

    const Place at(path, Place::Missing::Fail, Place::LastLink::Follow);
    const int fd = at.openRead();

    if (fd < 0)
    {
        return false;
    }

    // A second name of a file elsewhere (/etc/shadow) can be planted without being a link: leave such a file alone.
    struct stat st{};
    const bool planted = ::fstat(fd, &st) != 0 || (S_ISREG(st.st_mode) && st.st_nlink > 1 && at.othersCanWrite());
    const bool ok = !planted && ::fchmod(fd, mode_t(mode & 07777)) == 0;

    ::close(fd);
    return ok;
}

bool PosixDisk::makePath(const std::string& dir) const
{
    return Place::makeFolder(dir, nullptr);
}

bool PosixDisk::removeEmptyDir(const std::string& dir) const
{
    const Place at(dir);

    return at.ok() && ::unlinkat(at.folder(), at.name(), AT_REMOVEDIR) == 0;
}

bool PosixDisk::renameOver(const std::string& from, const std::string& to, std::string* err) const
{
    const Place a(from);
    const Place place(to);

    if (!a.ok() || !place.ok())
    {
        return fail(err, a.ok() ? place.why() : a.why());
    }

    return ::renameat(a.folder(), a.name(), place.folder(), place.name()) == 0 || fail(err, AtomicFile::errnoText());
}

bool PosixDisk::removeFileOrLink(const std::string& path) const
{
    const Place at(path);

    struct stat st{};
    if (!at.look(&st) || !(S_ISLNK(st.st_mode) || S_ISREG(st.st_mode)))
    {
        return false;
    }

    return ::unlinkat(at.folder(), at.name(), 0) == 0;
}

bool PosixDisk::copy(const std::string& from, const std::string& to, bool rootOwned, std::string* err) const
{
    const auto failed = [&](const std::string& why)
    {
        return fail(err, "cannot copy " + from + " to " + to + ": " + why);
    };

    PosixSource in(from);

    if (!in.why().empty())
    {
        return failed(in.why());
    }

    if (const std::string doubt = rootOwned ? in.doubtAbout(from) : std::string(); !doubt.empty())
    {
        return failed(doubt);
    }

    if (!S_ISREG(in.status().st_mode))
    {
        return failed("not a file");
    }

    if (!Files::ensureParent(to, err))
    {
        return false;
    }

    PosixAtomicFile out(to, AtomicFile::Link::Replace);

    if (!out.isOpen())
    {
        return failed(out.why());
    }

    std::string buf(std::size_t(1) << 20, '\0');
    std::ptrdiff_t n = 0;

    while ((n = in.read(buf.data(), buf.size())) > 0)
    {
        if (!out.write(std::string_view(buf.data(), std::size_t(n))))
        {
            return failed(out.why());
        }
    }

    if (n < 0)
    {
        return failed("it can't be read");
    }

    out.setMode(Place::copiedMode(in.status()));
    return out.commit() || failed(out.why());
}

bool PosixDisk::syncFile(const std::string& path, std::string* err) const
{
    const auto syncFd = [](const std::string& p, bool full)
    {
        const int fd = ::open(p.c_str(), O_RDONLY | O_CLOEXEC);

        if (fd < 0)
        {
            return false;
        }

#ifdef __APPLE__
        // plain fsync() on macOS does not reach the platter/NAND; F_FULLFSYNC does
        const bool ok = full ? ::fcntl(fd, F_FULLFSYNC) == 0 || ::fsync(fd) == 0 : ::fsync(fd) == 0;
#else
        (void)full;

        const bool ok = ::fsync(fd) == 0;
#endif

        ::close(fd);
        return ok;
    };

    if (!syncFd(path, true))
    {
        return fail(err, "cannot sync " + path);
    }

    syncFd(Files::absoluteFolderOf(path), false); // best effort: make the directory entry durable too
    return true;
}

std::vector<std::string> PosixDisk::list(const std::string& dir, bool* ok) const
{
    return Place::list(dir, ok);
}

std::string PosixDisk::readLink(const std::string& path) const
{
    std::string buf(4096, '\0');
    const ssize_t n = ::readlink(path.c_str(), buf.data(), buf.size());

    return n > 0 ? buf.substr(0, std::size_t(n)) : std::string();
}

bool PosixDisk::makeSymlink(const std::string& target, const std::string& linkPath, std::string* err) const
{
    const Place at(linkPath);
    if (at.ok() && ::symlinkat(target.c_str(), at.folder(), at.name()) == 0)
    {
        return true;
    }

    return fail(err, "cannot create symlink " + linkPath + " -> " + target);
}

bool PosixDisk::rightsOf(const std::string& path, Files::Rights* out, std::string* err) const
{
    const Place at(path);
    struct stat st{};

    if (!at.look(&st))
    {
        return fail(err, at.ok() ? AtomicFile::errnoText() : at.why());
    }

    if (!S_ISREG(st.st_mode))
    {
        return fail(err, path + " is no file");
    }

    *out =
    {
        Place::copiedMode(st),
        std::int64_t(st.st_uid),
        std::int64_t(st.st_gid),
        {}
    };

#ifdef __linux__
    const int fd = at.openRead();
    char label[512];
    const ssize_t n = fd >= 0 ? ::fgetxattr(fd, kLabel, label, sizeof label) : -1;

    if (n > 0)
    {
        out->label.assign(label, std::size_t(n));
    }

    if (fd >= 0)
    {
        ::close(fd);
    }
#endif

    return true;
}

bool PosixDisk::shareFolder(const std::string& dir, std::string* err) const
{
    return setMode(dir, 0755) || fail(err, "cannot set the permissions of " + dir);
}

bool PosixDisk::removeFolder(const std::string& dir, std::string*) const
{
    emptyAndRemove(dir);
    return true; // whoever asked looks at what is left
}

// Whatever is at `path`, a link never followed. Goes on after a failure: what is left shows at the end.
void PosixDisk::emptyAndRemove(const std::string& path) const
{
    const Place at(path);
    struct stat st{};

    if (!at.look(&st))
    {
        return;
    }

    if (!S_ISDIR(st.st_mode))
    {
        ::unlinkat(at.folder(), at.name(), 0);
        return;
    }

    if ((st.st_mode & 0700) != 0700)
    {
        setMode(path, int(st.st_mode & 07777) | 0700);
    }

    bool ok = false;
    for (const std::string& name : Place::list(path, &ok))
    {
        emptyAndRemove(path + "/" + name);
    }

    ::unlinkat(at.folder(), at.name(), AT_REMOVEDIR);
}

std::unique_ptr<FileSource> PosixDisk::source(const std::string& path) const
{
    return std::make_unique<PosixSource>(path);
}

} // namespace updraft::uds
