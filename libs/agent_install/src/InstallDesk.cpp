#include "updraft/agent_install/InstallDesk.h"

#include "ReleaseLookup.h"
#include "ways/InstallWays.h"

#include "updraft/agent_config/AgentConfig.h"

#include "updraft/agent_install/CachedFile.h"
#include "updraft/agent_install/HealthProbe.h"
#include "updraft/agent_install/HeldRelease.h"
#include "updraft/agent_install/HoldRule.h"
#include "updraft/agent_install/InstallLogs.h"
#include "updraft/agent_install/InstallLogStream.h"
#include "updraft/agent_install/OwnPackage.h"
#include "updraft/agent_install/OwnParts.h"
#include "updraft/agent_install/PendingRelease.h"
#include "updraft/agent_run/OpenPrograms.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/ProgressText.h"
#include "updraft/base/Text.h"
#include "updraft/base/Version.h"
#include "updraft/github/ReleaseDocuments.h"
#include "updraft/machine_care/ServiceManager.h"
#include "updraft/model/InstallerSpec.h"
#include "updraft/model/Manifest.h"
#include "updraft/model/SoftwareOffer.h"
#include "updraft/swap/SwapPlan.h"
#include "updraft/uds/Journal.h"

#include <algorithm>
#include <chrono>
#include <thread>
#include <utility>

