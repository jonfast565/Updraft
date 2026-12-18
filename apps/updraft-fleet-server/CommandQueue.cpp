#include "CommandQueue.h"

#include "updraft/base/Crypto.h"

#include <algorithm>
#include <cctype>

using updraft::base::Json;
using updraft::base::Time;
using updraft::base::TimePoint;
using updraft::fleet::Command;
using updraft::fleet::CommandCodec;

// The server cannot verify signatures (it holds no publisher key): it only checks the shape, so it can index and route.
std::optional<Command> CommandQueue::open(std::string_view envelope, std::string *why)
{
    const auto doc = envelope.size() > CommandCodec::kMaxPayloadBytes * 2 ? std::nullopt : Json::parse(envelope);
    const auto payload = doc && doc->isObject() ? updraft::base::Crypto::fromBase64Up((*doc)["payload"].asString(), CommandCodec::kMaxPayloadBytes) : std::nullopt;
    if (!payload || (*doc)["signature"].asString().empty()) {
        *why = "expected a signed command envelope";
        return std::nullopt;
    }
    return CommandCodec::decode(*payload, why);
}

bool CommandQueue::createTables(std::string *err) const
{
    const bool ok =
        m_db.execute(R"(CREATE TABLE IF NOT EXISTS commands (
            id TEXT PRIMARY KEY, serial INTEGER NOT NULL, received TEXT NOT NULL, expires TEXT NOT NULL, action TEXT NOT NULL,
            product TEXT, version TEXT, envelope TEXT NOT NULL, targets TEXT NOT NULL))") &&
        m_db.execute("CREATE UNIQUE INDEX IF NOT EXISTS idx_commands_serial ON commands(serial)") &&
        m_db.execute(R"(CREATE TABLE IF NOT EXISTS command_results (
            command TEXT NOT NULL, machine TEXT NOT NULL, received TEXT NOT NULL, outcome TEXT NOT NULL, code TEXT,
            PRIMARY KEY (command, machine)))");
    if (!ok && err) *err = m_db.lastError();
    return ok;
}

std::string CommandQueue::enqueue(std::string_view envelope, TimePoint now, std::string *id) const
{
    std::string why;
    const auto c = open(envelope, &why);
    if (!c) return why;
    if (c->expires <= now) return "command already expired";
    const auto count = m_db.scalar("SELECT COUNT(*) FROM commands");
    if (count && std::holds_alternative<std::int64_t>(*count) && std::get<std::int64_t>(*count) >= kMaxStored)
        return "too many stored commands; wait for some to expire";
    Json::Array machines(c->machines.begin(), c->machines.end()), groups(c->hostGroups.begin(), c->hostGroups.end());
    Json targets;   // keys in the order the Qt server wrote them (sorted), so stored rows stay byte-identical
    targets.set("all", c->allMachines).set("host_groups", std::move(groups)).set("machines", std::move(machines));
    const bool stored = m_db.execute("INSERT INTO commands(id, serial, received, expires, action, product, version, envelope, targets) VALUES (?,?,?,?,?,?,?,?,?)",
                                     {c->id, std::int64_t(c->serial), Time::toIso(now), Time::toIso(c->expires),
                                      CommandCodec::actionName(c->action), c->product, c->version, std::string(envelope), targets.dump()});
    if (!stored) return "a command with this id or serial already exists";
    *id = c->id;
    return {};
}

Json CommandQueue::deliverable(const std::string &machine, const std::vector<std::string> &groups, std::int64_t after, TimePoint now) const
{
    Json out{Json::Array{}};
    const auto rows = m_db.query("SELECT envelope FROM commands WHERE serial > ? AND expires > ? ORDER BY serial", {after, Time::toIso(now)});
    if (!rows) return out;
    for (const updraft::db::Row &row : *rows) {
        if (out.size() >= std::size_t(kMaxPerDelivery)) break;
        const std::string envelope = row.text(0);
        std::string why;
        const auto c = open(envelope, &why);
        if (c && c->targets(machine, groups)) out.push(*Json::parse(envelope));
    }
    return out;
}

bool CommandQueue::allOf(const std::string &s, std::size_t min, std::size_t max, bool (*ok)(char))
{
    return s.size() >= min && s.size() <= max && std::all_of(s.begin(), s.end(), ok);
}

bool CommandQueue::validResult(const std::string &machine, const std::string &command, const std::string &outcome, const std::string &code)
{
    const auto hex = [](char ch) { return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f'); };
    const auto idChar = [](char ch) { return std::isalnum(static_cast<unsigned char>(ch)) || ch == '.' || ch == '_' || ch == '-'; };
    const auto codeChar = [](char ch) { return (ch >= 'a' && ch <= 'z') || ch == '-'; };
    const bool knownOutcome = outcome == "applied" || outcome == "refused" || outcome == "failed";
    return allOf(machine, 8, 64, +hex) && allOf(command, 1, 64, +idChar) && knownOutcome && allOf(code, 0, 24, +codeChar);
}

bool CommandQueue::storeResult(const Json &o, const std::string &now) const
{
    const std::string &machine = o["machine"].asString(), &command = o["command"].asString(), &outcome = o["outcome"].asString(),
                      &code = o["code"].asString();
    if (!validResult(machine, command, outcome, code)) return false;
    return m_db.execute("INSERT INTO command_results(command, machine, received, outcome, code) VALUES (?,?,?,?,?) "
                        "ON CONFLICT(command, machine) DO UPDATE SET received = excluded.received, outcome = excluded.outcome, code = excluded.code",
                        {command, machine, now, outcome, code});
}

Json CommandQueue::countsOf(const std::string &id) const
{
    Json o;
    for (const char *k : {"applied", "refused", "failed"}) o.set(k, 0);
    if (const auto counts = m_db.query("SELECT outcome, COUNT(*) FROM command_results WHERE command = ? GROUP BY outcome", {id}))
        for (const updraft::db::Row &r : *counts) o.set(r.text(0), r.integer(1));
    return o;
}

Json CommandQueue::list(TimePoint now) const
{
    Json out{Json::Array{}};
    const auto rows = m_db.query("SELECT id, serial, received, expires, action, product, version, targets FROM commands ORDER BY serial DESC LIMIT 100");
    for (const updraft::db::Row &q : rows ? *rows : updraft::db::Rows{}) {
        const auto expires = Time::parseIso(q.text(3));
        Json o = countsOf(q.text(0));
        o.set("id", q.text(0)).set("serial", q.integer(1)).set("received", q.text(2)).set("expires", q.text(3))
            .set("expired", expires && *expires <= now).set("action", q.text(4)).set("product", q.text(5)).set("version", q.text(6))
            .set("targets", Json::parse(q.text(7)).value_or(Json{}));
        out.push(std::move(o));
    }
    Json result;
    result.set("commands", std::move(out));
    return result;
}
