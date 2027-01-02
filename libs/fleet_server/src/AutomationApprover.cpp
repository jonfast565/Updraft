#include "AutomationApprover.h"

#include "updraft/base/Text.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandCodec.h"
#include "updraft/fleet/CommandDraft.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet/CommandVerifier.h"
#include "updraft/fleet/Rights.h"
#include "updraft/sealed_script/PageReader.h"
#include "updraft/sealed_script/Recipients.h"
#include "updraft/sealed_script/ScriptSealer.h"

#include <algorithm>
#include <iostream>

using updraft::Account;
using updraft::base::Json;
using updraft::base::Text;
using updraft::base::Time;
using updraft::certs::EnrolledMachine;
using updraft::fleet::BuiltCommand;
using updraft::fleet::CommandAction;
using updraft::fleet::CommandBuilder;
using updraft::fleet::CommandCodec;
using updraft::fleet::CommandDraft;
using updraft::fleet::CommandSigner;
using updraft::fleet::CommandVerifier;
using updraft::fleet::JobControl;
using updraft::fleet::Rights;
using updraft::sealed_script::PageReader;
using updraft::sealed_script::Recipients;
using updraft::sealed_script::ScriptSealer;

namespace
{

constexpr const char* kDraft = " Draft it instead: a person approves it.";

std::int64_t seconds(updraft::base::TimePoint t)
{
    return std::chrono::duration_cast<std::chrono::seconds>(t.time_since_epoch()).count();
}

}

BuiltCommand AutomationApprover::no(std::string why)
{
    return { std::nullopt, std::move(why) };
}

std::string AutomationApprover::problem(const Options& o, const Options& approver, const std::string& updates,
                                        const std::string& rootFile)
{
    if (!o.on())
    {
        return {};
    }

    if (o.account.empty() || o.keys.empty())
    {
        return "automation needs both an account and a folder for its keys (--automate-as, --automate-keys)";
    }

    if (updates.empty() || rootFile.empty())
    {
        return "automation needs --updates, where the trust file is, and --root, which says what it may do";
    }

    if (!Account::validId(o.account))
    {
        return "'" + o.account + "' can't be the name of an account";
    }

    if (o.account == approver.account)
    {
        return "automation needs an account of its own, not the one of --approve-as";
    }

    if (!OwnKey::apart(o.keys, updates))
    {
        return "automation's keys must not lie in the folder that is handed out, nor around it";
    }

    return approver.keys.empty() || OwnKey::apart(o.keys, approver.keys)
               ? std::string()
               : "automation needs a folder of its own, not the one of --approval-keys";
}

bool AutomationApprover::start(const Options& o, const Options& approver, const std::string& updates, TimePoint now,
                               std::string* err)
{
    // There without automation, too: a stop holds, and what it approved before (CommandQueue) goes on being marked.
    if (!m_db.execute(
            "CREATE TABLE IF NOT EXISTS automation_stopped (id INTEGER PRIMARY KEY, who TEXT NOT NULL, at TEXT NOT NULL)"))
    {
        *err = "the database refused a table";

        return false;
    }

    if (*err = problem(o, approver, updates, m_trust.hasRoot() ? "root" : ""); !err->empty())
    {
        return false;
    }

    if (!o.on())
    {
        return true;
    }

    if (!m_key.start(o, now, err))
    {
        return false;
    }

    std::cerr << OwnKey::toCompare(waiting());
    return true;
}

void AutomationApprover::tick(TimePoint now)
{
    m_db.execute("DELETE FROM automatic_commands WHERE made < ? AND command NOT IN (SELECT id FROM commands)",
                 { seconds(now) - 3600 });
    m_key.tick(now);
}

// An account that is no automation could do far more than this server should: a key granted to one approves nothing.
std::string AutomationApprover::whyNot(TimePoint now) const
{
    const auto me = account();

    if (!me)
    {
        return "it has no certificate";
    }

    if (me->kind != Account::Kind::Automation)
    {
        return "its key was granted to an account that is no automation: revoke that one, and give it a new key";
    }

    if (me->may.empty())
    {
        return "its account has no rights";
    }

    const auto key = m_key.active();

    return m_trust.now().approvalProblem(me->may.front(), key->publicKey, now);
}

