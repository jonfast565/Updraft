#include "MachineChanges.h"

#include "FleetFields.h"

#include "updraft/base/Text.h"
#include "updraft/fleet/AccountChange.h"
#include "updraft/model/AccountReport.h"
#include "updraft/model/AdminTerm.h"
#include "updraft/model/ComputerDetails.h"
#include "updraft/model/DiskReport.h"
#include "updraft/model/SystemReport.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iterator>

using updraft::ComputerDetails;
using updraft::DiskReport;
using updraft::base::Text;

bool MachineChanges::createTables() const
{
    return m_db.execute(
               "CREATE TABLE IF NOT EXISTS machine_known (machine TEXT NOT NULL, source TEXT NOT NULL, items TEXT NOT NULL, PRIMARY KEY (machine, source))") &&
           m_db.execute(
               "CREATE TABLE IF NOT EXISTS machine_changes (id $ID, machine TEXT NOT NULL, source TEXT NOT NULL, at TEXT NOT NULL, item TEXT NOT NULL, was TEXT NOT NULL, became TEXT NOT NULL)") &&
           m_db.execute("CREATE INDEX IF NOT EXISTS idx_changes_machine ON machine_changes(machine, id)");
}

void MachineChanges::put(Known* k, const std::string& item, const std::string& value)
{
    if (!value.empty() && value != "unknown" && FleetFields::plainText(value, 200))
    {
        k->items[item] = value;
    }
}

std::string MachineChanges::listOf(const std::string& item)
{
    const std::size_t dot = item.find('.');

    return dot == std::string::npos ? std::string() : item.substr(0, dot);
}

std::vector<MachineChanges::Heard> MachineChanges::read(const Json& entry) const
{
    std::vector<Heard> out;
    const std::string& type = entry["type"].asString();

    if (type == "state")
    {
        state(entry, &out);
    }

    if (type == "telemetry")
    {
        telemetry(entry, &out);
    }

    if (type == "disks")
    {
        disks(entry, &out);
    }

    if (type == "accounts")
    {
        accounts(entry, &out);
    }

    if (type == "system")
    {
        system(entry, &out);
    }

    if (type == "software")
    {
        software(entry, &out);
    }

    return out;
}

void MachineChanges::state(const Json& entry, std::vector<Heard>* out) const
{
    const std::string& machine = entry["machine"].asString();

    Heard products
    {
        "state",
        {}
    };

    put(&products.now, "agent", entry["agent"].asString());
    products.now.whole.insert("product");

    for (const Json& p : entry["products"].array())
    {
        put(&products.now, "product." + p["product"].asString(), p["installed"].asString());
    }

    out->push_back(std::move(products));

    Heard name
    {
        "name",
        {},
        entry["label"].asString().empty() && entry["hostname"].asString().empty()
    };

    put(&name.now, "label", entry["label"].asString());
    put(&name.now, "hostname", entry["hostname"].asString());
    out->push_back(std::move(name));

    const auto computer = ComputerDetails::read(entry["computer"]);

    Heard details
    {
        "details",
        {},
        !computer
    };

    if (computer)
    {
        // Two sources may say the same in other words: the name and the system count once.
        if (entry["hostname"].asString().empty())
        {
            put(&details.now, "computer.name", computer->name);
        }

        if (!knows(machine, "telemetry", "os.version"))
        {
            put(&details.now, "computer.system", computer->system);
        }

        put(&details.now, "computer.maker", computer->maker);
        put(&details.now, "computer.model", computer->model);
        put(&details.now, "computer.serial", computer->serial);
        put(&details.now, "computer.processor", computer->processor);

        if (!computer->addresses.empty())
        {
            details.now.whole.insert("address"); // none at all: it was off the network when it looked
        }

        for (const std::string& a : computer->addresses)
        {
            put(&details.now, "address." + a, a);
        }
    }

    out->push_back(std::move(details));
}

