// +--------------------------------------------------------------------------------------------------+
// | File:        DiskFile.h                                                                          |
// | Description: The class DiskFile                                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/stuffit/Stream.h"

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

class DiskFile : public legacy::Stream
{
public:
    explicit DiskFile(std::FILE* file)
        : m_file(file)
    {}

    ~DiskFile() override { finish(); }

    std::ptrdiff_t read(char* to, std::size_t max) override
    {
        const std::size_t n = m_file ? std::fread(to, 1, max, m_file) : 0;

        return n == 0 && (!m_file || std::ferror(m_file)) ? -1 : std::ptrdiff_t(n);
    }

    bool write(const char* from, std::size_t count) override
    {
        return m_file && std::fwrite(from, 1, count, m_file) == count;
    }

    bool finish() override
    {
        std::FILE* const file = m_file;

        m_file = nullptr;

        const bool there = file && std::fflush(file) == 0 && fsync(fileno(file)) == 0;

        return file && std::fclose(file) == 0 && there;
    }

private:
    std::FILE* m_file;
};

} // namespace updraft::macosx
