#include "Requests.h"

#include "updraft/live/Parcel.h"

#include <algorithm>

namespace updraft::legacy
{

using base::Json;
using live::Parcel;

Json Requests::body(int hold, bool bye) const
{
    Parcel parcel = m_messages.parcel(0, m_most);

    if (bye && parcel.messages.size() == m_messages.count())
    {
        parcel.over = "bye";
    }

    return Json().set("link", m_link).set("ticket", m_ticket).set("hold", hold).set("parcel", parcel.dump());
}

Carrier::Turn Requests::turn(int hold, std::vector<std::string>* in)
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

    const auto parcel = status == 200 ? Parcel::parse(answer["parcel"].asString()) : std::nullopt;

    if (!parcel || !m_messages.use(*parcel, in))
    {
        return Turn::Failed;
    }

    return parcel->over.empty() ? Turn::Fine : Turn::Over;
}

void Requests::took(std::uint64_t milliseconds)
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

bool Requests::goodbye()
{
    for (int tries = 0; tries < 2; ++tries)
    {
        int status = 0;
        Json answer;
        if (m_post(body(0, true), &status, &answer).empty())
        {
            return true;
        }
    }

    return false;
}

} // namespace updraft::legacy
