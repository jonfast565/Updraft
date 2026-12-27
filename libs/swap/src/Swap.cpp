#include "updraft/swap/Swap.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/base/TrustedPath.h"
#include "updraft/setup/SetupSession.h"
#include "updraft/uds/Files.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <thread>

namespace updraft::selfswap
{

using base::Fs;
using base::Json;
using base::Text;
namespace fs = std::filesystem;

namespace
{

const char* const kPhases[] =
{
    "planned", "waiting", "installing", "starting", "committed", "rollingBack", "rolledBack", "failed"
};

// The JSON reads QJsonValue did: a default when the value has another type.
class Read
{
public:
    static std::string str(const Json& v, std::string def = {}) { return v.isString() ? v.asString() : def; }

    static std::vector<std::string> strings(const Json& v)
    {
        std::vector<std::string> out;

        for (const Json& x : v.array())
        {
            out.push_back(x.asString());
        }

        return out;
    }

    static Json array(const std::vector<std::string>& v)
    {
        Json a = Json::Array{};

        for (const std::string& s : v)
        {
            a.push(s);
        }

        return a;
    }

    // toInt(def): a whole number in int range, else def. toInteger(): a whole number, else 0.
    static int toInt(const Json& v, int def)
    {
        const auto i = v.integer();
        return i && *i >= INT32_MIN && *i <= INT32_MAX ? int(*i) : def;
    }

