#include "updraft/ipc/LineSplitter.h"

#include "updraft/ipc/Protocol.h"

namespace updraft::ipc
{

bool LineSplitter::feed(std::string_view bytes, std::vector<std::string>* lines)
{
    m_buf.append(bytes);

    std::size_t start = 0;

    std::size_t nl;
    while ((nl = m_buf.find('\n', start)) != std::string::npos)
    {
        if (nl - start > kMaxLine)
        {
            return false;
        }

        lines->push_back(m_buf.substr(start, nl - start));
        start = nl + 1;
    }

    m_buf.erase(0, start);
    return m_buf.size() <= kMaxLine;
}

} // namespace updraft::ipc
