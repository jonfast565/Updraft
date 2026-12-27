#include "updraft/legacy/DeskLink.h"

#include "updraft/live/Parcel.h"

#include <algorithm>

namespace updraft::legacy
{

using base::Json;
using live::Parcel;

void DeskLink::send(std::string message)
{
    m_bytes += message.size();
    m_out.push_back(std::move(message));
}

Json DeskLink::body(int hold, bool bye) const
{
    Parcel parcel;
    parcel.from = m_sent;
    parcel.ack = m_got;
    parcel.carries = true;

    std::size_t size = 0;
    for (const std::string& m : m_out)
    {
        size += m.size();

        if (!parcel.messages.empty() && size > m_most)
        {
            break;
        }

        parcel.messages.push_back(m);
    }

    if (bye && parcel.messages.size() == m_out.size())
    {
        parcel.over = "bye";
    }

    return Json().set("link", m_link).set("ticket", m_ticket).set("hold", hold).set("parcel", parcel.dump());
}

DeskLink::Turn DeskLink::turn(int hold, std::vector<std::string>* in)
{
    int status = 0;
    Json answer;

    if (!m_post(body(hold, false), &status, &answer).empty())
    {
        return Turn::Failed;
    }

    if (final(status))
    {
        return Turn::Over;
    }

    auto p = status == 200 ? Parcel::parse(answer["parcel"].asString()) : std::nullopt;

    if (!p || p->ack < m_sent || p->ack > m_sent + m_out.size() || p->from > m_got)
    {
        return Turn::Failed;
    }

    for (; m_sent < p->ack; ++m_sent)
    {
        m_bytes -= m_out.front().size();
        m_out.pop_front();
    }

    const auto had = std::size_t(std::min<std::uint64_t>(m_got - p->from, p->messages.size()));
    for (std::size_t i = had; i < p->messages.size(); ++i, ++m_got)
    {
        in->push_back(std::move(p->messages[i]));
    }

    return p->over.empty() ? Turn::Fine : Turn::Over;
}

void DeskLink::took(std::uint64_t milliseconds)
{
    if (milliseconds > kSlow)
    {
        m_most = std::max(kLeast, m_most / 2);
    }
    else if (milliseconds < kQuick)
    {
        m_most = std::min(kMost, m_most * 2);
    }
}

void DeskLink::goodbye()
{
    for (int tries = 0; tries < 2; ++tries)
    {
        int status = 0;
        Json answer;
        if (m_post(body(0, true), &status, &answer).empty())
        {
            return;
        }
    }
}

} // namespace updraft::legacy
