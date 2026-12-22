#include "MachineAbout.h"

#include "updraft/base/Text.h"
#include "updraft/fleet/AuditRecord.h"
#include "updraft/fleet/MachineTags.h"

#include <algorithm>
#include <set>

using updraft::base::Text;
using updraft::base::Time;
using updraft::fleet::MachineTags;
using Json = MachineAbout::Json;

bool MachineAbout::createTables() const
{
    return m_db.execute(R"(CREATE TABLE IF NOT EXISTS machine_about (
        machine TEXT PRIMARY KEY, tags TEXT NOT NULL, note TEXT NOT NULL, changed TEXT NOT NULL, changed_by TEXT NOT NULL))");
}

std::map<std::string, MachineAbout::Entry> MachineAbout::all() const
{
    std::map<std::string, Entry> out;
    const auto rows = m_db.query("SELECT machine, tags, note, changed, changed_by FROM machine_about");
    for (const updraft::db::Row &r : rows ? *rows : updraft::db::Rows{}) {
        Entry e{{}, r.text(2), r.text(4), r.text(3)};
        if (!r.text(1).empty()) e.tags = Text::split(r.text(1), ',');
        out[r.text(0)] = std::move(e);
    }
    return out;
}

std::optional<MachineAbout::Change> MachineAbout::Change::parse(const Json &body, std::string *why)
{
    const auto refuse = [&](const char *reason) { *why = reason; return std::nullopt; };
    Change c;
    std::vector<std::string> tags;
    if (!MachineTags::read(body["tags"], &tags, why) || !MachineTags::read(body["add"], &c.add, why) || !MachineTags::read(body["remove"], &c.remove, why)) return std::nullopt;
    if (body.contains("tags")) c.tags = std::move(tags);
    if (body.contains("note")) {
        if (!body["note"].isString() || !MachineTags::validNote(body["note"].asString())) return refuse("a note is at most 500 characters of plain text");
        c.note = body["note"].asString();
    }
    if (!c.tags && !c.note && c.add.empty() && c.remove.empty()) return refuse("nothing to change: give tags, note, add or remove");
    if (c.tags && (!c.add.empty() || !c.remove.empty())) return refuse("give either tags, or add and remove");
    return c;
}

Json MachineAbout::Change::summary() const
{
    const auto list = [](const std::vector<std::string> &v) { return Json(Json::Array(v.begin(), v.end())); };
    Json o{Json::Object{}};
    if (tags) o.set("tags", list(*tags));
    if (!add.empty()) o.set("added", list(add));
    if (!remove.empty()) o.set("removed", list(remove));
    if (note) o.set("note_changed", true);
    return o;
}

bool MachineAbout::apply(const Change &c, Entry *e, std::string *why)
{
    std::set<std::string> tags(e->tags.begin(), e->tags.end());
    if (c.tags) tags = {c.tags->begin(), c.tags->end()};
    tags.insert(c.add.begin(), c.add.end());
    for (const std::string &t : c.remove) tags.erase(t);
    if (c.note) e->note = *c.note;
    e->tags.assign(tags.begin(), tags.end());
    if (e->tags.size() <= MachineTags::kMaxTags) return true;
    *why = "a machine can have at most " + std::to_string(MachineTags::kMaxTags) + " tags";
    return false;
}

bool MachineAbout::save(const std::string &machine, const Entry &e) const
{
    if (e.empty()) return m_db.execute("DELETE FROM machine_about WHERE machine = ?", {machine});
    return m_db.execute("INSERT INTO machine_about(machine, tags, note, changed, changed_by) VALUES (?,?,?,?,?) ON CONFLICT(machine) DO UPDATE SET "
                        "tags = excluded.tags, note = excluded.note, changed = excluded.changed, changed_by = excluded.changed_by",
                        {machine, Text::join(e.tags, ","), e.note, e.at, e.by});
}

bool MachineAbout::change(const std::vector<std::string> &machines, const Change &c, const std::string &by, updraft::base::TimePoint now, std::string *why) const
{
    auto entries = all();
    updraft::db::Transaction tx(m_db);
    *why = "the server could not save it";
    if (!tx.started()) return false;
    for (const std::string &id : machines) {
        Entry &e = entries[id];
        if (!apply(c, &e, why)) return false;
        e.by = updraft::fleet::AuditEntry::clean(by, 64);
        e.at = Time::toIso(now);
        if (!save(id, e)) return false;
    }
    return tx.commit();
}
