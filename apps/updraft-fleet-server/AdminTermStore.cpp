#include "AdminTermStore.h"
#include "FleetFields.h"

#include "updraft/fleet/AccountChange.h"

#include <algorithm>

using updraft::AdminTerm;
using updraft::base::Json;
using updraft::base::Time;
using State = AdminTerm::State;

bool AdminTermStore::createTables() const
{
    return m_db.execute(
        "CREATE TABLE IF NOT EXISTS machine_admin_terms (machine TEXT NOT NULL, term TEXT NOT NULL, received TEXT NOT NULL, changed TEXT NOT NULL, state TEXT NOT NULL, body TEXT NOT NULL, "
        "PRIMARY KEY (machine, term))");
}

bool AdminTermStore::store(const Json& entry, const std::string& now) const
{
    const std::string& machine = entry["machine"].asString();
    const auto terms = AdminTerm::readAll(entry["terms"]);

    if (!FleetFields::machineId(machine) || !terms)
    {
        return false;
    }

    // One that ran and that the machine knows nothing of any more (it was set up anew): not said to run for ever.
    const auto running =
        m_db.query("SELECT term FROM machine_admin_terms WHERE machine = ? AND state <> 'ended'", { machine });
    for (const auto& q : running.value_or(updraft::db::Rows{}))
    {
        const std::string id = q.text(0);
        const bool told = std::any_of(terms->begin(), terms->end(),
                                      [&](const AdminTerm& t)
                                      {
                                          return t.id == id;
                                      });
        if (!told && !m_db.execute("DELETE FROM machine_admin_terms WHERE machine = ? AND term = ?", { machine, id }))
        {
            return false;
        }
    }

    for (const AdminTerm& t : *terms)
    {
        const std::string body = t.toJson().dump();

        const auto was =
            m_db.queryRow("SELECT body FROM machine_admin_terms WHERE machine = ? AND term = ?", { machine, t.id });
        if (was && was->text(0) == body)
        {
            continue;
        }

        if (!m_db.execute(
                "INSERT INTO machine_admin_terms(machine, term, received, changed, state, body) VALUES (?,?,?,?,?,?) "
                "ON CONFLICT(machine, term) DO UPDATE SET changed = excluded.changed, state = excluded.state, body = excluded.body",
                { machine, t.id, now, now, AdminTerm::name(t.state), body }))
        {
            return false;
        }
    }

    return true;
}

std::map<std::string, std::vector<AdminTerm>> AdminTermStore::all(const std::string& only) const
{
    std::map<std::string, std::vector<AdminTerm>> out;

    const std::string sql = "SELECT machine, body FROM machine_admin_terms", order = " ORDER BY received DESC, term";
    const auto rows = only.empty() ? m_db.query(sql + order) : m_db.query(sql + " WHERE machine = ?" + order, { only });
    for (const auto& q : rows.value_or(updraft::db::Rows{}))
    {
        const auto j = Json::parse(q.text(1));
        auto t = j ? AdminTerm::read(*j) : std::nullopt;
        auto& list = out[q.text(0)];
        if (t && list.size() < kMostShown)
        {
            list.push_back(std::move(*t));
        }
    }

    return out;
}

std::vector<AlertDesk::Event> AdminTermStore::events(updraft::base::TimePoint now) const
{
    std::vector<AlertDesk::Event> out;

    const std::string news = Time::toIso(now - kNews), added = Time::toIso(now - kNewsOfAdded);
    const auto rows = m_db.query(
        "SELECT machine, received, changed, body FROM machine_admin_terms WHERE state <> 'ended' OR changed > ?",
        { added });
    for (const auto& q : rows.value_or(updraft::db::Rows{}))
    {
        const auto j = Json::parse(q.text(3));
        const auto t = j ? AdminTerm::read(*j) : std::nullopt;

        if (!t)
        {
            continue;
        }

        const std::string machine = q.text(0), received = q.text(1), changed = q.text(2);

        if (t->state != State::Ended || received > news)
        {
            out.push_back(
            {
                "rights:" + t->id, machine, received,
                t->account + ", for " + updraft::fleet::AccountChange::howLong(int(t->minutes))
            });
        }

        if (t->state == State::Kept)
        {
            out.push_back({ "kept:" + t->id, machine, changed, t->account });
        }

        std::string names;

        for (const std::string& n : t->added)
        {
            names += (names.empty() ? "" : ", ") + n;
        }

        if (!names.empty())
        {
            out.push_back({ "added:" + t->id, machine, changed, names });
        }
    }

    return out;
}

std::int64_t AdminTermStore::removeOld(const std::string& before, std::int64_t most) const
{
    if (!m_db.execute(
            "DELETE FROM machine_admin_terms WHERE (machine, term) IN (SELECT machine, term FROM machine_admin_terms WHERE state = 'ended' AND changed < ? LIMIT ?)",
            { before, most }))
    {
        return -1;
    }

    return m_db.changes();
}
