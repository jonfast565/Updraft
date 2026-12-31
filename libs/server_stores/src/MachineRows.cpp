#include "MachineRows.h"

#include "AbilityStore.h"
#include "AccountStore.h"
#include "AdminTermStore.h"
#include "DiskStore.h"
#include "SoftwareStore.h"
#include "SystemStore.h"

#include "updraft/base/Text.h"
#include "updraft/rule_lang/MachineTags.h"

#include <algorithm>
#include <set>

using namespace updraft::fleet;
using updraft::base::Text;
using Json = updraft::base::Json;

Json MachineRows::objectOf(const Facts& facts)
{
    Json json
    {
        Json::Object{}
    };

    for (const auto& [k, v] : facts)
    {
        json.set(k, v);
    }

    return json;
}

std::vector<MachineRows::Row> MachineRows::loadRows(const std::string& only) const
{
    std::map<std::string, Row> rows;

    addTelemetry(rows, only);
    addSnapshots(rows, only);
    addNames(rows, only);
    addDetails(rows, only);
    addTrust(rows, only);
    addDisks(rows, only);
    addSystem(rows, only);
    addAbilities(rows, only);
    addAccounts(rows, only);
    addSoftware(rows, only);
    addAbout(rows, only);

    std::vector<Row> out;

    for (auto& [id, r] : rows)
    {
        if (!r.agent.empty())
        {
            r.facts["agent.version"] = r.agent;
        }

        if (!r.platform.empty())
        {
            r.facts["platform"] = r.platform;
        }

        out.push_back(std::move(r));
    }

    return out;
}

std::optional<updraft::db::Rows> MachineRows::rowsOf(const std::string& select, const std::string& only,
                                                     const char* order) const
{
    return only.empty() ? m_db.query(select + order) : m_db.query(select + " WHERE machine = ?" + order, { only });
}

void MachineRows::addTelemetry(std::map<std::string, Row>& rows, const std::string& only) const
{
    const auto all = rowsOf(
        "SELECT machine, received, platform, agent, host_groups, label, hostname, interval_min, facts FROM machine_telemetry",
        only);
    for (const updraft::db::Row& stored : all ? *all : updraft::db::Rows{})
    {
        Row& row = rows[stored.text(0)];
        row.id = stored.text(0);
        row.lastSeen = stored.text(1);
        row.platform = stored.text(2);
        row.agent = stored.text(3);

        if (!stored.text(4).empty())
        {
            row.groups = Text::split(stored.text(4), ',');
        }

        row.label = stored.text(5);
        row.hostname = stored.text(6);
        row.intervalMinutes = int(stored.integer(7));

        const auto facts = Json::parse(stored.text(8));

        if (!facts)
        {
            continue;
        }

        for (const auto& [name, value] : facts->object())
        {
            row.facts[name] = value;
        }
    }
}

void MachineRows::addTrust(std::map<std::string, Row>& rows, const std::string& only) const
{
    const auto trust = rowsOf("SELECT machine, keys FROM machine_trust", only);
    for (const updraft::db::Row& q : trust ? *trust : updraft::db::Rows{})
    {
        if (const auto row = rows.find(q.text(0)); row != rows.end())
        {
            row->second.trust = Json::parse(q.text(1)).value_or(Json());
        }
    }
}

void MachineRows::addDetails(std::map<std::string, Row>& rows, const std::string& only) const
{
    const auto all = rowsOf("SELECT machine, details, seen_from, seen_at FROM machine_details", only);
    for (const updraft::db::Row& stored : all ? *all : updraft::db::Rows{})
    {
        const auto row = rows.find(stored.text(0));
        const auto details = Json::parse(stored.text(1));

        if (row == rows.end() || !details || !details->isObject())
        {
            continue;
        }

        addComputerFacts(*details, &row->second.facts);
        row->second.computer = *details;

        if (!stored.text(2).empty())
        {
            row->second.computer.set("seen_from", stored.text(2)).set("seen_at", stored.text(3));
        }
    }
}

// Its texts are facts too, so that rules and smart groups can ask for them.
void MachineRows::addComputerFacts(const Json& details, Facts* facts)
{
    for (const auto& [key, value] : details.object())
    {
        if (value.isString())
        {
            (*facts)["computer." + key] = value;
        }
    }
}

void MachineRows::addNames(std::map<std::string, Row>& rows, const std::string& only) const
{
    const auto names = rowsOf("SELECT machine, label, hostname FROM machine_names", only);
    for (const updraft::db::Row& q : names ? *names : updraft::db::Rows{})
    {
        const auto row = rows.find(q.text(0));

        if (row == rows.end())
        {
            continue;
        }

        row->second.label = q.text(1);
        row->second.hostname = q.text(2);
    }
}