Json AutomationApprover::state(TimePoint now) const
{
    if (!on())
    {
        return Json();
    }

    Json state = m_key.state(account() ? whyNot(now) : std::string());
    Json may = Json::Array{};
    Json machines = Json::Array{};

    if (const auto me = account())
    {
        for (const std::string& r : me->may)
        {
            may.push(r);
        }

        for (const std::string& m : me->machines)
        {
            machines.push(m);
        }
    }

    state.set("may", std::move(may))
        .set("machines", std::move(machines))
        .set("last_hour", lastHour(now))
        .set("per_hour", kPerHour)
        .set("machines_at_once", kMostMachines);

    if (const auto row = m_db.queryRow("SELECT who, at FROM automation_stopped"))
    {
        state.set("stopped", Json().set("by", row->text(0)).set("at", row->text(1)));
    }

    return state;
}

AutomationApprover::Answer AutomationApprover::replace(const std::string& newId, TimePoint now)
{
    if (!on())
    {
        return { 409, Json().set("message", "This server has no automation (--automate-as).").set("ok", false) };
    }

    Answer answer = m_key.replace(newId, now);

    if (answer.status == 200)
    {
        answer.body.set("automation", state(now));
    }

    return answer;
}

std::int64_t AutomationApprover::lastHour(TimePoint now) const
{
    const auto row = m_db.queryRow("SELECT COUNT(*) FROM automatic_commands WHERE made > ?", { seconds(now) - 3600 });

    return row ? row->integer(0) : kPerHour;
}

// Whose key it is comes from a person's vouch, which the root answers for; this server's own list is not enough.
std::optional<EnrolledMachine> AutomationApprover::machine(const std::string& id) const
{
    const auto entry = m_around.enrolled(id);

    return entry ? EnrolledMachine::read(*entry, m_trust.now(), m_trust.roots(), {}) : std::nullopt;
}

std::string AutomationApprover::refusal(const Command& c, TimePoint now) const
{
    const auto me = account();

    if (!me)
    {
        return "Automation has no certificate.";
    }

    const std::string action = CommandCodec::actionName(c.action);

    if (c.allMachines || !c.hostGroups.empty() || c.machines.empty())
    {
        return std::string("Automation reaches named machines only.") + kDraft;
    }

    if (c.machines.size() > std::size_t(kMostMachines))
    {
        return "Automation reaches at most " + std::to_string(kMostMachines) + " machines at once." + kDraft;
    }

    if (!c.acceptLicense.empty())
    {
        return std::string("Only a person accepts a licence.") + kDraft;
    }

    if (!Rights::may(*me, c))
    {
        return "Automation may not approve that (" + action + (c.schedule ? " with a schedule" : "") + ")." + kDraft;
    }

    if (Rights::needsTwo(m_trust.now(), c.action))
    {
        return "Two people have to approve " + action + " in this fleet." + kDraft;
    }

    for (const std::string& m : c.machines)
    {
        if (!me->covers(m))
        {
            return "Automation was not granted for the machine " + m + "." + kDraft;
        }
    }

    const std::string why = m_trust.now().approvalProblem(Rights::of(c.action), m_key.active()->publicKey, now);

    return why.empty() ? why : "Automation may not approve that: " + why + "." + kDraft;
}

// Work of its own commands only, where it runs.
BuiltCommand AutomationApprover::makeJob(const Json& wanted, int minutes, TimePoint now) const
{
    const auto op = JobControl::opFromName(wanted["job"]["op"].asString());
    const std::string& id = wanted["job"]["command"].asString();
    const auto kept = op && m_queue.automatic(id) ? m_queue.envelope(id) : std::nullopt;

    if (!op)
    {
        return no("job.op is stop, pause or resume");
    }

    const auto there = kept ? CommandQueue::open((*kept)["envelope"].dump(), nullptr) : std::nullopt;

    if (!there)
    {
        return no("Automation controls only the commands it approved itself.");
    }

    return CommandBuilder::buildJob({ *op, id }, { false, {}, there->machines }, now, 0, minutes);
}

