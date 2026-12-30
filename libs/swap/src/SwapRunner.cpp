#include "updraft/swap/SwapRunner.h"

#include "PackageRun.h"
#include "SwapFiles.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/base/TrustedPath.h"
#include "updraft/setup/SetupSession.h"
#include "updraft/swap/FileJournalSink.h"
#include "updraft/swap/Phase.h"
#include "updraft/swap/SwapPlan.h"
#include "updraft/swap/SwapState.h"
#include "updraft/uds/Journal.h"

#include <chrono>
#include <filesystem>
#include <thread>

namespace updraft::selfswap
{

using base::Fs;
using base::Text;
namespace fs = std::filesystem;

bool SwapRunner::isTrusted(const std::string& p, std::string* why)
{
    std::string text;
    const bool ok = base::TrustedPath::isTrusted(p, &text);

    if (!ok && why)
    {
        *why = text;
    }

    return ok;
}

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

    base::Process::Options options;
    options.timeoutMs = 120000;

    const auto result = base::Process::run(cmd.front(), std::vector<std::string>(cmd.begin() + 1, cmd.end()), options);
    if (!result.ok())
    {
        s.warnings.push_back(std::string(what) + " command failed: " + Text::join(cmd, " ") + " " +
                             Text::trimmed(result.started ? result.output : result.error));
    }
}

void SwapRunner::rollBack(SwapState& s, const SwapPlan& plan)
{
    if (!plan.installer.empty())
    {
        putPackageBack(s, plan);
        return;
    }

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
                    (!SwapFiles::exists(m_dir.state()) || isTrusted(m_dir.state(), &err));
    if (ok)
    {
        return true;
    }

    refused->phase = Phase::Failed;
    refused->error = "refusing an untrusted swap directory: " + err;
    return false;
}

bool SwapRunner::waitForAgent(SwapState& s, const SwapPlan& plan)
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

    return true;
}

bool SwapRunner::waitAndInstall(SwapState& s, const SwapPlan& plan)
{
    if (!waitForAgent(s, plan))
    {
        return false;
    }

    if (!record(s, Phase::Installing))
    {
        return false;
    }

    if (!plan.installer.empty())
    {
        return installPackage(s, plan);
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
    session.setPartOfInstallation(true);

    uds::FaultInjection injection;
    injection.crashAtOp = m_faults.installCrashAtOp;
    injection.failAtOp = m_faults.installFailAtOp;

    session.setFaults(injection);

    const uds::RunResult result = session.install(nullptr);

    if (result.crashed)
    {
        return false; // test hook: "died" mid-install; the recorded phase is still `installing`
    }

    s.warnings.insert(s.warnings.end(), result.warnings.begin(), result.warnings.end());

    if (!result.ok)
    {
        s.error = result.error;

        // the interpreter already replayed the journal; a second pass (in rollBack) is a no-op if it succeeded
        return record(s, Phase::RollingBack);
    }

    s.installLog = result.installLog;

    std::error_code ec;

    fs::remove(Fs::path(m_dir.confirmed()), ec);
    return record(s, Phase::Starting);
}

bool SwapRunner::installPackage(SwapState& s, const SwapPlan& plan)
{
    s.error = PackageRun::of(m_dir, plan)->install(&s.warnings);

    if (!s.error.empty())
    {
        return record(s, Phase::RollingBack);
    }

    std::error_code ec;

    fs::remove(Fs::path(m_dir.confirmed()), ec);
    return record(s, Phase::Starting);
}

void SwapRunner::putPackageBack(SwapState& s, const SwapPlan& plan)
{
    if (const std::string why = PackageRun::of(m_dir, plan)->putBack(&s.warnings); !why.empty())
    {
        s.error += "; rollback incomplete: " + why;
    }

    // It runs already if the package started it: the restart that follows would complain about that.
    SwapState ignored;

    runCommand(plan.stopCommand, ignored, "stop");
}

bool SwapRunner::startAndConfirm(SwapState& s, const SwapPlan& plan)
{
    if (!plan.installer.empty())
    {
        // the package started the new agent before this phase was recorded, and only one that starts in it may confirm
        runCommand(plan.stopCommand, s, "stop");
    }

    runCommand(plan.restartCommand, s, "restart");

    const auto start = std::chrono::steady_clock::now();
    while (!SwapFiles::exists(m_dir.confirmed()) &&
           std::chrono::steady_clock::now() - start < std::chrono::milliseconds(plan.confirmTimeoutMs))
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    if (SwapFiles::exists(m_dir.confirmed()) && isTrusted(m_dir.confirmed(), nullptr))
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

    SwapState state = m_dir.readState().value_or(SwapState{});
    std::string err;
    const auto plan = m_dir.readPlan(&err);

    if (!plan)
    {
        state.error = err;
        state.phase = Phase::Failed;
        m_dir.writeState(state, nullptr);
        return state;
    }

    state.helperPid = base::Process::currentPid();

    while (step(state, *plan))
    {
    }

    return state;
}

} // namespace updraft::selfswap