// What rules can ask of them are facts; the lists themselves are for the machine's page.
void MachineRows::addDisks(std::map<std::string, Row>& rows, const std::string& only) const
{
    for (auto& [id, disks] : DiskStore(m_db).all(only))
    {
        const auto row = rows.find(id);

        if (row == rows.end())
        {
            continue;
        }

        for (const auto& [key, value] : disks.facts())
        {
            row->second.facts[key] = value;
        }

        row->second.disks = disks.toJson();
    }
}

void MachineRows::addAbilities(std::map<std::string, Row>& rows, const std::string& only) const
{
    for (const auto& [id, abilities] : AbilityStore(m_db).all(only))
    {
        if (const auto row = rows.find(id); row != rows.end())
        {
            row->second.lacks = abilities.toJson();
        }
    }
}

void MachineRows::addSystem(std::map<std::string, Row>& rows, const std::string& only) const
{
    for (const auto& [id, report] : SystemStore(m_db).all(only))
    {
        const auto row = rows.find(id);

        if (row == rows.end())
        {
            continue;
        }

        for (const auto& [key, value] : report.facts())
        {
            row->second.facts[key] = value;
        }

        row->second.system = updraft::SystemReport::toJson(report.states);
    }
}

void MachineRows::addAccounts(std::map<std::string, Row>& rows, const std::string& only) const
{
    for (auto& [id, accounts] : AccountStore(m_db).all(only))
    {
        const auto row = rows.find(id);

        if (row == rows.end())
        {
            continue;
        }

        for (const auto& [key, value] : accounts.facts())
        {
            row->second.facts[key] = value;
        }

        row->second.accounts = accounts.toJson();
    }

    for (const auto& [id, terms] : AdminTermStore(m_db).all(only))
    {
        const auto row = rows.find(id);

        if (row == rows.end())
        {
            continue;
        }

        row->second.adminTerms = Json(Json::Array{});

        for (const updraft::AdminTerm& t : terms)
        {
            row->second.adminTerms.push(t.toJson());
        }
    }
}

void MachineRows::addSoftware(std::map<std::string, Row>& rows, const std::string& only) const
{
    for (auto& [id, software] : SoftwareStore(m_db).all(only))
    {
        if (const auto row = rows.find(id); row != rows.end())
        {
            row->second.software = std::move(software);
        }
    }
}

// Tags become facts here, after everything a machine reported, so that conditions and rules can ask for them.
void MachineRows::addAbout(std::map<std::string, Row>& rows, const std::string& only) const
{
    for (auto& [id, about] : MachineAbout(m_db).all(only))
    {
        const auto row = rows.find(id);

        if (row == rows.end())
        {
            continue;
        }

        for (const std::string& t : about.tags)
        {
            row->second.facts[MachineTags::fact(t)] = true;
        }

        row->second.about = about;
    }
}

void MachineRows::addSnapshots(std::map<std::string, Row>& rows, const std::string& only) const
{
    const auto st = rowsOf(
        "SELECT machine, received, platform, agent, host_groups, product, installed, channel, install_mode, ready, delivery FROM machine_state",
        only, " ORDER BY product");
    for (const updraft::db::Row& s : st ? *st : updraft::db::Rows{})
    {
        Row& row = rows[s.text(0)];
        row.id = s.text(0);

        if (s.text(1) > row.lastSeen)
        {
            row.lastSeen = s.text(1);
        }

        if (row.platform.empty())
        {
            row.platform = s.text(2);
        }

        if (row.agent.empty())
        {
            row.agent = s.text(3);
        }

        if (row.groups.empty() && !s.text(4).empty())
        {
            row.groups = Text::split(s.text(4), ',');
        }

        const std::string text = s.text(5);
        const std::string ready = s.text(9);
        const std::string delivery = s.text(10);

        if (text.empty())
        {
            continue; // it has none
        }

        Json po;

        po.set("channel", s.text(7));

        if (!delivery.empty())
        {
            po.set("delivery", delivery);
        }

        po.set("install_mode", s.text(8)).set("installed", s.text(6)).set("product", text);

        if (!ready.empty())
        {
            po.set("ready", ready);
        }

        row.products.push(std::move(po));
        row.facts["product." + text + ".installed"] = s.text(6);
        row.facts["product." + text + ".channel"] = s.text(7);

        if (!ready.empty())
        {
            row.facts["product." + text + ".ready"] = ready;
        }
    }
}
