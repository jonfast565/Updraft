#include "Runs.h"

#include "ForkWriter.h"

#include <new>

namespace updraft::legacy::stuffit
{

void Runs::put(unsigned char c, ForkWriter& out)
{
    if (m_same == 4)
    {
        out.repeat(m_last, c);
        m_same = 0;
        return;
    }

    m_same = m_same > 0 && c == m_last ? m_same + 1 : 1;
    m_last = c;
    out.put(c);
}

} // namespace updraft::legacy::stuffit