    static std::int64_t toInteger(const Json& v) { return v.integer().value_or(0); }
};

bool exists(const std::string& p)
{
    std::error_code ec;
    return fs::exists(Fs::path(p), ec);
}

bool isTrusted(const std::string& p, std::string* why)
{
    std::string w;
    const bool ok = base::TrustedPath::isTrusted(p, &w);

    if (!ok && why)
    {
        *why = w;
    }

    return ok;
}

} // namespace

std::string Phases::name(Phase p)
{
    return kPhases[int(p)];
}

std::optional<Phase> Phases::parse(std::string_view s)
{
    for (int i = 0; i < int(std::size(kPhases)); ++i)
    {
        if (s == kPhases[i])
        {
            return Phase(i);
        }
    }

    return std::nullopt;
}

bool Phases::isTerminal(Phase p)
{
    return p == Phase::Committed || p == Phase::RolledBack || p == Phase::Failed;
}

Json SwapPlan::systemToJson(const uds::SystemContext& s)
{
    Json o = Json::Object{};

    for (const auto& f : uds::SystemContext::fields())
    {
        o.set(f.name, s.*f.member);
    }

    return o;
}

// A state file written before appDirAdmin / appDirUser were saved leaves them empty, as the helper used to see them.
uds::SystemContext SwapPlan::systemFromJson(const Json& o)
{
    uds::SystemContext s;

    for (const auto& f : uds::SystemContext::fields())
    {
        s.*f.member = Read::str(o[f.name]);
    }

    return s;
}

Json SwapPlan::toJson() const
{
    Json o;
    o.set("product", product)
        .set("package", package)
        .set("instDir", instDir)
        .set("from", from)
        .set("to", to)
        .set("mode", mode)
        .set("agentPid", agentPid)
        .set("restartCommand", Read::array(restartCommand))
        .set("stopCommand", Read::array(stopCommand))
        .set("waitExitMs", waitExitMs)
        .set("confirmTimeoutMs", confirmTimeoutMs)
        .set("allowForeignTarget", allowForeignTarget)
        .set("sha256", sha256);

    if (system)
    {
        o.set("system", systemToJson(*system));
    }

    return o;
}

std::optional<SwapPlan> SwapPlan::fromJson(const Json& o, std::string* err)
{
    SwapPlan p;
    p.product = Read::str(o["product"]);
    p.package = Read::str(o["package"]);
    p.instDir = Read::str(o["instDir"]);
    p.from = Read::str(o["from"]);
    p.to = Read::str(o["to"]);
    p.mode = Read::str(o["mode"], "upgrade");
    p.agentPid = Read::toInteger(o["agentPid"]);
    p.restartCommand = Read::strings(o["restartCommand"]);
    p.stopCommand = Read::strings(o["stopCommand"]);
    p.waitExitMs = Read::toInt(o["waitExitMs"], p.waitExitMs);
    p.confirmTimeoutMs = Read::toInt(o["confirmTimeoutMs"], p.confirmTimeoutMs);
    p.allowForeignTarget = o["allowForeignTarget"].asBool();
    p.sha256 = Read::str(o["sha256"]);

    if (o.contains("system"))
    {
        p.system = systemFromJson(o["system"]);
    }

    if (p.product.empty() || p.package.empty() || p.to.empty())
    { // instDir may be empty: the script's InstallDir
        if (err)
        {
            *err = "swap plan is incomplete (product, package and to are required)";
        }

        return std::nullopt;
    }

    return p;
}

Json SwapState::toJson() const
{
    Json o;
    o.set("phase", Phases::name(phase))
        .set("helperPid", helperPid)
        .set("error", error)
        .set("installLog", InstallLogEntry::toJson(installLog))
        .set("warnings", Read::array(warnings));
    return o;
}

SwapState SwapState::fromJson(const Json& o)
{
    SwapState s;
    s.phase = Phases::parse(Read::str(o["phase"])).value_or(Phase::Failed);
    s.helperPid = Read::toInteger(o["helperPid"]);
    s.error = Read::str(o["error"]);
    s.installLog = InstallLogEntry::fromJsonArray(o["installLog"].isArray() ? o["installLog"] : Json(Json::Array{}));
    s.warnings = Read::strings(o["warnings"]);
    return s;
}

std::string SwapDir::helperCopy() const
{
#ifdef _WIN32
    return path + "/updraft-swap.exe";
#else
    return path + "/updraft-swap";
#endif
}

// Atomic (temporary + rename) and synced; the same layout as before, so a helper of either build reads it.
bool SwapDir::writeJsonDurable(const std::string& path, const Json& o, std::string* err)
{
    std::string why;

    if (Fs::writeFileAtomic(path, o.dumpPretty(), Fs::Access::KeepOrShared, &why) && uds::Files::syncFile(path, &why))
    {
        return true;
    }

    if (err)
    {
        *err = why;
    }

    return false;
}

std::optional<Json> SwapDir::readJson(const std::string& path)
{
    const auto text = Fs::readFile(path, std::size_t(64) << 20);

    if (!text)
    {
        return std::nullopt;
    }

    auto j = Json::parse(*text);

    if (!j || !j->isObject())
    {
        return std::nullopt;
    }

    return j;
}

bool SwapDir::writePlan(const SwapPlan& p, std::string* err) const
{
    return writeJsonDurable(plan(), p.toJson(), err);
}

std::optional<SwapPlan> SwapDir::readPlan(std::string* err) const
{
    const auto o = readJson(plan());

    if (!o)
    {
        if (err)
        {
            *err = "cannot read " + plan();
        }

        return std::nullopt;
    }

    return SwapPlan::fromJson(*o, err);
}

bool SwapDir::writeState(const SwapState& s, std::string* err) const
{
    return writeJsonDurable(state(), s.toJson(), err);
}

std::optional<SwapState> SwapDir::readState() const
{
    const auto o = readJson(state());

    if (!o)
    {
        return std::nullopt;
    }

    return SwapState::fromJson(*o);
}

bool SwapDir::exists() const
{
    return selfswap::exists(plan());
}

// ---------- FileJournalSink ----------
// One compact JSON object per line, synced after each: {"t":"e",...} adds an entry, {"t":"s",...} changes a status.
bool FileJournalSink::writeLine(const Json& o)
{
    {
        std::ofstream f(Fs::path(m_path), std::ios::binary | std::ios::app);

        if (!f)
        {
            return false;
        }

        f << o.dump() << '\n';
        f.flush();

        if (!f)
        {
            return false;
        }
    }

    return uds::Files::syncFile(m_path, nullptr);
}

bool FileJournalSink::append(const uds::JournalEntry& e)
{
    return writeLine(Json()
                         .set("t", "e")
                         .set("seq", e.seq)
                         .set("op", e.op)
                         .set("args", e.argsJson)
                         .set("undo", e.undoJson)
                         .set("status", e.status));
}

bool FileJournalSink::setStatus(int seq, const std::string& status)
{
    return writeLine(Json().set("t", "s").set("seq", seq).set("status", status));
}

std::vector<uds::JournalEntry> FileJournalSink::load() const
{
    std::vector<uds::JournalEntry> out;

    std::ifstream f(Fs::path(m_path), std::ios::binary);
    std::string line;
    while (std::getline(f, line))
    {
        const auto o = Json::parse(Text::trimmed(line)); // a torn last line (crash mid-write) does not parse

        if (!o || !o->isObject())
        {
            continue;
        }

        const std::string& t = (*o)["t"].asString();
        const int seq = int((*o)["seq"].asNumber());
        if (t == "e")
        {
            out.push_back(
            {
                0, seq, (*o)["op"].asString(), (*o)["args"].asString(), (*o)["undo"].asString(),
                (*o)["status"].asString()
            });
        }
        else if (t == "s")
        {
            for (uds::JournalEntry& e : out)
            {
                if (e.seq == seq)
                {
                    e.status = (*o)["status"].asString();
                }
            }
        }
    }

    return out;
}

bool FileJournalSink::clear()
{
    std::error_code ec;
    return !selfswap::exists(m_path) || fs::remove(Fs::path(m_path), ec);
}

// ---------- SwapRunner ----------
bool SwapRunner::record(SwapState& s, Phase p)
{
    s.phase = p;

    std::string err;
    if (!m_dir.writeState(s, &err))
    {
        // Cannot persist progress: stop here rather than act without a record. Running the helper again resumes.
        s.error = "cannot write " + m_dir.state() + ": " + err;
        return false;
    }

    return !(m_faults.dieAfterRecording && *m_faults.dieAfterRecording == p);
}

void SwapRunner::runCommand(const std::vector<std::string>& cmd, SwapState& s, const char* what)
{
    if (cmd.empty())
    {
        return;
    }

    base::Process::Options o;
    o.timeoutMs = 120000;

    const auto r = base::Process::run(cmd.front(), std::vector<std::string>(cmd.begin() + 1, cmd.end()), o);
    if (!r.ok())
    {
        s.warnings.push_back(std::string(what) + " command failed: " + Text::join(cmd, " ") + " " +
                             Text::trimmed(r.started ? r.output : r.error));
    }
}

void SwapRunner::rollBack(SwapState& s, const SwapPlan& plan)
{
    runCommand(plan.stopCommand, s, "stop");
    FileJournalSink sink(m_dir.journal());
    uds::Journal journal(sink, m_dir.backup());
    const uds::RollbackReport rep = journal.rollback(); // idempotent: undone entries are skipped on a second pass
    s.warnings.insert(s.warnings.end(), rep.warnings.begin(), rep.warnings.end());

    if (rep.ok)
    {
        journal.commit();
    }
    else
    {
        s.error += (s.error.empty() ? std::string() : "; ") + "rollback incomplete: " + Text::join(rep.warnings, "; ");
    }
}

// The plan names commands to run and a package to install, usually as root: only follow one that nobody but this
// user (or root) could have written. Nothing is written into a directory that fails the check.
bool SwapRunner::trusted(SwapState* refused) const
{
    std::string err;

    const bool ok = isTrusted(m_dir.path, &err) && isTrusted(m_dir.plan(), &err) &&
                    (!exists(m_dir.state()) || isTrusted(m_dir.state(), &err));
    if (ok)
    {
        return true;
    }

    refused->phase = Phase::Failed;
    refused->error = "refusing an untrusted swap directory: " + err;
    return false;
}

bool SwapRunner::waitAndInstall(SwapState& s, const SwapPlan& plan)
{
    const auto start = std::chrono::steady_clock::now();
    const auto waited = [&]
    {
        return std::chrono::steady_clock::now() - start < std::chrono::milliseconds(plan.waitExitMs);
    };

    while (base::Process::isAlive(plan.agentPid) && waited())
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    if (base::Process::isAlive(plan.agentPid))
    {
        s.error = "the agent (pid " + std::to_string(plan.agentPid) + ") did not exit; nothing was changed";
        record(s, Phase::Failed);
        return false;
    }

    if (!record(s, Phase::Installing))
    {
        return false;
    }

    FileJournalSink(m_dir.journal()).clear(); // a fresh journal for this attempt
    setup::SetupOptions so;
    so.package = plan.package;
    so.trustedSha256 = plan.sha256;
    so.instDir = plan.instDir;
    so.silent = true;
    so.systemOverride = plan.system;
    so.allowForeignTarget = plan.allowForeignTarget;
    setup::SetupSession session(so);

    if (std::string loadErr; !session.load(&loadErr))
    {
        s.error = loadErr;
        record(s, Phase::RolledBack); // nothing was touched yet
        runCommand(plan.restartCommand, s, "restart");
        m_dir.writeState(s, nullptr);
        return false;
    }

    FileJournalSink sink(m_dir.journal());
    session.setJournal(&sink, m_dir.backup());
    session.setMode(plan.mode, plan.from);
    session.setCommitOnSuccess(false);
    uds::FaultInjection f;
    f.crashAtOp = m_faults.installCrashAtOp;
    f.failAtOp = m_faults.installFailAtOp;
    session.setFaults(f);
    const uds::RunResult r = session.install(nullptr);

    if (r.crashed)
    {
        return false; // test hook: "died" mid-install; the recorded phase is still `installing`
    }

    s.warnings.insert(s.warnings.end(), r.warnings.begin(), r.warnings.end());

    if (!r.ok)
    {
        s.error = r.error;
        // the interpreter already replayed the journal; a second pass (in rollBack) is a no-op if it succeeded
        return record(s, Phase::RollingBack);
    }

    s.installLog = r.installLog;
    std::error_code ec;
    fs::remove(Fs::path(m_dir.confirmed()), ec);
    return record(s, Phase::Starting);
}

bool SwapRunner::startAndConfirm(SwapState& s, const SwapPlan& plan)
{
    runCommand(plan.restartCommand, s, "restart");

    const auto start = std::chrono::steady_clock::now();
    while (!exists(m_dir.confirmed()) &&
           std::chrono::steady_clock::now() - start < std::chrono::milliseconds(plan.confirmTimeoutMs))
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    if (exists(m_dir.confirmed()) && isTrusted(m_dir.confirmed(), nullptr))
    {
        FileJournalSink sink(m_dir.journal());
        uds::Journal(sink, m_dir.backup()).commit();
        record(s, Phase::Committed);
        return false;
    }

    s.error =
        plan.product + " " + plan.to + " did not confirm within " + std::to_string(plan.confirmTimeoutMs / 1000) + " s";
    return record(s, Phase::RollingBack);
}

bool SwapRunner::step(SwapState& s, const SwapPlan& plan)
{
    switch (s.phase)
    {
    case Phase::Planned:
        return record(s, Phase::Waiting);
    case Phase::Waiting:
        return waitAndInstall(s, plan);
    case Phase::Installing:
        // Resumed after a crash during the install: undo whatever part of it happened.
        if (s.error.empty())
        {
            s.error = "the update was interrupted while installing";
        }

        return record(s, Phase::RollingBack);
    case Phase::Starting:
        return startAndConfirm(s, plan);
    case Phase::RollingBack:
        rollBack(s, plan);
        s.installLog.clear();
        runCommand(plan.restartCommand, s, "restart"); // the old version
        // The terminal phase is the last write: the agent forgets the swap directory as soon as it reads it.
        record(s, Phase::RolledBack);
        return false;
    case Phase::Committed:
    case Phase::RolledBack:
    case Phase::Failed:
        return false;
    }

    return false;
}

SwapState SwapRunner::run()
{
    if (SwapState refused; !trusted(&refused))
    {
        return refused;
    }

    SwapState s = m_dir.readState().value_or(SwapState{});
    std::string err;
    const auto plan = m_dir.readPlan(&err);

    if (!plan)
    {
        s.error = err;
        s.phase = Phase::Failed;
        m_dir.writeState(s, nullptr);
        return s;
    }

    s.helperPid = base::Process::currentPid();

    while (step(s, *plan))
    {
    }

    return s;
}

} // namespace updraft::selfswap
