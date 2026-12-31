#include "MachineAbout.h"

#include "updraft/base/Text.h"
#include "updraft/db/Transaction.h"
#include "updraft/fleet/AuditEntry.h"
#include "updraft/rule_lang/MachineTags.h"

#include <algorithm>
#include <iterator>
#include <set>
#include <utility>

using updraft::base::Text;
using updraft::base::Time;
using updraft::fleet::MachineCategories;
using updraft::fleet::MachineTags;
using Json = MachineAbout::Json;

bool MachineAbout::createTables() const
{
    return m_db.execute(R"(CREATE TABLE IF NOT EXISTS machine_about (
        machine TEXT PRIMARY KEY, tags TEXT NOT NULL, note TEXT NOT NULL, changed TEXT NOT NULL, changed_by TEXT NOT NULL))");
}

std::map<std::string, MachineAbout::Entry> MachineAbout::all(const std::string& only) const
{
    std::map<std::string, Entry> out;

    const auto rows = m_db.query("SELECT machine, tags, note, changed, changed_by FROM machine_about" +
                                     std::string(only.empty() ? "" : " WHERE machine = ?"),
                                 only.empty() ? updraft::db::Params{} : updraft::db::Params{ only });
    for (const updraft::db::Row& r : rows ? *rows : updraft::db::Rows{})
    {
        Entry entry
        {
            {},
            r.text(2),
            r.text(4),
            r.text(3)
        };

        if (!r.text(1).empty())
        {
            entry.tags = Text::split(r.text(1), ',');
        }

        out[r.text(0)] = std::move(entry);
    }

    return out;
}

std::optional<MachineAbout::Change> MachineAbout::Change::parse(const Json& body, std::string* why)
{
    const auto refuse = [&](const char* reason)
    {
        *why = reason;

        return std::nullopt;
    };

    Change change;
    std::vector<std::string> tags;

    if (!MachineTags::read(body["tags"], &tags, why) || !MachineTags::read(body["add"], &change.add, why) ||
        !MachineTags::read(body["remove"], &change.remove, why))
    {
        return std::nullopt;
    }

    if (body.contains("tags"))
    {
        change.tags = std::move(tags);
    }

    if (body.contains("note"))
    {
        if (!body["note"].isString() || !MachineTags::validNote(body["note"].asString()))
        {
            return refuse("a note is at most 500 characters of plain text");
        }

        change.note = body["note"].asString();
    }

    if (!change.tags && !change.note && change.add.empty() && change.remove.empty())
    {
        return refuse("nothing to change: give tags, note, add or remove");
    }

    if (change.tags && (!change.add.empty() || !change.remove.empty()))
    {
        return refuse("give either tags, or add and remove");
    }

    return change;
}

// Every value of the category goes, then the one that was chosen comes.
std::optional<MachineAbout::Change> MachineAbout::Change::toValues(const Json& set, const MachineCategories& categories,
                                                                   std::string* why)
{
    const auto refuse = [&](const std::string& reason)
    {
        *why = reason;

        return std::nullopt;
    };

    Change change;
    change.values = true;

    for (const auto& [id, value] : set.object())
    {
        const std::string prefix = id + ".";
        const auto* category = categories.owner(prefix);

        if (!category)
        {
            return refuse("there is no category \"" + updraft::fleet::AuditEntry::clean(id, 40) + "\"");
        }

        if (!value.isNull() && !categories.value(prefix + value.asString()))
        {
            return refuse(category->name + " has no value \"" +
                          updraft::fleet::AuditEntry::clean(value.asString(), 40) + "\"");
        }

        for (const auto& v : category->values)
        {
            change.remove.push_back(category->tag(v));
        }

        if (!value.isNull())
        {
            change.add.push_back(prefix + value.asString());
        }
    }

    return change;
}