// The agent waits for the security settings before it sends facts, so facts without any mean that they are switched
// off.
void MachineChanges::telemetry(const Json& entry, std::vector<Heard>* out) const
{
    Heard load
    {
        "telemetry",
        {},
        true
    };

    Heard security
    {
        "security",
        {},
        true
    };

    for (const auto& [key, value] : entry["facts"].object())
    {
        const bool own = key.starts_with("security.");

        if (own)
        {
            security.off = false;
        }
        else if (key == "os.version" || key == "memory.total_gb" || key.starts_with("package."))
        {
            load.off = false;
        }

        if (own && (value.asString() == "on" || value.asString() == "off"))
        {
            put(&security.now, key, value.asString()); // not why one is unknown
        }

        if (key == "os.version")
        {
            put(&load.now, key, value.asString());
        }

        if (key == "memory.total_gb" && value.asNumber() > 0)
        {
            char gb[32];

            std::snprintf(gb, sizeof gb, "%.1f GB", value.asNumber());
            put(&load.now, key, gb);
        }

        if (!key.starts_with("package.") || !key.ends_with(".state"))
        {
            continue;
        }

        const std::string item = key.substr(0, key.size() - std::string(".state").size());

        if (value.asString() == "absent")
        {
            load.now.items[item] = "";
        }

        if (value.asString() == "installed")
        {
            put(&load.now, item, entry["facts"][item + ".version"].asString());
        }
    }

    out->push_back(std::move(load));
    out->push_back(std::move(security));
}

// A disk is what it is, not the letter it got at this start. One that could not be read makes the list no whole list.
void MachineChanges::disks(const Json& entry, std::vector<Heard>* out)
{
    const auto report = DiskReport::read(entry["report"]);

    Heard heard
    {
        "disks",
        {},
        !report
    };

    bool whole = report && !report->disks.empty();

    std::map<std::string, int> alike;
    for (const DiskReport::Disk& d : report ? report->disks : std::vector<DiskReport::Disk>{})
    {
        if (d.reason == "timeout" || d.reason == "failed")
        {
            whole = false;
            continue;
        }

        std::string name = (d.model.empty() ? d.name : d.model) + ", " + std::to_string(std::llround(d.sizeGb)) + " GB";

        if (const int n = ++alike[name]; n > 1)
        {
            name += " (" + std::to_string(n) + ")";
        }

        if (FleetFields::plainText(name, 200))
        {
            heard.now.items["disk." + name] = DiskReport::healthName(d.health);
        }
    }

    if (whole)
    {
        heard.now.whole.insert("disk");
    }

    out->push_back(std::move(heard));
}

// How the operating system's settings stand. One that nobody can tell makes the list no whole list.
void MachineChanges::system(const Json& entry, std::vector<Heard>* out)
{
    using Is = updraft::SystemState::Is;
    const auto report = updraft::SystemReport::read(entry["report"]);

    Heard heard
    {
        "system",
        {},
        !report
    };

    bool whole = bool(report);

    for (const auto& [id, s] : report ? report->states : updraft::SystemReport::States{})
    {
        whole = whole && s.is != Is::Unknown;
        put(&heard.now, "kept." + id, updraft::SystemState::word(s.is));
    }

    if (whole)
    {
        heard.now.whole.insert("kept");
    }

    out->push_back(std::move(heard));
}

// What the agent did about them. A report that comes a second time tells nothing new.
void MachineChanges::events(const Json& entry, const std::string& now) const
{
    const std::string& machine = entry["machine"].asString();
    const auto report = updraft::SystemReport::read(entry["report"]);

    if (!report || report->events.empty())
    {
        return;
    }

    bool any = false;
    const Known before = known(machine, "system-told", &any);

    const Known after
    {
        { { "at", report->at } },
        {}
    };

    if (after == before)
    {
        return;
    }

    std::vector<Change> changes;

    for (const auto& e : report->events)
    {
        changes.push_back({ "kept." + e.id, {}, e.what });
    }

    keep(machine, "system-told", after);
    add(machine, "system", changes, now);
}

// Who administers the machine. One of whom that is not certain is neither new nor gone, so the list then is no whole
// list.
void MachineChanges::accounts(const Json& entry, std::vector<Heard>* out)
{
    using Is = updraft::AccountReport::Is;
    const auto report = updraft::AccountReport::read(entry["report"]);

    Heard heard
    {
        "accounts",
        {},
        !report
    };

    bool whole = report && report->whole && report->reason.empty();

    for (const auto& a : report ? report->accounts : std::vector<updraft::AccountReport::Account>{})
    {
        whole = whole && a.admin != Is::Unknown;

        if (a.admin == Is::Yes)
        {
            put(&heard.now, "admin." + a.name, "yes");
        }
    }

    if (whole)
    {
        heard.now.whole.insert("admin");
    }

    out->push_back(std::move(heard));
}

