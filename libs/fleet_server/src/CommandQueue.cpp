#include "CommandQueue.h"

#include "AbilityStore.h"

#include "ScheduleList.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/ApprovedBy.h"
#include "updraft/fleet/Approver.h"
#include "updraft/fleet/CommandCodec.h"
#include "updraft/fleet/Rights.h"
#include "updraft/fleet/TaskRun.h"
#include "updraft/model/KeyFingerprint.h"
#include "updraft/model/Signatures.h"

#include <algorithm>
#include <cctype>

using updraft::base::Json;
using updraft::base::Time;
using updraft::base::TimePoint;
using updraft::fleet::Command;
using updraft::fleet::CommandAction;
using updraft::fleet::CommandCodec;
using updraft::fleet::CommandEnvelope;
using updraft::fleet::KeyFingerprint;
using updraft::fleet::Packages;
using updraft::fleet::TaskRun;
using updraft::fleet::TaskSchedule;
using updraft::db::Value;
using updraft::fleet::Vms;

// Only the shape, so it can be indexed and routed.
std::optional<Command> CommandQueue::open(std::string_view envelope, std::string* why)
{
    const auto env = CommandEnvelope::parse(envelope);

    if (!env)
    {
        *why = "expected an approved command envelope";

        return std::nullopt;
    }

    return CommandCodec::decode(env->payload, why);
}

// What the product column holds for a command that has no product: the file, the host names, the packages or the VMs.
std::string CommandQueue::subject(const Command& command)
{
    if (const auto single = singleSubject(command))
    {
        return *single;
    }

    const std::vector<std::string> names = subjectNames(command);

    if (names.empty())
    {
        return command.action == CommandAction::Netboot ? std::string() : command.product;
    }

    std::string text = names.front();

    for (std::size_t i = 1; i < names.size(); ++i)
    {
        text += (command.action == CommandAction::Packages && i == 1 ? " " : ", ") + names[i];
    }

    return text.size() > 200 ? text.substr(0, text.rfind(", ", 200)) + ", ..." : text;
}

std::optional<std::string> CommandQueue::singleSubject(const Command& command)
{
    switch (command.action)
    {
    case CommandAction::Fetch:
        return command.fetch.name;

    case CommandAction::Desktop:
        return updraft::fleet::DesktopGrant::scopeName(command.desktop.scope);

    case CommandAction::Terminal:
        return std::string();

    case CommandAction::Manage:
        return updraft::fleet::ManageGrant::scopeName(command.manage.control);

    case CommandAction::Macro:
        return command.macro.name;

    case CommandAction::Message:
        return command.message.title;

    case CommandAction::LocalAccount:
        return command.localAccount.describe();

    case CommandAction::RunScript:
        return command.schedule ? command.schedule->name : std::string();

    case CommandAction::Wake:
        return std::to_string(command.wake.macs.size()) +
               (command.wake.macs.size() == 1 ? " address" : " addresses"); // not which: viewers read this

    case CommandAction::Job:
        return updraft::fleet::JobControl::opName(command.job.op) + " " + command.job.command;

    default:
        return std::nullopt;
    }
}

std::vector<std::string> CommandQueue::subjectNames(const Command& command)
{
    std::vector<std::string> names;

    if (command.action == CommandAction::Netboot)
    {
        for (const auto& profile : command.netboot.profiles)
        {
            names.push_back(profile.hostname);
        }
    }

    if (command.action == CommandAction::Packages)
    {
        names.push_back(Packages::opName(command.packages.op));

        for (const auto& package : command.packages.packages)
        {
            names.push_back(package.version.empty() ? package.name : package.name + "=" + package.version);
        }
    }

    if (command.action == CommandAction::Collect)
    {
        names = command.collect.names;

        for (const std::string& vm : command.collect.vms)
        {
            names.push_back("screen of " + vm);
        }
    }

    if (command.action == CommandAction::Vm)
    {
        for (const auto& vm : command.vms.vms)
        {
            names.push_back(Vms::describe(vm));
        }
    }

    return names;
}