namespace updraft::agent
{

namespace
{

using Version = base::Version;

}

InstallDesk::InstallDesk(const AgentConfig& config, StateDb& db, io::HttpClient& http, io::Scheduler& scheduler,
                         InstallHost& host)
    : m_config(config),
      m_db(db),
      m_scheduler(scheduler),
      m_host(host),
      m_teller(
          config, db, scheduler, host,
          [this]
          {
              return m_job.get();
          },
          [this]
          {
              return JobTeller::Count
              {
                  m_inARow,
                  m_inARow + waiting()
              };
          }),
      m_fetch(http, scheduler, db, config.maxBytesPerSec, fetchHost()),
      m_vendors(config, db),
      m_check(config, db, host),
      m_lookup(std::make_unique<ReleaseLookup>(host, static_cast<InstallCourse&>(*this), m_teller, m_check,
                                               [this](InstallJob& j)
                                               {
                                                   phaseDownload(j);
                                               })),
      m_ways(std::make_unique<InstallWays>(InstallWay::Tools
      {
          config,
          db,
          host,
          *this,
          m_teller,
          m_fetch,
          m_vendors
      }))
{}

InstallDesk::~InstallDesk()
{
    if (m_job)
    {
        m_job->cancel = true;
        m_job->stopHealth = true;
        m_job->joinWorker();
    }
}

PackageFetch::Host InstallDesk::fetchHost()
{
    PackageFetch::Host host;

    host.request = [this](const ReleaseAsset& asset)
    {
        return m_host.source().downloadRequest(asset);
    };

    host.requestUrl = [this](const std::string& url)
    {
        return m_host.source().downloadRequest(url);
    };

    host.progress = [this](double fraction, const std::string& detail, base::Json extra)
    {
        if (m_job)
        {
            m_teller.progress(*m_job, "download", fraction, detail, std::move(extra));
        }
    };

    host.log = [this](const std::string& level, const std::string& message)
    {
        m_host.log(level, m_job ? m_job->spec.product : std::string(), message);
    };

    host.got = [this]
    {
        onFetched();
    };

    host.failed = [this](const std::string& why)
    {
        onFetchFailed(why);
    };

    return host;
}

void InstallDesk::onFetched()
{
    if (!m_job || m_job->phase != "download")
    {
        return;
    }

    InstallJob& job = *m_job;

    if (job.wayBack.empty())
    {
        phasePreflight(job);
        return;
    }

    m_ways->of(job).fetched(job);
}

void InstallDesk::onFetchFailed(const std::string& why)
{
    if (!m_job || m_job->phase != "download")
    {
        return;
    }

    if (m_job->wayBack.empty())
    {
        fail("download", why);
        return;
    }

    m_ways->of(*m_job).fetchFailed(*m_job, why);
}

void InstallDesk::askNearby(std::vector<std::string> peers, NearbyFetch::Pass pass)
{
    m_fetch.askNearby(std::move(peers), std::move(pass));
}

PackageCache InstallDesk::cache() const
{
    return PackageCache(m_config.stateDir + "/cache", m_config.platform);
}

void InstallDesk::prune(const std::string& product) const
{
    std::vector<std::string> keep{ PendingRelease::load(m_db, product).version() };

    if (const auto rec = m_db.product(product))
    {
        keep.insert(keep.end(), { rec->installedVersion, rec->previousVersion });
    }

    cache().prune(product, keep, m_config.keepPackages);
}

// The agent's own lines about the running job belong in its install log, too.
void InstallDesk::alsoInLog(const std::string& level, const std::string& product, const std::string& message)
{
    if (m_job && m_job->logStream && product == m_job->spec.product)
    {
        m_job->logStream->line("[" + level + "] " + message, level == "error" || level == "warn");
    }
}

bool InstallDesk::refused(std::string* err, const std::string& why)
{
    if (err)
    {
        *err = why;
    }

    return false;
}

bool InstallDesk::enqueue(const InstallSpec& spec, std::string* err)
{
    if (spec.kind != "uninstall" && !m_host.productConfig(spec.product))
    {
        if (err)
        {
            *err = "unknown product '" + spec.product + "'";
        }

        return false;
    }

    if (!Version::parse(spec.version))
    {
        if (err)
        {
            *err = "'" + spec.version + "' is not a valid version";
        }

        return false;
    }

    const auto same = [&](const InstallSpec& s)
    {
        return s.product == spec.product && s.version == spec.version &&
               (s.kind == "uninstall") == (spec.kind == "uninstall");
    };

    if ((m_job && same(m_job->spec)) || std::ranges::any_of(m_queue, same))
    {
        return true; // already under way
    }

    m_queue.push_back(spec);

    pump();
    return true;
}

bool InstallDesk::rollback(const std::string& product, const std::string& version, const std::string& logId,
                           std::string* err)
{
    std::string text = version;

    if (text.empty())
    {
        const auto rec = m_db.product(product);

        if (!rec || rec->previousVersion.empty())
        {
            return refused(err, "no previous version recorded for '" + product + "'");
        }

        text = rec->previousVersion;
    }

    const auto target = Version::parse(text);

    if (!target)
    {
        return refused(err, "'" + text + "' is not a valid version");
    }

    // An explicit target must be older; with none, "rollback" undoes the last change (after a downgrade that is newer).
    if (const auto rec = m_db.product(product); !version.empty() && rec && !rec->installedVersion.empty())
    {
        if (const auto installed = Version::parse(rec->installedVersion); installed && !(*target < *installed))
        {
            return refused(err, text + " is not older than the installed " + rec->installedVersion + ": use install");
        }
    }

    if (const std::string why = m_check.recalled(product, *target); !why.empty())
    {
        return refused(err, why);
    }

    if (const std::string why = m_vendors.rollbackRefusal(product); !why.empty())
    {
        return refused(err, why);
    }

    m_failed.erase(product);
    m_db.setSetting("self.bad." + product, {});

    InstallSpec spec
    {
        product,
        text,
        "rollback"
    };

    spec.logId = logId;
    return enqueue(spec, err);
}

bool InstallDesk::has(const std::string& product) const
{
    if (m_job && m_job->spec.product == product)
    {
        return true;
    }

    const auto hasProduct = [&](const InstallSpec& s)
    {
        return s.product == product;
    };

    return std::ranges::any_of(m_queue, hasProduct);
}

bool InstallDesk::removing(const std::string& product) const
{
    const auto it = [&](const InstallSpec& s)
    {
        return s.product == product && s.kind == "uninstall";
    };

    return (m_job && it(m_job->spec)) || std::ranges::any_of(m_queue, it);
}

InstallSpec* InstallDesk::queued(const std::string& logId)
{
    const auto hasLogId = [&](const InstallSpec& s)
    {
        return s.logId == logId;
    };

    const auto it = std::ranges::find_if(m_queue, hasLogId);

    return it == m_queue.end() ? nullptr : &*it;
}

void InstallDesk::drop(const std::string& logId)
{
    const auto hasLogId = [&](const InstallSpec& s)
    {
        return s.logId == logId;
    };

    std::erase_if(m_queue, hasLogId);
}

void InstallDesk::retryWithNewTrust(const std::string& product)
{
    const auto it = m_unvouched.find(product);
    if (it != m_unvouched.end() && it->second != m_host.trustSerial())
    {
        m_unvouched.erase(it);
        m_failed.erase(product);
    }
}

int InstallDesk::waiting() const
{
    const auto matches = [](const InstallSpec& s)
    {
        return !s.held;
    };

    return int(std::ranges::count_if(m_queue, matches));
}

void InstallDesk::jobGone()
{
    m_job.reset();

    if (waiting() == 0)
    {
        m_inARow = 0;
    }
}

void InstallDesk::dropUnwanted()
{
    const auto matches = [this](const InstallSpec& s)
    {
        if (m_host.stillWanted(s))
        {
            return false;
        }

        m_host.record("info", s.product,
                      s.version + " is no longer installed: it is not what this machine should have now");
        return true;
    };

    std::erase_if(m_queue, matches);
}

void InstallDesk::pump()
{
    if (!m_job)
    {
        dropUnwanted();
    }

    const auto matches = [](const InstallSpec& s)
    {
        return !s.held;
    };

    const auto next = std::ranges::find_if(m_queue, matches);

    if (m_job || next == m_queue.end() || m_host.selfUpdate().holding())
    {
        return;
    }

    const InstallSpec spec = *next;

    m_queue.erase(next);
    begin(spec);
}

void InstallDesk::begin(const InstallSpec& spec)
{
    m_job = std::make_unique<InstallJob>();
    m_job->spec = spec;
    ++m_inARow;

    const auto rec = m_db.product(m_job->spec.product);

    m_job->from = rec ? rec->installedVersion : std::string();
    m_job->target = *Version::parse(m_job->spec.version);
    m_job->id = m_db.createJob(m_job->spec.product, m_job->spec.kind, m_job->from, m_job->spec.version);
    m_job->clock.restart();
    m_job->clock.seedTotalSeconds(m_db.typicalJobSeconds(m_job->spec.product));

    InstallJob& job = *m_job;
    const bool removal = job.spec.kind == "uninstall";

    if (removal)
    {
        m_host.record("info", job.spec.product, "removing " + job.spec.version);
    }
    else
    {
        m_host.record("info", job.spec.product,
                      job.spec.kind + " " + (job.from.empty() ? std::string("(none)") : job.from) + " -> " +
                          job.spec.version + " started" + (job.spec.automatic ? " (policy)" : " (manual)"));
    }

    ProductRecord record = rec.value_or(ProductRecord{});
    record.name = job.spec.product;
    record.state = removal ? "removing" : "updating";

    m_db.upsertProduct(record);
    m_teller.beginLog(job);
    m_host.changed();

    if (InstallWay& way = m_ways->of(job); way.needsRelease())
    {
        m_lookup->start(job);
    }
    else
    {
        way.start(job);
    }
}

void InstallDesk::phaseDownload(InstallJob& j)
{
    j.phase = "download";
    j.pkgPath = cache().path(j.spec.product, j.spec.version);

    if (base::Fs::existsAny(j.pkgPath) && CachedFile::matches(j.pkgPath, j.artifact))
    {
        m_teller.progress(j, "download", 1, "Using cached package");
        phasePreflight(j);
        return;
    }

    base::Fs::remove(j.pkgPath); // stale or corrupt cache entry

    PackageFetch::Order order
    {
        j.artifact,
        j.release,
        j.hosts,
        j.pkgPath,
        {},
        {}
    };

    if (!j.from.empty() && j.spec.kind != "rollback")
    {
        order.from = j.from;
        order.fromPath = cache().path(j.spec.product, j.from);
    }

    m_fetch.start(std::move(order));
}

void InstallDesk::phasePreflight(InstallJob& job)
{
    if (!job.artifact.external())
    {
        m_host.packageHere(job.artifact.sha256, job.pkgPath);
    }

    job.phase = "preflight";
    m_teller.progress(job, "preflight", 0, "Checking disk space");

    const std::int64_t free = base::Fs::freeBytes(m_config.stateDir);

    // a vendor installer is run in place, not unpacked; the application on a disk image is copied out of it, and takes
    // more room there
    const int copies = !job.artifact.external() ? 3 : job.artifact.installer->type == InstallerSpec::Type::Dmg ? 4 : 2;
    const std::int64_t needed = job.artifact.size * copies;
    if (free >= 0 && free < needed)
    {
        fail("preflight", "not enough disk space (" + std::to_string(free >> 20) + " MiB free, " +
                              std::to_string(needed >> 20) + " MiB needed)");
        return;
    }

    if (const auto gate = preflightGate(job); !gate.reason.empty())
    {
        holdReady(job, gate.reason, gate.until);
        return;
    }

    phaseInstall(job);
}

InstallGate::Result InstallDesk::preflightGate(const InstallJob& job) const
{
    const ProductConfig* product = m_host.productConfig(job.spec.product);
    if (!job.spec.automatic || job.spec.approved || job.spec.kind == "rollback" || (product && product->self))
    {
        return {};
    }

    if (!job.spec.prestage.empty())
    {
        return { job.spec.prestage, {} }; // fetched ahead of time: it is not this machine's target yet
    }

    PendingRelease release = PendingRelease::load(m_db, job.spec.product);

    if (release.version() != job.spec.version)
    {
        release = {};
    }

    return m_host.installGate(job.spec.product, release);
}

void InstallDesk::phaseInstall(InstallJob& j)
{
    j.phase = "install";
    m_teller.progress(j, "install", 0, "Installing " + j.spec.product + " " + j.spec.version);

    if (const auto open = m_host.openPart(j.spec.product))
    {
        inUse(j, *open);
        return;
    }

    if (!j.artifact.external() && !m_host.productConfig(j.spec.product))
    {
        fail("install", j.spec.product + " is no longer one of this machine's products");
        return;
    }

    m_ways->of(j).start(j);
}

InstallJob* InstallDesk::running(int id)
{
    return m_job && m_job->id == id ? m_job.get() : nullptr;
}

void InstallDesk::hold(InstallJob& job, const std::string& reason)
{
    holdReady(job, reason, {});
}

void InstallDesk::handedOff(InstallJob& job)
{
    const std::string product = job.spec.product;

    m_teller.endLog(job, "handed-off"); // updraft-swap finishes it; the restarted agent reports the new version
    jobGone();
    m_host.handedOff(product);
}

void InstallDesk::later(int id, std::function<void(InstallJob&)> f)
{
    auto path = [this, id, f = std::move(f)]
    {
        if (m_job && m_job->id == id)
        {
            f(*m_job);
        }
    };

    m_scheduler.post(std::move(path));
}

// Kept for later when the policy still wants it: it installs once the application is closed.
void InstallDesk::inUse(InstallJob& job, const ExternalResult& r)
{
    job.joinWorker();

    if (job.spec.kind != "rollback" && m_host.isTarget(job.spec.product, job.spec.version))
    {
        job.openApp = r.inUse;
        holdReady(job, "in-use", {});
        return;
    }

    const std::string product = job.spec.product;

    fail("install", r.error + "; close it and try again");
    m_failed.erase(product);
}

void InstallDesk::installed(InstallJob& job, const uds::RunResult& r)
{
    job.joinWorker();

    if (!r.ok)
    {
        finishJob(false, r.rolledBack || r.cancelled ? "rolledback" : "failed",
                  r.cancelled ? std::string("cancelled") : r.error + (r.rolledBack ? " (changes rolled back)" : ""));
        return;
    }

    rememberInstall(job, r);

    for (const std::string& w : r.warnings)
    {
        m_host.log("warn", job.spec.product, w);
    }

    phaseHealthCheck(job);
}

// What is here now, and what it takes to undo it.
void InstallDesk::rememberInstall(const InstallJob& job, const uds::RunResult& r)
{
    const InstallLog oldLog = job.from.empty() ? InstallLog() : InstallLogs::read(m_db, job.spec.product, job.from);

    InstallLogs::replace(m_db, job.spec.product, job.spec.version, r.installLog);

    if (!job.from.empty() && job.from != job.spec.version && !job.artifact.external())
    {
        // a vendor installer keeps no log of its files here
        m_host.selfUpdate().removeStaleFiles(job.spec.product, oldLog, r.installLog);
        m_db.clearInstallLog(job.spec.product, job.from);
    }

    if (!oldLog.empty() && !job.artifact.external())
    {
        InstallLogs::replace(m_db, job.spec.product, job.spec.version, InstallLogs::withEarlier(oldLog, r.installLog));
    }

    ProductRecord rec = m_db.productOrNew(job.spec.product);

    if (job.from != job.spec.version)
    {
        rec.previousVersion = job.from;
    }

    rec.installedVersion = job.spec.version;
    rec.state = "idle";
    m_db.upsertProduct(rec);

    // Whether this version may later be undone without consent comes from its own signed manifest; unknown = no.
    const bool undo =
        job.manifest.product == job.spec.product && job.manifest.version == job.target && job.manifest.undoAllowed &&
        (!job.artifact.external() || job.artifact.installer->uninstall ||
         job.artifact.installer->type ==
             InstallerSpec::Type::
                 // a vendor install can be undone only if its manifest says how to remove it, or it is one application
             Dmg);

    m_db.setSetting("undo.allowed." + job.spec.product, undo ? "1" : "0");
    m_db.setSetting("dir." + job.spec.product, job.installedIn);
    m_db.setSetting(Removal::scriptKey(job.spec.product), job.program);
    m_vendors.note(job.spec.product, job.artifact.external() ? &job : nullptr);
}

void InstallDesk::phaseHealthCheck(InstallJob& j)
{
    const ProductConfig* pc = m_host.productConfig(j.spec.product);

    // Rollbacks are the escape hatch: they are never health-gated (that could flap between two versions).
    if ((pc->healthCheck.empty() && !j.serviceRan) || j.spec.kind == "rollback")
    {
        finishJob(true, "succeeded", {});
        return;
    }

    j.phase = "health";
    m_teller.progress(j, "health", 0, "Running health check");

    auto probe = [this, id = j.id, service = j.serviceRan, folder = pc->installDir, command = pc->healthCheck,
                  timeoutMs = pc->healthCheckTimeoutMs, limits = m_config.ownUpdate, stop = &j.stopHealth]
    {
        const auto why =
            service ? HealthProbe::service(folder, limits, *stop) : HealthProbe::command(command, timeoutMs, *stop);

        if (!why)
        {
            return; // the agent is going away
        }

        auto report = [this, why = *why](InstallJob& job)
        {
            onHealthDone(job, why);
        };

        later(id, std::move(report));
    };

    // The install worker is done (joined in onInstallDone): the health check gets the job's thread.
    j.joinWorker();
    j.thread = std::thread(std::move(probe));
}

void InstallDesk::onHealthDone(InstallJob& j, const std::string& why)
{
    if (why.empty())
    {
        finishJob(true, "succeeded", {});
        return;
    }

    const std::string from = j.from;
    const std::string to = j.spec.version;
    const std::string product = j.spec.product;

    finishJob(false, "failed", "health check failed (" + why + ")");

    // Automatic rollback to the previous version, from the package cache when possible.
    if (from.empty())
    {
        return;
    }

    m_host.record("warn", product, "rolling back to " + from + " after a failed health check");

    std::string err;

    m_failed[product] = to; // the next check would only put it there again

    if (OwnParts::find(product))
    {
        m_db.setSetting("self.bad." + product, to); // nor after a restart
    }

    InstallSpec back
    {
        product,
        from,
        "rollback",
        true
    };

    back.undoes = to;
    enqueue(back, &err);
}

void InstallDesk::finishJob(bool ok, const std::string& state, const std::string& error)
{
    if (!m_job)
    {
        return;
    }

    InstallJob& job = *m_job;

    m_db.updateJob(job.id, state, ok ? std::string("done") : job.phase, ok ? 1.0 : 0.0, error);

    if (ok)
    {
        settleSucceeded(job);
    }
    else
    {
        settleFailed(job);
    }

    tellFinished(job, ok, state, error);
    job.joinWorker();

    const InstallHost::Ended end
    {
        job.spec,
        job.id,
        ok,
        state
    };

    jobGone();
    m_host.jobEnded(end);
}

void InstallDesk::settleSucceeded(const InstallJob& job)
{
    // what was waiting for approval is settled once that version (or a newer one) is installed
    const PendingRelease release = PendingRelease::load(m_db, job.spec.product);
    const auto waiting = Version::parse(release.version());
    if (!release.empty() && (!waiting || !(job.target < *waiting)))
    {
        PendingRelease::save(m_db, job.spec.product, {});
    }

    m_db.clearJournal(job.id);
    base::Fs::removeTree(uds::Journal::backupDirFor(m_config.stateDir, job.id));

    prune(job.spec.product);
}

void InstallDesk::settleFailed(const InstallJob& job)
{
    ProductRecord rec = m_db.productOrNew(job.spec.product);
    rec.state = "idle";

    m_db.upsertProduct(rec);

    if (job.spec.automatic)
    {
        m_failed[job.spec.product] = job.spec.version;
    }

    if (job.unvouched)
    {
        m_unvouched[job.spec.product] = m_host.trustSerial();
    }
    else
    {
        m_unvouched.erase(job.spec.product);
    }
}

void InstallDesk::tellFinished(InstallJob& job, bool ok, const std::string& state, const std::string& error)
{
    const double seconds = job.clock.elapsedMs() / 1000.0;

    m_host.report(job, state, error);

    const std::string took = base::ProgressText::duration(seconds);

    m_host.record(ok ? "info" : "error", job.spec.product,
                  ok ? job.spec.kind + " to " + job.spec.version + " succeeded in " + took
                     : job.spec.kind + " to " + job.spec.version + " " + state + " after " + took + ": " + error);
    m_teller.finished(job, ok, state, error);
    m_teller.endLog(job, ok ? "succeeded" : state);
}

void InstallDesk::fail(const std::string& phase, const std::string& error)
{
    if (!m_job)
    {
        return;
    }

    finishJob(false, "failed", phase + ": " + error);
}

void InstallDesk::holdReady(InstallJob& j, const std::string& reason, const std::optional<base::TimePoint>& until)
{
    const PendingRelease old = PendingRelease::load(m_db, j.spec.product);
    const auto merge = HoldRule::merge(old.version(), old.reason(), j.spec.version, reason);
    const bool ahead = HoldRule::fetchedAhead(reason);
    const bool approval = reason == "approval";
    const std::string state = approval ? "awaiting-approval" : "ready";

    const HeldRelease held
    {
        reason, until, m_host.now(), m_host.installMode(j.spec.product), m_host.target(j.spec.product).floor
    };

    const PendingRelease release = held.record(j, old, merge);

    if (!merge.keepOld)
    {
        PendingRelease::save(m_db, j.spec.product, release);
    }

    m_db.updateJob(j.id, state, approval ? "approval" : "ready", 0.6, {});

    if (!merge.keepOld)
    {
        ProductRecord rec = m_db.productOrNew(j.spec.product);

        if (!ahead)
        {
            rec.state = state; // a package fetched ahead of time is not an update for this machine yet
        }

        m_db.upsertProduct(rec);
    }

    m_host.log("info", j.spec.product, held.message(j.spec.version));

    base::Json ev = release.json();

    ev.set("product", j.spec.product);

    if (approval)
    {
        m_host.report(j, "awaiting-approval", {});
        ev.set("notify", release.text("mode") == "ask");
        m_host.event("approvalNeeded", ev);
    }
    else if (!ahead)
    {
        m_host.event("updateReady", ev);
    }

    m_teller.finished(j, true, state, {});
    m_teller.endLog(j, "held"); // downloaded and verified; installing it later is a job (and a log) of its own
    jobGone();
    m_host.jobHeld(reason);
}

// When it worked, the worker has already forgotten the product, in one step with the job: here it is only said.
void InstallDesk::removed(const Removal::Result& r)
{
    if (!r.ok)
    {
        return finishJob(false, r.rolledBack ? "rolledback" : "failed", r.error);
    }

    InstallJob& job = *m_job;

    job.joinWorker();

    const std::string product = job.spec.product;

    m_db.updateJob(job.id, "succeeded", "done", 1); // progress may have been written after the worker's last word

    for (const std::string& w : r.warnings)
    {
        m_host.log("warn", product, w);
    }

    const auto hasProduct = [&](const InstallSpec& s)
    {
        return s.product == product;
    };

    std::erase_if(m_queue, hasProduct);
    m_host.dropTarget(product);
    m_failed.erase(product);
    cache().prune(product, {}, 0);
    m_host.report(job, "succeeded", {});

    const double seconds = job.clock.elapsedMs() / 1000.0;

    m_host.record("info", product, job.spec.version + " removed in " + base::ProgressText::duration(seconds));
    m_teller.finished(job, true, "succeeded", {});
    m_teller.endLog(job, "succeeded");

    const InstallHost::Ended end
    {
        job.spec,
        job.id,
        true,
        "succeeded"
    };

    jobGone();
    m_host.removed(end);
}

bool InstallDesk::cancel(int jobId)
{
    if (!m_job || m_job->id != jobId)
    {
        return false;
    }

    m_job->cancel = true;

    if (m_job->phase == "download")
    {
        m_fetch.stop();
        fail("download", "cancelled");
    }

    return true;
}

std::string InstallDesk::stopRefusal(const InstallJob& j) const
{
    if (j.phase == "health")
    {
        return "not-stoppable";
    }

    return m_ways->of(j).stopRefusal(j);
}

WorkAnswer InstallDesk::stop()
{
    InstallJob& job = *m_job;

    if (const std::string why = stopRefusal(job); !why.empty())
    {
        return { why };
    }

    job.cancel = true;

    if (job.phase == "download" && !job.downloadPaused)
    {
        m_fetch.stop();
    }

    if (job.phase == "download" || job.phase == "resolve")
    {
        fail(job.phase, "cancelled");
        return {};
    }

    return { "", true };
}

WorkAnswer InstallDesk::pause()
{
    InstallJob& job = *m_job;

    if (job.pause || job.downloadPaused)
    {
        return { "already-paused" };
    }

    if (job.phase == "download")
    {
        job.downloadPaused = true;
        m_fetch.stop();
        m_teller.line(job, "Paused: the download stops; what it fetched is kept and checked again when it goes on");
        m_teller.holding(job, true);
        return {};
    }

    if (job.phase != "install" || !stopRefusal(job).empty())
    {
        return { "not-pausable" };
    }

    job.pause = true;
    return { "", true };
}

WorkAnswer InstallDesk::resume()
{
    InstallJob& job = *m_job;

    if (job.downloadPaused)
    {
        job.downloadPaused = false;
        m_teller.line(job, "Resumed: the download goes on from where it stopped");
        m_teller.holding(job, false);

        if (!m_fetch.resume())
        {
            fail("download", "the download could not resume");
        }

        return {};
    }

    if (!job.pause)
    {
        return { "not-paused" };
    }

    job.pause = false;
    return { "", true };
}

} // namespace updraft::agent
