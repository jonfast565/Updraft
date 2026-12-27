#include "SoftwareStore.h"

#include "FleetFields.h"

#include "updraft/base/Text.h"
#include "updraft/model/Grant.h"

#include <algorithm>
#include <set>

using updraft::Grant;
using updraft::base::Text;

// Of what a machine sends only the known members are kept.
bool SoftwareStore::readPackage(const SoftwareStore::Json& p, std::set<std::string>* seen, SoftwareStore::Json* out)
{
    const std::string& id = p["id"].asString();
    const std::string& kind = p["kind"].asString();
    const std::string& version = p["version"].asString();
    const std::string& by = p["by"].asString();

    if (!Grant::validId(id) || !seen->insert(id).second || version.empty() || !FleetFields::plainText(version, 100))
    {
        return false;
    }

    if ((kind != "release" && kind != "system") || (by != "person" && by != "fleet"))
    {
        return false;
    }

    out->push(SoftwareStore::Json().set("id", id).set("kind", kind).set("version", version).set("by", by));
    return true;
}

// Why assigned software is not there, in the words of SoftwareOffer.
bool SoftwareStore::readMissing(const SoftwareStore::Json& m, SoftwareStore::Json* out)
{
    if (!m.isNull() && (!m.isObject() || m.size() > SoftwareStore::kMaxPackages))
    {
        return false;
    }

    *out = SoftwareStore::Json::Object{};
    for (const auto& [id, one] : m.object())
    {
        const std::string& why = one["why"].asString();
        const auto number = one["number"].integer();

        if (!Grant::validId(id) || !number || *number < 0 || why.size() > 24 ||
            why.find_first_not_of("abcdefghijklmnopqrstuvwxyz-") != std::string::npos)
        {
            return false;
        }

        out->set(id, SoftwareStore::Json().set("number", *number).set("why", why));
    }

    return true;
}

bool SoftwareStore::validNote(const std::string& note)
{
    const auto matches = [](unsigned char c)
    {
        return (c < 0x20 && c != '\n') || c == 0x7f;
    };

    return Text::utf16Length(note) <= SoftwareStore::kMaxNote && std::ranges::none_of(note, matches);
}

bool SoftwareStore::createTables() const
{
    return m_db.execute(
               "CREATE TABLE IF NOT EXISTS machine_software (machine TEXT PRIMARY KEY, received TEXT NOT NULL, software TEXT NOT NULL)") &&
           m_db.execute(
               "CREATE TABLE IF NOT EXISTS software_requests (id $ID, machine TEXT NOT NULL, package TEXT NOT NULL, note TEXT NOT NULL, received TEXT NOT NULL, UNIQUE(machine, package))");
}

bool SoftwareStore::store(const Json& o, const std::string& now) const
{
    const std::string& machine = o["machine"].asString();
    const std::string& manager = o["manager"].asString();
    const auto catalog = o["catalog"].integer();

    if (!FleetFields::machineId(machine) || !catalog || *catalog < -1 || !o["packages"].isArray() ||
        o["packages"].size() > kMaxPackages)
    {
        return false;
    }

    if (!manager.empty() && std::ranges::find(Grant::managers(), manager) == Grant::managers().end())
    {
        return false;
    }

    Json packages = Json::Array{};

    std::set<std::string> seen;
    for (const Json& p : o["packages"].array())
    {
        if (!readPackage(p, &seen, &packages))
        {
            return false;
        }
    }

    Json missing;

    if (!readMissing(o["missing"], &missing))
    {
        return false;
    }

    Json kept = Json()
                    .set("catalog", *catalog)
                    .set("manager", manager)
                    .set("packages", std::move(packages))
                    .set("received", now);

    if (missing.size() > 0)
    {
        kept.set("missing", std::move(missing));
    }

    return m_db.execute(
        "INSERT INTO machine_software(machine, received, software) VALUES (?,?,?) ON CONFLICT(machine) DO UPDATE SET received = excluded.received, software = excluded.software",
        { machine, now, kept.dump() });
}

bool SoftwareStore::storeRequest(const Json& o, const std::string& now) const
{
    const std::string& machine = o["machine"].asString();
    const std::string& package = o["package"].asString();
    const std::string& note = o["note"].asString();

    if (!FleetFields::machineId(machine) || !Grant::validId(package) || !validNote(note))
    {
        return false;
    }

    const auto others = m_db.queryRow("SELECT COUNT(*) FROM software_requests WHERE machine = ? AND package <> ?",
                                      { machine, package });
    if (!others || others->integer(0) >= kMaxAskedPerMachine)
    {
        return false;
    }

    m_db.execute("DELETE FROM software_declined WHERE machine = ? AND package = ?",
                 { machine, package }); // Assignments: the answer before no longer counts
    return m_db.execute(
        "INSERT INTO software_requests(machine, package, note, received) VALUES (?,?,?,?) ON CONFLICT(machine, package) DO UPDATE SET note = excluded.note, received = excluded.received",
        { machine, package, note, now });
}

std::map<std::string, SoftwareStore::Json> SoftwareStore::all(const std::string& only) const
{
    std::map<std::string, Json> out;

    const auto rows = m_db.query("SELECT machine, software FROM machine_software" +
                                     std::string(only.empty() ? "" : " WHERE machine = ?"),
                                 only.empty() ? updraft::db::Params{} : updraft::db::Params{ only });
    for (const updraft::db::Row& q : rows ? *rows : updraft::db::Rows{})
    {
        if (auto parsed = Json::parse(q.text(1)))
        {
            out.emplace(q.text(0), std::move(*parsed));
        }
    }

    return out;
}

SoftwareStore::Json SoftwareStore::requests() const
{
    Json out = Json::Array{};

    const auto rows = m_db.query("SELECT id, machine, package, note, received FROM software_requests ORDER BY id");
    for (const updraft::db::Row& q : rows ? *rows : updraft::db::Rows{})
    {
        out.push(Json()
                     .set("id", q.integer(0))
                     .set("machine", q.text(1))
                     .set("package", q.text(2))
                     .set("note", q.text(3))
                     .set("at", q.text(4)));
    }

    return out;
}
