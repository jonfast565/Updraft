#include "updraft/agent_install/SelfUpdate.h"

#include "updraft/agent_config/AgentConfig.h"

#include "updraft/agent_install/InstallLogs.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/base/TrustedPath.h"
#include "updraft/swap/Phases.h"

#include <filesystem>

namespace updraft::agent
{

using namespace selfswap;

SelfUpdate::SelfUpdate(const AgentConfig& config, StateDb& db, io::Scheduler& scheduler, Host& host)
    : m_config(config),
      m_db(db),
      m_host(host),
      m_confirm(scheduler),
      m_poll(scheduler)
{
    const auto callback = [this]
    {
        confirm();
    };

    m_confirm.setCallback(callback);

    const auto onPollDue = [this]
    {
        poll();
    };

    m_poll.setCallback(onPollDue);
    m_poll.setRepeating(true);
}

void SelfUpdate::remove(const SwapDir& dir)
{
    base::Fs::removeTree(dir.path);
}

bool SelfUpdate::handOff(const SwapPlan& plan, int jobId, std::string* err)
{
    const SwapDir swapDir = dir();

    if (const auto st = swapDir.readState(); st && !Phases::isTerminal(st->phase))
    {
        *err = "a self-update is already in progress";

        return false;
    }

    if (!prepareDir(swapDir, err) || !runsHere(swapDir, err))
    {
        remove(swapDir);
        return false;
    }

    if (!plan.previous.empty() && !keepPrevious(plan, swapDir, err))
    {
        remove(swapDir);
        return false;
    }

    if (!swapDir.writePlan(plan, err) || !swapDir.writeState(SwapState{}, err))
    {
        remove(swapDir);
        return false;
    }

    if (!startHelper(swapDir))
    {
        remove(swapDir);

        *err = "cannot start the self-update helper";

        return false;
    }

    m_db.updateJob(jobId, "handedoff", "install", 0.5, {});
    m_holding = true;
    return true;
}

// A fresh private swap directory with a copy of the helper: it runs from the state directory, never from the
// directory it is about to replace.
bool SelfUpdate::prepareDir(const SwapDir& d, std::string* err) const
{
    remove(d);

    if (!base::TrustedPath::makePrivateDir(d.path, 0700, err))
    {
        return false;
    }

    const base::Os os = base::Platform::currentOs();
    const std::string exe = os == base::Os::Windows ? "/updraft-swap.exe" : "/updraft-swap";
    const std::string helper = m_config.swapHelper.empty() ? base::Process::executableDir() + exe : m_config.swapHelper;
    std::error_code ec;

    namespace fs = std::filesystem;

    if (!fs::copy_file(base::Fs::path(helper), base::Fs::path(d.helperCopy()), fs::copy_options::overwrite_existing,
                       ec))
    {
        *err = "cannot copy the self-update helper " + helper;

        return false;
    }

    fs::permissions(base::Fs::path(d.helperCopy()),
                    fs::perms::owner_read | fs::perms::owner_write | fs::perms::owner_exec, fs::perm_options::replace,
                    ec);

    std::string from = base::Fs::utf8(base::Fs::path(helper).parent_path());

    if (os == base::Os::MacOS || os == base::Os::Linux)
    {
        from = base::Fs::utf8(base::Fs::path(from).parent_path() / "lib");
    }

    for (const std::string& file : runtimeFiles(from))
    {
        if (!fs::copy_file(base::Fs::path(from + "/" + file), base::Fs::path(d.path + "/" + file),
                           fs::copy_options::overwrite_existing, ec))
        {
            *err = "cannot copy " + file + " beside the self-update helper";

            return false;
        }
    }

    return true;
}

// The way back must not depend on the system: Windows Installer forgets its copy of the old package as soon as the new
// one is installed, and dpkg has none.
bool SelfUpdate::keepPrevious(const SwapPlan& plan, const SwapDir& d, std::string* err)
{
    std::error_code ec;

    std::filesystem::copy_file(base::Fs::path(plan.previous), base::Fs::path(d.previousPackage(plan.format)), ec);

    if (ec)
    {
        *err = "cannot keep the installed version's package (" + plan.previous + "): " + ec.message();
    }

    return !ec;
}

// What the helper needs and a fresh system may lack goes with its copy, and it looks for that beside itself. Windows:
// the MSVC runtime, from the agent's own folder. A Mac and Linux: the libraries of others that the agent's package
// brings, from lib/ beside bin/. Elsewhere none. Our own libraries are in the helper itself: it is about to replace
// them.
std::vector<std::string> SelfUpdate::runtimeFiles(const std::string& dir)
{
    std::vector<std::string> out;

    std::error_code ec;
    for (std::filesystem::directory_iterator it(base::Fs::path(dir), ec), end; !ec && it != end; it.increment(ec))
    {
        const std::string file = base::Fs::utf8(it->path().filename());
        if (const std::string name = runtimeFile(base::Platform::currentOs(), file); !name.empty())
        {
            out.push_back(name);
        }
    }

    return out;
}

std::string SelfUpdate::runtimeFile(base::Os os, const std::string& file)
{
    const bool ours = file.starts_with("libupdraft_");
    const std::string name = base::Text::lower(file);
    switch (os)
    {
    case base::Os::Windows:
        return name.ends_with(".dll") && (name.starts_with("vcruntime") || name.starts_with("msvcp")) ? name
                                                                                                      : std::string();
    case base::Os::MacOS:
        return file.ends_with(".dylib") && !ours ? file : std::string();
    case base::Os::Linux:
        return base::Text::contains(file, ".so") && !ours ? file : std::string();
    default:
        return {};
    }
}

// Once the agent has ended for a helper that can't run, nothing is updated and the next check does the same again.
bool SelfUpdate::runsHere(const SwapDir& d, std::string* err)
{
    base::Process::Options options;
    options.timeoutMs = 20000;
    const auto said = base::Process::run(d.helperCopy(), { "--version" }, options);

    if (said.started && said.exitCode == 0)
    {
        return true;
    }

    *err = "the self-update helper doesn't run here (" +
           (said.started ? "exit code " + std::to_string(said.exitCode) : said.error) + "); nothing was changed";

    return false;
}

bool SelfUpdate::startHelper(const SwapDir& d)
{
    return base::Process::startDetached(d.helperCopy(), { "--dir", d.path }, d.path, nullptr);
}

// Never run a helper, or follow a plan, that someone else could have put there.
bool SelfUpdate::trusted(const SwapDir& d)
{
    std::string why;
    std::vector<std::string> files{ d.path, d.plan(), d.state(), d.helperCopy() };

    for (const std::string& file : runtimeFiles(d.path))
    {
        files.push_back(d.path + "/" + file);
    }

    for (const std::string& p : files)
    {
        if (base::Fs::existsAny(p) && !base::TrustedPath::isTrusted(p, &why))
        {
            m_host.selfUpdateLog("error", {}, "ignoring the self-update in " + d.path + ": " + why);
            return false;
        }
    }

    return true;
}

int SelfUpdate::confirmMs(const std::string& product) const
{
    int ms = m_config.ownUpdate.confirmMs;

    for (const ProductConfig& configured : m_config.products)
    {
        if (configured.name == product)
        {
            ms = configured.selfConfirmMs;
        }
    }

    return ms;
}

void SelfUpdate::resume()
{
    const SwapDir swapDir = dir();

    if (!swapDir.exists() || !trusted(swapDir))
    {
        return;
    }

    std::string err;
    auto st = swapDir.readState();
    const auto plan = swapDir.readPlan(&err);

    if (!st || !plan)
    {
        m_host.selfUpdateLog("error", {},
                             "unreadable self-update state in " + swapDir.path + " (" + err + "); discarding it");
        remove(swapDir);
        return;
    }

    if (Phases::isTerminal(st->phase))
    {
        reconcile();
        return;
    }

    if (!base::Process::isAlive(st->helperPid))
    {
        if (st->phase == Phase::Planned || st->phase == Phase::Waiting)
        {
            // The helper never got to change anything.
            st->phase = Phase::Failed;
            st->error = "the self-update helper stopped before installing; nothing was changed";
            swapDir.writeState(*st, nullptr);
            reconcile();
            return;
        }

        // It died mid-swap: start it again; it resumes from the recorded phase (rolling back or re-confirming).
        m_host.selfUpdateLog("warn", plan->product,
                             "the self-update helper stopped in phase " + Phases::name(st->phase) + "; resuming it");

        if (!startHelper(swapDir))
        {
            m_host.selfUpdateLog("error", plan->product,
                                 "cannot restart " + swapDir.helperCopy() + ": run it by hand with --dir " +
                                     swapDir.path);
        }
    }

    m_holding = true;

    // Only a process that *started* while the helper waits for confirmation is the new version. One that the service
    // manager restarted earlier (during the install) is the old binary and must never confirm.
    if (st->phase == Phase::Starting)
    {
        m_confirm.start(std::chrono::milliseconds(confirmMs(plan->product)));
    }

    m_poll.start(std::chrono::milliseconds(250));
}

void SelfUpdate::confirm()
{
    base::Fs::writeFileAtomic(dir().confirmed(), std::to_string(base::Process::currentPid()));
    m_host.selfUpdateLog("info", {}, "this version stayed up: confirming the self-update");
}

void SelfUpdate::poll()
{
    const auto st = dir().readState();
    if (st && !Phases::isTerminal(st->phase))
    {
        return;
    }

    m_poll.stop();
    m_confirm.stop();
    reconcile();
}

// Records the outcome of a finished swap in the database, then forgets the swap directory.
void SelfUpdate::reconcile()
{
    const SwapDir swapDir = dir();
    const auto st = swapDir.readState();
    const auto plan = swapDir.readPlan(nullptr);

    m_holding = false;

    if (!st || !plan)
    {
        remove(swapDir);
        return;
    }

    std::optional<JobRecord> job;

    for (const JobRecord& j : m_db.jobsInState("handedoff"))
    {
        if (j.product == plan->product && j.toVer == plan->to)
        {
            job = j;
        }
    }

    ProductRecord rec = m_db.product(plan->product).value_or(ProductRecord{});
    rec.name = plan->product;
    rec.state = "idle";

    if (st->phase == Phase::Committed)
    {
        recordCommitted(*plan, *st, job, rec);
    }
    else
    {
        recordFailed(*plan, *st, job);
    }

    for (const std::string& w : st->warnings)
    {
        m_host.selfUpdateLog("warn", plan->product, w);
    }

    m_db.upsertProduct(rec);
    remove(swapDir);
    m_host.selfUpdateSettled();
}

void SelfUpdate::recordCommitted(const SwapPlan& plan, const SwapState& st, const std::optional<JobRecord>& job,
                                 ProductRecord& rec)
{
    const std::string& product = plan.product;
    const std::string& from = plan.from;
    const std::string& to = plan.to;
    const InstallLog oldLog = from.empty() ? InstallLog() : InstallLogs::read(m_db, product, from);

    InstallLogs::replace(m_db, product, to, st.installLog);

    if (!from.empty() && from != to)
    {
        removeStaleFiles(product, oldLog, st.installLog);
        m_db.clearInstallLog(product, from);
        rec.previousVersion = from;
    }

    rec.installedVersion = to;
    m_db.setSetting("self.bad." + product, {});
    m_host.selfUpdateBadVersion(product, {});

    if (job)
    {
        m_db.updateJob(job->id, "succeeded", "done", 1.0, {});
    }

    m_host.selfUpdateLog("info", product, "self-update to " + to + " confirmed");
    m_host.selfUpdateEvent("selfUpdateConfirmed", base::Json().set("product", product).set("version", to));
}

void SelfUpdate::recordFailed(const SwapPlan& plan, const SwapState& st, const std::optional<JobRecord>& job)
{
    const bool rolledBack = st.phase == Phase::RolledBack;

    if (rolledBack)
    {
        // An automatic retry would only loop: remember the bad version across restarts until someone asks for it.
        m_db.setSetting("self.bad." + plan.product, plan.to);
        m_host.selfUpdateBadVersion(plan.product, plan.to);
    }

    if (job)
    {
        m_db.updateJob(job->id, rolledBack ? "rolledback" : "failed", "install", 0, st.error);
    }

    m_host.selfUpdateLog("error", plan.product,
                         "self-update to " + plan.to + (rolledBack ? " was rolled back: " : " failed: ") + st.error);
    m_host.selfUpdateEvent("selfUpdateFailed",
                           base::Json().set("product", plan.product).set("version", plan.to).set("error", st.error));
}

void SelfUpdate::removeStaleFiles(const std::string& product, const InstallLog& oldLog, const InstallLog& newLog)
{
    if (const int n = InstallLogs::removeStale(oldLog, newLog))
    {
        m_host.selfUpdateLog("info", product,
                             "removed " + std::to_string(n) + " file(s) the new version no longer ships");
    }
}

selfswap::SwapDir SelfUpdate::dir() const
{
    return selfswap::SwapDir(selfswap::SwapDir::forStateDir(m_config.stateDir));
}

} // namespace updraft::agent