bool CommandQueue::createTables(std::string* err) const
{
    const bool ok =
        m_db.execute(R"(CREATE TABLE IF NOT EXISTS commands (
            id TEXT PRIMARY KEY, serial INTEGER NOT NULL, received TEXT NOT NULL, expires TEXT NOT NULL, action TEXT NOT NULL,
            product TEXT, version TEXT, envelope TEXT NOT NULL, targets TEXT NOT NULL, account TEXT NOT NULL, cosigned INTEGER NOT NULL,
            payload_sha256 TEXT NOT NULL, schedule TEXT, runs_until TEXT))") &&
        m_db.execute(
            "CREATE UNIQUE INDEX IF NOT EXISTS idx_commands_account_serial ON commands(account, cosigned, serial)") &&
        m_db.execute(
            // AutomationApprover
            "CREATE TABLE IF NOT EXISTS automatic_commands (command TEXT PRIMARY KEY, made BIGINT NOT NULL, who TEXT NOT NULL, reason TEXT NOT NULL)") &&
        m_db.execute(R"(CREATE TABLE IF NOT EXISTS command_results (
            command TEXT NOT NULL, machine TEXT NOT NULL, received TEXT NOT NULL, outcome TEXT NOT NULL, code TEXT,
            PRIMARY KEY (command, machine)))") &&
        m_db.execute(R"(CREATE TABLE IF NOT EXISTS command_output (
            command TEXT NOT NULL, machine TEXT NOT NULL, seq INTEGER NOT NULL, stream TEXT NOT NULL, data TEXT NOT NULL,
            size INTEGER NOT NULL, received TEXT NOT NULL, PRIMARY KEY (command, machine, seq)))") &&
        m_db.execute(R"(CREATE TABLE IF NOT EXISTS install_logs (
            machine TEXT NOT NULL, log TEXT NOT NULL, product TEXT NOT NULL, version TEXT NOT NULL, kind TEXT NOT NULL, state TEXT NOT NULL,
            bytes INTEGER, truncated INTEGER, started TEXT NOT NULL, updated TEXT NOT NULL, PRIMARY KEY (machine, log)))");

    // run-script results, on databases from before them; each fails harmlessly when the column exists
    for (const char* col :
    {
        "final INTEGER", "exit_code INTEGER", "timed_out INTEGER", "bytes INTEGER", "truncated INTEGER", "checks TEXT",
        "signers TEXT", "started TEXT", "parent TEXT"
    })
    {
        m_db.execute(std::string("ALTER TABLE command_results ADD COLUMN ") + col);
    }

    for (const char* col : { "schedule TEXT", "runs_until TEXT" })
    {
        m_db.execute(std::string("ALTER TABLE commands ADD COLUMN ") + col);
    }

    m_db.execute("CREATE INDEX IF NOT EXISTS idx_results_parent ON command_results(parent, received)");

    if (!ok && err)
    {
        *err = m_db.lastError();
    }

    return ok;
}

bool CommandQueue::automatic(const std::string& id) const
{
    return m_db.queryRow("SELECT command FROM automatic_commands WHERE command = ?", { id }).has_value();
}

bool CommandQueue::acceptsMore(bool automatic) const
{
    const auto count = m_db.queryRow(std::string("SELECT COUNT(*) FROM commands WHERE id ") +
                                     (automatic ? "IN" : "NOT IN") + " (SELECT command FROM automatic_commands)");

    return !count || count->integer(0) < kMaxStored;
}

bool CommandQueue::taken(const Command& c) const
{
    return m_db
        .queryRow("SELECT id FROM commands WHERE id = ? OR (account = ? AND cosigned = ? AND serial = ?)",
                  { c.id, c.account, std::int64_t(c.needsTwo), c.serial })
        .has_value();
}

std::int64_t CommandQueue::lastSerial(const std::string& account, std::int64_t ceiling) const
{
    const auto row = m_db.queryRow(
        "SELECT COALESCE(MAX(serial), 0) FROM commands WHERE account = ? AND cosigned = 0 AND serial <= ?",
        { account, ceiling });

    return row ? row->integer(0) : 0;
}

std::string CommandQueue::enqueue(std::string_view envelope, TimePoint now, std::string* id) const
{
    std::string why;
    const auto opened = open(envelope, &why);

    if (!opened)
    {
        return why;
    }

    if (opened->inClear())
    {
        return "a script has to be encrypted for its machines: this one could be read here";
    }

    if (opened->needsTwo)
    {
        return "this command needs two approvals: send it to /admin/pending";
    }

    if (opened->expires <= now)
    {
        return "command already expired";
    }

    if (why = AbilityStore(m_db).refusal(*opened); !why.empty())
    {
        return why;
    }

    if (const bool own = automatic(opened->id); !acceptsMore(own))
    {
        return own ? "the server keeps as many commands of automation as it can: --keep-commands-days removes old ones"
                   : "too many stored commands; wait for some to expire";
    }

    if (m_db.queryRow("SELECT id FROM pending_commands WHERE id = ?", { opened->id }))
    {
        return "a command with this id already exists";
    }

    why = store(*CommandEnvelope::parse(envelope), now);

    if (why.empty())
    {
        *id = opened->id;
    }

    return why;
}

