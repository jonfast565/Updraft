#include "WakeStore.h"

#include "FleetFields.h"

#include "updraft/base/Text.h"
#include "updraft/fleet/Wake.h"

using updraft::base::Text;
using updraft::fleet::Wake;

bool WakeStore::createTables() const
{
    return m_db.execute(
        "CREATE TABLE IF NOT EXISTS machine_wake (machine TEXT PRIMARY KEY, received TEXT NOT NULL, network TEXT NOT NULL, macs TEXT NOT NULL, sender INTEGER NOT NULL)");
}

bool WakeStore::store(const Json& o, const std::string& now) const
{
    const std::string& machine = o["machine"].asString();
    const std::string& network = o["network"].asString();

    if (!FleetFields::machineId(machine) || !o["network"].isString())
    {
        return false;
    }

    if (network.empty())
    {
        return m_db.execute("DELETE FROM machine_wake WHERE machine = ?", { machine });
    }

    Wake wake;

    std::string why;
    // a machine that only wakes others may have no card of its own to name
    const bool none = o["macs"].isArray() && o["macs"].size() == 0;
    if (!Wake::validNetwork(network) || !o["send"].isBool() ||
        (!none && !Wake::read(Json().set("macs", o["macs"]), &wake, &why)))
    {
        return false;
    }

    return m_db.execute(
        "INSERT INTO machine_wake(machine, received, network, macs, sender) VALUES (?,?,?,?,?) ON CONFLICT(machine) DO UPDATE SET "
        "received = excluded.received, network = excluded.network, macs = excluded.macs, sender = excluded.sender",
        { machine, now, network, Text::join(wake.macs, ","), std::int64_t(o["send"].asBool()) });
}

std::map<std::string, WakeStore::Entry> WakeStore::all() const
{
    std::map<std::string, Entry> out;

    const auto rows = m_db.query("SELECT machine, network, macs, sender FROM machine_wake");
    for (const updraft::db::Row& q : rows ? *rows : updraft::db::Rows{})
    {
        Entry e
        {
            q.text(1),
            {},
            q.integer(3) != 0
        };

        for (const std::string& mac : Text::split(q.text(2), ','))
        {
            if (!mac.empty())
            {
                e.macs.push_back(mac);
            }
        }

        out.emplace(q.text(0), std::move(e));
    }

    return out;
}

WakeStore::Json WakeStore::plan(const std::vector<std::string>& ids, const Json& machines) const
{
    const auto entries = all();
    std::map<std::string, const Json*> byId;
    std::map<std::string, Json> senders; // network -> the first machine there that is online and may send
    const auto named = [](const Json& m)
    {
        return Json().set("id", m["id"]).set("name", m["label"].asString().empty() ? m["hostname"] : m["label"]);
    };

    for (const Json& m : machines.array())
    {
        byId[m["id"].asString()] = &m;

        const auto e = entries.find(m["id"].asString());
        if (e != entries.end() && e->second.sender && m["presence"].asString() == "Online")
        {
            senders.emplace(e->second.network, named(m));
        }
    }

    Json out = Json::Array{};

    for (const std::string& id : ids)
    {
        const auto m = byId.find(id);

        if (m == byId.end())
        {
            continue;
        }

        Json o = named(*m->second);
        o.set("presence", (*m->second)["presence"]);

        if (const auto e = entries.find(id); e != entries.end())
        {
            Json macs = Json::Array{};

            for (const std::string& mac : e->second.macs)
            {
                macs.push(mac);
            }

            o.set("network", e->second.network).set("macs", std::move(macs));

            if (const auto s = senders.find(e->second.network); s != senders.end())
            {
                o.set("sender", s->second);
            }
        }

        out.push(std::move(o));
    }

    return Json().set("machines", std::move(out));
}
