#include "ResultStore.h"

#include "FileQueueStore.h"

#include "CommandQueue.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/TaskRun.h"
#include "updraft/model/KeyFingerprint.h"
#include "updraft/model/Signatures.h"

#include <algorithm>
#include <cctype>

using updraft::base::Json;
using updraft::base::Time;
using updraft::KeyFingerprint;
using updraft::fleet::TaskRun;
using updraft::db::Value;

// The run-script fields of a final result, checked and cut to size; null when there are none (or they are malformed).
// A final result without them (an install that streams no log, a refusal) only says nothing more will follow.
Json ResultStore::resultExtras(const Json& o)
{
    if (!o["final"].asBool(false))
    {
        return Json();
    }

    const auto exit = o["exit_code"].integer();
    const auto bytes = o["bytes"].integer();

    if (!exit || !bytes || *bytes < 0 || !o["checks"].isArray() ||
        o["checks"].size() > updraft::fleet::Script::kMaxChecks)
    {
        return Json();
    }

    Json checks = Json::Array{};

    for (const Json& c : o["checks"].array())
    {
        const std::string& name = c["name"].asString();

        if (!OutputChunks::allOf(
                name, 1, 40,
                +[](char ch)
                {
                    return std::isalnum(static_cast<unsigned char>(ch)) || ch == '.' || ch == '_' || ch == '-';
                }))
        {
            return Json();
        }

        checks.push(Json().set("name", name).set("pass", c["pass"].asBool(false)));
    }

    Json json;

    return json.set("exit_code", *exit)
        .set("timed_out", o["timed_out"].asBool(false))
        .set("bytes", *bytes)
        .set("truncated", o["truncated"].asBool(false))
        .set("checks", std::move(checks));
}

// A final result is never replaced by an earlier one arriving late (the agent's "started" retried after a timeout).
bool ResultStore::storeResult(const Json& o, const std::string& now) const
{
    const std::string& machine = o["machine"].asString();
    const std::string command = commandOf(o);
    const std::string& outcome = o["outcome"].asString();
    const std::string& code = o["code"].asString();

    if (!OutputChunks::validResult(machine, command, outcome, code))
    {
        return false;
    }

    const std::string parent = TaskRun::taskOf(command); // of one run of a scheduled script
    const Json extras = resultExtras(o);
    const bool final = o["final"].asBool(false), script = !extras.isNull();
    const Value none;

    return m_db.execute(
        "INSERT INTO command_results(command, machine, received, outcome, code, final, exit_code, timed_out, bytes, truncated, checks, signers, started, parent) "
        "VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?) "
        "ON CONFLICT(command, machine) DO UPDATE SET received = excluded.received, outcome = excluded.outcome, code = excluded.code, "
        "final = excluded.final, exit_code = excluded.exit_code, timed_out = excluded.timed_out, bytes = excluded.bytes, "
        "truncated = excluded.truncated, checks = excluded.checks, signers = COALESCE(excluded.signers, command_results.signers) "
        "WHERE command_results.final IS NULL OR command_results.final = 0 OR excluded.final = 1",
        {
            command, machine, now, outcome, code, std::int64_t(final),
            script ? Value(extras["exit_code"].asInt()) : none,
            script ? Value(std::int64_t(extras["timed_out"].asBool())) : none,
            script ? Value(extras["bytes"].asInt()) : none,
            script ? Value(std::int64_t(extras["truncated"].asBool())) : none,
            script ? Value(extras["checks"].dump()) : none, approversOf(o), now, parent.empty() ? none : Value(parent)
        }); // started: the first word of it, kept
}

std::string ResultStore::commandOf(const Json& o) const
{
    const std::string& id = o["command"].asString();
    const std::string& hash = o["payload_sha256"].asString();

    if (!id.empty() || !KeyFingerprint::valid(hash))
    {
        return id; // both are a SHA-256 in lower-case hex
    }

    const auto row = m_db.queryRow("SELECT id FROM commands WHERE payload_sha256 = ?", { hash });

    return row ? row->text(0) : std::string();
}

