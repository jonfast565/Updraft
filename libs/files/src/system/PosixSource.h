// +--------------------------------------------------------------------------------------------------+
// | File:        PosixSource.h                                                                       |
// | Description: An open file, read at any place.                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/files/Disk.h"

#include <cerrno>
#include <cstring>
#include <cstdio>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
#ifdef __APPLE__
#include <ctime>
#include <sys/xattr.h>
#endif
#ifdef __linux__
#include <sys/vfs.h>
#endif
#include <cstddef>

namespace updraft::files
{

// An open file, read at any place.
class PosixSource : public Disk::Source
{
public:
    static std::int64_t millis(const struct stat& st);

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

} // namespace updraft::files
