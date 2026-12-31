#include "updraft/agent_install/InstallDesk.h"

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

constexpr double kPrepareShare = 0.3; // of the install phase: copying, checking and unpacking the package

}

InstallDesk::InstallDesk(const AgentConfig& config, StateDb& db, io::HttpClient& http, io::Scheduler& scheduler,
                         InstallHost& host)
    : m_config(config),
      m_db(db),
      m_scheduler(scheduler),
      m_host(host),
      m_fetch(http, scheduler, db, config.maxBytesPerSec, fetchHost()),
      m_vendors(config, db),
      m_check(config, db, host),
      m_ownDebs(db),
      m_logTimer(scheduler)
{
    m_logTimer.setRepeating(true);

    const auto onLogDue = [this]
    {
        if (m_job && m_job->logStream)
        {
            m_job->logStream->tick();
        }
    };

    m_logTimer.setCallback(onLogDue);
}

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
            progress(*m_job, "download", fraction, detail, std::move(extra));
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

    m_ownDebs.note(job.from, job.wayBack, {});
    job.phase = "install";
    handOffSelfUpdate(job, ReleaseCheck::mode(job.from, job.target));
}

void InstallDesk::onFetchFailed(const std::string& why)
{
    if (!m_job || m_job->phase != "download")
    {
        return;
    }

    if (m_job->wayBack.empty())
    {
        failJob("download", why);
        return;
    }

    noWayBack(why);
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
    beginInstallLog(job);
    m_host.changed();

    if (removal)
    {
        phaseRemove(job);
    }
    else
    {
        phaseResolve(job);
    }
}

void InstallDesk::beginInstallLog(InstallJob& j)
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

void InstallDesk::endInstallLog(InstallJob& j, const std::string& state)
{
    if (!j.logStream)
    {
        return;
    }

    j.logStream->end(state);
    j.logStream.reset();
    m_logTimer.stop();
}

void InstallDesk::jobLine(InstallJob& j, const std::string& line, bool error)
{
    m_host.event("jobLog", base::Json().set("job", j.id).set("line", line));

    if (j.logStream)
    {
        j.logStream->line(line, error);
    }
}

std::pair<double, double> InstallDesk::shareOf(const std::string& phase)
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

void InstallDesk::progress(InstallJob& j, const std::string& phase, double f, const std::string& detail,
                           base::Json extra)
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

    if (const int all = m_inARow + waiting(); all > 1)
    {
        extra.set("number", m_inARow).set("of", all); // the second of five
    }

    m_host.event("jobProgress", extra);
}

void InstallDesk::phaseResolve(InstallJob& j)
{
    if (m_host.isInOwnPackage(j.spec.product))
    {
        phaseFeature(j);
        return;
    }

    const ProductConfig* pc = m_host.productConfig(j.spec.product);

    progress(j, "resolve", 0, "Looking up release " + j.spec.version);

    const auto onFound = [this, id = j.id](base::Result<Release> rel)
    {
        if (m_job && m_job->id == id)
        {
            onRelease(*m_job, std::move(rel));
        }
    };

    m_host.source().releaseByTag(pc->name, pc->repo, pc->tagPrefix + j.spec.version, onFound);
}

void InstallDesk::onRelease(InstallJob& j, base::Result<Release> rel)
{
    if (!rel.ok())
    {
        failJob("resolve", rel.error().message);
        return;
    }

    j.release = *rel;

    const auto [ma, sa] = ReleaseDocuments::of(j.release, j.spec.product);

    if (!ma || !sa)
    {
        failJob("resolve", "release has no approved manifest");
        return;
    }

    auto callback = [this, id = j.id, sa = sa](base::Result<std::string> mb)
    {
        if (!m_job || m_job->id != id)
        {
            return;
        }

        if (!mb.ok())
        {
            failJob("resolve", mb.error().message);
            return;
        }

        auto onManifestSignature = [this, id, manifestBytes = *mb](base::Result<std::string> sb)
        {
            if (!m_job || m_job->id != id)
            {
                return;
            }

            if (!sb.ok())
            {
                failJob("resolve", sb.error().message);
                return;
            }

            acceptManifest(*m_job, manifestBytes, *sb);
        };

        m_host.source().fetchAsset(*sa, std::move(onManifestSignature));
    };

    m_host.source().fetchAsset(*ma, std::move(callback));
}