// Only the first result of a command names its signers; null keeps what is there.
updraft::db::Value ResultStore::approversOf(const Json& o)
{
    std::vector<std::string> keys;

    for (const Json& k : o["signers"].array())
    {
        if (KeyFingerprint::valid(k.asString()) && keys.size() < updraft::Signatures::kMax)
        {
            keys.push_back(k.asString());
        }
    }

    return keys.empty() ? updraft::db::Value() : updraft::db::Value(updraft::base::Text::join(keys, ","));
}

Json ResultStore::approversJson(const std::string& stored)
{
    Json out = Json::Array{};

    if (!stored.empty())
    {
        for (const std::string& k : updraft::base::Text::split(stored, ','))
        {
            out.push(k);
        }
    }

    return out;
}

// A machine names the logs of its own installations itself, so only so many of them are kept. A command of this server
// always has its place.
bool ResultStore::roomForLog(const std::string& id, const std::string& machine) const
{
    if (m_db.queryRow("SELECT 1 FROM commands WHERE id = ?", { taskOrSelf(id) }))
    {
        return true;
    }

    const auto row = m_db.queryRow("SELECT COUNT(DISTINCT command) FROM command_output WHERE machine = ?", { machine });

    return row && row->integer(0) < kMostLogs;
}

// One chunk of a script's output. A chunk sent twice (the outbox retries) is kept once; past OutputChunks::kMaxOutput
// nothing more is kept.
bool ResultStore::storeOutput(const Json& o, const std::string& now) const
{
    const std::string& machine = o["machine"].asString();
    const std::string& command = o["command"].asString();
    const std::string& stream = o["stream"].asString();
    const std::string& data = o["data"].asString();
    const auto seq = o["seq"].integer();

    if (!OutputChunks::validResult(machine, command, "applied", {}) || !seq || *seq < 1 || *seq > 10'000'000)
    {
        return false;
    }

    if ((stream != "out" && stream != "err" && stream != "file" && stream != "sealed") || !o["data"].isString() ||
        data.size() > OutputChunks::kMaxChunk)
    {
        return false;
    }

    const auto used = m_db.scalar("SELECT COALESCE(SUM(size), 0) FROM command_output WHERE command = ? AND machine = ?",
                                  { command, machine });
    const std::int64_t sum = used && std::holds_alternative<std::int64_t>(*used) ? std::get<std::int64_t>(*used) : 0;

    if (sum == 0 && !roomForLog(command, machine))
    {
        return true;
    }

    if (sum + std::int64_t(data.size()) > OutputChunks::kMaxOutput)
    {
        return true; // taken, not kept: the console shows it as cut short
    }

    return m_db.execute(
        "INSERT INTO command_output(command, machine, seq, stream, data, size, received) VALUES (?,?,?,?,?,?,?) "
        "ON CONFLICT(command, machine, seq) DO NOTHING",
        { command, machine, *seq, stream, data, std::int64_t(data.size()), now });
}

Json ResultStore::resultJson(const updraft::db::Row& q)
{
    Json json;

    json.set("machine", q.text(0))
        .set("received", q.text(1))
        .set("outcome", q.text(2))
        .set("code", q.text(3))
        .set("final", q.integer(4) != 0)
        .set("output_bytes", q.integer(10));

    if (!q.isNull(11))
    {
        json.set("install", q.text(11)); // an install or rollback the command started: how it went
    }

    if (q.isNull(5))
    {
        return json; // no script fields
    }

    json.set("exit_code", q.integer(5))
        .set("timed_out", q.integer(6) != 0)
        .set("bytes", q.integer(7))
        .set("truncated", q.integer(8) != 0)
        .set("checks", Json::parse(q.text(9)).value_or(Json(Json::Array{})));
    return json;
}