// Its letter comes in clear, as scripts do: this server seals it for the machines. What a machine sends back is locked
// for the key of whoever asked, which the server never has.
BuiltCommand AutomationApprover::makeFiles(const Json& wanted, int minutes, TimePoint now)
{
    for (const auto& [name, value] : wanted.object())
    {
        if (name != "action" && name != "machines" && name != "file_job")
        {
            return no("a file-job has no '" + name.substr(0, 60) + "'");
        }
    }

    const Json& asked = wanted["file_job"];
    updraft::fleet::FileJob job;
    std::vector<std::string> machines;
    std::string why;

    job.parcel = asked["parcel"].asString();
    job.size = std::uint64_t(std::max<std::int64_t>(0, asked["size"].asInt()));
    job.back = asked["back"].asBool();

    if (!job.readLetter(asked["letter"].asString(), &why))
    {
        return no("file_job: " + why);
    }

    if (!job.op.travels())
    {
        return no(
            std::string("Automation sends files into a machine's build folder and gets them out of it, and nothing "
                        "else.") +
            kDraft);
    }

    if (job.back && job.readers.empty())
    {
        return no("file_job: it names no key that the files come back for");
    }

    for (const Json& machine : wanted["machines"].array())
    {
        machines.push_back(machine.asString());
    }

    return CommandBuilder::buildFileJob(job, { false, {}, machines }, now, 0, minutes);
}

BuiltCommand AutomationApprover::make(const Json& wanted, int minutes, TimePoint now) const
{
    std::string why;

    if (wanted["action"].asString() == "job")
    {
        return makeJob(wanted, minutes, now);
    }

    if (wanted["action"].asString() == "file-job")
    {
        BuiltCommand built = makeFiles(wanted, minutes, now);

        why = built.command ? refusal(*built.command, now) : std::string();

        return why.empty() ? std::move(built) : no(why);
    }

    const auto draft = CommandDraft::read(wanted, CommandDraft::kNobody, minutes, now, &why);

    if (!draft)
    {
        return no(why);
    }

    if (why = refusal(*draft, now); !why.empty())
    {
        return no(why);
    }

    return CommandBuilder::again(*draft, { false, {}, draft->machines }, now, 0);
}

// The console's rule for machines that a person picked by their names (Recipients): an AI picks them by what they call
// themselves, too, and one that somebody broke into can take the name of another.
std::string AutomationApprover::doubt(const std::vector<std::string>& machines, Readers* keys) const
{
    const std::string what = " A person looks at that in the console, under Machines, Joining, and vouches for it.";
    for (const std::string& id : machines)
    {
        Json listed = Json::Array{};

        if (Json json = m_around.listed(id); json.isObject())
        {
            listed.push(std::move(json));
        }

        const auto known = machine(id);
        const Recipients recipients = Recipients::of(listed, { false, {}, { id } },
                                                     known ? std::vector{ *known } : std::vector<EnrolledMachine>{});

        if (!recipients.renamed.empty())
        {
            return "Nobody has vouched for the name that the machine " + id + " has now." + what + kDraft;
        }

        if (!recipients.open.empty())
        {
            return "Nobody has vouched for the machine " + id + "." + what + kDraft;
        }

        if (!recipients.broken.empty())
        {
            return "The machine " + id + " has another key than the one that somebody vouched for." + what + kDraft;
        }

        if (recipients.ready.empty())
        {
            return "The machine " + id + " is not in the fleet, is shut out, or has to join again." + kDraft;
        }

        for (ScriptSealer::Machine& m : recipients.keys())
        {
            keys->push_back(std::move(m));
        }
    }

    return {};
}

AutomationApprover::Answer AutomationApprover::refuse(int status, const std::string& why, TimePoint now) const
{
    m_audit.commandRefused(why, now);
    return { status, Json().set("message", why).set("ok", false) };
}