std::string CommandQueue::store(const CommandEnvelope& env, TimePoint now) const
{
    std::string why;
    const auto decoded = CommandCodec::decode(env.payload, &why);

    if (!decoded)
    {
        return why;
    }

    if (decoded->needsTwo ? env.signatures.size() < 2 : env.signatures.size() != 1)
    {
        return "the command does not carry the approvals it needs";
    }

    Json::Array machines(decoded->machines.begin(), decoded->machines.end());
    Json::Array groups(decoded->hostGroups.begin(), decoded->hostGroups.end());
    Json targets; // keys in the order the Qt server wrote them (sorted), so stored rows stay byte-identical

    targets.set("all", decoded->allMachines).set("host_groups", std::move(groups)).set("machines", std::move(machines));

    const bool stored = m_db.execute(
        "INSERT INTO commands(id, serial, received, expires, action, product, version, envelope, targets, cosigned, payload_sha256, account, schedule, runs_until) VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?)",
        {
            decoded->id, std::int64_t(decoded->serial), Time::toIso(now), Time::toIso(decoded->expires),
            CommandCodec::actionName(decoded->action), subject(*decoded), decoded->version, env.dump(), targets.dump(),
            std::int64_t(decoded->needsTwo), updraft::base::Crypto::sha256Hex(env.payload), decoded->account,
            decoded->schedule ? Value(TaskSchedule::toJson(*decoded->schedule).dump()) : Value(),
            decoded->schedule ? Value(Time::toIso(decoded->schedule->over())) : Value()
        });

    return stored ? std::string() : "a command with this id or serial already exists";
}

updraft::fleet::Serials CommandQueue::Seen::serials(const Json& accounts)
{
    updraft::fleet::Serials out;

    for (const auto& [account, serial] : accounts.object())
    {
        if (out.size() < updraft::TrustFile::kMaxAccounts)
        {
            out[account] = serial.asInt();
        }
    }

    return out;
}

CommandQueue::Seen CommandQueue::Seen::of(const Json& report)
{
    Seen seen;
    seen.after = serials(report["after"]);
    seen.afterByTwo = serials(report["after_cosigned"]);

    for (const Json& hash : report["refused"].array())
    {
        if (seen.refused.size() < 100)
        {
            seen.refused.insert(hash.asString());
        }
    }

    return seen;
}

Json CommandQueue::deliverable(const std::string& machine, const std::vector<std::string>& groups, const Seen& seen,
                               TimePoint now) const
{
    Json out
    {
        Json::Array{}
    };

    const auto rows =
        m_db.query("SELECT envelope, account, cosigned, serial FROM commands WHERE expires > ? ORDER BY serial",
                   { Time::toIso(now) });

    if (!rows)
    {
        return out;
    }

    for (const updraft::db::Row& row : *rows)
    {
        if (out.size() >= std::size_t(kMaxPerDelivery))
        {
            break;
        }

        const updraft::fleet::Serials& used = row.integer(2) ? seen.afterByTwo : seen.after;
        const auto last = used.find(row.text(1));
        if (last != used.end() && row.integer(3) <= last->second)
        {
            continue;
        }

        std::string why;
        const auto opened = open(row.text(0), &why);
        if (!opened || !opened->targets(machine, groups))
        {
            continue;
        }

        Json envelope = *Json::parse(row.text(0));
        if (seen.refused.empty() || !seen.refused.contains(updraft::base::Crypto::sha256Hex(envelope.dump())))
        {
            out.push(std::move(envelope));
        }
    }

    return out;
}

bool CommandQueue::allOf(const std::string& s, std::size_t min, std::size_t max, bool (*ok)(char))
{
    return s.size() >= min && s.size() <= max && std::ranges::all_of(s, ok);
}

bool CommandQueue::validResult(const std::string& machine, const std::string& command, const std::string& outcome,
                               const std::string& code)
{
    const auto hex = [](char ch)
    {
        return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f');
    };

    const auto idChar = [](char ch)
    {
        return std::isalnum(static_cast<unsigned char>(ch)) || ch == '.' || ch == '_' || ch == '-';
    };

    const auto codeChar = [](char ch)
    {
        return (ch >= 'a' && ch <= 'z') || ch == '-';
    };

    const bool knownOutcome = outcome == "applied" || outcome == "refused" || outcome == "failed";

    return allOf(machine, 8, 64, +hex) && allOf(command, 1, 64, +idChar) && knownOutcome &&
           allOf(code, 0, 24, +codeChar);
}

