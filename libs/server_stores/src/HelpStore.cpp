#include "HelpStore.h"

#include "FleetFields.h"
#include "updraft/base/Time.h"

using updraft::HelpRequest;
using updraft::HelpState;
using updraft::base::Json;
using updraft::base::Time;
using State = HelpState::State;

Json HelpStore::Item::toJson() const
{
    Json json = Json()
                    .set("number", number)
                    .set("machine", machine)
                    .set("received", received)
                    .set("state", HelpState::name(state))
                    .set("request", request.toJson());

    if (!by.empty())
    {
        json.set("by", by).set("changed", changed);
    }

    return json;
}

bool HelpStore::createTables() const
{
    return m_db.execute(
        "CREATE TABLE IF NOT EXISTS help_requests (id $ID, machine TEXT NOT NULL, request TEXT NOT NULL, received TEXT NOT NULL, body TEXT NOT NULL, state TEXT NOT NULL, "
        "who TEXT NOT NULL, changed TEXT NOT NULL, UNIQUE(machine, request))");
}

// One that comes twice (its answer was lost) is there already. The limit counts by this server's clock.
bool HelpStore::store(const Json& entry, const std::string& now) const
{
    const std::string& machine = entry["machine"].asString();
    const auto request = HelpRequest::read(entry["request"]);

    if (!FleetFields::machineId(machine) || !request)
    {
        return false;
    }

    if (m_db.queryRow("SELECT id FROM help_requests WHERE machine = ? AND request = ?", { machine, request->id }))
    {
        return true;
    }

    const std::string yesterday = Time::toIso(Time::parseIso(now).value_or(Time::now()) - std::chrono::hours(24));
    const auto today =
        m_db.queryRow("SELECT COUNT(*) FROM help_requests WHERE machine = ? AND received > ?", { machine, yesterday });
    const auto open = m_db.queryRow("SELECT COUNT(*) FROM help_requests WHERE state <> 'closed'");
    if (!today || today->integer(0) >= HelpRequest::kPerDay || !open || open->integer(0) >= kMostOpen)
    {
        return false;
    }

    return m_db.execute(
        "INSERT INTO help_requests(machine, request, received, body, state, who, changed) VALUES (?,?,?,?,'sent','',?)",
        { machine, request->id, now, request->toJson().dump(), now });
}

std::vector<HelpStore::Item> HelpStore::read(const std::string& where, const updraft::db::Params& with,
                                             std::size_t most) const
{
    std::vector<Item> out;

    const auto rows = m_db.query("SELECT id, machine, received, body, state, who, changed FROM help_requests " + where +
                                     " ORDER BY id DESC LIMIT " + std::to_string(most),
                                 with);
    for (const auto& q : rows.value_or(updraft::db::Rows{}))
    {
        const auto body = Json::parse(q.text(3));
        auto request = body ? HelpRequest::read(*body) : std::nullopt;
        if (request)
        {
            out.push_back(
            {
                q.integer(0), q.text(1), q.text(2), q.text(5), q.text(6), std::move(*request),
                HelpState::stateOf(q.text(4)).value_or(State::Sent)
            });
        }
    }

    return out;
}

std::vector<HelpStore::Item> HelpStore::list(bool closedToo) const
{
    return read(closedToo ? "" : "WHERE state <> 'closed'", {}, kMostListed);
}

std::vector<HelpStore::Item> HelpStore::waiting() const
{
    return read("WHERE state = 'sent'", {}, kMostListed);
}

HelpStore::Moved HelpStore::move(std::int64_t number, State to, const std::string& by, const std::string& now,
                                 std::string* machine) const
{
    const auto row = m_db.queryRow("SELECT machine, state, who FROM help_requests WHERE id = ?", { number });

    if (!row)
    {
        return Moved::Unknown;
    }

    *machine = row->text(0);

    const auto from = HelpState::stateOf(row->text(1)).value_or(State::Sent);
    if (to == State::Sent || from == State::Closed || (from == to && row->text(2) == by))
    {
        return Moved::Already;
    }

    return m_db.execute("UPDATE help_requests SET state = ?, who = ?, changed = ? WHERE id = ?",
                        { HelpState::name(to), by, now, number })
               ? Moved::Done
               : Moved::Failed;
}

Json HelpStore::states(const std::string& machine) const
{
    Json list
    {
        Json::Array{}
    };

    for (const Item& i : read("WHERE machine = ?", { machine }, HelpState::kMost))
    {
        list.push(HelpState{ i.request.id, i.state, i.changed }.toJson());
    }

    return list;
}

std::int64_t HelpStore::removeOld(const std::string& before, std::int64_t most) const
{
    if (!m_db.execute(
            "DELETE FROM help_requests WHERE id IN (SELECT id FROM help_requests WHERE changed < ? ORDER BY id LIMIT ?)",
            { before, most }))
    {
        return -1;
    }

    return m_db.changes();
}
