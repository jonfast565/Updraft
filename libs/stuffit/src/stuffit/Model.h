// +--------------------------------------------------------------------------------------------------+
// | File:        Model.h                                                                             |
// | Description: How often each symbol came so far.                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <new>
#include <vector>

namespace updraft::legacy::stuffit
{

// How often each symbol came so far.
class Model
{
public:
    Model(int symbols, int step, int limit)
        : m_counts(std::size_t(symbols), step),
          m_step(step),
          m_limit(limit),
          m_total(symbols * step)
    {}

    void reset()
    {
        std::fill(m_counts.begin(), m_counts.end(), m_step);
        m_total = int(m_counts.size()) * m_step;
    }

private:
    friend class ArithmeticDecoder;

    void count(std::size_t symbol);

    std::vector<int> m_counts;
    int m_step;
    int m_limit;
    int m_total;
};

} // namespace updraft::legacy::stuffit
