#include "updraft/agent_install/JobTeller.h"

#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_install/InstallLogStream.h"

#include <algorithm>
#include <chrono>
#include <map>
#include <memory>

namespace updraft::agent
{

namespace
{

constexpr double kPrepareShare = 0.3; // of the install phase: copying, checking and unpacking the package

}

JobTeller::JobTeller(const AgentConfig& config, StateDb& db, io::Scheduler& scheduler, InstallHost& host,
                     std::function<InstallJob*()> running, std::function<Count()> count)
    : m_config(config),
      m_db(db),
      m_host(host),
      m_count(std::move(count)),
      m_logTimer(scheduler)
{
    m_logTimer.setRepeating(true);

    const auto onLogDue = [running = std::move(running)]
    {
        if (InstallJob* const job = running(); job && job->logStream)
        {
            job->logStream->tick();
        }
    };

    m_logTimer.setCallback(onLogDue);
}

void JobTeller::beginLog(InstallJob& j)
{
    if (!m_config.report.installLogs || m_config.report.url.empty())
    {
        return;
    }

    InstallLogStream::Job info
    {
        m_host.machineHash(),
        j.spec.logId.empty() ? InstallLogStream::newLogId() : j.spec.logId,
        j.spec.product,
        j.spec.version,
        j.spec.kind
    };

    const auto sendRecord = [this](const base::Json& r)
    {
        m_host.queueRecord(r);
    };

    j.logStream = std::make_unique<InstallLogStream>(std::move(info), std::size_t(m_config.scripts.maxOutputKib) * 1024,
                                                     sendRecord);
    j.logStream->begin();
    j.logStream->line(j.spec.kind + " " + (j.from.empty() ? std::string("(none)") : j.from) + " -> " + j.spec.version +
                      (j.spec.automatic ? " (policy)" : " (manual)"));
    m_logTimer.start(std::chrono::milliseconds(1000));
}

void JobTeller::endLog(InstallJob& j, const std::string& state)
{
    if (!j.logStream)
    {
        return;
    }

    j.logStream->end(state);
    j.logStream.reset();
    m_logTimer.stop();
}

void JobTeller::line(InstallJob& j, const std::string& line, bool error)
{
    m_host.event("jobLog", base::Json().set("job", j.id).set("line", line));

    if (j.logStream)
    {
        j.logStream->line(line, error);
    }
}

std::pair<double, double> JobTeller::shareOf(const std::string& phase)
{
    static const std::map<std::string, std::pair<double, double>, std::less<>> range =
    {
        {
            "resolve",
            { 0.0, 0.05 }
        },
        {
            "download",
            { 0.05, 0.55 }
        },
        {
            "preflight",
            { 0.55, 0.6 }
        },
        {
            "install",
            { 0.6, 0.95 }
        },
        {
            "health",
            { 0.95, 1.0 }
        }
    };

    const auto it = range.find(phase);

    return it == range.end() ? std::pair{ 0.0, 1.0 } : it->second;
}

void JobTeller::progress(InstallJob& j, const std::string& phase, double f, const std::string& detail, base::Json extra)
{
    if (phase == "download" || phase == "install" || phase == "resolve")
    {
        j.phase = phase;
    }

    const auto r = shareOf(phase);
    const double shown = j.clock.update(r.first + (r.second - r.first) * std::clamp(f, 0.0, 1.0));

    // always passed on: a new phase, a new preparation stage (copying / checking / unpacking), the end of a phase
    const std::string stage = extra["stage"].asString();
    const bool force = phase != j.lastPhase || f >= 1 || (!stage.empty() && stage != j.lastStage);

    j.lastPhase = phase;

    if (!stage.empty())
    {
        j.lastStage = stage;
    }

    j.shown = shown;

    if (!j.throttle.due(force))
    {
        return;
    }

    m_db.updateJob(j.id, "running", phase, shown, {});
    extra.set("phaseProgress", std::clamp(f, 0.0, 1.0))
        .set("elapsed", j.clock.elapsedMs() / 1000.0)
        .set("remaining", j.clock.remainingSeconds())
        .set("job", j.id)
        .set("product", j.spec.product)
        .set("kind", j.spec.kind)
        .set("version", j.spec.version)
        .set("phase", phase)
        .set("progress", shown)
        .set("detail", detail);

    if (const Count count = m_count(); count.of > 1)
    {
        extra.set("number", count.number).set("of", count.of); // the second of five
    }

    m_host.event("jobProgress", extra);
}

void JobTeller::holding(InstallJob& j, bool waits)
{
    if (j.holding == waits)
    {
        return;
    }

    j.holding = waits;

    if (j.phase == "install")
    {
        line(j, waits ? "Paused before the next step" : "Resumed");
    }

    m_db.updateJob(j.id, waits ? "paused" : "running", j.phase, j.shown, {});

    if (j.logStream)
    {
        j.logStream->setPaused(waits);
    }

    m_host.event("jobPaused", base::Json().set("job", j.id).set("paused", waits).set("product", j.spec.product));
    m_host.event("workChanged",
                 base::Json().set("command", j.spec.logId).set("job", j.id).set("state", waits ? "paused" : "running"));
}

void JobTeller::finished(const InstallJob& j, bool ok, const std::string& state, const std::string& error)
{
    base::Json json;

    json.set("job", j.id)
        .set("product", j.spec.product)
        .set("kind", j.spec.kind)
        .set("version", j.spec.version)
        .set("ok", ok)
        .set("state", state)
        .set("error", error)
        .set("seconds", j.clock.elapsedMs() / 1000.0);
    m_host.event("jobFinished", json);
}

InstallWorker::Events JobTeller::workerEvents(InstallCourse& course, int id)
{
    InstallWorker::Events events;

    events.preparing = [this, &course, id](double fraction, const std::string& stage)
    {
        auto show = [this, fraction, stage](InstallJob& job)
        {
            progress(job, "install", kPrepareShare * fraction, stage, base::Json().set("stage", stage));
        };

        course.later(id, std::move(show));
    };

    events.operation = [this, &course, id](int index, int count, const std::string& text)
    {
        auto show = [this, index, count, text](InstallJob& job)
        {
            job.ops.op(index, count, text);
            progress(job, "install", kPrepareShare + (1 - kPrepareShare) * job.ops.fraction(), text,
                     base::Json().set("opIndex", index).set("opCount", count));
        };

        course.later(id, std::move(show));
    };

    events.step = [this, &course, id](std::int64_t done, std::int64_t total, const std::string& item)
    {
        auto show = [this, done, total, item](InstallJob& job)
        {
            job.ops.step(done, total, item);
            progress(job, "install", kPrepareShare + (1 - kPrepareShare) * job.ops.fraction(), job.ops.detail(),
                     base::Json()
                         .set("opIndex", job.ops.index())
                         .set("opCount", job.ops.count())
                         .set("item", item)
                         .set("bytes", double(done))
                         .set("total", double(total)));
        };

        course.later(id, std::move(show));
    };

    events.line = [this, &course, id](const std::string& text)
    {
        auto show = [this, text](InstallJob& job)
        {
            line(job, text);
        };

        course.later(id, std::move(show));
    };

    events.holding = [this, &course, id](bool waits)
    {
        auto show = [this, waits](InstallJob& job)
        {
            holding(job, waits);
        };

        course.later(id, std::move(show));
    };

    return events;
}

} // namespace updraft::agent
