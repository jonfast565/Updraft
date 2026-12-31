#include "ContactWatch.h"

#include <algorithm>

using updraft::base::Time;

void ContactWatch::open(TimePoint now)
{
    m_live = m_store.onLine();
    m_start = now;
}

ContactWatch::TimePoint ContactWatch::lastHeard(const MachineStore::Contact& c) const
{
    TimePoint last = Time::parseIso(c.lastSeen).value_or(TimePoint{});

    for (const auto* known : { &m_heard, &m_lines })
    {
        if (const auto it = known->find(c.id); it != known->end())
        {
            last = std::max(last, it->second);
        }
    }

    return last;
}

int ContactWatch::silentMinutes(const MachineStore::Contact& c, int chosen) const
{
    return m_live.contains(c.id)
               ? chosen
               : std::max(chosen, kMissedChecks * (c.intervalMinutes > 0 ? c.intervalMinutes : kUnknownInterval));
}

void ContactWatch::look(const MachineStore::Contact& contact, TimePoint now)
{
    const bool line = m_onLine(contact.id);

    if (line)
    {
        m_lines[contact.id] = now;
    }

    const auto stood = m_lines.find(contact.id);

    // it reports, but its line did not come back: it is asked by its checks from now on
    const auto told = m_heard.find(contact.id);
    const bool without = !line && told != m_heard.end() &&
                         told->second - (stood == m_lines.end() ? m_start : stood->second) > std::chrono::minutes(15);

    if (line && m_live.insert(contact.id).second)
    {
        m_store.setOnLine(contact.id, true);
    }

    if (without && m_live.erase(contact.id))
    {
        m_store.setOnLine(contact.id, false);
    }
}

// How soon silence is noticed, which depends on the machine: those with a live line are missed at once, the others when
// they don't ask.
ContactWatch::Json ContactWatch::reach(const std::vector<MachineStore::Contact>& contacts) const
{
    std::int64_t live = 0;
    std::int64_t others = 0;
    int longest = 0;

    for (const auto& c : contacts)
    {
        const bool on = m_live.contains(c.id) || m_onLine(c.id);

        ++(on ? live : others);

        if (!on)
        {
            longest = std::max(longest, kMissedChecks * (c.intervalMinutes > 0 ? c.intervalMinutes : kUnknownInterval));
        }
    }

    return Json().set("live", live).set("others", others).set("others_minutes", longest);
}
