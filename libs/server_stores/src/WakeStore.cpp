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
    for (const updraft::db::Row& row : rows ? *rows : updraft::db::Rows{})
    {
        Entry entry
        {
            row.text(1),
            Text::split(row.text(2), ','),
            row.integer(3) != 0
        };

        std::erase(entry.macs, std::string());
        out.emplace(row.text(0), std::move(entry));
    }

    return out;
}

WakeStore::Json WakeStore::plan(const std::vector<std::string>& ids, const Json& machines) const
{
    const auto entries = all();
    std::map<std::string, const Json*> byId;
    std::map<std::string, Json> senders; // network -> the first machine there that is online and may send

    const auto named = [](const Json& machine)
    {
        return Json()
            .set("id", machine["id"])
            .set("name", machine["label"].asString().empty() ? machine["hostname"] : machine["label"]);
    };

    for (const Json& machine : machines.array())
    {
        byId[machine["id"].asString()] = &machine;

        const auto entry = entries.find(machine["id"].asString());
        if (entry != entries.end() && entry->second.sender && machine["presence"].asString() == "Online")
        {
            senders.emplace(entry->second.network, named(machine));
        }
    }

    Json out = Json::Array{};

    for (const std::string& id : ids)
    {
        const auto machine = byId.find(id);

        if (machine == byId.end())
        {
            continue;
        }

        Json json = named(*machine->second);

        json.set("presence", (*machine->second)["presence"]);

        if (const auto entry = entries.find(id); entry != entries.end())
        {
            addNetwork(entry->second, senders, &json);
        }

        out.push(std::move(json));
    }

    return Json().set("machines", std::move(out));
}

void WakeStore::addNetwork(const Entry& entry, const std::map<std::string, Json>& senders, Json* machine)
{
    machine->set("network", entry.network).set("macs", Json::Array(entry.macs.begin(), entry.macs.end()));

    if (const auto sender = senders.find(entry.network); sender != senders.end())
    {
        machine->set("sender", sender->second);
    }
}
