#include "LinkMessages.h"

#include <algorithm>
#include <utility>

namespace updraft::legacy
{

using live::Parcel;

void LinkMessages::add(std::string message)
{
    m_bytes += message.size();
    m_out.push_back(std::move(message));
}

Parcel LinkMessages::parcel(std::size_t from, std::size_t most) const
{
    Parcel parcel;
    parcel.from = m_sent + from;
    parcel.ack = m_got;
    parcel.carries = true;

    std::size_t size = 0;
    for (std::size_t i = from; i < m_out.size(); ++i)
    {
        size += m_out[i].size();

        if (!parcel.messages.empty() && size > most)
        {
            break;
        }

        parcel.messages.push_back(m_out[i]);
    }

    return parcel;
}

bool LinkMessages::use(Parcel p, std::vector<std::string>* in)
{
    if (p.ack < m_sent || p.ack > m_sent + m_out.size() || p.from > m_got)
    {
        return false;
    }

    for (; m_sent < p.ack; ++m_sent)
    {
        m_bytes -= m_out.front().size();
        m_out.pop_front();
    }

    const auto had = std::size_t(std::min<std::uint64_t>(m_got - p.from, p.messages.size()));
    for (std::size_t i = had; i < p.messages.size(); ++i, ++m_got)
    {
        in->push_back(std::move(p.messages[i]));
    }

    return true;
}

} // namespace updraft::legacy
