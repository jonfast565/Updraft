// Stop, pause and resume of the work signed commands started (and of the tray app's install job). Each kind of work has
// a handler for each op; what a kind cannot do safely it refuses with a reason, so a command never claims more than
// happened. An install stops only where it can roll back; a running package manager, vendor installer or hypervisor
// tool is never cut off part-way.
#include "updraft/agent/AgentEngine.h"
#include "EngineJob.h"

#include "updraft/base/Process.h"

#include <algorithm>
#include <cstdlib>

namespace updraft::agent
{

using Op = fleet::JobControl::Op;

const std::map<AgentEngine::WorkKind, AgentEngine::WorkHandlers>& AgentEngine::workHandlers()
{
    using E = AgentEngine;

    static const std::map<WorkKind, WorkHandlers> table
    {
        {
            WorkKind::None,
            { &E::noJob, &E::noJob, &E::noJob }
        },
        {
            WorkKind::Script,
            { &E::scriptStop, &E::scriptPause, &E::scriptGo }
        },
        {
            WorkKind::Fetch,
            { &E::fetchStop, &E::fetchPause, &E::fetchGo }
        },
        {
            WorkKind::FetchQueued,
            { &E::queuedFetchStop, &E::queuedFetchPause, &E::queuedFetchGo }
        },
        {
            WorkKind::Install,
            { &E::installStop, &E::installPause, &E::installGo }
        },
        {
            WorkKind::InstallQueued,
            { &E::queuedInstallStop, &E::queuedInstallPause, &E::queuedInstallGo }
        },
        // a package manager or a hypervisor tool cut off part-way can leave the system or a VM half changed
        {
            WorkKind::Packages,
            { &E::notStoppable, &E::notPausable, &E::notPaused }
        },
        {
            WorkKind::PackagesQueued,
            { &E::queuedPackagesStop, &E::queuedPackagesPause, &E::queuedPackagesGo }
        },
        {
            WorkKind::Vm,
            { &E::notStoppable, &E::notPausable, &E::notPaused }
        },
        {
            WorkKind::Collect,
            { &E::collectStop, &E::notPausable, &E::notPaused }
        },
        {
            WorkKind::Task,
            { &E::taskStop, &E::taskPause, &E::taskGo }
        },
        {
            WorkKind::Restart,
            { &E::restartStop, &E::notPausable, &E::notPaused }
        },
    };

    return table;
}

const char* AgentEngine::workKindName(WorkKind k)
{
    switch (k)
    {
    case WorkKind::Script:
        return "script";
    case WorkKind::Fetch:
    case WorkKind::FetchQueued:
        return "fetch";
    case WorkKind::Install:
    case WorkKind::InstallQueued:
        return "install";
    case WorkKind::Packages:
    case WorkKind::PackagesQueued:
        return "packages";
    case WorkKind::Vm:
        return "vm";
    case WorkKind::Restart:
        return "restart";
    case WorkKind::Collect:
        return "collect";
    case WorkKind::Task:
        return "scheduled script";
    case WorkKind::None:
        break;
    }

    return "work";
}

AgentEngine::WorkKind AgentEngine::workOf(const WorkRef& w) const
{
    if (w.job)
    {
        return m_job && m_job->id == w.job ? WorkKind::Install : WorkKind::None;
    }

    const std::string& id = w.command;

    if (id.empty())
    {
        return WorkKind::None;
    }

    if (m_scriptRunning && m_scriptId == id)
    {
        return WorkKind::Script;
    }

    if (m_fetcher && m_fetchId == id)
    {
        return WorkKind::Fetch;
    }

    if (m_fetchQueue.holds(id))
    {
        return WorkKind::FetchQueued;
    }

    if (m_job && m_job->spec.logId == id)
    {
        return WorkKind::Install;
    }

    if (std::any_of(m_queue.begin(), m_queue.end(),
                    [&](const Spec& s)
                    {
                        return s.logId == id;
                    }))
    {
        return WorkKind::InstallQueued;
    }

    if (m_packages && m_packages->runs(id))
    {
        return WorkKind::Packages;
    }

    if (m_packages && m_packages->waits(id))
    {
        return WorkKind::PackagesQueued;
    }

    if (m_vms && m_vms->runs(id))
    {
        return WorkKind::Vm;
    }

    if (m_bundles && m_bundles->runs(id))
    {
        return WorkKind::Collect;
    }

    if (m_restarts && m_restarts->holds(id))
    {
        return WorkKind::Restart;
    }

    if (m_tasks && m_tasks->holds(id))
    {
        return WorkKind::Task;
    }

    return WorkKind::None;
}

AgentEngine::WorkAnswer AgentEngine::controlWork(Op op, const std::string& commandId,
                                                 std::optional<base::TimePoint> until)
{
    return controlRef(op, { commandId, 0 }, until);
}

AgentEngine::WorkAnswer AgentEngine::controlJob(Op op, int jobId)
{
    return jobId > 0 ? controlRef(op, { {}, jobId }, {}) : WorkAnswer{ "no-job" };
}

// The handler for the work's kind, a line in the activity log, and the pause's lease: it ends by itself at `until`.
AgentEngine::WorkAnswer AgentEngine::controlRef(Op op, const WorkRef& w, std::optional<base::TimePoint> until)
{
    const WorkKind kind = workOf(w);
    const WorkHandlers& h = workHandlers().at(kind);
    const WorkAnswer a = (this->*(op == Op::Stop ? h.stop : op == Op::Pause ? h.pause : h.resume))(w);
    const std::string what =
        std::string(workKindName(kind)) + " " + (w.job ? "job " + std::to_string(w.job) : w.command);
    const std::string how = !a.refusal.empty() ? "refused (" + a.refusal + ")"
                            : a.pending        ? "asked; it takes effect at its next safe point"
                                               : "done";
    record(a.refusal.empty() ? "info" : "warn", {}, fleet::JobControl::opName(op) + " " + what + ": " + how);

    if (!a.refusal.empty() || kind == WorkKind::Task)
    {
        return a; // a scheduled script stays paused until somebody resumes it
    }

    if (op != Op::Pause)
    {
        m_pauseUntil.erase(leaseKey(w));
        return a;
    }

    const base::TimePoint cap = m_now() + std::chrono::hours(kMaxPauseHours);
    m_pauseUntil[leaseKey(w)] = until ? std::min(*until, cap) : cap;

    if (!m_pauseTimer.isActive())
    {
        m_pauseTimer.start(m_pauseCheckEvery);
    }

    return a;
}

// A pause that reached its limit ends as if resumed; the work goes on.
void AgentEngine::expirePauses()
{
    const base::TimePoint now = m_now();
    std::vector<std::string> due;

    for (const auto& [key, until] : m_pauseUntil)
    {
        if (until <= now)
        {
            due.push_back(key);
        }
    }

    for (const std::string& key : due)
    {
        m_pauseUntil.erase(key);
        const WorkRef w = key.starts_with("job:") ? WorkRef{ {}, std::atoi(key.c_str() + 4) } : WorkRef{ key, 0 };
        record("info", {}, "the pause of " + key + " reached its time limit; it goes on");
        controlRef(Op::Resume, w, {});
    }

    if (m_pauseUntil.empty())
    {
        m_pauseTimer.stop();
    }
}

// The work's own (not final) result says it is paused, or going again with `goingCode` (started | queued).
void AgentEngine::reportPaused(const std::string& commandId, bool paused, const std::string& goingCode)
{
    emitEvent("workChanged", base::Json().set("command", commandId).set("state", paused ? "paused" : "running"));

    if (commandId.empty() || m_config.report.url.empty())
    {
        return;
    }

    queueCommandResult(commandId, "applied", paused ? "paused" : goingCode);
    m_scheduler->post(
        [this]
        {
            flushReports();
        });
}

// ---------------------------------------------------------------- scripts

// Its final result follows when it has ended (failed, "cancelled"); the whole process group goes, paused or not.
AgentEngine::WorkAnswer AgentEngine::scriptStop(const WorkRef&)
{
    m_scriptCancel = true;
    return {};
}

AgentEngine::WorkAnswer AgentEngine::scriptPause(const WorkRef&)
{
    if (!base::Process::canPause())
    {
        return { "cannot-pause" };
    }

    if (m_scriptPause)
    {
        return { "already-paused" };
    }

    m_scriptPause = true;
    return { "", true };
}

AgentEngine::WorkAnswer AgentEngine::scriptGo(const WorkRef&)
{
    if (!m_scriptPause)
    {
        return { "not-paused" };
    }

    m_scriptPause = false;
    return { "", true };
}

// From the script's thread, once its processes are stopped or going again.
void AgentEngine::onScriptPaused(const std::string& commandId, bool paused)
{
    if (m_scriptId != commandId)
    {
        return;
    }

    record("info", {},
           "command " + commandId + " (run-script): " + (paused ? "paused, with its time limit" : "going again"));
    reportPaused(commandId, paused, "started");
}

// ---------------------------------------------------------------- fetches

// Ends as failed ("cancelled"); the .part file stays, so a later fetch of the same signed file resumes it.
AgentEngine::WorkAnswer AgentEngine::fetchStop(const WorkRef&)
{
    m_fetcher->cancel();
    return {};
}

AgentEngine::WorkAnswer AgentEngine::fetchPause(const WorkRef& w)
{
    if (m_fetcher->paused())
    {
        return { "already-paused" };
    }

    if (!m_fetcher->pause())
    {
        return { "not-pausable" }; // still checking a file already in place
    }

    reportPaused(w.command, true, "started");
    return {};
}

AgentEngine::WorkAnswer AgentEngine::fetchGo(const WorkRef& w)
{
    if (!m_fetcher->paused())
    {
        return { "not-paused" };
    }

    reportPaused(w.command, false, "started");
    m_fetcher->resume();
    return {};
}

AgentEngine::WorkAnswer AgentEngine::queuedFetchStop(const WorkRef& w)
{
    m_fetchQueue.remove(w.command);
    saveFetchQueue();
    reportFetch(w.command, { "failed", "cancelled", "stopped before it started", 0 });
    return {};
}

AgentEngine::WorkAnswer AgentEngine::queuedFetchPause(const WorkRef& w)
{
    if (m_fetchQueue.held(w.command))
    {
        return { "already-paused" };
    }

    m_fetchQueue.hold(w.command, true);
    reportPaused(w.command, true, "queued");
    return {};
}

AgentEngine::WorkAnswer AgentEngine::queuedFetchGo(const WorkRef& w)
{
    if (!m_fetchQueue.held(w.command))
    {
        return { "not-paused" };
    }

    m_fetchQueue.hold(w.command, false);
    reportPaused(w.command, false, "queued");
    startNextFetch();
    return {};
}

// ---------------------------------------------------------------- installs

// A vendor installer, a self-update hand-off and a health check cannot be undone from here once they run.
std::string AgentEngine::installSafety(const Job& j) const
{
    if (j.phase == "health")
    {
        return "not-stoppable";
    }

    const ProductConfig* pc = productConfig(j.spec.product);

    if (j.spec.kind == "uninstall")
    {
        return vendorRecord(j.spec.product).size() > 0 ? "not-stoppable" : "";
    }

    const bool started = j.phase != "resolve" && j.phase != "download";
    if (started && (j.artifact.external() || (pc && pc->self)))
    {
        return "not-stoppable";
    }

    return {};
}

// Before the install phase nothing has changed; in it, the interpreter stops before its next op and rolls back.
AgentEngine::WorkAnswer AgentEngine::installStop(const WorkRef&)
{
    Job& j = *m_job;

    if (const std::string why = installSafety(j); !why.empty())
    {
        return { why };
    }

    j.cancel = true;

    if (j.phase == "download" && !j.downloadPaused)
    {
        stopDownload(j);
    }

    if (j.phase == "download" || j.phase == "resolve")
    {
        failJob(j.phase, "cancelled");
        return {};
    }

    return { "", true };
}

AgentEngine::WorkAnswer AgentEngine::installPause(const WorkRef&)
{
    Job& j = *m_job;

    if (j.pause || j.downloadPaused)
    {
        return { "already-paused" };
    }

    if (j.phase == "download")
    {
        j.downloadPaused = true;
        stopDownload(j);
        jobLine(j, "Paused: the download stops; what it fetched is kept and checked again when it goes on");
        onInstallHolding(j, true);
        return {};
    }

    if (j.phase != "install" || !installSafety(j).empty())
    {
        return { "not-pausable" };
    }

    j.pause = true;
    return { "", true };
}

AgentEngine::WorkAnswer AgentEngine::installGo(const WorkRef&)
{
    Job& j = *m_job;

    if (j.downloadPaused)
    {
        j.downloadPaused = false;
        jobLine(j, "Resumed: the download goes on from where it stopped");
        onInstallHolding(j, false);

        if (j.nearby)
        {
            phaseDownload(j); // what a machine nearby sent was not kept
        }
        else if (!m_downloads.resume(j.downloadId))
        {
            failJob("download", "the download could not resume");
        }

        return {};
    }

    if (!j.pause)
    {
        return { "not-paused" };
    }

    j.pause = false;
    return { "", true };
}

// The install log, the job record and the tray app all say so once the install really holds (or goes on).
void AgentEngine::onInstallHolding(Job& j, bool holding)
{
    if (j.holding == holding)
    {
        return;
    }

    j.holding = holding;

    if (j.phase == "install")
    {
        jobLine(j, holding ? "Paused before the next step" : "Resumed");
    }

    m_db.updateJob(j.id, holding ? "paused" : "running", j.phase, j.shown, {});

    if (j.logStream)
    {
        j.logStream->setPaused(holding);
    }

    emitEvent("jobPaused", base::Json().set("job", j.id).set("paused", holding).set("product", j.spec.product));
    emitEvent("workChanged",
              base::Json().set("command", j.spec.logId).set("job", j.id).set("state", holding ? "paused" : "running"));
}

AgentEngine::Spec* AgentEngine::queuedSpec(const std::string& commandId)
{
    const auto it = std::find_if(m_queue.begin(), m_queue.end(),
                                 [&](const Spec& s)
                                 {
                                     return s.logId == commandId;
                                 });
    return it == m_queue.end() ? nullptr : &*it;
}

AgentEngine::WorkAnswer AgentEngine::queuedInstallStop(const WorkRef& w)
{
    std::erase_if(m_queue,
                  [&](const Spec& s)
                  {
                      return s.logId == w.command;
                  });
    queueCommandResult(w.command, "failed", "cancelled");
    m_scheduler->post(
        [this]
        {
            flushReports();
        });
    emitEvent("stateChanged", status());
    return {};
}

AgentEngine::WorkAnswer AgentEngine::queuedInstallPause(const WorkRef& w)
{
    Spec* s = queuedSpec(w.command);

    if (s->held)
    {
        return { "already-paused" };
    }

    s->held = true;
    reportPaused(w.command, true, "queued");
    return {};
}

AgentEngine::WorkAnswer AgentEngine::queuedInstallGo(const WorkRef& w)
{
    Spec* s = queuedSpec(w.command);

    if (!s->held)
    {
        return { "not-paused" };
    }

    s->held = false;
    reportPaused(w.command, false, "queued");
    pump();
    return {};
}

// ---------------------------------------------------------------- packages waiting their turn

AgentEngine::WorkAnswer AgentEngine::queuedPackagesStop(const WorkRef& w)
{
    return m_packages->remove(w.command) ? WorkAnswer{} : WorkAnswer{ "no-job" };
}

AgentEngine::WorkAnswer AgentEngine::queuedPackagesPause(const WorkRef& w)
{
    if (m_packages->held(w.command))
    {
        return { "already-paused" };
    }

    if (!m_packages->hold(w.command, true))
    {
        return { "no-job" };
    }

    reportPaused(w.command, true, "queued");
    return {};
}

AgentEngine::WorkAnswer AgentEngine::queuedPackagesGo(const WorkRef& w)
{
    if (!m_packages->held(w.command))
    {
        return { "not-paused" };
    }

    reportPaused(w.command, false, "queued");
    m_packages->hold(w.command, false);
    return {};
}

// ---------------------------------------------------------------- a planned restart

AgentEngine::WorkAnswer AgentEngine::restartStop(const WorkRef& w)
{
    return m_restarts->cancel(w.command) ? WorkAnswer{} : WorkAnswer{ "not-stoppable" };
}

// ---------------------------------------------------------------- scheduled scripts

// No more runs. One that is under way has an id of its own and goes on.
AgentEngine::WorkAnswer AgentEngine::taskStop(const WorkRef& w)
{
    return m_tasks->stop(w.command) ? WorkAnswer{} : WorkAnswer{ "no-job" };
}

AgentEngine::WorkAnswer AgentEngine::taskPause(const WorkRef& w)
{
    return m_tasks->pause(w.command, true) ? WorkAnswer{} : WorkAnswer{ "already-paused" };
}

AgentEngine::WorkAnswer AgentEngine::taskGo(const WorkRef& w)
{
    return m_tasks->pause(w.command, false) ? WorkAnswer{} : WorkAnswer{ "not-paused" };
}

AgentEngine::WorkAnswer AgentEngine::collectStop(const WorkRef&)
{
    m_bundles->cancel();
    return {};
}

// ---------------------------------------------------------------- what is under way

// The operations the agent would take now, so a window offers only those (it still shows the answer to any refusal).
base::Json AgentEngine::canDo(bool stop, bool pause, bool resume)
{
    base::Json ops = base::Json::Array{};

    if (stop)
    {
        ops.push("stop");
    }

    if (pause)
    {
        ops.push("pause");
    }

    if (resume)
    {
        ops.push("resume");
    }

    return ops;
}

base::Json AgentEngine::installWork(const Job& j) const
{
    const bool safe = installSafety(j).empty(), held = j.holding || j.downloadPaused;
    const bool pausable = !j.pause && !j.downloadPaused && (j.phase == "download" || (j.phase == "install" && safe));
    base::Json o;
    o.set("command", j.spec.logId)
        .set("job", j.id)
        .set("kind", "install")
        .set("phase", j.phase)
        .set("product", j.spec.product)
        .set("version", j.spec.version)
        .set("action", j.spec.kind)
        .set("state", held      ? "paused"
                      : j.pause ? "pausing"
                                : "running")
        .set("can", canDo(safe, pausable, j.pause || j.downloadPaused));
    return o;
}

base::Json AgentEngine::work() const
{
    base::Json list = base::Json::Array{};
    const auto entry = [](const std::string& id, const char* kind, bool paused, const char* waiting, bool pausable)
    {
        return base::Json()
            .set("command", id)
            .set("kind", kind)
            .set("state", paused ? "paused" : waiting)
            .set("can", canDo(true, !paused && pausable, paused));
    };

    if (m_scriptRunning)
    {
        list.push(entry(m_scriptId, "script", m_scriptPause, "running", base::Process::canPause()));
    }

    if (m_fetcher)
    {
        list.push(entry(m_fetchId, "fetch", m_fetcher->paused(), "running", true));
    }

    for (const Spec& s : m_queue)
    {
        if (!s.logId.empty())
        {
            list.push(entry(s.logId, "install", s.held, "queued", true)
                          .set("product", s.product)
                          .set("version", s.version)
                          .set("action", s.kind));
        }
    }

    if (m_job)
    {
        list.push(installWork(*m_job));
    }

    return list;
}

} // namespace updraft::agent
