#include "FileQueueStore.h"

#include "FleetFields.h"

#include "updraft/files/FileBook.h"

#include <algorithm>

using updraft::base::Json;

bool FileQueueStore::createTables() const
{
    return m_db.execute("CREATE TABLE IF NOT EXISTS machine_files (machine TEXT PRIMARY KEY, received TEXT NOT NULL, "
                        "open INTEGER NOT NULL, thousandths INTEGER NOT NULL, sealed TEXT NOT NULL)") &&
           m_db.execute("CREATE TABLE IF NOT EXISTS file_progress (command TEXT NOT NULL, machine TEXT NOT NULL, "
                        "number BIGINT NOT NULL, state TEXT NOT NULL, thousandths INTEGER NOT NULL, "
                        "PRIMARY KEY (command, machine))");
}

bool FileQueueStore::store(const Json& entry, const std::string& now) const
{
    const std::string& machine = entry["machine"].asString();
    const std::string& sealed = entry["sealed"].asString();

    if (!FleetFields::machineId(machine) || sealed.size() > kMaxLetter || entry["jobs"].size() > kMaxJobs ||
        !m_db.execute("DELETE FROM file_progress WHERE machine = ?", { machine }))
    {
        return false;
    }

    for (const Json& job : entry["jobs"].array())
    {
        if (!storeJob(machine, job))
        {
            return false;
        }
    }

    const std::int64_t open = std::clamp<std::int64_t>(entry["open"].asInt(), 0, 100'000);
    const std::int64_t far = std::clamp<std::int64_t>(entry["thousandths"].asInt(), -1, 1000);

    return m_db.execute(
        "INSERT INTO machine_files(machine, received, open, thousandths, sealed) VALUES (?,?,?,?,?) ON CONFLICT(machine) DO UPDATE SET "
        "received = excluded.received, open = excluded.open, thousandths = excluded.thousandths, sealed = excluded.sealed",
        { machine, now, open, far, sealed });
}

bool FileQueueStore::storeJob(const std::string& machine, const Json& job) const
{
    const std::string& command = job["command"].asString();
    const std::string& state = job["state"].asString();

    if (command.empty() || command.size() > 64 || !updraft::files::FileBook::stateOf(state))
    {
        return false;
    }

    return m_db.execute(
        "INSERT INTO file_progress(command, machine, number, state, thousandths) VALUES (?,?,?,?,?) ON CONFLICT(command, machine) DO UPDATE SET "
        "number = excluded.number, state = excluded.state, thousandths = excluded.thousandths",
        {
            command, machine, job["number"].asInt(), state,
            std::clamp<std::int64_t>(job["thousandths"].asInt(), -1, 1000)
        });
}

Json FileQueueStore::queue(const std::string& machine) const
{
    const auto row =
        m_db.queryRow("SELECT received, open, thousandths, sealed FROM machine_files WHERE machine = ?", { machine });

    if (!row)
    {
        return Json::Object{};
    }

    return Json()
        .set("received", row->text(0))
        .set("open", row->integer(1))
        .set("thousandths", row->integer(2))
        .set("sealed", row->text(3));
}

Json FileQueueStore::queues(const std::string& since) const
{
    Json out = Json::Array{};

    const auto rows =
        m_db.query("SELECT machine, received, open, thousandths FROM machine_files WHERE open > 0 OR received >= ? "
                   "ORDER BY machine",
                   { since });
    for (const updraft::db::Row& row : rows ? *rows : updraft::db::Rows{})
    {
        out.push(Json()
                     .set("machine", row.text(0))
                     .set("received", row.text(1))
                     .set("open", row.integer(2))
                     .set("thousandths", row.integer(3)));
    }

    return out;
}

std::map<std::string, Json> FileQueueStore::progress(const std::string& command) const
{
    std::map<std::string, Json> out;

    const auto rows =
        m_db.query("SELECT machine, state, thousandths, number FROM file_progress WHERE command = ?", { command });
    for (const updraft::db::Row& row : rows ? *rows : updraft::db::Rows{})
    {
        out.emplace(row.text(0),
                    Json().set("state", row.text(1)).set("thousandths", row.integer(2)).set("number", row.integer(3)));
    }

    return out;
}
