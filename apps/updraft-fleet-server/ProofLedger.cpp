#include "ProofLedger.h"

#include <algorithm>

using updraft::base::Json;

void ProofLedger::leave(const std::string& run)
{
    if (run.empty())
    {
        return;
    }

    m_earlier.push_back(run);

    if (m_earlier.size() > kRuns)
    {
        m_earlier.erase(m_earlier.begin());
    }
}

void ProofLedger::offer(const std::string& run)
{
    if (!m_offers)
    {
        m_earlier.clear();
    }

    m_offers = true;
    leave(m_offered);
    m_offered = run;
}

// The counter first: what somebody recorded and sends again says nothing about copies.
ProofLedger::Verdict ProofLedger::follow(const std::string& run, std::int64_t counter)
{
    if (std::ranges::find(m_recent, counter) != m_recent.end())
    {
        return Verdict::Seen;
    }

    if (counter <= m_most)
    {
        return Verdict::Behind;
    }

    if (std::ranges::find(m_earlier, run) != m_earlier.end())
    {
        return Verdict::Copied;
    }

    if (run != m_offered)
    {
        leave(m_offered); // the answer got lost, or this goes on from an earlier place
    }

    if (run != m_offered && run != m_run)
    {
        leave(m_run);
    }

    m_offered.clear();
    m_run = run;
    m_since = m_most = counter;
    m_recent.push_back(counter);

    if (m_recent.size() > kTogether)
    {
        m_recent.erase(m_recent.begin());
    }

    return Verdict::Fresh;
}

ProofLedger::Verdict ProofLedger::take(const std::string& run, std::int64_t counter)
{
    if (m_offers)
    {
        return follow(run, counter);
    }

    if (run != m_run)
    {
        if (std::ranges::find(m_earlier, run) != m_earlier.end())
        {
            return counter > m_since ? Verdict::Copied : Verdict::Seen; // a late one, or a copy
        }

        if (counter <= m_most)
        {
            return Verdict::Behind;
        }

        leave(m_run);
        m_run = run;
        m_since = counter;
    }

    const auto at = std::ranges::lower_bound(m_recent, counter);

    if (at != m_recent.end() && *at == counter)
    {
        return Verdict::Seen;
    }

    if (counter < m_most && (counter < m_since || (m_recent.size() >= kTogether && at == m_recent.begin())))
    {
        return Verdict::Behind;
    }

    m_recent.insert(at, counter);

    if (m_recent.size() > kTogether)
    {
        m_recent.erase(m_recent.begin());
    }

    m_most = std::max(m_most, counter);
    return Verdict::Fresh;
}

Json ProofLedger::toJson() const
{
    Json recent = Json::Array{};
    Json earlier = Json::Array{};

    for (const std::int64_t n : m_recent)
    {
        recent.push(n);
    }

    for (const std::string& r : m_earlier)
    {
        earlier.push(r);
    }

    Json json = Json().set("run", m_run).set("since", m_since).set("recent", recent).set("earlier", earlier);

    if (m_offers)
    {
        json.set("offered", m_offered);
    }

    return json;
}

ProofLedger ProofLedger::fromJson(const Json& o)
{
    ProofLedger ledger;
    ledger.m_run = o["run"].asString();
    ledger.m_since = o["since"].asInt();
    ledger.m_offers = o.contains("offered");
    ledger.m_offered = o["offered"].asString();

    for (const Json& n : o["recent"].array())
    {
        ledger.m_recent.push_back(n.asInt());
    }

    for (const Json& r : o["earlier"].array())
    {
        ledger.m_earlier.push_back(r.asString());
    }

    std::ranges::sort(ledger.m_recent);
    ledger.m_most = ledger.m_recent.empty() ? 0 : ledger.m_recent.back();
    return ledger;
}
