#include "updraft/agent/PackageRunner.h"

#include "updraft/base/Json.h"

#include <algorithm>

#ifndef _WIN32
#include <unistd.h>
#endif

namespace updraft::agent
{

using base::Json;
using Kind = PackageManager::Kind;

PackageRunner::PackageRunner(io::Scheduler& scheduler, Options options, Host host)
    : m_scheduler(scheduler),
      m_opt(std::move(options)),
      m_host(std::move(host)),
      m_kind(PackageManager::detect(m_opt.config.manager, m_opt.dirs)),
      m_holds(UpdateHolds::read(m_opt.holds))
{}

PackageRunner::~PackageRunner()
{
    *m_alive = false;
    m_cancel = true;

    if (m_worker.joinable())
    {
        m_worker.join();
    }
}

bool PackageRunner::isRoot()
{
#ifdef _WIN32
    return true; // the system agent runs as SYSTEM; winget needs no root either way
#else
    return geteuid() == 0;
#endif
}

// The system's own updates have an owner's yes of their own: os_packages says nothing about them.
std::string PackageRunner::systemUpdateRefusal(const fleet::Packages& p) const
{
    using Op = fleet::Packages::Op;
    const bool windows = m_opt.os == OsUpdates::Os::Windows;

    if (!m_opt.updates.enabled)
    {
        return "os-updates-off";
    }

    if (!windows && (p.op != Op::SystemUpdate || !p.packages.empty()))
    {
        return "windows-only";
    }

    if (p.op != Op::SystemUpdate && !m_opt.updates.hold)
    {
        return "hold-off";
    }

    if (p.op == Op::HoldUpdates)
    {
        if (const std::string why = UpdateHolds::refusal(p, m_opt.updates.maxHoldDays, base::Time::now()); !why.empty())
        {
            return why;
        }
    }

    if (p.op == Op::SystemUpdate && p.packages.empty() && m_holds.paused())
    {
        return "updates-held";
    }

    if (m_opt.os == OsUpdates::Os::Linux && (!m_kind || !PackageManager::needsRoot(*m_kind)))
    {
        return "no-manager";
    }

    if (!m_opt.root)
    {
        return "needs-system";
    }

    return m_waiting.size() >= kMaxWaiting ? "busy" : "";
}

std::string PackageRunner::refusal(const fleet::Packages& p, bool ownYes) const
{
    if (fleet::Packages::takesKbs(p.op))
    {
        return systemUpdateRefusal(p);
    }

    const AgentConfig::OsPackages& c = m_opt.config;

    if (!c.enabled)
    {
        return "packages-off";
    }

    if (!m_kind)
    {
        return "no-manager";
    }

    if (PackageManager::needsRoot(*m_kind) && !m_opt.root)
    {
        return "needs-system";
    }

    if (PackageManager::refusesRoot(*m_kind) && m_opt.root)
    {
        return "needs-user";
    }

    for (const fleet::PackageRef& r : p.packages)
    {
        if (!ownYes && (!m_opt.granted || !m_opt.granted(r.name)))
        {
            return "not-granted";
        }

        if (!r.version.empty() && !PackageManager::takesVersions(*m_kind))
        {
            return "version";
        }
    }

    if (p.op == fleet::Packages::Op::Remove && !c.remove)
    {
        return "remove-off";
    }

    const bool upgrade = p.op == fleet::Packages::Op::Upgrade;

    if (upgrade && p.packages.empty() && !c.upgrade)
    {
        return "upgrade-off"; // named ones have a grant
    }

    if (*m_kind == Kind::Winget && !upgrade && p.packages.size() > 1)
    {
        return "one-at-a-time";
    }

    return m_waiting.size() >= kMaxWaiting ? "busy" : "";
}

bool PackageRunner::start(const std::string& id, const fleet::Packages& packages)
{
    if (!refusal(packages).empty())
    {
        return false;
    }

    m_waiting.push_back({ id, packages, {}, {} });

    if (m_running && m_host.chunk)
    {
        m_host.chunk(id, { 1, "out", "queued behind " + std::to_string(m_waiting.size()) + " packages command(s)\n" });
    }

    save();
    runNext();
    return true;
}

bool PackageRunner::submit(const std::string& label, const fleet::Packages& packages, Extras extras, Done done)
{
    if (!refusal(packages, extras.ownYes).empty())
    {
        return false;
    }

    m_waiting.push_back({ label, packages, std::move(extras), std::move(done) });
    m_waiting.back().waited = bool(m_running);
    runNext();
    return true;
}

bool PackageRunner::holdsLabel(const std::string& label) const
{
    return (m_running && m_running->id == label) || waits(label);
}

bool PackageRunner::waits(const std::string& id) const
{
    return std::any_of(m_waiting.begin(), m_waiting.end(),
                       [&](const Entry& e)
                       {
                           return e.id == id;
                       });
}

bool PackageRunner::remove(const std::string& id)
{
    const auto it = std::find_if(m_waiting.begin(), m_waiting.end(),
                                 [&](const Entry& e)
                                 {
                                     return e.id == id && !e.done;
                                 });

    if (it == m_waiting.end())
    {
        return false;
    }

    m_waiting.erase(it);
    save();

    if (m_host.log)
    {
        m_host.log("info", "command " + id + " (packages): removed from queue by an approved command");
    }

    if (m_host.result)
    {
        m_host.result(id, { "failed", "cancelled", "stopped before it started", {}, 0 });
    }

    return true;
}

bool PackageRunner::hold(const std::string& id, bool held)
{
    const auto it = std::find_if(m_waiting.begin(), m_waiting.end(),
                                 [&](const Entry& e)
                                 {
                                     return e.id == id && !e.done;
                                 });

    if (it == m_waiting.end())
    {
        return false;
    }

    it->held = held;

    if (!held)
    {
        runNext();
    }

    return true;
}

bool PackageRunner::held(const std::string& id) const
{
    return std::any_of(m_waiting.begin(), m_waiting.end(),
                       [&](const Entry& e)
                       {
                           return e.id == id && e.held;
                       });
}

void PackageRunner::runNext()
{
    const auto next = std::find_if(m_waiting.begin(), m_waiting.end(),
                                   [](const Entry& e)
                                   {
                                       return !e.held;
                                   });

    if (m_running || next == m_waiting.end())
    {
        return;
    }

    if (m_worker.joinable())
    {
        m_worker.join(); // the last one has already posted its result
    }

    m_running = std::move(*next);
    m_waiting.erase(next);

    if (const std::string why =
            m_running->waited && m_running->extras.again ? m_running->extras.again(m_running->extras) : std::string();
        !why.empty())
    {
        const Done done = m_running->done;
        m_running.reset();
        save();

        if (done)
        {
            done({ "failed", why, "", {}, 0 });
        }

        return runNext();
    }

    save();
    PackageJob::Options o;
    const bool system = fleet::Packages::takesKbs(m_running->packages.op);
    o.kind = m_kind.value_or(Kind::Apt); // macOS' and Windows' own updates need none
    o.os = m_opt.os;
    o.dirs = m_opt.dirs;
    o.timeoutMs = (system ? m_opt.updates.timeoutMinutes : m_opt.config.timeoutMinutes) * 60 * 1000;
    o.cancel = &m_cancel;
    o.refreshFirst = m_running->extras.refreshFirst;
    o.downgrade = m_running->extras.downgrade;
    o.healthCheck = m_running->extras.healthCheck;
    o.healthCheckTimeoutMs = m_running->extras.healthCheckTimeoutMs;
    o.output.maxOutput = m_opt.maxOutput;
    o.output.lastSeq = 1; // after a possible "queued behind" line
    beginHolds(*m_running, &o);
    const auto alive = m_alive;
    const std::string id = m_running->id;
    const bool own = bool(m_running->done); // the agent's own work has no command to stream output to
    o.output.onChunk = [this, alive, id, own](ScriptChunk c)
    {
        if (!own)
        {
            m_scheduler.post(
                [this, alive, id, c]
                {
                    if (*alive && m_host.chunk)
                    {
                        m_host.chunk(id, c);
                    }
                });
        }
    };

    if (m_host.log && !m_running->upkeep)
    {
        m_host.log(
            "info",
            "command " + id + ": " + fleet::Packages::describe(m_running->packages) +
                (m_kind && !(system && o.os != OsUpdates::Os::Linux) ? " with " + PackageManager::name(*m_kind) : ""));
    }

    m_worker = std::thread(
        [this, alive, id, packages = m_running->packages, o]
        {
            const PackageJob::Result r = PackageJob::run(packages, o);
            m_scheduler.post(
                [this, alive, id, r]
                {
                    if (*alive)
                    {
                        onDone(id, r);
                    }
                });
        });
}

void PackageRunner::onDone(const std::string& id, const PackageJob::Result& r)
{
    const Done done = m_running ? m_running->done : Done();
    const fleet::Packages packages = m_running ? m_running->packages : fleet::Packages();

    if (m_running)
    {
        endHolds(*m_running, r.outcome == "applied");
    }

    m_running.reset();
    save();

    if (done)
    {
        done(r);
    }
    else
    {
        if (m_host.log)
        {
            m_host.log(r.outcome == "applied" ? "info" : "warn",
                       "command " + id + " (packages): " + r.outcome + (r.code.empty() ? "" : " (" + r.code + ")"));
        }

        if (m_host.changed)
        {
            m_host.changed(packages, r);
        }

        if (m_host.result)
        {
            m_host.result(id, r);
        }
    }

    runNext();
}

// The holds are written down before Windows is touched: whatever happens next, the agent knows what to lift.
void PackageRunner::beginHolds(const Entry& e, PackageJob::Options* o)
{
    if (m_opt.os != OsUpdates::Os::Windows || !fleet::Packages::takesKbs(e.packages.op))
    {
        return;
    }

    m_holdsBefore = m_holds;
    m_holds.expire(base::Time::now());

    if (!m_opt.updates.enabled || !m_opt.updates.hold)
    {
        m_holds.release({});
    }

    if (e.packages.op == fleet::Packages::Op::HoldUpdates)
    {
        m_holds.hold(e.packages);
    }

    if (e.packages.op == fleet::Packages::Op::ReleaseUpdates && !e.upkeep)
    {
        m_holds.release(e.packages.packages);
    }

    if (m_host.saveHolds)
    {
        m_host.saveHolds(m_holds.dump());
    }

    o->windows = m_holds.values();
    o->windows["SKIP"] = o->windows["HIDE"];
    o->windows["ONLINE"] = e.upkeep ? "0" : "1"; // upkeep goes by Windows' own last search
}

void PackageRunner::endHolds(const Entry& e, bool applied)
{
    if (m_opt.os != OsUpdates::Os::Windows || !fleet::Packages::takesKbs(e.packages.op))
    {
        return;
    }

    if (e.packages.op == fleet::Packages::Op::SystemUpdate)
    {
        if (applied)
        {
            m_holds.forget(e.packages.packages);
        }
    }
    else if (applied)
    {
        m_holds.settled();
    }
    else if (e.packages.op == fleet::Packages::Op::HoldUpdates)
    {
        m_holds.undo(m_holdsBefore);
        m_upkeptAt.reset(); // lifted soon
    }

    if (m_host.saveHolds)
    {
        m_host.saveHolds(m_holds.dump());
    }
}

void PackageRunner::upkeep(base::TimePoint now)
{
    static const std::string label = "windows-holds";

    if (m_opt.os != OsUpdates::Os::Windows || !m_opt.root || m_holds.empty() || holdsLabel(label))
    {
        return;
    }

    if (m_upkeptAt && now >= *m_upkeptAt && now - *m_upkeptAt < kUpkeep)
    {
        return;
    }

    m_upkeptAt = now;

    Entry e
    {
        label,
        { fleet::Packages::Op::ReleaseUpdates, {}, {} },
        {},
        [this](const PackageJob::Result& r)
        {
            if (m_host.log && r.outcome != "applied")
            {
                m_host.log("warn", "held Windows updates: " + r.code + (r.detail.empty() ? "" : ": " + r.detail));
            }
        }
    };

    e.upkeep = true;
    m_waiting.push_back(std::move(e));
    runNext();
}

void PackageRunner::save() const
{
    if (!m_host.save)
    {
        return;
    }

    if (!m_running && m_waiting.empty())
    {
        return m_host.save({});
    }

    const bool commands = (m_running && !m_running->done) || std::any_of(m_waiting.begin(), m_waiting.end(),
                                                                         [](const Entry& e)
                                                                         {
                                                                             return !e.done;
                                                                         });
    if (!commands)
    {
        return m_host.save({});
    }

    Json waiting = Json::Array{};

    for (const Entry& e : m_waiting)
    {
        if (!e.done)
        {
            waiting.push(Json().set("id", e.id).set("packages", fleet::Packages::toJson(e.packages)));
        }
    }

    Json o;
    o.set("waiting", waiting);

    if (m_running && !m_running->done)
    {
        o.set("running", m_running->id);
    }

    m_host.save(o.dump());
}

void PackageRunner::abandon(const std::string& stateJson, const std::function<void(const std::string& id)>& each)
{
    const auto o = Json::parse(stateJson);

    if (!o || !o->isObject())
    {
        return;
    }

    if (!(*o)["running"].asString().empty())
    {
        each((*o)["running"].asString());
    }

    if (!(*o)["waiting"].isArray())
    {
        return;
    }

    for (const Json& e : (*o)["waiting"].array())
    {
        if (!e["id"].asString().empty())
        {
            each(e["id"].asString());
        }
    }
}

void PackageRunner::resume(const std::string& stateJson)
{
    const auto o = Json::parse(stateJson);

    if (!o || !o->isObject())
    {
        return;
    }

    const std::string interrupted = (*o)["running"].asString();
    if (!interrupted.empty() && m_host.result)
    {
        m_host.result(
            interrupted,
            { "failed", "interrupted", "the agent stopped while it ran; what it changed is not known", {}, 0 });
    }

    for (const Json& e : (*o)["waiting"].isArray() ? (*o)["waiting"].array() : Json::Array{})
    {
        fleet::Packages p;
        std::string why;
        const std::string id = e["id"].asString();

        if (id.empty())
        {
            continue;
        }

        if (!fleet::Packages::read(e["packages"], &p, &why) || !refusal(p).empty())
        {
            if (m_host.result)
            {
                m_host.result(id, { "refused", why.empty() ? refusal(p) : "state", why, {}, 0 });
            }

            continue;
        }

        m_waiting.push_back({ id, p, {}, {} });
    }

    save();
    runNext();
}

} // namespace updraft::agent
