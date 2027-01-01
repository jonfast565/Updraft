#include "PosixSource.h"
#include "../AtomicFile.h"

#include <cerrno>
#include <unistd.h>

namespace updraft::uds
{

using base::Place;

PosixSource::PosixSource(const std::string& path)
    : m_at(path, Place::Missing::Fail, Place::LastLink::Follow),
      m_fd(m_at.openRead())
{
    if (m_fd < 0)
    {
        fail(m_at.ok() ? AtomicFile::errnoText() : m_at.why());
    }
    else if (::fstat(m_fd, &m_stat) != 0)
    {
        fail(AtomicFile::errnoText());
    }
}

PosixSource::~PosixSource()
{
    if (m_fd >= 0)
    {
        ::close(m_fd);
    }
}

std::ptrdiff_t PosixSource::read(char* to, std::size_t size)
{
    ssize_t n = 0;

    do
    {
        n = ::read(m_fd, to, size);
    } while (n < 0 && errno == EINTR);

    return n;
}

std::string PosixSource::doubted(const std::string& path) const
{
    return rootOnly() ? std::string() : path + " can be changed by somebody other than root";
}

} // namespace updraft::uds
