#include "PosixSink.h"

#include <cerrno>
#include <cstring>
#include <cstdio>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
#include <utility>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace updraft::files
{

bool PosixSink::write(std::string_view bytes)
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

bool PosixSink::close()
{
    if (m_fd < 0)
    {
        return true;
    }

    const bool kept = ::fsync(m_fd) == 0;

    return ::close(std::exchange(m_fd, -1)) == 0 && kept;
}

} // namespace updraft::files