std::optional<AutomationApprover::Answer> AutomationApprover::closed(TimePoint now) const
{
    if (!on())
    {
        return refuse(409, std::string("This server approves no commands by itself.") + kDraft, now);
    }

    const auto halted = stopped();

    if (!halted)
    {
        return refuse(500, "The server can't tell whether somebody stopped automation, so nothing was approved.", now);
    }

    if (*halted)
    {
        return refuse(
            409, std::string("Somebody stopped automation. An admin turns it on again in the console.") + kDraft, now);
    }

    if (const std::string why = whyNot(now); !why.empty())
    {
        return refuse(409, "Automation approves nothing now: " + why + "." + kDraft, now);
    }

    if (lastHour(now) >= kPerHour)
    {
        return refuse(
            429, "Automation approved " + std::to_string(kPerHour) + " commands in the last hour. Wait." + kDraft, now);
    }

    return std::nullopt;
}

BuiltCommand AutomationApprover::sealed(Command command, const std::string& key, TimePoint now) const
{
    Readers machines; // work of its own can be stopped anywhere

    if (const std::string why = command.action == CommandAction::Job ? "" : doubt(command.machines, &machines);
        !why.empty())
    {
        return no(why);
    }

    const CommandAction action = command.action;

    if (action != CommandAction::RunScript && action != CommandAction::FileJob)
    {
        return { std::move(command), {} };
    }

    // For the machines, and for everybody who may approve scripts themselves: somebody has to be able to read what ran.
    return ScriptSealer::seal(std::move(command), machines, ScriptSealer::approvers(m_trust.now(), now, action), key);
}

AutomationApprover::Answer AutomationApprover::send(const Command& command, const std::string& key,
                                                    const std::string& reason, const std::string& who, TimePoint now)
{
    const std::string envelope = CommandSigner::sign(command, key);

    if (envelope.empty())
    {
        return refuse(500, "the command could not be approved", now);
    }

    // Noted first: nothing goes out that is not counted, or that nobody asked for.
    if (!m_db.execute("INSERT INTO automatic_commands(command, made, who, reason) VALUES (?,?,?,?)",
                      { command.id, seconds(now), who, reason }))
    {
        return refuse(500, "the server could not note it", now);
    }

    if (const std::string why = m_around.send(envelope, now); !why.empty())
    {
        m_db.execute("DELETE FROM automatic_commands WHERE command = ?", { command.id });
        return refuse(400, why, now);
    }

    m_audit.changed("automation-ran", command.id,
                    Json()
                        .set("action", CommandCodec::actionName(command.action))
                        .set("reason", updraft::fleet::AuditEntry::clean(reason, 200)),
                    now);
    return { 200, Json().set("id", command.id).set("ok", true) };
}

AutomationApprover::Answer AutomationApprover::run(const Json& body, const std::string& who, TimePoint now)
{
    if (const auto refusedNow = closed(now))
    {
        return *refusedNow;
    }

    const std::string reason = Text::trimmed(body["reason"].asString());

    if (reason.empty() || reason.size() > std::size_t(kMaxReason) || Text::sanitizeUtf8(reason) != reason)
    {
        return refuse(400, "say why, in at most 1000 characters", now);
    }

    const auto minutes =
        body.contains("valid_minutes") ? body["valid_minutes"].integer() : std::optional<std::int64_t>(kUsualMinutes);

    if (!minutes || *minutes < 1 || *minutes > kMostMinutes)
    {
        return refuse(400, "valid_minutes: 1 to " + std::to_string(kMostMinutes), now);
    }

    const auto ownAccount = account();
    const auto key = m_key.secret();

    if (!key.ok())
    {
        return refuse(500, key.error, now);
    }

    BuiltCommand built = make(body["command"], int(*minutes), now);

    if (!built.command)
    {
        return refuse(400, built.error, now);
    }

    Command& command = *built.command;
    command.account = ownAccount->id;
    command.serial =
        std::max(command.serial, m_queue.lastSerial(command.account, CommandVerifier::highestAllowedSerial(now)) + 1);

    if (const std::string why = refusal(command, now); !why.empty())
    {
        return refuse(400, why, now);
    }

    const BuiltCommand ready = sealed(std::move(command), key.key, now);

    if (!ready.command)
    {
        return refuse(409, ready.error, now);
    }

    return send(*ready.command, key.key, reason, who, now);
}

