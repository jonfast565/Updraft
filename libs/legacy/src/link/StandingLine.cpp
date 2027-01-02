#include "StandingLine.h"

#include "updraft/live/Parcel.h"

#include <algorithm>

namespace updraft::legacy
{

using live::Parcel;

void StandingLine::drop()
{
    m_wire.reset();
}

void StandingLine::look()
{
    if (usable())
    {
        return;
    }

    if (m_wire)
    {
        std::vector<std::string> first;

        // before it has heard from this side, the relay says nothing but its proof
        if (!m_wire->take(&first) || !first.empty())
        {
            drop();
        }

        return;
    }

    const std::int64_t now = m_way.seconds();

    if (now < m_tryAt)
    {
        return;
    }

    m_tryAt = now + m_pause;
    m_pause = std::min(m_pause * 2, kLongest);
    m_askedAt = now;
    m_wire = m_way.open();
    m_next = 0;
    m_told = kNothing; // the relay is to hear at once that it may use the line
}

bool StandingLine::hear(std::vector<std::string>* in, bool* over)
{
    std::vector<std::string> frames;

    if (!m_wire->take(&frames))
    {
        return false;
    }

    for (const std::string& frame : frames)
    {
        auto parcel = Parcel::unpack(frame);
        *over = *over || (parcel && !parcel->over.empty());

        if (!parcel || !m_messages.use(std::move(*parcel), in))
        {
            return false;
        }
    }

    return true;
}

bool StandingLine::say()
{
    m_next = std::max(m_next, m_messages.confirmed());

    const Parcel parcel = m_messages.parcel(std::size_t(m_next - m_messages.confirmed()), kMost);

    m_next += parcel.messages.size();
    m_told = parcel.ack;

    return m_wire->send(parcel.pack());
}

// What has come is asked for between two parcels: input should not wait for a large picture.
Carrier::Turn StandingLine::turn(int, std::vector<std::string>* in)
{
    if (!usable())
    {
        return Turn::Fine; // it asks
    }

    bool over = false;
    bool good = hear(in, &over);

    const auto waits = [this]
    {
        const std::uint64_t flying = m_next - std::min(m_next, m_messages.confirmed());

        return flying < m_messages.count() && (flying == 0 || m_messages.bytes() < kFlying);
    };

    while (good && !over && waits())
    {
        good = say() && hear(in, &over);
    }

    good = good && (over || m_told == m_messages.got() || say());

    if (over)
    {
        return Turn::Over;
    }

    if (good)
    {
        m_pause = kAgain;
    }
    else
    {
        drop(); // what was not confirmed goes again with the next carrier
    }

    return Turn::Fine;
}

bool StandingLine::goodbye()
{
    m_next = std::max(m_next, m_messages.confirmed());

    for (bool last = false; !last;)
    {
        Parcel parcel = m_messages.parcel(std::size_t(m_next - m_messages.confirmed()), kMost);

        m_next += parcel.messages.size();
        last = m_next == m_messages.confirmed() + m_messages.count();
        parcel.over = last ? "bye" : "";

        if (!m_wire->send(parcel.pack()))
        {
            drop();
            return false;
        }
    }

    m_wire->close();
    drop();
    return true;
}

} // namespace updraft::legacy