// Times as administrator are events, not a state: each begins and ends in the history, the first ones and those that
// were over before anybody heard of them, too.
void MachineChanges::terms(const Json& entry, const std::string& now) const
{
    using updraft::AdminTerm;
    const std::string& machine = entry["machine"].asString();
    bool any = false;
    const Known before = known(machine, "terms", &any);
    Known after;
    std::vector<Change> changes;

    for (const AdminTerm& t : AdminTerm::readAll(entry["terms"]).value_or(std::vector<AdminTerm>{}))
    {
        const auto was = before.items.find(t.id);
        const std::string item = "rights." + t.account;
        const std::string given = FleetFields::left("for " + updraft::fleet::AccountChange::howLong(int(t.minutes)) +
                                                        (t.how == "ahead" ? ", allowed beforehand"
                                                         : t.by.empty()   ? ""
                                                                          : ", allowed by " + t.by) +
                                                        (t.why.empty() ? "" : ": " + t.why),
                                                    200);
        std::string added;

        for (const std::string& n : t.added)
        {
            added += (added.empty() ? ", new administrators: " : ", ") + n;
        }

        const std::string state = t.state == AdminTerm::State::Ended
                                      ? FleetFields::left("ended (" + t.end + ")" + added, 200)
                                  : t.state == AdminTerm::State::Kept ? "not taken back (" + t.trouble + ")"
                                                                      : "running";

        after.items[t.id] = state;

        if (was == before.items.end())
        {
            changes.push_back({ item, {}, given });
        }

        if (state != "running" && (was == before.items.end() || was->second != state))
        {
            changes.push_back({ item, given, state });
        }
    }

    if (!(after == before))
    {
        keep(machine, "terms", after);
    }

    add(machine, "terms", changes, now);
}

// Only system packages: products are in the state already. With facts about packages (telemetry) those say it better.
void MachineChanges::software(const Json& entry, std::vector<Heard>* out) const
{
    Heard heard
    {
        "software",
        {}
    };

    heard.now.whole.insert("software");

    for (const Json& p : entry["packages"].array())
    {
        if (p["kind"].asString() == "system")
        {
            put(&heard.now, "software." + p["id"].asString(), p["version"].asString());
        }
    }

    if (knows(entry["machine"].asString(), "telemetry", "package."))
    {
        return forget(entry["machine"].asString(), "software", false);
    }

    out->push_back(std::move(heard));
}

// What a kernel calls all of the memory differs by a few MB from version to version.
bool MachineChanges::same(const std::string& item, const std::string& a, const std::string& b)
{
    if (a == b)
    {
        return true;
    }

    if (item.starts_with("disk.") && (a == "unknown" || b == "unknown"))
    {
        return !a.empty() && !b.empty();
    }

    if (item != "memory.total_gb")
    {
        return false;
    }

    const double x = std::strtod(a.c_str(), nullptr);
    const double y = std::strtod(b.c_str(), nullptr);

    return std::fabs(x - y) < 0.03 * std::max(x, y);
}

void MachineChanges::compare(Known* known, const std::string& item, const std::string& value, std::vector<Change>* out)
{
    const auto it = known->items.find(item);
    const std::string was = it == known->items.end() ? std::string() : it->second;
    const bool comparable = it != known->items.end() || known->whole.contains(listOf(item));

    if (comparable && same(item, was, value))
    {
        if (was == "unknown")
        {
            known->items[item] = value;
        }

        return; // the old value stays, so that small steps add up
    }

    if (comparable)
    {
        out->push_back({ item, was, value });
    }

    known->items[item] = value;
}

// Makes `known` what is known now.
std::vector<MachineChanges::Change> MachineChanges::between(Known* known, const Known& now)
{
    std::vector<Change> out;

    for (const auto& [item, value] : now.items)
    {
        compare(known, item, value, &out);
    }

    for (auto it = known->items.begin(); it != known->items.end();)
    {
        const bool gone = !now.items.contains(it->first) && now.whole.contains(listOf(it->first));

        if (gone)
        {
            out.push_back({ it->first, it->second, {} });
        }

        it = gone ? known->items.erase(it) : std::next(it);
    }

    known->whole.insert(now.whole.begin(), now.whole.end());
    return out;
}

void MachineChanges::note(const Json& entry, const std::string& now) const
{
    const std::string& machine = entry["machine"].asString();

    if (entry["type"].asString() == "admin_terms")
    {
        return terms(entry, now);
    }

    if (entry["type"].asString() == "system")
    {
        events(entry, now);
    }

    for (const Heard& h : read(entry))
    {
        if (h.off)
        {
            forget(machine, h.source, true);
            continue;
        }

        bool any = false;
        const Known before = known(machine, h.source, &any);
        Known after = any ? before : h.now;
        const auto changes = any ? between(&after, h.now) : std::vector<Change>{};

        if (!any || !(after == before))
        {
            keep(machine, h.source, after);
        }

        add(machine, h.source, changes, now);
    }
}

