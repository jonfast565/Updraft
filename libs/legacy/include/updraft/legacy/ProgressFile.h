// +--------------------------------------------------------------------------------------------------+
// | File:        ProgressFile.h                                                                      |
// | Description: What a client is doing, in a small file for a window in a program of its own:       |
// |              Contents::readProgress.                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Bars.h"
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Host.h"
#include "updraft/legacy/Step.h"

#include <cstdint>
#include <string>

namespace updraft::legacy
{

// What a client is doing, in a small file for a window in a program of its own: Contents::readProgress. Gone when the
// work is.
class UPDRAFT_LEGACY_EXPORT ProgressFile
{
public:
    ProgressFile(Host& host, std::string path)
        : m_host(host),
          m_path(std::move(path))
    {}

    ~ProgressFile();
    ProgressFile(const ProgressFile&) = delete;
    ProgressFile& operator=(const ProgressFile&) = delete;

    void working(const std::string& what); // "" = the same as before

    void step(const Step& step) { m_bars.step(step); }

    void progress(int percent); // written once a second at most: an old disk has other things to do

private:
    void write();
    Host& m_host;
    std::string m_path;
    Bars m_bars;
    std::int64_t m_when = -1;
    bool m_written = false;
};

} // namespace updraft::legacy
