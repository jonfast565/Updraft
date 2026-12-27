#include "LineReader.h"

namespace updraft::agent
{

void LineReader::add(std::string_view piece)
{
    for (std::size_t end; (end = piece.find('\n')) != std::string_view::npos; piece.remove_prefix(end + 1))
    {
        m_held.append(piece.substr(0, end));

        if (!m_tooLong && !m_held.empty())
        {
            m_line(m_held);
        }

        m_held.clear();
        m_tooLong = false;
    }

    if (m_held.size() + piece.size() > kLongest)
    {
        m_tooLong = true;
    }

    if (m_tooLong)
    {
        m_held.clear();
    }
    else
    {
        m_held.append(piece);
    }
}

} // namespace updraft::agent