// With what the command was and whom it was for, so that whoever is still silent can be named too.
std::optional<Json> ResultStore::machines(const std::string& id) const
{
    const auto about = m_db.queryRow(
        "SELECT action, product, version, received, expires, targets FROM commands WHERE id = ?", { taskOrSelf(id) });

    if (!about)
    {
        return std::nullopt;
    }

    const auto expires = Time::parseIso(about->text(4));
    const auto rows = m_db.query(
        "SELECT r.machine, r.received, r.outcome, r.code, COALESCE(r.final, 0), r.exit_code, r.timed_out, r.bytes, r.truncated, r.checks, "
        "(SELECT COALESCE(SUM(size), 0) FROM command_output o WHERE o.command = r.command AND o.machine = r.machine), "
        "(SELECT state FROM install_logs l WHERE l.machine = r.machine AND l.log = r.command), r.signers, COALESCE(r.started, '') "
        "FROM command_results r WHERE r.command = ? ORDER BY r.machine",
        { id });
    Json list = Json::Array{};
    const auto files = about->text(0) == "file-job" ? FileQueueStore(m_db).progress(id) : std::map<std::string, Json>{};

    for (const updraft::db::Row& q : rows ? *rows : updraft::db::Rows{})
    {
        Json json = resultJson(q).set("signers", approversJson(q.text(12)));

        if (const auto it = files.find(q.text(0)); it != files.end())
        {
            json.set("files", it->second);
        }

        if (!q.text(13).empty())
        {
            json.set("started", q.text(13));
        }

        list.push(std::move(json));
    }

    Json out;

    out.set("action", about->text(0))
        .set("subject", about->text(1))
        .set("version", about->text(2))
        .set("sent", about->text(3))
        .set("expires", about->text(4))
        .set("expired", expires && *expires <= Time::now())
        .set("targets", Json::parse(about->text(5)).value_or(Json{}));
    return out.set("command", id).set("machines", std::move(list));
}

std::string ResultStore::taskOrSelf(const std::string& id)
{
    const std::string task = TaskRun::taskOf(id);

    return task.empty() ? id : task;
}

std::optional<Json> ResultStore::runs(const std::string& id, const std::string& machine) const
{
    const auto about = m_db.queryRow(
        "SELECT product, schedule, runs_until FROM commands WHERE id = ? AND schedule IS NOT NULL", { id });

    if (!about)
    {
        return std::nullopt;
    }

    const auto rows = m_db.query(
        "SELECT r.machine, r.received, r.outcome, r.code, COALESCE(r.final, 0), r.exit_code, r.timed_out, r.bytes, r.truncated, r.checks, "
        "(SELECT COALESCE(SUM(size), 0) FROM command_output o WHERE o.command = r.command AND o.machine = r.machine), NULL, r.command, COALESCE(r.started, '') "
        "FROM command_results r WHERE r.parent = ? AND (? = '' OR r.machine = ?) ORDER BY r.received DESC, r.command DESC, r.machine LIMIT ?",
        { id, machine, machine, std::int64_t(CommandQueue::kMaxJobs) });
    Json list = Json::Array{};

    for (const updraft::db::Row& q : rows ? *rows : updraft::db::Rows{})
    {
        list.push(resultJson(q).set("command", q.text(12)).set("started", q.text(13)));
    }

    return Json()
        .set("command", id)
        .set("name", about->text(0))
        .set("schedule", Json::parse(about->text(1)).value_or(Json()))
        .set("runs_until", about->text(2))
        .set("runs", std::move(list));
}

// A command's output ends with its final result, or (an install the command started) when the install log ends.
std::optional<Json> ResultStore::output(const std::string& id, const std::string& machine, std::int64_t after) const
{
    const auto sent = m_db.queryRow("SELECT action FROM commands WHERE id = ?", { taskOrSelf(id) });

    if (!sent)
    {
        return std::nullopt;
    }

    Json out = m_chunks.page(id, machine, after).set("action", sent->text(0));
    const auto fin = m_db.queryRow(
        "SELECT COALESCE(final, 0), truncated, outcome FROM command_results WHERE command = ? AND machine = ?",
        { id, machine });
    bool truncated = fin && fin->integer(1) != 0;
    const bool final = (fin && (fin->integer(0) != 0 || fin->text(2) != "applied")) ||
                       m_installs.installEnded(machine, id, &truncated);

    if (fin && final)
    {
        out.set("outcome", fin->text(2)); // an encrypted script's own word for it is in its last chunk
    }

    return out.set("final", final).set("truncated", truncated);
}
