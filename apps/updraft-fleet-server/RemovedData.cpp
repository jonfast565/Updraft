#include "RemovedData.h"

#include <utility>

using updraft::base::Json;
using updraft::fleet::Removed;

bool RemovedData::createTables(std::string* err) const
{
    const bool ok = m_db.execute(R"(CREATE TABLE IF NOT EXISTS removed_data (
            kind TEXT NOT NULL, id TEXT NOT NULL, machine TEXT NOT NULL, at TEXT NOT NULL, reason TEXT NOT NULL,
            amount BIGINT NOT NULL, last_active TEXT NOT NULL, unfinished INTEGER NOT NULL, answered INTEGER NOT NULL, PRIMARY KEY (kind, id, machine)))");

    if (!ok && err)
    {
        *err = m_db.lastError();
    }

    return ok;
}

const char* RemovedData::kindName(Kind k)
{
    return k == Kind::Output ? "output" : k == Kind::Command ? "command" : "install";
}

bool RemovedData::mark(Kind kind, const std::string& id, const std::string& machine, const Removed& why,
                       const std::string& lastActive) const
{
    return m_db.execute(
        "INSERT INTO removed_data(kind, id, machine, at, reason, amount, last_active, unfinished, answered) VALUES (?,?,?,?,?,?,?,?,?) "
        "ON CONFLICT(kind, id, machine) DO UPDATE SET at = excluded.at, reason = excluded.reason, amount = excluded.amount, "
        "last_active = excluded.last_active, unfinished = excluded.unfinished, answered = excluded.answered",
        {
            kindName(kind), id, machine, why.at, why.reason == Removed::Reason::Age ? "age" : "cap", why.limit,
            lastActive, why.unfinished, std::int64_t(why.answered)
        });
}

std::optional<Removed> RemovedData::find(Kind kind, const std::string& id, const std::string& machine) const
{
    const auto row = m_db.queryRow(
        "SELECT at, reason, amount, unfinished, answered FROM removed_data WHERE kind = ? AND id = ? AND machine = ?",
        { kindName(kind), id, machine });

    if (!row)
    {
        return std::nullopt;
    }

    return Removed
    {
        row->text(0), row->text(1) == "cap" ? Removed::Reason::Cap : Removed::Reason::Age, row->integer(2),
        row->integer(3), row->integer(4) != 0
    };
}

// Adds "output_removed" to the entries of answer[list] whose text is gone. keyOf gives an entry's (log id, machine).
template <typename KeyOf>
void RemovedData::annotateList(Json* answer, const char* list, KeyOf keyOf) const
{
    Json out = Json::Array{};

    for (Json entry : (*answer)[list].array())
    {
        const std::pair<std::string, std::string> key = keyOf(entry);
        if (const auto why = find(Kind::Output, key.first, key.second))
        {
            entry.set("output_removed", why->toJson());
        }

        out.push(std::move(entry));
    }

    answer->set(list, std::move(out));
}

void RemovedData::annotateJobs(Json* answer) const
{
    annotateList(answer, "jobs",
                 [](const Json& j)
                 {
                     return std::pair(j["command"].asString(), j["machine"].asString());
                 });

    if (RetentionPolicy::limited(m_policy.commandsDays))
    {
        answer->set("kept_days", *m_policy.commandsDays);
    }
}

void RemovedData::annotateMachines(const std::string& command, Json* answer) const
{
    annotateList(answer, "machines",
                 [&](const Json& m)
                 {
                     return std::pair(command, m["machine"].asString());
                 });
}

void RemovedData::annotateInstalls(const std::string& machine, Json* answer) const
{
    annotateList(answer, "installs",
                 [&](const Json& i)
                 {
                     return std::pair(i["log"].asString(), machine);
                 });

    if (RetentionPolicy::limited(m_policy.reportsDays))
    {
        answer->set("kept_days", *m_policy.reportsDays);
    }
}

void RemovedData::annotateOutput(const std::string& id, const std::string& machine, Json* answer) const
{
    const auto why = find(Kind::Output, id, machine);

    if (!why)
    {
        return;
    }

    answer->set("removed", why->toJson());

    if (why->unfinished > 0 && (*answer)["chunks"].size() == 0)
    {
        answer->set("final", true); // given up: nobody should wait for more
    }
}

bool RemovedData::late(const Json& e) const
{
    const std::string &type = e["type"].asString(), &machine = e["machine"].asString();

    if (type != "command_result" && type != "command_output" && type != "install_log")
    {
        return false;
    }

    const std::string& id = e[type == "install_log" ? "log" : "command"].asString();
    const bool command = find(Kind::Command, id, {}).has_value();

    if (type == "command_result")
    {
        return command;
    }

    if (!command && !find(Kind::Install, id, machine))
    {
        return false;
    }

    return !m_db.queryRow("SELECT log FROM install_logs WHERE machine = ? AND log = ?",
                          { machine, id }); // an install log outlives its command
}

Json RemovedData::withoutLate(const Json& reports, int* dropped) const
{
    Json out = Json::Array{};

    for (const Json& e : reports.array())
    {
        if (late(e))
        {
            ++*dropped;
        }
        else
        {
            out.push(e);
        }
    }

    return out;
}

// One shape for every question about something removed: the lists a caller expects are there and empty, and "removed"
// says why.
Json RemovedData::emptyAnswer(const Removed& why)
{
    Json o;
    return o.set("removed", why.toJson())
        .set("machines", Json::Array{})
        .set("chunks", Json::Array{})
        .set("next", 0)
        .set("more", false)
        .set("final", true)
        .set("truncated", false);
}

std::optional<Json> RemovedData::commandAnswer(const std::string& id) const
{
    const auto why = find(Kind::Command, id, {});

    if (!why)
    {
        return std::nullopt;
    }

    Json o = emptyAnswer(*why);
    return o.set("command", id).set("script", Json());
}

std::optional<Json> RemovedData::installAnswer(const std::string& machine, const std::string& log) const
{
    const auto why = find(Kind::Install, log, machine);
    return why ? std::optional<Json>(emptyAnswer(*why)) : std::nullopt;
}
