// +--------------------------------------------------------------------------------------------------+
// | File:        PosixSource.h                                                                       |
// | Description: macOS, Linux and Haiku: opened through its Place.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Place.h"
#include "FileSource.h"

#include <string>
#include <sys/stat.h>

namespace updraft::uds
{

// macOS, Linux and Haiku: opened through its Place.
class PosixSource : public FileSource
{
public:
    explicit PosixSource(const std::string& path);
    ~PosixSource() override;

    std::ptrdiff_t read(char* to, std::size_t size) override;

    const struct stat& status() const { return m_stat; }

protected:
    std::string doubted(const std::string& path) const override;

private:
    // Only root can have made it what it is: the file and its folder are root's and nobody else may write them.
    bool rootOnly() const { return !m_at.othersCanWrite() && base::Place::rootOnly(m_stat); }

    base::Place m_at;
    int m_fd = -1;
    struct stat m_stat{};
};

} // namespace updraft::uds