// The run-script fields of a final result, checked and cut to size; null when there are none (or they are malformed).
// A final result without them (an install that streams no log, a refusal) only says nothing more will follow.
Json CommandQueue::resultExtras(const Json& o)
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

        if (!allOf(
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
bool CommandQueue::storeResult(const Json& o, const std::string& now) const
{
    const std::string& machine = o["machine"].asString();
    const std::string command = commandOf(o);
    const std::string& outcome = o["outcome"].asString();
    const std::string& code = o["code"].asString();

    if (!validResult(machine, command, outcome, code))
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

std::string CommandQueue::commandOf(const Json& o) const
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
updraft::db::Value CommandQueue::approversOf(const Json& o)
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

Json CommandQueue::approversJson(const std::string& stored)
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
bool CommandQueue::roomForLog(const std::string& id, const std::string& machine) const
{
    if (m_db.queryRow("SELECT 1 FROM commands WHERE id = ?", { taskOrSelf(id) }))
    {
        return true;
    }

    const auto row = m_db.queryRow("SELECT COUNT(DISTINCT command) FROM command_output WHERE machine = ?", { machine });

    return row && row->integer(0) < kMostLogs;
}

// One chunk of a script's output. A chunk sent twice (the outbox retries) is kept once; past kMaxOutput nothing more is
// kept.
bool CommandQueue::storeOutput(const Json& o, const std::string& now) const
{
    const std::string& machine = o["machine"].asString();
    const std::string& command = o["command"].asString();
    const std::string& stream = o["stream"].asString();
    const std::string& data = o["data"].asString();
    const auto seq = o["seq"].integer();

    if (!validResult(machine, command, "applied", {}) || !seq || *seq < 1 || *seq > 10'000'000)
    {
        return false;
    }

    if ((stream != "out" && stream != "err" && stream != "file" && stream != "sealed") || !o["data"].isString() ||
        data.size() > kMaxChunk)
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

    if (sum + std::int64_t(data.size()) > kMaxOutput)
    {
        return true; // taken, not kept: the console shows it as cut short
    }

    return m_db.execute(
        "INSERT INTO command_output(command, machine, seq, stream, data, size, received) VALUES (?,?,?,?,?,?,?) "
        "ON CONFLICT(command, machine, seq) DO NOTHING",
        { command, machine, *seq, stream, data, std::int64_t(data.size()), now });
}

Json CommandQueue::resultJson(const updraft::db::Row& q)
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
std::optional<Json> CommandQueue::machines(const std::string& id) const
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

    for (const updraft::db::Row& q : rows ? *rows : updraft::db::Rows{})
    {
        Json json = resultJson(q).set("signers", approversJson(q.text(12)));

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

std::string CommandQueue::taskOrSelf(const std::string& id)
{
    const std::string task = TaskRun::taskOf(id);

    return task.empty() ? id : task;
}

std::optional<Json> CommandQueue::runs(const std::string& id, const std::string& machine) const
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
        { id, machine, machine, std::int64_t(kMaxJobs) });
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

Json CommandQueue::page(const std::string& log, const std::string& machine, std::int64_t after) const
{
    const auto rows = m_db.query(
        "SELECT seq, stream, data FROM command_output WHERE command = ? AND machine = ? AND seq > ? ORDER BY seq LIMIT ?",
        { log, machine, after, std::int64_t(kMaxChunksPerPage) });
    Json chunks = Json::Array{};
    std::int64_t next = after;

    for (const updraft::db::Row& q : rows ? *rows : updraft::db::Rows{})
    {
        next = q.integer(0);
        chunks.push(Json().set("seq", next).set("stream", q.text(1)).set("data", q.text(2)));
    }

    Json out;

    return out.set("chunks", std::move(chunks))
        .set("next", next)
        .set("more", rows && rows->size() == std::size_t(kMaxChunksPerPage));
}

bool CommandQueue::installEnded(const std::string& machine, const std::string& log, bool* truncated) const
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

// A command's output ends with its final result, or (an install the command started) when the install log ends.
std::optional<Json> CommandQueue::output(const std::string& id, const std::string& machine, std::int64_t after) const
{
    const auto sent = m_db.queryRow("SELECT action FROM commands WHERE id = ?", { taskOrSelf(id) });

    if (!sent)
    {
        return std::nullopt;
    }

    Json out = page(id, machine, after).set("action", sent->text(0));
    const auto fin = m_db.queryRow(
        "SELECT COALESCE(final, 0), truncated, outcome FROM command_results WHERE command = ? AND machine = ?",
        { id, machine });
    bool truncated = fin && fin->integer(1) != 0;
    const bool final =
        (fin && (fin->integer(0) != 0 || fin->text(2) != "applied")) || installEnded(machine, id, &truncated);

    if (fin && final)
    {
        out.set("outcome", fin->text(2)); // an encrypted script's own word for it is in its last chunk
    }

    return out.set("final", final).set("truncated", truncated);
}

bool CommandQueue::storeInstallLog(const Json& o, const std::string& now) const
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

    if (!validResult(machine, log, "applied", {}) || !allOf(product, 1, 100, +nameChar) ||
        !allOf(version, 1, 64, +nameChar))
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

Json CommandQueue::installs(const std::string& machine) const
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

std::optional<Json> CommandQueue::installOutput(const std::string& machine, const std::string& log,
                                                std::int64_t after) const
{
    if (!m_db.queryRow("SELECT log FROM install_logs WHERE machine = ? AND log = ?", { machine, log }))
    {
        return std::nullopt;
    }

    Json out = page(log, machine, after);
    bool truncated = false;
    const bool final = installEnded(machine, log, &truncated);

    return out.set("final", final).set("truncated", truncated);
}

// What the agents reported for each command a machine ran (a script, an install, a fetch...), newest first. The
// interpreter comes from the stored envelope, which the server cannot verify.
Json CommandQueue::jobs(const std::string& machine) const
{
    const auto rows = m_db.query(
        "SELECT r.machine, r.received, r.outcome, r.code, COALESCE(r.final, 0), r.exit_code, r.timed_out, r.bytes, r.truncated, r.checks, "
        "(SELECT COALESCE(SUM(size), 0) FROM command_output o WHERE o.command = r.command AND o.machine = r.machine), "
        "(SELECT state FROM install_logs l WHERE l.machine = r.machine AND l.log = r.command), "
        "r.command, c.action, c.product, c.received, c.envelope, c.version, r.signers, r.parent, c.schedule "
        "FROM command_results r JOIN commands c ON c.id = COALESCE(r.parent, r.command) "
        "WHERE c.action NOT IN ('check-now', 'pause', 'resume', 'job') AND (? = '' OR r.machine = ?) ORDER BY r.received DESC, r.command LIMIT ?",
        { machine, machine, std::int64_t(kMaxJobs) });
    Json list = Json::Array{};

    for (const updraft::db::Row& q : rows ? *rows : updraft::db::Rows{})
    {
        Json json = resultJson(q);

        json.set("command", q.text(12))
            .set("action", q.text(13))
            .set("subject", q.text(14))
            .set("version", q.text(17))
            .set("sent", q.text(15))
            .set("updated", q.text(1))
            .set("signers", approversJson(q.text(18)));

        if (!q.isNull(19))
        {
            json.set("task", q.text(19));
        }

        if (!q.isNull(20))
        {
            json.set("schedule", Json::parse(q.text(20)).value_or(Json()));
        }

        list.push(std::move(json));
    }

    Json out;

    return out.set("jobs", std::move(list));
}

std::optional<Json> CommandQueue::envelope(const std::string& id) const
{
    const auto row = m_db.queryRow("SELECT envelope FROM commands WHERE id = ?", { id });

    if (!row)
    {
        return std::nullopt;
    }

    Json out;

    return out.set("command", id).set("envelope", Json::parse(row->text(0)).value_or(Json()));
}

std::optional<Json> CommandQueue::script(const std::string& run) const
{
    const std::string id = taskOrSelf(run);
    const auto row = m_db.queryRow("SELECT action, received, envelope FROM commands WHERE id = ?", { id });

    if (!row)
    {
        return std::nullopt;
    }

    Json out;

    out.set("command", id)
        .set("action", row->text(0))
        .set("sent", row->text(1))
        .set("source", "server")
        .set("script", Json());

    std::string why;
    const auto c = row->text(0) == "run-script" ? open(row->text(2), &why) : std::nullopt;

    if (!c)
    {
        return out;
    }

    return out.set("account", c->account)
        .set("sealed", updraft::base::Crypto::toBase64(c->sealedScript)); // for those who signed it to open
}

// One question for all of them: a list of a hundred would otherwise be two hundred trips to the database.
std::map<std::string, Json> CommandQueue::countsOf(const updraft::db::Rows& commands) const
{
    std::map<std::string, Json> all;
    updraft::db::Params ids;
    std::string marks;

    for (const updraft::db::Row& c : commands)
    {
        Json& one = all[c.text(0)];
        for (const char* k : { "applied", "refused", "failed", "running", "open" })
        {
            one.set(k, 0);
        }

        ids.push_back(c.text(0));
        marks += marks.empty() ? "?" : ",?";
    }

    if (ids.empty())
    {
        return all;
    }

    // a script that has started but not ended, a fetch waiting its turn, or work paused, counts as running, not applied
    const auto counts = m_db.query(
        "SELECT command, CASE WHEN code IN ('started', 'queued', 'paused') AND COALESCE(final, 0) = 0 THEN 'running' ELSE outcome END AS o, COUNT(*) "
        "FROM command_results WHERE command IN (" +
            marks + ") GROUP BY command, o",
        ids);
    for (const updraft::db::Row& r : counts ? *counts : updraft::db::Rows{})
    {
        all[r.text(0)].set(r.text(1), r.integer(2));
    }

    // machines that took it and have more to say: a script that runs, an install whose log has not ended
    const auto open = m_db.query(
        "SELECT r.command, COUNT(*) FROM command_results r WHERE r.command IN (" + marks +
            ") AND r.outcome = 'applied' AND COALESCE(r.final, 0) = 0 AND NOT EXISTS "
            "(SELECT 1 FROM install_logs l WHERE l.machine = r.machine AND l.log = r.command AND l.state NOT IN ('running', 'paused')) GROUP BY r.command",
        ids);
    for (const updraft::db::Row& r : open ? *open : updraft::db::Rows{})
    {
        all[r.text(0)].set("open", r.integer(1));
    }

    return all;
}

void CommandQueue::nameSubject(Json* entry, const updraft::db::Row& q)
{
    if (q.text(4) == "fetch")
    {
        entry->set("file", q.text(5)).set("product", ""); // a fetch keeps its file name in the product column
    }

    if (q.text(4) == "netboot")
    {
        entry->set("hosts", q.text(5)).set("product", ""); // a netboot, the host names it installs
    }

    if (q.text(4) == "packages" || q.text(4) == "vm" || q.text(4) == "job" || q.text(4) == "collect" ||
        q.text(4) == "wake" || q.text(4) == "message" || (q.text(4) == "run-script" && !q.isNull(10)))
    {
        entry->set("subject", q.text(5)).set("product", ""); // "install htop", "create lab01", "stop cmd-…"
    }
}

Json CommandQueue::list(TimePoint now) const
{
    Json out
    {
        Json::Array{}
    };

    const auto rows = m_db.query(
        "SELECT id, serial, received, expires, action, product, version, targets, COALESCE(cosigned, 0), account, schedule, runs_until FROM commands ORDER BY serial DESC LIMIT 100");
    auto counts = countsOf(rows ? *rows : updraft::db::Rows{});
    std::vector<std::string> scheduled;

    for (const updraft::db::Row& q : rows ? *rows : updraft::db::Rows{})
    {
        if (!q.isNull(10))
        {
            scheduled.push_back(q.text(0));
        }
    }

    auto held = ScheduleList(m_db).states(scheduled);
    for (const updraft::db::Row& q : rows ? *rows : updraft::db::Rows{})
    {
        const auto expires = Time::parseIso(q.text(3));
        Json moved = std::move(counts[q.text(0)]);

        if (q.integer(8) != 0)
        {
            moved.set("cosigned", true);
        }

        moved.set("id", q.text(0))
            .set("account", q.text(9))
            .set("serial", q.integer(1))
            .set("received", q.text(2))
            .set("expires", q.text(3))
            .set("expired", expires && *expires <= now)
            .set("action", q.text(4))
            .set("product", q.text(5))
            .set("version", q.text(6))
            .set("targets", Json::parse(q.text(7)).value_or(Json{}));

        if (!q.isNull(10))
        {
            const auto& state = held[q.text(0)];

            moved.set("active", ScheduleList::standing(state, moved["targets"], q.text(3), q.text(11), now).active)
                .set("holding", state.holding())
                .set("schedule", Json::parse(q.text(10)).value_or(Json()))
                .set("runs_until", q.text(11));
        }

        nameSubject(&moved, q);
        out.push(std::move(moved));
    }

    Json result;

    result.set("commands", std::move(out));
    return result;
}
