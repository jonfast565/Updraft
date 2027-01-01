// +--------------------------------------------------------------------------------------------------+
// | File:        PosixSink.h                                                                         |
// | Description: A file that is being filled.                                                        |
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

namespace updraft::files
{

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

    bool write(std::string_view bytes) override;

    bool close() override;

private:
    int m_fd;
    std::uint64_t m_size;
};

} // namespace updraft::files