void InstallDesk::acceptManifest(InstallJob& job, const std::string& bytes, const std::string& sig)
{
    const std::string bad = m_host.verifyRelease(bytes, sig);

    if (!bad.empty() && !job.trustAsked)
    {
        // whoever signed it may be newer than the file known here
        job.trustAsked = true;

        auto then = [this, id = job.id, bytes, sig]
        {
            if (m_job && m_job->id == id)
            {
                acceptManifest(*m_job, bytes, sig);
            }
        };

        return m_host.fetchTrust(std::move(then));
    }

    job.unvouched = !bad.empty();

    if (job.unvouched)
    {
        failJob("verify", "manifest signature: " + bad);
        return;
    }

    std::string parseError;
    const auto manifest = Manifest::fromJson(bytes, &parseError);

    if (!manifest)
    {
        failJob("verify", "manifest invalid: " + parseError);
        return;
    }

    if (const std::string why = m_check.manifest(job, *manifest); !why.empty())
    {
        failJob("verify", why);
        return;
    }

    const Artifact& artifact =
        *manifest->artifactFor(m_host.platformFor(job.spec.product)); // there is one, or it was refused

    if (artifact.external())
    {
        job.hosts = m_host.servers(job.spec.product, artifact);
    }

    if (artifact.url.empty() && !job.release.asset(artifact.asset))
    {
        failJob("resolve", "release is missing asset " + artifact.asset);
        return;
    }

    job.manifest = *manifest;
    job.artifact = artifact;
    phaseDownload(job);
}

