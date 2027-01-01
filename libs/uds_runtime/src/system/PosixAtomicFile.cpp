#include "PosixAtomicFile.h"
#include "PosixDisk.h"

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

PosixAtomicFile::PosixAtomicFile(const std::string& path, Link link)
    : AtomicFile(path, link),
      m_at(m_final, Place::Missing::Fail, link == Link::Replace ? Place::LastLink::Keep : Place::LastLink::Follow)
{
    if (!m_at.ok())
    {
        m_why = m_at.why();
        return;
    }

    m_temp = m_at.name() + tempSuffix();

    struct stat st{};

    m_there = ::fstatat(m_at.folder(), m_at.name(), &st, 0) == 0;
    m_mode = m_there ? Place::copiedMode(st) : umaskMode();
    m_fd = ::openat(m_at.folder(), m_temp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    m_open = m_fd >= 0;

    if (!m_open)
    {
        m_why = errnoText();
    }
}

PosixAtomicFile::~PosixAtomicFile()
{
    cancel();
}

int PosixAtomicFile::umaskMode()
{
    const mode_t m = ::umask(0);

    ::umask(m);
    return 0666 & ~int(m);
}

bool PosixAtomicFile::replacesReadOnly() const
{
    return m_there && ::faccessat(m_at.folder(), m_at.name(), W_OK, 0) != 0;
}

bool PosixAtomicFile::write(std::string_view data)
{
    for (std::size_t done = 0; done < data.size();)
    {
        const ssize_t n = ::write(m_fd, data.data() + done, data.size() - done);

        if (n < 0 && errno == EINTR)
        {
            continue;
        }

        if (n <= 0)
        {
            m_why = errnoText();
            return false;
        }

        done += std::size_t(n);
    }

    return true;
}

bool PosixAtomicFile::giveRights()
{
    if (!m_rights)
    {
        return true;
    }

    if ((m_rights->owner >= 0 || m_rights->group >= 0) &&
        ::fchown(m_fd, uid_t(m_rights->owner), gid_t(m_rights->group)) != 0)
    {
        return false;
    }

#ifdef __linux__
    if (!m_rights->label.empty() &&
        ::fsetxattr(m_fd, PosixDisk::kLabel, m_rights->label.data(), m_rights->label.size(), 0) != 0 &&
        errno != ENOTSUP)
    {
        return false;
    }
#endif

    return true;
}

bool PosixAtomicFile::commit()
{
    if (!m_open)
    {
        return false;
    }

    bool ok = giveRights() && ::fchmod(m_fd, mode_t(m_mode)) == 0 &&
              ::fsync(m_fd) == 0; // the owner first: changing it takes set-id bits away

    if (!ok)
    {
        m_why = errnoText();
    }

    ok = ::close(m_fd) == 0 && ok;
    m_fd = -1;
    m_open = false;

    if (ok && ::renameat(m_at.folder(), m_temp.c_str(), m_at.folder(), m_at.name()) == 0)
    {
        return true;
    }

    if (ok)
    {
        m_why = errnoText();
    }

    ::unlinkat(m_at.folder(), m_temp.c_str(), 0);
    return false;
}

void PosixAtomicFile::cancel()
{
    if (!m_open)
    {
        return;
    }

    m_open = false;
    ::close(m_fd);
    m_fd = -1;
    ::unlinkat(m_at.folder(), m_temp.c_str(), 0);
}

} // namespace updraft::uds
