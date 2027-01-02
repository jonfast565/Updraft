#include "updraft/legacy/Commands.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/CommandCodec.h"
#include "updraft/fleet/SealedFileJob.h"
#include "updraft/fleet/SealedScript.h"
#include "updraft/legacy/Collector.h"
#include "updraft/legacy/Computer.h"
#include "updraft/legacy/DiskNames.h"
#include "updraft/legacy/Engine.h"
#include "updraft/legacy/Files.h"
#include "updraft/model/MachineKey.h"
#include "updraft/model/SealedFiles.h"
#include "updraft/model/SealedOutput.h"
#include "updraft/script_text/ScriptLanguages.h"

#include <algorithm>
#include <utility>

namespace updraft::legacy
{

using base::Crypto;
using base::Json;
using fleet::CommandAction;
using fleet::ScriptCheck;

namespace
{

constexpr const char* kOldSystem = "old-system";
constexpr std::size_t kFilePiece = 15000; // as the agent's: a multiple of 3, so the pieces' base64 joins up

} // namespace

bool Commands::has(const std::vector<std::string>& all, const std::string& one)
{
    return std::find(all.begin(), all.end(), one) != all.end();
}

// A batch file that ends its lines in LF confuses COMMAND.COM.
std::string Commands::fileBytes(const std::string& interpreter, const std::string& body)
{
    if (interpreter != "cmd")
    {
        return body;
    }

    return base::Text::replaceAll(base::Text::replaceAll(body, "\r\n", "\n"), "\n", "\r\n");
}

fleet::Abilities Commands::abilities() const
{
    using Why = fleet::Abilities::Why;
    fleet::Abilities out;

    for (const CommandAction a :
    {
        CommandAction::Fetch, CommandAction::Netboot, CommandAction::Packages, CommandAction::Vm, CommandAction::Macro,
        CommandAction::Terminal, CommandAction::Wake, CommandAction::LocalAccount, CommandAction::Manage
    })
    {
        out.lack(a, Why::OldSystem);
    }

    if (!m_host.restarter())
    {
        out.lack(CommandAction::Restart, Why::OldSystem);
    }

    if (!m_host.screen())
    {
        out.lack(CommandAction::Desktop, Why::OldSystem);
    }

    if (!m_host.disks())
    {
        out.lack(CommandAction::Files, Why::OldSystem);
        out.lack(CommandAction::FileJob, Why::OldSystem);
    }

    if (!m_host.tellsPeople())
    {
        out.lack(CommandAction::Message, Why::OldSystem);
    }

    const auto runsHere = [here = m_host.platform()](const auto& language)
    {
        return language.runsOn(here);
    };

    const auto& languages = fleet::ScriptLanguages::all();
    if (std::none_of(languages.begin(), languages.end(), runsHere))
    {
        out.lack(CommandAction::RunScript, Why::System);
    }

    return out;
}

void Commands::describe(Json* report) const
{
    report->set("commands", m_config.report.commands);

    if (!m_config.report.commands)
    {
        return;
    }

    report->set("lacks", abilities().toJson());
    m_door.describe(report, m_state.commands.used, m_state.commands.usedByTwo);
}

void Commands::take(const Json& envelopes)
{
    if (!m_config.report.commands || !m_trust.file())
    {
        return;
    }

    for (const Json& envelope : envelopes.array())
    {
        if (!takeOne(envelope.dump()))
        {
            return; // it comes again, and before the ones after it
        }
    }
}

bool Commands::takeOne(const std::string& envelope)
{
    State::Commands& mine = m_state.commands;
    const auto open = mine.open;
    bool saved = true;

    const auto save = [&](const fleet::Command& command, bool runs)
    {
        std::string why;

        if (runs)
        {
            mine.open.push_back(command.id);
        }

        return saved = m_save(&why);
    };

    auto admitted = fleet::CommandDoor::admit(
        envelope, m_trust,
        { m_machine, m_config.hostGroups, m_host.now(), mine.used, mine.usedByTwo, m_config.automation }, &mine.used,
        &mine.usedByTwo, save);

    if (admitted.command)
    {
        m_waiting.push_back({ std::move(*admitted.command), std::move(admitted.approvedBy) });
        return true;
    }

    mine.open = open;

    if (!saved)
    {
        return false;
    }

    if (const auto refusal = m_door.refusal(admitted, m_machine, envelope, m_host.now()))
    {
        m_state.report(refusal->dump());
    }

    return true;
}

void Commands::interrupted(const std::string& version)
{
    // The computer went off with a script on its disk, in clear.
    const std::string work = m_host.paths().join(m_folder, "work");
    for (const Host::Listed& f : m_host.list(work))
    {
        if (base::Text::lower(f.name).starts_with("script.") || base::Text::lower(f.name) == "output.txt")
        {
            m_host.remove(m_host.paths().join(work, f.name));
        }
    }

    State::Commands& mine = m_state.commands;

    for (const std::string& id : std::exchange(mine.open, {}))
    {
        const bool itself = id == mine.replacing;
        const bool there = itself && version == mine.replacingWith;

        m_state.report(Json()
                           .set("type", "command_result")
                           .set("machine", m_machine)
                           .set("command", id)
                           .set("outcome", there ? "applied" : "failed")
                           .set("code", there    ? ""
                                        : itself ? "install"
                                                 : "interrupted")
                           .set("final", true)
                           .dump());
    }

    mine.replacing.clear();
}

void Commands::run(const Updates& updates)
{
    for (Waiting& w : std::exchange(m_waiting, {}))
    {
        m_seq = 0;

        Json result;
        const Outcome outcome = obey(w, updates, &result);

        if (outcome.outcome.empty())
        {
            // this client is being replaced: the next one tells
            m_state.commands.replacing = w.command.id;
            m_state.commands.replacingWith = outcome.code;

            std::string why;

            m_save(&why);
            continue;
        }

        finish(w, outcome, std::move(result));
    }
}

void Commands::finish(const Waiting& w, const Outcome& o, Json result)
{
    const std::string action = fleet::CommandCodec::actionName(w.command.action);
    Json keys = Json::Array{};

    for (const fleet::Approver& s : w.by.approvers)
    {
        keys.push(s.fingerprint);
    }

    result.set("type", "command_result")
        .set("machine", m_machine)
        .set("command", w.command.id)
        .set("outcome", o.outcome)
        .set("code", o.code)
        .set("signers", std::move(keys))
        .set("final", o.code != "queued"); // its end comes when somebody saw it
    m_state.report(result.dump());
    m_state.commands.last = Engine::when(m_host.now()) + ", " + action + " by " + w.by.describe() + ": " + o.outcome +
                            (o.code.empty() ? "" : " (" + o.code + ")");
    std::erase(m_state.commands.open, w.command.id);

    std::string why;

    m_save(&why); // if not, it is reported as interrupted: less than is known, but nothing false
}

Commands::Outcome Commands::obey(Waiting& w, const Updates& updates, Json* result)
{
    if (const std::string why = open(&w.command); !why.empty())
    {
        return { "refused", why };
    }

    switch (w.command.action)
    {
    case CommandAction::CheckNow:
        return updates.check() ? Outcome{ "applied", "" } : Outcome{ "failed", "check" };
    case CommandAction::Pause:
    case CommandAction::Resume:
        return updates.pause(w.command.action == CommandAction::Pause) ? Outcome{ "applied", "" }
                                                                       : Outcome{ "failed", "state" };
    case CommandAction::Install:
        return updates.install(w.command);
    case CommandAction::Rollback:
        return updates.rollBack(w.command);
    case CommandAction::Uninstall:
        return updates.uninstall(w.command);
    case CommandAction::RunScript:
        return w.command.schedule ? schedule(w) : script(w, result);
    case CommandAction::Message:
        return message(w);
    case CommandAction::Restart:
        return m_host.restarter() ? updates.restart(w.command, w.by) : Outcome{ "refused", kOldSystem };
    case CommandAction::Job:
    {
        const auto outcome = updates.control(w.command.job);

        return outcome ? *outcome : control(w.command.job);
    }
    case CommandAction::FileJob:
        return hasFiles() ? updates.fileJob(w.command, w.by)
                          : Outcome{ "refused", m_host.disks() ? "files-off" : kOldSystem };
    case CommandAction::Files:
    {
        std::string said;
        const Outcome outcome = hasFiles() ? updates.files(w.command, w.by, &said)
                                           : Outcome{ "refused", m_host.disks() ? "files-off" : kOldSystem };

        put(w, "out", (said.empty() ? outcome.code : said) + "\n");
        return outcome;
    }
    case CommandAction::Collect:
        return collect(w);
    case CommandAction::Desktop:
    {
        std::string said;
        const Outcome outcome = updates.desktop(w.command, w.by, &said);

        put(w, "out", said + "\n");
        return outcome;
    }
    default:
        return { "refused", kOldSystem };
    }
}

// Sealed to the key this computer had when it was sent, which may be the one before.
std::string Commands::open(fleet::Command* c) const
{
    const State::Member& me = m_state.member;

    const auto openOwn = [this, &me](std::string_view about, std::string_view letter)
    {
        auto now = SealedLetter::open(me.key, about, letter);
        const bool older = !now.mine && !me.before.empty() && MachineKey::beforeOpens(me.made, m_host.now());

        return older ? SealedLetter::open(me.before, about, letter) : now;
    };

    const auto find = [this](const std::string& place)
    {
        return placeOf(place);
    };

    const std::string why = fleet::SealedFileJob::openIn(c, files::Places::Find(find), openOwn, nullptr);

    return why.empty() ? fleet::SealedScript::openIn(c, openOwn, nullptr) : why;
}

// Where the system itself says they are: they have another name in every language.
std::string Commands::placeOf(const std::string& place) const
{
    static constexpr std::pair<std::string_view, const char*> kNames[] =
    {
        {
            "programs",
            "PROGRAMFILES"
        },
        {
            "settings",
            "PROGRAMDATA"
        },
        {
            "temp",
            "TEMP"
        }
    };

    for (const auto& [name, variable] : kNames)
    {
        if (name == place && m_host.computer())
        {
            return DiskNames(m_host.paths().style(), m_host.charset()).path(m_host.computer()->places(true)[variable]);
        }
    }

    return {};
}

std::string Commands::scriptRefusal(const fleet::Script& s, std::string* file) const
{
    if (!m_config.scripts.enabled)
    {
        return "scripts-off";
    }

    if (!has(m_config.scripts.interpreters, s.interpreter))
    {
        return "interpreter";
    }

    const auto* language = fleet::ScriptLanguages::find(s.interpreter);

    if (!language || !language->runsOn(m_host.platform()))
    {
        return language ? language->missingCode : "interpreter";
    }

    const auto hasKind = [](const ScriptCheck& c)
    {
        return c.kind == ScriptCheck::Kind::Program;
    };

    if (std::any_of(s.checks.begin(), s.checks.end(), hasKind))
    {
        return kOldSystem;
    }

    const std::string extension =
        s.interpreter == "cmd" ? ".bat" : "." + language->extensions.front(); // every Windows runs a .bat
    InstallerSpec spec;
    spec.type = InstallerSpec::Type::Custom;
    spec.args = s.args;

    if (!m_host.refusal(spec, extension).empty())
    {
        return "arguments";
    }

    *file = m_host.paths().join(m_host.paths().join(m_folder, "work"), "script" + extension);

    return {};
}

std::string Commands::printed(const std::string& file, std::int64_t* bytes) const
{
    std::string out;

    const auto in = m_host.open(file, false);
    const std::size_t most = std::size_t(std::min(m_config.scripts.maxOutputKib, SealedOutput::kMaxKib)) * 1024;
    char block[4096];
    for (std::ptrdiff_t n = 0; in && (n = in->read(block, sizeof block)) > 0; *bytes += n)
    {
        out.append(block, std::min(std::size_t(n), most - out.size()));
    }

    return m_host.printed(out);
}

Commands::Outcome Commands::script(const Waiting& waiting, Json* result)
{
    const fleet::Script& script = waiting.command.script;
    std::string file;

    if (const std::string no = scriptRefusal(script, &file); !no.empty())
    {
        return { "refused", no };
    }

    const std::string said = m_host.paths().join(m_host.paths().join(m_folder, "work"), "output.txt");

    m_host.working("Running a script by " + waiting.by.describe());

    const RunResult ran = runScript(script, file, said);

    std::int64_t count = 0;
    std::string text = printed(said, &count);
    const bool cut =
        std::size_t(count) > std::size_t(std::min(m_config.scripts.maxOutputKib, SealedOutput::kMaxKib)) * 1024;

    if (!ran.said.empty())
    {
        text += Charset::toUtf8(ran.said, m_host.charset()) + "\n";
        count += std::int64_t(ran.said.size());
    }

    if (!ran.error.empty())
    {
        text += Charset::toUtf8(ran.error, m_host.charset()) + "\n";
    }

    if (ran.end != RunResult::End::TimedOut)
    {
        m_host.remove(file);
    }

    m_host.remove(said);

    for (std::size_t at = 0; at < text.size(); at += SealedOutput::kChunkBytes)
    {
        put(waiting, "out", std::string_view(text).substr(at, SealedOutput::kChunkBytes));
    }

    bool pass = true;
    Json checks = checked(script, ran, text, &pass);
    const Outcome outcome = outcomeOf(ran, pass);

    put(waiting, SealedOutput::kEnd,
        Json()
            .set("outcome", outcome.outcome)
            .set("code", outcome.code)
            .set("exit_code", ran.exitCode)
            .set("bytes", count)
            .dump());
    result->set("exit_code", ran.exitCode)
        .set("timed_out", ran.end == RunResult::End::TimedOut)
        .set("bytes", count)
        .set("truncated", cut)
        .set("checks", std::move(checks));
    return outcome;
}

RunResult Commands::runScript(const fleet::Script& script, const std::string& file, const std::string& said)
{
    const std::string work = m_host.paths().join(m_folder, "work");
    const std::string bytes = fileBytes(script.interpreter, script.body);
    std::string why;

    m_host.remove(said);
    m_host.remove(file);

    const bool isThere = m_host.makeFolder(work) && Files::writePrivate(m_host, said, {}, &why) &&
                         Files::writePrivate(m_host, file, bytes, &why) &&
                         Files::matches(m_host, file, std::int64_t(bytes.size()), Crypto::sha256Hex(bytes));
    if (!isThere)
    {
        return {};
    }

    return m_host.run(
    {
        file,
        work,
        InstallerSpec::Type::Custom,
        script.args,
        script.timeoutSec,
        std::int64_t(bytes.size()),
        false,
        {},
        said
    });
}

Json Commands::checked(const fleet::Script& script, const RunResult& ran, const std::string& text, bool* pass) const
{
    const bool ended = ran.end == RunResult::End::Exited;
    Json checks = Json::Array{};

    const auto exists = [this](const std::string& path)
    {
        return Files::exists(m_host, path);
    };

    for (const ScriptCheck& check : script.checks)
    {
        const bool holds = check.holds(ended, ran.exitCode, text, exists).value_or(false);

        checks.push(Json().set("name", check.name).set("pass", holds));

        *pass = *pass && holds;
    }

    return checks;
}

Commands::Outcome Commands::outcomeOf(const RunResult& ran, bool pass)
{
    if (ran.end == RunResult::End::TimedOut)
    {
        return { "failed", "timeout" };
    }

    if (ran.end != RunResult::End::Exited)
    {
        return { "failed", "start" };
    }

    if (ran.exitCode != 0)
    {
        return { "failed", "exit" };
    }

    return pass ? Outcome{ "applied", "" } : Outcome{ "failed", "check" };
}

bool Commands::keepTasks()
{
    m_state.tasks = m_tasks.dump();

    std::string why;

    return m_save(&why);
}

void Commands::tell(const std::string& id, const Outcome& o)
{
    m_state.report(Json()
                       .set("type", "command_result")
                       .set("machine", m_machine)
                       .set("command", id)
                       .set("outcome", o.outcome)
                       .set("code", o.code)
                       .set("final", true)
                       .dump());
}

Commands::Outcome Commands::schedule(const Waiting& w)
{
    std::string file;
    if (const std::string no = scriptRefusal(w.command.script, &file); !no.empty())
    {
        return { "refused", no };
    }

    if (const std::string no = m_tasks.add(w.command, w.by); !no.empty())
    {
        return { "refused", no };
    }

    if (keepTasks())
    {
        return { "applied", "scheduled" };
    }

    m_tasks.remove(w.command.id);
    m_state.tasks = m_tasks.dump();
    return { "failed", "state" };
}

Commands::Outcome Commands::control(const fleet::JobControl& job)
{
    using Op = fleet::JobControl::Op;

    if (!m_tasks.find(job.command))
    {
        return { "refused", "no-job" };
    }

    if (job.op == Op::Stop)
    {
        return endTask(job.command, { "applied", "task-stopped" }), Outcome
        {
            "applied",
            ""
        };
    }

    const bool pause = job.op == Op::Pause;

    if (!m_tasks.setPaused(job.command, pause))
    {
        return { "refused", pause ? "already-paused" : "not-paused" };
    }

    keepTasks();
    tell(job.command, { "applied", pause ? "task-paused" : "scheduled" });
    return { "applied", "" };
}

void Commands::endTask(const std::string& id, const Outcome& o)
{
    m_tasks.remove(id);
    keepTasks();
    tell(id, o);
}

// Each at most once a check, however long that takes.
void Commands::runTasks()
{
    for (std::size_t left = m_tasks.all().size(); left > 0; --left)
    {
        const auto* next = m_tasks.due(m_host.now());

        if (!next)
        {
            break;
        }

        runTask(fleet::ScheduledTask(*next));
    }

    const auto over = m_tasks.takeOver(m_host.now());

    if (over.empty())
    {
        return;
    }

    keepTasks();

    for (const fleet::ScheduledTask& t : over)
    {
        tell(t.id, t.last ? Outcome{ "applied", "task-ended" } : Outcome{ "failed", "task-missed" });
    }
}

// The slot is written down as used first: a computer that goes off in the middle does not run it a second time.
void Commands::runTask(const fleet::ScheduledTask& task)
{
    using Standing = fleet::TaskBook::Standing;
    Waiting run;
    const Standing standing = fleet::TaskBook::standing(task, m_trust, m_machine, m_host.now(), &run.by);

    if (standing == Standing::Ended)
    {
        return endTask(task.id, { "refused", "not-allowed" });
    }

    run.command.action = CommandAction::RunScript;
    run.command.script = task.script;
    run.command.id = m_tasks.begin(task.id, *task.due(m_host.now()));
    m_state.commands.open.push_back(run.command.id);

    if (!keepTasks())
    {
        std::erase(m_state.commands.open, run.command.id);
        return;
    }

    m_seq = 0;

    Json result;
    const Outcome outcome = !m_config.report.commands    ? Outcome{ "refused", "commands-off" }
                            : standing == Standing::Wait ? Outcome{ "refused", "certificate-ended" }
                                                         : script(run, &result);

    finish(run, outcome, std::move(result));
}

Commands::Outcome Commands::message(const Waiting& w)
{
    if (!m_config.messages)
    {
        return { "refused", "messages-off" };
    }

    if (!m_host.tellsPeople())
    {
        return { "refused", kOldSystem };
    }

    if (m_state.messages.size() >= State::kMaxMessages)
    {
        return { "refused", "too-many" };
    }

    m_state.messages.push_back(
        { w.command.id, w.by.describe(), w.command.message.title, w.command.message.text, w.command.expires });
    return { "applied", "queued" };
}

// While nobody is there they wait for the next check, until the command that brought them is over.
void Commands::tellPeople()
{
    bool there = m_host.canTell();
    for (const State::Message& m : std::vector<State::Message>(m_state.messages))
    {
        const bool late = m.expires <= m_host.now();
        const bool seen =
            !late && m_config.messages && there && m_host.tell({ m.by, m.title, m.text }) != Host::Heard::Nobody;

        if (!late && m_config.messages && !seen)
        {
            there = false;
            continue;
        }

        const auto hasId = [&m](const State::Message& one)
        {
            return one.id == m.id;
        };

        std::erase_if(m_state.messages, hasId);
        tell(m.id, seen ? Outcome{ "applied", "shown" } : Outcome{ "failed", "not-shown" });

        std::string why;

        m_save(&why);
    }
}

Commands::Outcome Commands::collect(const Waiting& w)
{
    const Collector collector(m_host, m_config.collect, m_folder);

    if (const std::string why = collector.refusal(w.command.collect); !why.empty())
    {
        return { "refused", why };
    }

    m_host.working("Collecting files for " + w.by.describe());

    const auto made = collector.make(w.command.collect, w.command.id, m_machine);

    if (!made.code.empty())
    {
        return { "failed", made.code };
    }

    const std::string& key = m_state.member.key;

    const auto sign = [&key](std::string_view text)
    {
        const auto signature = Signature::make(DocumentKind::Output, text, key);

        return signature ? signature->signature : std::string();
    };

    const std::string sealed =
        SealedFiles::seal(w.command.id, m_machine, made.archive, w.by.keys(), sign, SealedLetter::workedOut(key));

    if (sealed.empty())
    {
        return { "failed", "seal" };
    }

    const auto piece = [&](const char* stream, std::string data)
    {
        m_output.push_back(Json()
                               .set("type", "command_output")
                               .set("machine", m_machine)
                               .set("command", w.command.id)
                               .set("seq", ++m_seq)
                               .set("stream", stream)
                               .set("data", std::move(data)));
    };

    piece("out", made.summary);

    for (std::size_t at = 0; at < sealed.size(); at += kFilePiece)
    {
        piece("file", Crypto::toBase64(std::string_view(sealed).substr(at, kFilePiece)));
    }

    return { "applied", "" };
}

// What can't be sealed is not sent.
void Commands::put(const Waiting& w, std::string_view stream, std::string_view text)
{
    const std::string& key = m_state.member.key;

    const auto sign = [&key](std::string_view t)
    {
        const auto signature = Signature::make(DocumentKind::Output, t, key);

        return signature ? signature->signature : std::string();
    };

    const std::string sealed = SealedOutput::seal({ w.command.id, m_machine, ++m_seq }, stream, text, w.by.keys(), sign,
                                                  SealedLetter::workedOut(key));

    if (sealed.empty())
    {
        return;
    }

    m_output.push_back(Json()
                           .set("type", "command_output")
                           .set("machine", m_machine)
                           .set("command", w.command.id)
                           .set("seq", m_seq)
                           .set("stream", SealedOutput::kStream)
                           .set("data", sealed));
}

} // namespace updraft::legacy