void InstallDesk::phaseDownload(InstallJob& j)
{
    j.phase = "download";
    j.pkgPath = cache().path(j.spec.product, j.spec.version);

    if (base::Fs::existsAny(j.pkgPath) && CachedFile::matches(j.pkgPath, j.artifact))
    {
        progress(j, "download", 1, "Using cached package");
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
    progress(job, "preflight", 0, "Checking disk space");

    const std::int64_t free = base::Fs::freeBytes(m_config.stateDir);

    // a vendor installer is run in place, not unpacked; the application on a disk image is copied out of it, and takes
    // more room there
    const int copies = !job.artifact.external() ? 3 : job.artifact.installer->type == InstallerSpec::Type::Dmg ? 4 : 2;
    const std::int64_t needed = job.artifact.size * copies;
    if (free >= 0 && free < needed)
    {
        failJob("preflight", "not enough disk space (" + std::to_string(free >> 20) + " MiB free, " +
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
    progress(j, "install", 0, "Installing " + j.spec.product + " " + j.spec.version);

    const ProductConfig* pc = m_host.productConfig(j.spec.product);
    const std::string mode = ReleaseCheck::mode(j.from, j.target);

    if (const auto open = m_host.openPart(j.spec.product))
    {
        onApplicationOpen(j, *open);
        return;
    }

    if (j.artifact.external())
    {
        phaseVendor(j);
        return;
    }

    if (!pc)
    {
        failJob("install", j.spec.product + " is no longer one of this machine's products");
        return;
    }

    if (pc->self)
    {
        if (m_host.platformFor(j.spec.product) != m_config.platform && OwnPackage::isDeb(m_config))
        {
            phaseWayBack(j, mode);
            return;
        }

        handOffSelfUpdate(j, mode);
        return;
    }

    if (const OwnParts::Part* part = OwnParts::find(j.spec.product); part && part->staysUp)
    {
        j.serviceRan = OpenPrograms::under(pc->installDir);
    }

    installPackage(j, *pc, mode);
}

void InstallDesk::installPackage(InstallJob& j, const ProductConfig& pc, const std::string& mode)
{
    InstallWork work
    {
        j.id,
        j.pkgPath,
        j.artifact.sha256,
        j.from,
        pc.installDir,
        m_config.stateDir + "/updraft.db",
        m_config.stateDir,
        mode,
        m_config,
        &j.cancel,
        &j.pause
    };

    auto run = [this, work = std::move(work)]
    {
        const InstallWorker::Done done = InstallWorker::run(work, workerEvents(work.id));

        auto report = [this, done](InstallJob& job)
        {
            job.installedIn = done.installedIn;
            job.program = done.program;
            onInstallDone(job, done.result);
        };

        postToJob(work.id, std::move(report));
    };

    j.thread = std::thread(std::move(run));
}

void InstallDesk::postToJob(int id, std::function<void(InstallJob&)> f)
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

InstallWorker::Events InstallDesk::workerEvents(int id)
{
    InstallWorker::Events events;

    events.preparing = [this, id](double fraction, const std::string& stage)
    {
        auto show = [this, fraction, stage](InstallJob& job)
        {
            progress(job, "install", kPrepareShare * fraction, stage, base::Json().set("stage", stage));
        };

        postToJob(id, std::move(show));
    };

    events.operation = [this, id](int index, int count, const std::string& text)
    {
        auto show = [this, index, count, text](InstallJob& job)
        {
            job.ops.op(index, count, text);
            progress(job, "install", kPrepareShare + (1 - kPrepareShare) * job.ops.fraction(), text,
                     base::Json().set("opIndex", index).set("opCount", count));
        };

        postToJob(id, std::move(show));
    };

    events.step = [this, id](std::int64_t done, std::int64_t total, const std::string& item)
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

        postToJob(id, std::move(show));
    };

    events.line = [this, id](const std::string& line)
    {
        auto show = [this, line](InstallJob& job)
        {
            jobLine(job, line);
        };

        postToJob(id, std::move(show));
    };

    events.holding = [this, id](bool holding)
    {
        auto show = [this, holding](InstallJob& job)
        {
            onHolding(job, holding);
        };

        postToJob(id, std::move(show));
    };

    return events;
}

void InstallDesk::phaseVendor(InstallJob& job)
{
    if (job.artifact.installer->attended)
    {
        holdReady(job, "attended", {});
        return;
    }

    job.phase = "install";
    progress(job, "install", 0, "Running the " + InstallerSpec::typeName(job.artifact.installer->type) + " installer");

    VendorWork work;
    work.spec = *job.artifact.installer;
    work.file = job.pkgPath;
    work.sha = job.artifact.sha256;
    work.size = job.artifact.size;
    work.os = m_config.platform.substr(0, m_config.platform.find('-'));
    work.cancel = &job.cancel;
    work.old = job.spec.kind == "rollback" ? m_vendors.record(job.spec.product) : base::Json();

    if (work.old["installer"]["type"].asString() == "dmg")
    {
        if (work.spec.type != InstallerSpec::Type::Dmg)
        {
            failJob("install", "remove the application by hand first: the older version does not come on a disk image");
            return;
        }

        work.old = {}; // it is replaced, not removed
    }

    work.apps = m_vendors.applications(job.spec.product, m_host.productConfig(job.spec.product));

    auto run = [this, id = job.id, work = std::move(work)]
    {
        const ExternalResult external = InstallWorker::runVendor(work, workerEvents(id).line);

        auto report = [this, external](InstallJob& job)
        {
            onVendorDone(job, external);
        };

        postToJob(id, std::move(report));
    };

    job.thread = std::thread(std::move(run));
}

void InstallDesk::onVendorDone(InstallJob& job, const ExternalResult& external)
{
    if (!external.inUse.empty())
    {
        onApplicationOpen(job, external);
        return;
    }

    job.application = external.application;
    job.identifier = external.identifier;

    if (external.uninstalled)
    {
        m_vendors.forget(job.spec.product);
        m_host.record("info", job.spec.product, "the installed version was removed by its uninstaller");
    }

    if (external.rebootRequired)
    {
        m_host.log("warn", job.spec.product,
                   "the installer asks for a restart (exit code " + std::to_string(external.exitCode) + ")");
    }

    uds::RunResult result;
    result.ok = external.ok;
    result.error = external.error;

    onInstallDone(job, result);
}

// Kept for later when the policy still wants it: it installs once the application is closed.
void InstallDesk::onApplicationOpen(InstallJob& job, const ExternalResult& r)
{
    job.joinWorker();

    if (job.spec.kind != "rollback" && m_host.isTarget(job.spec.product, job.spec.version))
    {
        job.openApp = r.inUse;
        holdReady(job, "in-use", {});
        return;
    }

    const std::string product = job.spec.product;

    failJob("install", r.error + "; close it and try again");
    m_failed.erase(product);
}

void InstallDesk::phaseFeature(InstallJob& j)
{
    if (!m_host.consoleLacks().empty())
    {
        failJob("verify", SoftwareOffer::text(m_host.consoleLacks()));
        return;
    }

    j.phase = "install";
    progress(j, "install", 0, "Windows Installer adds it");

    auto install = [this, id = j.id, config = m_config]
    {
        uds::RunResult result;
        result.error = OwnPackage::addFleet(config);
        result.ok = result.error.empty();

        auto report = [this, result](InstallJob& job)
        {
            onInstallDone(job, result);
        };

        postToJob(id, std::move(report));
    };

    j.thread = std::thread(std::move(install));
}

void InstallDesk::onInstallDone(InstallJob& job, const uds::RunResult& r)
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
    progress(j, "health", 0, "Running health check");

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

        postToJob(id, std::move(report));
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
    m_host.event("jobFinished", finishedEvent(job, ok, state, error, seconds));
    endInstallLog(job, ok ? "succeeded" : state);
}

base::Json InstallDesk::finishedEvent(const InstallJob& j, bool ok, const std::string& state, const std::string& error,
                                      double seconds)
{
    base::Json json;

    json.set("job", j.id)
        .set("product", j.spec.product)
        .set("kind", j.spec.kind)
        .set("version", j.spec.version)
        .set("ok", ok)
        .set("state", state)
        .set("error", error)
        .set("seconds", seconds);
    return json;
}

void InstallDesk::failJob(const std::string& phase, const std::string& error)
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

    m_host.event("jobFinished", finishedEvent(j, true, state, {}, j.clock.elapsedMs() / 1000.0));
    endInstallLog(j, "held"); // downloaded and verified; installing it later is a job (and a log) of its own
    jobGone();
    m_host.jobHeld(reason);
}

