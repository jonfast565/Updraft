// +--------------------------------------------------------------------------------------------------+
// | File:        OpProgress.h                                                                        |
// | Description: Turns a host's progress() and stepProgress() calls into one fraction of the whole   |
// |              run, for any progress bar.                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds_runtime/Export.h"

#include <cstdint>
#include <string>

namespace updraft::uds
{

// Turns a host's progress() and stepProgress() calls into one fraction of the whole run, for any progress bar.
class OpProgress
{
public:
    void op(int index, int count, const std::string& detail)
    {
        m_i = index;
        m_n = count > 0 ? count : 1;
        m_sub = 0;
        m_detail = detail;
        m_item.clear();
    }

    void step(std::int64_t done, std::int64_t total, const std::string& item)
    {
        m_sub = total > 0 ? double(done) / double(total) : 0;
        m_item = item;
    }

    double fraction() const
    {
        const double f = (m_i + m_sub) / m_n;

        return f < 0 ? 0 : (f > 1 ? 1 : f);
    }

    int index() const { return m_i; }

    int count() const { return m_n; }

    const std::string& detail() const { return m_detail; }

    const std::string& item() const { return m_item; } // the file being copied inside the current step, if any
private:
    int m_i = 0;
    int m_n = 1;
    double m_sub = 0;
    std::string m_detail;
    std::string m_item;
};

} // namespace updraft::uds