bool MachineChanges::knows(const std::string& machine, const std::string& source, const std::string& item) const
{
    bool any = false;
    const Known currentKnown = known(machine, source, &any);
    const auto it = currentKnown.items.lower_bound(item);

    return it != currentKnown.items.end() && (item.ends_with(".") ? it->first.starts_with(item) : it->first == item);
}

MachineChanges::Known MachineChanges::known(const std::string& machine, const std::string& source, bool* any) const
{
    Known known;
    const auto row =
        m_db.queryRow("SELECT items FROM machine_known WHERE machine = ? AND source = ?", { machine, source });
    const auto parsed = row ? Json::parse(row->text(0)) : std::nullopt;
    *any = parsed.has_value();

    if (!parsed)
    {
        return known;
    }

    for (const auto& [item, value] : (*parsed)["items"].object())
    {
        known.items[item] = value.asString();
    }

    for (const Json& w : (*parsed)["whole"].array())
    {
        known.whole.insert(w.asString());
    }

    return known;
}

void MachineChanges::keep(const std::string& machine, const std::string& source, const Known& k) const
{
    Json items = Json::Object{};
    Json whole = Json::Array{};

    for (const auto& [item, value] : k.items)
    {
        items.set(item, value);
    }

    for (const std::string& w : k.whole)
    {
        whole.push(w);
    }

    m_db.execute(
        "INSERT INTO machine_known(machine, source, items) VALUES (?,?,?) ON CONFLICT(machine, source) DO UPDATE SET items = excluded.items",
        { machine, source, Json().set("items", std::move(items)).set("whole", std::move(whole)).dump() });
}

void MachineChanges::forget(const std::string& machine, const std::string& source, bool history) const
{
    m_db.execute("DELETE FROM machine_known WHERE machine = ? AND source = ?", { machine, source });

    if (history && m_db.changes() > 0)
    {
        m_db.execute("DELETE FROM machine_changes WHERE machine = ? AND source = ?", { machine, source });
    }
}

void MachineChanges::add(const std::string& machine, const std::string& source, const std::vector<Change>& changes,
                         const std::string& now) const
{
    for (const Change& c : changes)
    {
        m_db.execute("INSERT INTO machine_changes(machine, source, at, item, was, became) VALUES (?,?,?,?,?,?)",
                     { machine, source, now, c.item, c.before, c.after });
    }

    if (!changes.empty())
    {
        m_db.execute(
            "DELETE FROM machine_changes WHERE machine = ? AND id <= (SELECT id FROM machine_changes WHERE machine = ? ORDER BY id DESC LIMIT 1 OFFSET ?)",
            { machine, machine, kMostPerMachine });
    }
}

MachineChanges::Json MachineChanges::list(const std::string& machine, std::int64_t before, int limit, bool* more) const
{
    std::string sql = "SELECT id, machine, at, item, was, became FROM machine_changes WHERE id < ?";
    updraft::db::Params with{ before > 0 ? before : INT64_MAX };

    if (!machine.empty())
    {
        sql += " AND machine = ?";
        with.push_back(machine);
    }

    with.push_back(std::int64_t(limit) + 1);

    const auto rows = m_db.query(sql + " ORDER BY id DESC LIMIT ?", with);
    Json out = Json::Array{};
    *more = rows && rows->size() > std::size_t(limit);

    for (const updraft::db::Row& q : rows ? *rows : updraft::db::Rows{})
    {
        if (out.size() == std::size_t(limit))
        {
            break;
        }

        out.push(Json()
                     .set("id", q.integer(0))
                     .set("machine", q.text(1))
                     .set("at", q.text(2))
                     .set("item", q.text(3))
                     .set("before", q.text(4))
                     .set("after", q.text(5)));
    }

    return out;
}

std::int64_t MachineChanges::removeOld(const std::string& cutoff, std::int64_t most) const
{
    if (!m_db.execute(
            "DELETE FROM machine_changes WHERE at < ? AND id IN (SELECT id FROM machine_changes ORDER BY id LIMIT ?)",
            { cutoff, most }))
    {
        return -1;
    }

    return m_db.changes();
}