void InstallDesk::phaseRemove(InstallJob& j)
{
    j.phase = "remove";
    progress(j, "remove", 0, "Removing " + j.spec.product);

    Removal::Work otherWork
    {
        j.id,
        j.spec.product,
        j.spec.version,
        m_config.stateDir + "/updraft.db",
        m_config.platform.substr(0, m_config.platform.find('-')),
        m_config,
        &j.cancel
    };

    auto work = [this, otherWork = std::move(otherWork)]
    {
        Removal::Host host;

        host.line = workerEvents(otherWork.job).line;

        host.progress = [this, id = otherWork.job](int i, int n, const std::string& d)
        {
            auto showOperation = [this, i, n, d](InstallJob& j)
            {
                progress(j, "remove", n > 0 ? double(i) / n : 0, d, base::Json().set("opIndex", i).set("opCount", n));
            };

            postToJob(id, std::move(showOperation));
        };

        const Removal::Result result = Removal::run(otherWork, host);

        auto finishJobNow = [this, result](InstallJob&)
        {
            finishRemoval(result);
        };

        postToJob(otherWork.job, std::move(finishJobNow));
    };

    j.thread = std::thread(std::move(work));
}

// When it worked, the worker has already forgotten the product, in one step with the job: here it is only said.
void InstallDesk::finishRemoval(const Removal::Result& r)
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
    m_host.event("jobFinished", finishedEvent(job, true, "succeeded", {}, seconds));
    endInstallLog(job, "succeeded");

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

void InstallDesk::phaseWayBack(InstallJob& j, const std::string& mode)
{
    if (OwnPackage::debIsHeld(m_config))
    {
        return failJob("install", std::string("somebody holds the package ") + OwnPackage::kDeb + " at its version");
    }

    if (m_ownDebs.isHere(j.from, cache().path(j.spec.product, j.from)))
    {
        return handOffSelfUpdate(j, mode);
    }

    progress(j, "resolve", 1, "Looking for " + j.from + ", to be able to go back to it");

    const ProductConfig* pc = m_host.productConfig(j.spec.product);

    const auto verify = [this](const std::string& bytes, const std::string& signature)
    {
        return m_host.verifyRelease(bytes, signature);
    };

    const auto onFound = [this, id = j.id](const base::Result<ApprovedPackage::Found>& found)
    {
        if (!m_job || m_job->id != id)
        {
            return;
        }

        return found ? downloadWayBack(*m_job, *found) : noWayBack(found.error().message);
    };

    ApprovedPackage(m_host.source(), verify)
        .find({ pc->name, pc->repo, pc->tagPrefix + j.from, j.from, m_host.platformFor(pc->name) }, onFound);
}

