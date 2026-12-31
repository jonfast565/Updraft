#include "AbilityStore.h"

using updraft::base::Json;
using updraft::fleet::Abilities;

bool AbilityStore::createTables() const
{
    return m_db.execute("CREATE TABLE IF NOT EXISTS machine_lacks (machine TEXT PRIMARY KEY, lacks TEXT NOT NULL)");
}

void AbilityStore::store(const std::string& machine, const Json& lacks) const
{
    if (!lacks.isObject())
    {
        m_db.execute("DELETE FROM machine_lacks WHERE machine = ?", { machine });
        return;
    }

    const std::string text = Abilities::read(lacks).toJson().dump();
    const auto row = m_db.queryRow("SELECT lacks FROM machine_lacks WHERE machine = ?", { machine });
    if (!row || row->text(0) != text)
    {
        m_db.execute(
            "INSERT INTO machine_lacks(machine, lacks) VALUES (?,?) ON CONFLICT(machine) DO UPDATE SET lacks = excluded.lacks",
            { machine, text });
    }
}

std::map<std::string, Abilities> AbilityStore::all(const std::string& only) const
{
    std::map<std::string, Abilities> out;

    const auto rows = only.empty() ? m_db.query("SELECT machine, lacks FROM machine_lacks")
                                   : m_db.query("SELECT machine, lacks FROM machine_lacks WHERE machine = ?", { only });
    for (const updraft::db::Row& row : rows ? *rows : updraft::db::Rows{})
    {
        out.emplace(row.text(0), Abilities::read(Json::parse(row.text(1)).value_or(Json())));
    }

    return out;
}

std::string AbilityStore::refusal(const updraft::fleet::Command& c) const
{
    if (c.allMachines || !c.hostGroups.empty() || c.machines.empty())
    {
        return {};
    }

    std::string why;

    for (const std::string& machine : c.machines)
    {
        const auto known = all(machine);
        const auto lacks = known.empty() ? std::nullopt : known.begin()->second.lacks(c.action);

        if (!lacks)
        {
            return {};
        }

        why = Abilities::words(*lacks);
    }

    return (c.machines.size() == 1 ? "This machine can't do that. " : "None of these machines can do that. ") + why;
}
