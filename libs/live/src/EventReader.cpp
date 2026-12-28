#include "updraft/live/EventReader.h"

#include <utility>

namespace updraft::live
{

bool EventReader::feed(std::string_view bytes, std::vector<std::string>* events)
{
    while (!bytes.empty())
    {
        const std::size_t end = bytes.find('\n');

        m_line.append(bytes.substr(0, end));

        if (m_line.size() + m_data.size() > m_most)
        {
            return false;
        }

        if (end == std::string_view::npos)
        {
            return true;
        }

        bytes.remove_prefix(end + 1);

        if (m_line.ends_with('\r'))
        {
            m_line.pop_back();
        }

        line(std::exchange(m_line, {}), events);
    }

    return true;
}

void EventReader::line(std::string_view l, std::vector<std::string>* events)
{
    if (l.empty())
    {
        if (std::exchange(m_any, false))
        {
            events->push_back(std::exchange(m_data, {}));
        }

        return;
    }

    if (!l.starts_with("data:"))
    {
        return;
    }

    l.remove_prefix(l.starts_with("data: ") ? 6 : 5);

    if (std::exchange(m_any, true))
    {
        m_data += '\n';
    }

    m_data += l;
}

} // namespace updraft::live
