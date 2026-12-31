#include "Forward.h"

#include "updraft/stuffit/Stream.h"

#include <algorithm>
#include <Processes.h>
#include <cstdint>

namespace updraft::macos9
{

bool Forward::pass(std::int64_t count, legacy::Stream* out)
{
    while (count > 0)
    {
        const std::ptrdiff_t n =
            m_in->read(m_block.data(), std::size_t(std::min<std::int64_t>(count, std::int64_t(m_block.size()))));

        if (n <= 0 || (out && !out->write(m_block.data(), std::size_t(n))))
        {
            return false;
        }

        count -= n;
        m_at += n;
    }

    return true;
}

} // namespace updraft::macos9
