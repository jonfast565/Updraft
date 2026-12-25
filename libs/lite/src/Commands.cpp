#include "updraft/lite/Commands.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/ScriptLanguages.h"
#include "updraft/fleet/SealedScript.h"
#include "updraft/lite/Collector.h"
#include "updraft/lite/Engine.h"
#include "updraft/lite/Files.h"
#include "updraft/model/SealedOutput.h"

#include <algorithm>
#include <utility>

namespace updraft::lite {

using base::Crypto;
using base::Json;
using fleet::CommandAction;
using fleet::ScriptCheck;

namespace {

constexpr const char *kOldSystem = "old-system";
constexpr std::size_t kFilePiece = 15000;         // as the agent's: a multiple of 3, so the pieces' base64 joins up

bool has(const std::vector<std::string> &all, const std::string &one) { return std::find(all.begin(), all.end(), one) != all.end(); }

// A batch file that ends its lines in LF confuses COMMAND.COM.
std::string fileBytes(const std::string &interpreter, const std::string &body)
{
    if (interpreter != "cmd") return body;
    return base::Text::replaceAll(base::Text::replaceAll(body, "\r\n", "\n"), "\n", "\r\n");
}

} // namespace

void Commands::describe(Json *report) const
{
    report->set("commands", m_config.report.commands);
    if (!m_config.report.commands) return;
    report->set("after", fleet::SerialsJson::of(m_state.commands.used)).set("after_cosigned", fleet::SerialsJson::of(m_state.commands.usedCosigned));
    Json refused = Json::Array{};
    for (const std::string &hash : m_refused) refused.push(hash);
    if (!m_refused.empty()) report->set("refused", std::move(refused));
}

void Commands::take(const Json &envelopes)
{
    if (!m_config.report.commands || !m_trust.file()) return;
    for (const Json &one : envelopes.array()) {
        const std::string bytes = one.dump();
        State::Commands &mine = m_state.commands;
        auto v = fleet::CommandVerifier::verify(bytes, m_trust, {m_machine, m_config.hostGroups, m_host.now(), mine.used, mine.usedCosigned});
        if (!v.command) {
            Json r = v.refusal(m_machine, bytes);
            if (!r.isNull() && m_refused.insert(Crypto::sha256Hex(bytes)).second) m_state.report(r.dump());
            continue;
        }
        const State::Commands before = mine;
        (v.command->cosign ? mine.usedCosigned : mine.used)[v.command->account] = v.command->serial;
        mine.open.push_back(v.command->id);
        std::string why;
        if (!m_save(&why)) { mine = before; return; }      // it could run twice
        m_waiting.push_back({std::move(*v.command), std::move(v.signedBy)});
    }
}

void Commands::interrupted(const std::string &version)
{
    // The computer went off with a script on its disk, in clear.
    const std::string work = m_host.paths().join(m_folder, "work");
    for (const Host::Listed &f : m_host.list(work))
        if (base::Text::lower(f.name).starts_with("script.") || base::Text::lower(f.name) == "output.txt") m_host.remove(m_host.paths().join(work, f.name));
    State::Commands &mine = m_state.commands;
    for (const std::string &id : std::exchange(mine.open, {})) {
        const bool itself = id == mine.replacing, there = itself && version == mine.replacingWith;
        m_state.report(Json().set("type", "command_result").set("machine", m_machine).set("command", id).set("outcome", there ? "applied" : "failed").set("code", there ? "" : itself ? "install" : "interrupted").set("final", true).dump());
    }
    mine.replacing.clear();
}

void Commands::run(const Updates &updates)
{
    for (Waiting &w : std::exchange(m_waiting, {})) {
        m_seq = 0;
        Json result;
        const Outcome o = obey(w, updates, &result);
        if (o.outcome.empty()) {                  // this client is being replaced: the next one tells
            m_state.commands.replacing = w.command.id;
            m_state.commands.replacingWith = o.code;
            std::string why;
            m_save(&why);
            continue;
        }
        finish(w, o, std::move(result));
    }
}

void Commands::finish(const Waiting &w, const Outcome &o, Json result)
{
    const std::string action = fleet::CommandCodec::actionName(w.command.action);
    Json keys = Json::Array{};
    for (const fleet::Signer &s : w.by.signers) keys.push(s.fingerprint);
    result.set("type", "command_result").set("machine", m_machine).set("command", w.command.id).set("outcome", o.outcome).set("code", o.code).set("signers", std::move(keys)).set("final", o.code != "queued");   // its end comes when somebody saw it
    m_state.report(result.dump());
    m_state.commands.last = Engine::when(m_host.now()) + ", " + action + " by " + w.by.describe() + ": " + o.outcome + (o.code.empty() ? "" : " (" + o.code + ")");
    std::erase(m_state.commands.open, w.command.id);
    std::string why;
    m_save(&why);        // if not, it is reported as interrupted: less than is known, but nothing false
}

Commands::Outcome Commands::obey(Waiting &w, const Updates &updates, Json *result)
{
    if (const std::string why = open(&w.command); !why.empty()) return {"refused", why};
    switch (w.command.action) {
    case CommandAction::CheckNow: return updates.check() ? Outcome{"applied", ""} : Outcome{"failed", "check"};
    case CommandAction::Pause:
    case CommandAction::Resume: return updates.pause(w.command.action == CommandAction::Pause) ? Outcome{"applied", ""} : Outcome{"failed", "state"};
    case CommandAction::Install: return updates.install(w.command);
    case CommandAction::Rollback: return updates.rollBack(w.command);
    case CommandAction::Uninstall: return updates.uninstall(w.command);
    case CommandAction::RunScript: return w.command.schedule ? schedule(w) : script(w, result);
    case CommandAction::Message: return message(w);
    case CommandAction::Job: return control(w.command.job);
    case CommandAction::Collect: return collect(w);
    case CommandAction::Desktop: {
        std::string said;
        const Outcome o = updates.desktop(w.command, w.by, &said);
        put(w, "out", said + "\n");
        return o;
    }
    default: return {"refused", kOldSystem};
    }
}

// Sealed to the key this computer had when it was sent, which may be the one before.
std::string Commands::open(fleet::Command *c) const
{
    const State::Member &me = m_state.member;
    return fleet::SealedScript::openIn(c, [&me](std::string_view about, std::string_view letter) {
        auto now = SealedLetter::open(me.key, about, letter);
        return now.text || me.before.empty() ? now : SealedLetter::open(me.before, about, letter);
    }, nullptr);
}

std::string Commands::scriptRefusal(const fleet::Script &s, std::string *file) const
{
    if (!m_config.scripts.enabled) return "scripts-off";
    if (!has(m_config.scripts.interpreters, s.interpreter)) return "interpreter";
    const auto *language = fleet::ScriptLanguages::find(s.interpreter);
    if (!language || !language->runsOn(m_host.platform())) return language ? language->missingCode : "interpreter";
    if (std::any_of(s.checks.begin(), s.checks.end(), [](const ScriptCheck &c) { return c.kind == ScriptCheck::Kind::Program; })) return kOldSystem;
    const std::string extension = s.interpreter == "cmd" ? ".bat" : "." + language->extensions.front();   // every Windows runs a .bat
    InstallerSpec spec;
    spec.type = InstallerSpec::Type::Custom;
    spec.args = s.args;
    if (!m_host.refusal(spec, extension).empty()) return "arguments";
    *file = m_host.paths().join(m_host.paths().join(m_folder, "work"), "script" + extension);
    return {};
}

std::string Commands::printed(const std::string &file, std::int64_t *bytes) const
{
    std::string out;
    const auto in = m_host.open(file, false);
    const std::size_t most = std::size_t(std::min(m_config.scripts.maxOutputKib, SealedOutput::kMaxKib)) * 1024;
    char block[4096];
    for (std::ptrdiff_t n = 0; in && (n = in->read(block, sizeof block)) > 0; *bytes += n) out.append(block, std::min(std::size_t(n), most - out.size()));
    return m_host.printed(out);
}

Commands::Outcome Commands::script(const Waiting &w, Json *result)
{
    const fleet::Script &s = w.command.script;
    std::string file, why;
    if (const std::string no = scriptRefusal(s, &file); !no.empty()) return {"refused", no};
    const std::string work = m_host.paths().join(m_folder, "work"), said = m_host.paths().join(work, "output.txt"), bytes = fileBytes(s.interpreter, s.body);
    m_host.working("Running a script by " + w.by.describe());
    RunResult r;
    m_host.remove(said);
    m_host.remove(file);
    if (m_host.makeFolder(work) && Files::writePrivate(m_host, said, {}, &why) && Files::writePrivate(m_host, file, bytes, &why)
        && Files::matches(m_host, file, std::int64_t(bytes.size()), Crypto::sha256Hex(bytes)))
        r = m_host.run({file, work, InstallerSpec::Type::Custom, s.args, s.timeoutSec, std::int64_t(bytes.size()), false, {}, said});

    std::int64_t count = 0;
    std::string text = printed(said, &count);
    const bool cut = std::size_t(count) > std::size_t(std::min(m_config.scripts.maxOutputKib, SealedOutput::kMaxKib)) * 1024;
    if (!r.error.empty()) text += Charset::toUtf8(r.error, m_host.charset()) + "\n";
    if (r.end != RunResult::End::TimedOut) m_host.remove(file);
    m_host.remove(said);
    for (std::size_t at = 0; at < text.size(); at += SealedOutput::kChunkBytes) put(w, "out", std::string_view(text).substr(at, SealedOutput::kChunkBytes));

    Json checks = Json::Array{};
    bool pass = true;
    for (const ScriptCheck &c : s.checks) {
        const bool holds = c.kind == ScriptCheck::Kind::ExitCode ? std::to_string(r.exitCode) == c.value
                         : c.kind == ScriptCheck::Kind::OutputContains ? base::Text::contains(text, c.value) : Files::exists(m_host, c.value);
        checks.push(Json().set("name", c.name).set("pass", holds));
        pass = pass && holds;
    }
    const bool ended = r.end == RunResult::End::Exited;
    const std::string code = r.end == RunResult::End::TimedOut ? "timeout" : !ended ? "start" : r.exitCode != 0 ? "exit" : pass ? "" : "check";
    const Outcome o{code.empty() ? "applied" : "failed", code};
    put(w, SealedOutput::kEnd, Json().set("outcome", o.outcome).set("code", code).set("exit_code", r.exitCode).set("bytes", count).dump());
    result->set("exit_code", r.exitCode).set("timed_out", r.end == RunResult::End::TimedOut).set("bytes", count).set("truncated", cut).set("checks", std::move(checks));
    return o;
}

// ---------------------------------------------------------------- scripts with times of their own

bool Commands::keepTasks()
{
    m_state.tasks = m_tasks.dump();
    std::string why;
    return m_save(&why);
}

void Commands::tell(const std::string &id, const Outcome &o)
{
    m_state.report(Json().set("type", "command_result").set("machine", m_machine).set("command", id).set("outcome", o.outcome).set("code", o.code).set("final", true).dump());
}

Commands::Outcome Commands::schedule(const Waiting &w)
{
    std::string file;
    if (const std::string no = scriptRefusal(w.command.script, &file); !no.empty()) return {"refused", no};
    if (const std::string no = m_tasks.add(w.command, w.by); !no.empty()) return {"refused", no};
    if (keepTasks()) return {"applied", "scheduled"};
    m_tasks.remove(w.command.id);
    m_state.tasks = m_tasks.dump();
    return {"failed", "state"};
}

Commands::Outcome Commands::control(const fleet::JobControl &job)
{
    using Op = fleet::JobControl::Op;
    if (!m_tasks.find(job.command)) return {"refused", "no-job"};
    if (job.op == Op::Stop) return endTask(job.command, {"applied", "task-stopped"}), Outcome{"applied", ""};
    const bool pause = job.op == Op::Pause;
    if (!m_tasks.setPaused(job.command, pause)) return {"refused", pause ? "already-paused" : "not-paused"};
    keepTasks();
    tell(job.command, {"applied", pause ? "task-paused" : "scheduled"});
    return {"applied", ""};
}

void Commands::endTask(const std::string &id, const Outcome &o)
{
    m_tasks.remove(id);
    keepTasks();
    tell(id, o);
}

// Each at most once a check, however long that takes.
void Commands::runTasks()
{
    for (std::size_t left = m_tasks.all().size(); left > 0; --left) {
        const auto *next = m_tasks.due(m_host.now());
        if (!next) break;
        runTask(fleet::ScheduledTask(*next));
    }
    const auto over = m_tasks.takeOver(m_host.now());
    if (over.empty()) return;
    keepTasks();
    for (const fleet::ScheduledTask &t : over) tell(t.id, t.last ? Outcome{"applied", "task-ended"} : Outcome{"failed", "task-missed"});
}

// The slot is written down as used first: a computer that goes off in the middle does not run it a second time.
void Commands::runTask(const fleet::ScheduledTask &task)
{
    using Standing = fleet::TaskBook::Standing;
    Waiting run;
    const Standing standing = fleet::TaskBook::standing(task, m_trust, m_machine, m_host.now(), &run.by);
    if (standing == Standing::Ended) return endTask(task.id, {"refused", "not-allowed"});
    run.command.action = CommandAction::RunScript;
    run.command.script = task.script;
    run.command.id = m_tasks.begin(task.id, *task.due(m_host.now()));
    m_state.commands.open.push_back(run.command.id);
    if (!keepTasks()) { std::erase(m_state.commands.open, run.command.id); return; }
    m_seq = 0;
    Json result;
    const Outcome o = !m_config.report.commands ? Outcome{"refused", "commands-off"} : standing == Standing::Wait ? Outcome{"refused", "certificate-ended"} : script(run, &result);
    finish(run, o, std::move(result));
}

// ---------------------------------------------------------------- messages

Commands::Outcome Commands::message(const Waiting &w)
{
    if (!m_config.messages) return {"refused", "messages-off"};
    if (!m_host.tellsPeople()) return {"refused", kOldSystem};
    if (m_state.messages.size() >= State::kMaxMessages) return {"refused", "too-many"};
    m_state.messages.push_back({w.command.id, w.by.describe(), w.command.message.title, w.command.message.text, w.command.expires});
    return {"applied", "queued"};
}

// While nobody is there they wait for the next check, until the command that brought them is over.
void Commands::tellPeople()
{
    bool there = m_host.canTell();
    for (const State::Message &m : std::vector<State::Message>(m_state.messages)) {
        const bool late = m.expires <= m_host.now();
        const bool seen = !late && m_config.messages && there && m_host.tell({m.by, m.title, m.text});
        if (!late && m_config.messages && !seen) { there = false; continue; }
        std::erase_if(m_state.messages, [&m](const State::Message &one) { return one.id == m.id; });
        tell(m.id, seen ? Outcome{"applied", "shown"} : Outcome{"failed", "not-shown"});
        std::string why;
        m_save(&why);
    }
}

Commands::Outcome Commands::collect(const Waiting &w)
{
    const Collector collector(m_host, m_config.collect, m_folder);
    if (const std::string why = collector.refusal(w.command.collect); !why.empty()) return {"refused", why};
    m_host.working("Collecting files for " + w.by.describe());
    const auto made = collector.make(w.command.collect, w.command.id, m_machine);
    if (!made.code.empty()) return {"failed", made.code};
    const std::string &key = m_state.member.key;
    const std::string sealed = SealedFiles::seal(w.command.id, m_machine, made.archive, w.by.keys(),
        [&key](std::string_view text) { const auto s = Signature::make(DocumentKind::Output, text, key); return s ? s->signature : std::string(); }, SealedLetter::workedOut(key));
    if (sealed.empty()) return {"failed", "seal"};
    const auto piece = [&](const char *stream, std::string data) {
        m_output.push_back(Json().set("type", "command_output").set("machine", m_machine).set("command", w.command.id).set("seq", ++m_seq).set("stream", stream).set("data", std::move(data)));
    };
    piece("out", made.summary);
    for (std::size_t at = 0; at < sealed.size(); at += kFilePiece) piece("file", Crypto::toBase64(std::string_view(sealed).substr(at, kFilePiece)));
    return {"applied", ""};
}

// What can't be sealed is not sent.
void Commands::put(const Waiting &w, std::string_view stream, std::string_view text)
{
    const std::string &key = m_state.member.key;
    const std::string sealed = SealedOutput::seal({w.command.id, m_machine, ++m_seq}, stream, text, w.by.keys(),
        [&key](std::string_view t) { const auto s = Signature::make(DocumentKind::Output, t, key); return s ? s->signature : std::string(); }, SealedLetter::workedOut(key));
    if (!sealed.empty()) m_output.push_back(Json().set("type", "command_output").set("machine", m_machine).set("command", w.command.id).set("seq", m_seq).set("stream", SealedOutput::kStream).set("data", sealed));
}

} // namespace updraft::lite
