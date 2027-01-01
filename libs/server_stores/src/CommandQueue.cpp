#include "CommandQueue.h"

#include "AbilityStore.h"

#include "ScheduleList.h"

#include "updraft/base/Crypto.h"
#include "updraft/fleet/CommandCodec.h"
#include "updraft/model/TrustFile.h"

#include <algorithm>
#include <cctype>

using updraft::base::Json;
using updraft::base::Time;
using updraft::base::TimePoint;
using updraft::fleet::Command;
using updraft::fleet::CommandAction;
using updraft::fleet::CommandCodec;
using updraft::fleet::CommandEnvelope;
using updraft::fleet::Packages;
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

    case CommandAction::Files:
        return updraft::fleet::FilesGrant::scopeName(command.files.change);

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
        return command.job.describe();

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

// What the agents reported for each command a machine ran (a script, an install, a fetch...), newest first. The
// interpreter comes from the stored envelope, which the server cannot verify.
Json CommandQueue::jobs(const std::vector<std::string>& machines) const
{
    std::string only;
    std::vector<updraft::db::Value> values;

    for (const std::string& machine : machines)
    {
        only += only.empty() ? "AND r.machine IN (?" : ", ?";
        values.emplace_back(machine);
    }

    only += only.empty() ? "" : ") ";
    values.emplace_back(std::int64_t(kMaxJobs));

    const auto rows = m_db.query(
        "SELECT r.machine, r.received, r.outcome, r.code, COALESCE(r.final, 0), r.exit_code, r.timed_out, r.bytes, r.truncated, r.checks, "
        "(SELECT COALESCE(SUM(size), 0) FROM command_output o WHERE o.command = r.command AND o.machine = r.machine), "
        "(SELECT state FROM install_logs l WHERE l.machine = r.machine AND l.log = r.command), "
        "r.command, c.action, c.product, c.received, c.envelope, c.version, r.signers, r.parent, c.schedule "
        "FROM command_results r JOIN commands c ON c.id = COALESCE(r.parent, r.command) "
        "WHERE c.action NOT IN ('check-now', 'pause', 'resume', 'job') " +
            only + "ORDER BY r.received DESC, r.command LIMIT ?",
        values);
    Json list = Json::Array{};

    for (const updraft::db::Row& q : rows ? *rows : updraft::db::Rows{})
    {
        Json json = ResultStore::resultJson(q);

        json.set("command", q.text(12))
            .set("action", q.text(13))
            .set("subject", q.text(14))
            .set("version", q.text(17))
            .set("sent", q.text(15))
            .set("updated", q.text(1))
            .set("signers", ResultStore::approversJson(q.text(18)));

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
    const std::string id = ResultStore::taskOrSelf(run);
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