void InstallDesk::downloadWayBack(InstallJob& j, const ApprovedPackage::Found& found)
{
    DownloadRequest request;
    request.request = m_host.source().downloadRequest(found.asset);
    request.destPath = cache().path(j.spec.product, j.from);
    request.expectedSize = found.artifact.size;
    request.expectedSha256 = found.artifact.sha256;

    j.wayBack = found.artifact.sha256;
    base::Fs::remove(request.destPath);
    j.phase = "download";
    m_fetch.fetch(request, j.from + ", to be able to go back to it");
}

void InstallDesk::noWayBack(const std::string& why)
{
    failJob("install", "the package of the installed version can't be got, so there would be no way back (" + why +
                           "). Nothing was changed: install the newer .deb by hand");
}

void InstallDesk::handOffSelfUpdate(InstallJob& j, const std::string& mode)
{
    std::string err;
    if (!m_host.selfUpdate().handOff(swapPlan(j, mode), j.id, &err))
    {
        failJob("install", err);
        return;
    }

    if (OwnPackage::isDeb(m_config))
    {
        m_ownDebs.note(j.spec.version, j.artifact.sha256, j.from); // the way back of the update after this one
    }

    m_host.record("info", j.spec.product,
                  "handing " + j.from + " -> " + j.spec.version + " to updraft-swap; restarting");
    endInstallLog(j, "handed-off"); // updraft-swap finishes it; the restarted agent reports the new version

    const std::string product = j.spec.product;

    jobGone();
    m_host.handedOff(product);
}

selfswap::SwapPlan InstallDesk::swapPlan(const InstallJob& j, const std::string& mode) const
{
    const ProductConfig* pc = m_host.productConfig(j.spec.product);
    selfswap::SwapPlan plan;
    plan.product = j.spec.product;
    plan.package = j.pkgPath;
    plan.sha256 = j.artifact.sha256;
    plan.instDir = pc->installDir;
    plan.from = j.from;
    plan.to = j.spec.version;
    plan.mode = mode;
    plan.agentPid =
        m_config.selfAgentPid == 0 ? base::Process::currentPid() : std::max<std::int64_t>(0, m_config.selfAgentPid);
    plan.restartCommand = m_config.selfRestartCommand.empty() ? ServiceManager::here()->restart(m_config.scope)
                                                              : m_config.selfRestartCommand;
    plan.stopCommand = m_config.selfStopCommand.empty() ? ServiceManager::here()->stopForUpdate(m_config.scope)
                                                        : m_config.selfStopCommand;
    plan.confirmTimeoutMs = pc->selfSwapTimeoutMs;

    if (m_host.platformFor(j.spec.product) != m_config.platform)
    {
        plan.installer = OwnPackage::installer(m_config);
        plan.previous = OwnPackage::installed(m_config);
    }

    if (OwnPackage::isDeb(m_config) && !plan.installer.empty())
    {
        plan.format = "deb";
        plan.previous = cache().path(j.spec.product, j.from);
    }

    plan.system = m_config.system;
    plan.allowForeignTarget = m_config.allowForeignTarget;
    return plan;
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
        failJob("download", "cancelled");
    }

    return true;
}

std::string InstallDesk::stopRefusal(const InstallJob& j) const
{
    if (j.phase == "health")
    {
        return "not-stoppable";
    }

    const ProductConfig* pc = m_host.productConfig(j.spec.product);

    if (j.spec.kind == "uninstall")
    {
        return m_vendors.record(j.spec.product).size() > 0 ? "not-stoppable" : "";
    }

    const bool started = j.phase != "resolve" && j.phase != "download";
    if (started && (j.artifact.external() || (pc && pc->self)))
    {
        return "not-stoppable";
    }

    return {};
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
        failJob(job.phase, "cancelled");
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
        jobLine(job, "Paused: the download stops; what it fetched is kept and checked again when it goes on");
        onHolding(job, true);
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
        jobLine(job, "Resumed: the download goes on from where it stopped");
        onHolding(job, false);

        if (!m_fetch.resume())
        {
            failJob("download", "the download could not resume");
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

void InstallDesk::onHolding(InstallJob& j, bool holding)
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

    m_host.event("jobPaused", base::Json().set("job", j.id).set("paused", holding).set("product", j.spec.product));
    m_host.event(
        "workChanged",
        base::Json().set("command", j.spec.logId).set("job", j.id).set("state", holding ? "paused" : "running"));
}

} // namespace updraft::agent
