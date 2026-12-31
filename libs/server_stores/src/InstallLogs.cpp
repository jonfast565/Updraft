#include "InstallLogs.h"

#include <algorithm>
#include <cctype>

using updraft::base::Json;
using updraft::db::Value;

bool InstallLogs::installEnded(const std::string& machine, const std::string& log, bool* truncated) const
{
    const auto row =
        m_db.queryRow("SELECT state, truncated FROM install_logs WHERE machine = ? AND log = ?", { machine, log });

    if (!row || row->text(0) == "running" || row->text(0) == "paused")
    {
        return false;
    }

    *truncated = row->integer(1) != 0;

    return true;
}

bool InstallLogs::storeInstallLog(const Json& o, const std::string& now) const
{
    static const std::vector<std::string> states =
    {
        "running", "paused", "succeeded", "failed", "rolledback", "held", "handed-off"
    };

    static const std::vector<std::string> kinds = { "install", "update", "rollback", "uninstall" };
    const std::string& machine = o["machine"].asString();
    const std::string& log = o["log"].asString();
    const std::string& product = o["product"].asString();
    const std::string& version = o["version"].asString();
    const std::string& kind = o["kind"].asString();
    const std::string& state = o["state"].asString();

    const auto nameChar = [](char ch)
    {
        return std::isalnum(static_cast<unsigned char>(ch)) || ch == '.' || ch == '_' || ch == '-' || ch == '+';
    };

    if (!OutputChunks::validResult(machine, log, "applied", {}) || !OutputChunks::allOf(product, 1, 100, +nameChar) ||
        !OutputChunks::allOf(version, 1, 64, +nameChar))
    {
        return false;
    }

    if (std::ranges::find(states, state) == states.end() || std::ranges::find(kinds, kind) == kinds.end())
    {
        return false;
    }

    const bool ended = state != "running" && state != "paused";
    const auto bytes = o["bytes"].integer();

    return m_db.execute(
        "INSERT INTO install_logs(machine, log, product, version, kind, state, bytes, truncated, started, updated) VALUES (?,?,?,?,?,?,?,?,?,?) "
        "ON CONFLICT(machine, log) DO UPDATE SET state = excluded.state, bytes = excluded.bytes, truncated = excluded.truncated, updated = excluded.updated "
        "WHERE install_logs.state IN ('running', 'paused')", // an end is final: a late "running" does not reopen it
        { machine, log, product, version, kind, state, ended && bytes ? Value(*bytes) : Value(),
          ended ? Value(std::int64_t(o["truncated"].asBool())) : Value(), now, now });
}

Json InstallLogs::installs(const std::string& machine) const
{
    const auto rows = m_db.query(
        "SELECT l.log, l.product, l.version, l.kind, l.state, l.started, l.updated, l.bytes, COALESCE(l.truncated, 0), "
        "(SELECT COALESCE(SUM(size), 0) FROM command_output o WHERE o.command = l.log AND o.machine = l.machine), "
        "(SELECT COUNT(*) FROM commands c WHERE c.id = l.log) "
        "FROM install_logs l WHERE l.machine = ? ORDER BY l.started DESC, l.log LIMIT ?",
        { machine, std::int64_t(kMaxInstallLogs) });
    Json list = Json::Array{};

    for (const updraft::db::Row& q : rows ? *rows : updraft::db::Rows{})
    {
        Json json;

        json.set("log", q.text(0))
            .set("product", q.text(1))
            .set("version", q.text(2))
            .set("kind", q.text(3))
            .set("state", q.text(4))
            .set("started", q.text(5))
            .set("updated", q.text(6))
            .set("truncated", q.integer(8) != 0)
            .set("output_bytes", q.integer(9))
            .set("command", q.integer(10) > 0);

        if (!q.isNull(7))
        {
            json.set("bytes", q.integer(7));
        }

        list.push(std::move(json));
    }

    Json out;

    return out.set("machine", machine).set("installs", std::move(list));
}

std::optional<Json> InstallLogs::installOutput(const std::string& machine, const std::string& log,
                                               std::int64_t after) const
{
    if (!m_db.queryRow("SELECT log FROM install_logs WHERE machine = ? AND log = ?", { machine, log }))
    {
        return std::nullopt;
    }

    Json out = m_chunks.page(log, machine, after);
    bool truncated = false;
    const bool final = installEnded(machine, log, &truncated);

    return out.set("final", final).set("truncated", truncated);
}
