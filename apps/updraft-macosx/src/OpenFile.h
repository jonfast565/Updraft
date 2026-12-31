// +--------------------------------------------------------------------------------------------------+
// | File:        OpenFile.h                                                                          |
// | Description: On old Mac OS X, an open file descriptor read or written as a stream.               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/stuffit/Stream.h"

#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/xattr.h>
#include <unistd.h>

namespace updraft::macosx
{

class OpenFile : public legacy::Stream
{
public:
    explicit OpenFile(int fd)
        : m_fd(fd)
    {}

    ~OpenFile() override
    {
        if (m_fd >= 0)
        {
            close(m_fd);
        }
    }

    std::ptrdiff_t read(char* to, std::size_t max) override { return ::read(m_fd, to, max); }

    bool write(const char* from, std::size_t count) override;

    bool finish() override
    {
        const int fd = m_fd;

        m_fd = -1;
        return close(fd) == 0;
    }

private:
    int m_fd;
};

} // namespace updraft::macosx
