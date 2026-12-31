// +--------------------------------------------------------------------------------------------------+
// | File:        Progress.h                                                                          |
// | Description: How far a piece of work is, counted in bytes, told to the host as a part of 100.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Host.h"
#include "updraft/stuffit/Stream.h"

#include <cstdint>
#include <memory>

namespace updraft::legacy
{

// How far a piece of work is, counted in bytes, told to the host as a part of 100.
class UPDRAFT_LEGACY_EXPORT Progress
{
public:
    // It takes the bar from `from` to `to`.
    Progress(Host& host, std::int64_t total, int from = 0, int to = 100)
        : m_host(host),
          m_total(total),
          m_from(from),
          m_to(to)
    {}

    void add(std::int64_t bytes) { reach(m_done + bytes); }

    void reach(std::int64_t bytes);

    std::int64_t done() const { return m_done; }

    // `in`, telling how much of it was read.
    static std::unique_ptr<Stream> counted(Host& host, std::unique_ptr<Stream> in, std::int64_t total, int from = 0,
                                           int to = 100);

private:
    Host& m_host;
    std::int64_t m_total;
    std::int64_t m_done = 0;
    int m_from;
    int m_to;
    int m_said = -1;
};

} // namespace updraft::legacy
