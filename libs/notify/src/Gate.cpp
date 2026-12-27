#include "updraft/notify/Gate.h"

#include "updraft/notify/Category.h"
#include "updraft/notify/Message.h"
#include "updraft/notify/Severity.h"

namespace updraft::notify
{

using namespace std::chrono;

namespace
{

const std::string kMutedKey = "notifications/muted";

}

std::string Gate::catKey(const std::string& id)
{
    return "notifications/" + id;
}

bool Gate::enabled(const std::string& category) const
{
    for (const Category& c : m_categories)
    {
        if (c.id == category)
        {
            return m_prefs.value(catKey(category), c.defaultOn);
        }
    }

    return false; // an unregistered category never speaks
}

void Gate::setEnabled(const std::string& category, bool on)
{
    m_prefs.setValue(catKey(category), on);
}

bool Gate::muted() const
{
    return m_prefs.value(kMutedKey, false);
}

void Gate::setMuted(bool on)
{
    m_prefs.setValue(kMutedKey, on);
}

bool Gate::allowed(const Message& m, base::TimePoint now)
{
    if (muted() || !enabled(m.category))
    {
        return false;
    }

    const std::string key = m.category + '|' + (m.key.empty() ? m.title : m.key);

    const auto seen = m_seen.find(key);
    if (seen != m_seen.end() && now - seen->second < minutes(kDedupeMinutes))
    {
        return false;
    }

    m_seen[key] = now;
    return true;
}

std::vector<Message> Gate::admit(const Message& m, base::TimePoint now)
{
    if (!allowed(m, now))
    {
        return {};
    }

    while (!m_recent.empty() && now - m_recent.front() >= minutes(1))
    {
        m_recent.pop_front();
    }

    if (int(m_recent.size()) >= kMaxPerMinute)
    {
        // over the cap: count it, say so once the minute has passed
        ++m_overflow;
        m_overflowAction = m.action;
        return {};
    }

    std::vector<Message> out;

    if (m_overflow > 0)
    {
        out.push_back(
        {
            "overflow",
            {},
            std::to_string(m_overflow) + " more notifications",
            "Open the app to see everything that happened.",
            Severity::Info,
            m_overflowAction
        });
        m_overflow = 0;
        m_recent.push_back(now);
    }

    m_recent.push_back(now);
    out.push_back(m);
    return out;
}

std::string Gate::groupedTitle(int count, const std::string& singular, const std::string& plural)
{
    if (count == 1)
    {
        return singular;
    }

    std::string text = plural;

    if (const auto at = text.find("%1"); at != std::string::npos)
    {
        text.replace(at, 2, std::to_string(count));
    }

    return text;
}

std::string Gate::nameList(const std::vector<std::string>& names, int maxNames)
{
    const auto join = [](auto first, auto last)
    {
        std::string text;

        for (auto it = first; it != last; ++it)
        {
            text += (text.empty() ? "" : ", ") + *it;
        }

        return text;
    };

    if (int(names.size()) <= maxNames)
    {
        return join(names.begin(), names.end());
    }

    return join(names.begin(), names.begin() + maxNames) + " and " + std::to_string(int(names.size()) - maxNames) +
           " more";
}

} // namespace updraft::notify