Json MachineAbout::Change::summary() const
{
    const auto list = [](const std::vector<std::string>& v)
    {
        return Json(Json::Array(v.begin(), v.end()));
    };

    Json json
    {
        Json::Object{}
    };

    if (tags)
    {
        json.set("tags", list(*tags));
    }

    if (!add.empty())
    {
        json.set("added", list(add));
    }

    if (!remove.empty())
    {
        json.set("removed", list(remove));
    }

    if (note)
    {
        json.set("note_changed", true);
    }

    return json;
}

bool MachineAbout::apply(const Change& c, const MachineCategories& categories, Entry* e, std::string* why)
{
    const auto before = categories.valuesIn(e->tags);
    std::set<std::string> tags(e->tags.begin(), e->tags.end());

    if (c.tags)
    {
        tags = { c.tags->begin(), c.tags->end() };
    }

    for (const std::string& t : c.remove)
    {
        tags.erase(t);
    }

    tags.insert(c.add.begin(), c.add.end());

    if (c.note)
    {
        e->note = *c.note;
    }

    const std::vector<std::string> had = std::exchange(e->tags, { tags.begin(), tags.end() });

    if (*why = categories.problem(e->tags); !why->empty())
    {
        return false;
    }

    for (const std::string& t : e->tags)
    {
        // a category that has no values yet claims no tags
        const auto* owner = c.values || std::ranges::find(had, t) != had.end() ? nullptr : categories.owner(t);
        if (owner && !owner->values.empty())
        {
            *why = "\"" + t + "\" would be a value of " + owner->name + ", which is set as a category";

            return false;
        }
    }

    if (!c.values && categories.valuesIn(e->tags) != before)
    {
        *why = "a category's value is not removed as a tag";

        return false;
    }

    if (e->tags.size() <= MachineTags::kMaxTags)
    {
        return true;
    }

    *why = "a machine can have at most " + std::to_string(MachineTags::kMaxTags) + " tags";

    return false;
}

std::set<std::string> MachineAbout::touched(const std::vector<std::string>& machines, const Change& c) const
{
    std::set<std::string> out;

    const auto entries = all();
    for (const std::string& id : machines)
    {
        const auto it = entries.find(id);
        const std::set<std::string> had = it == entries.end()
                                              ? std::set<std::string>()
                                              : std::set<std::string>(it->second.tags.begin(), it->second.tags.end());
        std::set<std::string> gets = c.tags ? std::set<std::string>(c.tags->begin(), c.tags->end()) : had;

        for (const std::string& t : c.remove)
        {
            gets.erase(t);
        }

        gets.insert(c.add.begin(), c.add.end());
        std::set_symmetric_difference(had.begin(), had.end(), gets.begin(), gets.end(), std::inserter(out, out.end()));
    }

    return out;
}

bool MachineAbout::save(const std::string& machine, const Entry& e) const
{
    if (e.empty())
    {
        return m_db.execute("DELETE FROM machine_about WHERE machine = ?", { machine });
    }

    return m_db.execute(
        "INSERT INTO machine_about(machine, tags, note, changed, changed_by) VALUES (?,?,?,?,?) ON CONFLICT(machine) DO UPDATE SET "
        "tags = excluded.tags, note = excluded.note, changed = excluded.changed, changed_by = excluded.changed_by",
        { machine, Text::join(e.tags, ","), e.note, e.at, e.by });
}

bool MachineAbout::change(const std::vector<std::string>& machines, const Change& c,
                          const MachineCategories& categories, const std::string& by, updraft::base::TimePoint now,
                          std::string* why) const
{
    auto entries = all();
    updraft::db::Transaction tx(m_db);
    *why = "the server could not save it";

    if (!tx.started())
    {
        return false;
    }

    for (const std::string& id : machines)
    {
        Entry& entry = entries[id];

        if (!apply(c, categories, &entry, why))
        {
            return false;
        }

        entry.by = updraft::fleet::AuditEntry::clean(by, 128);
        entry.at = Time::toIso(now);

        if (!save(id, entry))
        {
            return false;
        }
    }

    return tx.commit();
}
