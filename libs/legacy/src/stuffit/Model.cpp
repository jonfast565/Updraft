#include "Model.h"

#include <cstddef>
#include <cstdio>
#include <new>

namespace updraft::legacy::stuffit
{

void Model::count(std::size_t symbol)
{
    m_counts[symbol] += m_step;

    if ((m_total += m_step) <= m_limit)
    {
        return;
    }

    m_total = 0;

    for (int& c : m_counts)
    {
        m_total += c = (c + 1) / 2;
    }
}

} // namespace updraft::legacy::stuffit