std::optional<bool> AutomationApprover::stopped() const
{
    const auto rows = m_db.query("SELECT id FROM automation_stopped");

    return rows ? std::optional(!rows->empty()) : std::nullopt;
}

// Also on a server that was started without automation: what it approved before may still wait in the queue.
AutomationApprover::Answer AutomationApprover::stop(const std::string& who, TimePoint now)
{
    if (!stopped().value_or(false) &&
        !m_db.execute("INSERT INTO automation_stopped(id, who, at) VALUES (1, ?, ?)", { who, Time::toIso(now) }))
    {
        return { 500, Json().set("message", "the server could not store that").set("ok", false) };
    }

    // Taken back for good: turning it on again sends nothing that was approved before.
    const bool ended = m_db.execute(
        "UPDATE commands SET expires = ? WHERE expires > ? AND id IN (SELECT command FROM automatic_commands)",
        { Time::toIso(now), Time::toIso(now) });

    m_audit.changed("automation-stopped", {}, Json(Json::Object{}), now);

    if (!ended)
    {
        return
        {
            500, Json()
                     .set("message", "Automation is stopped, but what it approved before could not be taken back.")
                     .set("ok", false)
        };
    }

    return { 200, Json().set("automation", state(now)).set("ok", true) };
}

AutomationApprover::Answer AutomationApprover::resume(TimePoint now)
{
    if (!on())
    {
        return { 409, Json().set("message", "This server has no automation.").set("ok", false) };
    }

    if (!m_db.execute("DELETE FROM automation_stopped"))
    {
        return { 500, Json().set("message", "the server could not store that").set("ok", false) };
    }

    m_audit.changed("automation-resumed", {}, Json(Json::Object{}), now);
    return { 200, Json().set("automation", state(now)).set("ok", true) };
}

// Read from its beginning each time, so that whether something is missing doesn't depend on who asked before.
std::optional<Json> AutomationApprover::output(const std::string& command, const std::string& id,
                                               std::int64_t after) const
{
    if (!on() || !m_queue.automatic(command))
    {
        return std::nullopt;
    }

    const auto currentMachine = machine(id);

    const auto machineKeys = [&](const std::string&)
    {
        return currentMachine ? currentMachine->keys : std::vector<std::string>();
    };

    PageReader reader(machineKeys);

    for (const std::string& k : m_key.openingKeys())
    {
        reader.addKey(k);
    }

    const auto page = [&](std::int64_t from) -> std::optional<Json>
    {
        auto raw = m_queue.results().output(command, id, from);

        if (raw)
        {
            raw = reader.read("/admin/commands/" + command + "/output?machine=" + id + "&after=" + std::to_string(from),
                              std::move(*raw));
        }

        return raw;
    };

    for (std::int64_t at = 0; at < after;)
    {
        const auto one = page(at);

        if (!one)
        {
            return std::nullopt;
        }

        if ((*one)["next"].asInt() <= at)
        {
            break;
        }

        at = (*one)["next"].asInt();
    }

    auto out = page(after);

    if (!out || !out->contains("sealed"))
    {
        return out;
    }

    const std::string& how =
        (*out)["sealed"].asString(); // "opened" with the server's key, not with that of whoever asks

    out->set("note", PageReader::text(how == PageReader::noteName(PageReader::Note::Opened)
                                          ? PageReader::noteName(PageReader::Note::Server)
                                          : how));
    return out;
}

void AutomationApprover::mark(Json* commands, bool names) const
{
    std::map<std::string, Json> known;

    const auto rows = m_db.query("SELECT command, who, reason FROM automatic_commands");
    for (const updraft::db::Row& q : rows ? *rows : updraft::db::Rows{})
    {
        known[q.text(0)] = names ? Json().set("by", q.text(1)).set("reason", q.text(2)) : Json(Json::Object{});
    }

    if (known.empty())
    {
        return;
    }

    Json list = Json::Array{};

    for (Json c : (*commands)["commands"].array())
    {
        if (const auto it = known.find(c["id"].asString()); it != known.end())
        {
            c.set("automatic", it->second);
        }

        list.push(std::move(c));
    }

    commands->set("commands", std::move(list));
}
