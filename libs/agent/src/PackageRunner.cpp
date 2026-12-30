#include "updraft/agent/PackageRunner.h"

#include "updraft/agent/PackageHolds.h"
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
      m_pins(readPins(m_opt.pins)),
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
    Extras extras;
    extras.ownYes = ownYes;

    return packageRefusal(p, extras);
}

std::string PackageRunner::packageRefusal(const fleet::Packages& p, const Extras& extras) const
{
    const bool ownYes = extras.ownYes;

    if (fleet::Packages::takesKbs(p.op))
    {
        return systemUpdateRefusal(p);
    }

    const AgentConfig::OsPackages& packages = m_opt.config;

    if (!packages.enabled)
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

        if (!ownYes && !extras.byPolicy && m_pins.contains(r.name))
        {
            return "pinned";
        }
    }

    if (p.op == fleet::Packages::Op::Remove && !packages.remove)
    {
        return "remove-off";
    }

    const bool upgrade = p.op == fleet::Packages::Op::Upgrade;

    if (upgrade && p.packages.empty() && !packages.upgrade)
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
    if (!packageRefusal(packages, extras).empty())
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
    const auto hasId = [&](const Entry& e)
    {
        return e.id == id;
    };

    return std::ranges::any_of(m_waiting, hasId);
}

bool PackageRunner::remove(const std::string& id)
{
    const auto matches = [&](const Entry& e)
    {
        return e.id == id && !e.done;
    };

    const auto it = std::ranges::find_if(m_waiting, matches);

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
    const auto matches = [&](const Entry& e)
    {
        return e.id == id && !e.done;
    };

    const auto it = std::ranges::find_if(m_waiting, matches);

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
    const auto matches = [&](const Entry& e)
    {
        return e.id == id && e.held;
    };

    return std::ranges::any_of(m_waiting, matches);
}

bool PackageRunner::runsStill()
{
    const std::string why =
        m_running->waited && m_running->extras.again ? m_running->extras.again(m_running->extras) : std::string();

    if (why.empty())
    {
        return true;
    }

    const Done done = m_running->done;

    m_running.reset();
    save();

    if (done)
    {
        done({ "failed", why, "", {}, 0 });
    }

    return false;
}

PackageJob::Options PackageRunner::jobOptions(const Entry& entry) const
{
    PackageJob::Options options;
    const bool system = fleet::Packages::takesKbs(entry.packages.op);
    options.kind = m_kind.value_or(Kind::Apt); // macOS' and Windows' own updates need none
    options.os = m_opt.os;
    options.dirs = m_opt.dirs;
    options.timeoutMs = (system ? m_opt.updates.timeoutMinutes : m_opt.config.timeoutMinutes) * 60 * 1000;
    options.cancel = &m_cancel;
    options.refreshFirst = entry.extras.refreshFirst;
    options.downgrade = entry.extras.downgrade;
    options.holdsOnly = entry.extras.holdsOnly;
    options.ours = m_pins;

    for (const fleet::PackageRef& ref : entry.packages.packages)
    {
        const bool asItWas = entry.extras.pin == Extras::Pin::AsItIs && m_pins.contains(ref.name);
        if (asItWas || entry.extras.pin == Extras::Pin::Hold)
        {
            options.pin.insert(ref.name);
        }
    }

    options.healthCheck = entry.extras.healthCheck;
    options.healthCheckTimeoutMs = entry.extras.healthCheckTimeoutMs;
    options.output.maxOutput = m_opt.maxOutput;
    options.output.lastSeq = 1; // after a possible "queued behind" line

    return options;
}

void PackageRunner::sayStarted(const Entry& entry) const
{
    if (!m_host.log || entry.upkeep || entry.extras.holdsOnly)
    {
        return;
    }

    const bool byTheSystem = fleet::Packages::takesKbs(entry.packages.op) && m_opt.os != OsUpdates::Os::Linux;

    m_host.log("info", "command " + entry.id + ": " + fleet::Packages::describe(entry.packages) +
                           (m_kind && !byTheSystem ? " with " + PackageManager::name(*m_kind) : ""));
}

// On the worker's thread.
void PackageRunner::postChunk(const std::shared_ptr<bool>& alive, const std::string& id, const ScriptChunk& chunk)
{
    auto deliver = [this, alive, id, chunk]
    {
        if (*alive && m_host.chunk)
        {
            m_host.chunk(id, chunk);
        }
    };

    m_scheduler.post(std::move(deliver));
}

void PackageRunner::runNext()
{
    const auto isFree = [](const Entry& e)
    {
        return !e.held;
    };

    const auto next = std::ranges::find_if(m_waiting, isFree);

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

    if (!runsStill())
    {
        return runNext();
    }

    save();

    claimPins(*m_running);

    PackageJob::Options options = jobOptions(*m_running);

    beginHolds(*m_running, &options);

    const auto alive = m_alive;
    const std::string id = m_running->id;
    const bool own = bool(m_running->done); // the agent's own work has no command to stream output to

    options.output.onChunk = [this, alive, id, own](ScriptChunk chunk)
    {
        if (!own)
        {
            postChunk(alive, id, chunk);
        }
    };

    sayStarted(*m_running);

    auto work = [this, alive, id, packages = m_running->packages, options]
    {
        const PackageJob::Result result = PackageJob::run(packages, options);

        auto report = [this, alive, id, result]
        {
            if (*alive)
            {
                onDone(id, result);
            }
        };

        m_scheduler.post(std::move(report));
    };

    m_worker = std::thread(std::move(work));
}

void PackageRunner::onDone(const std::string& id, const PackageJob::Result& r)
{
    const Done done = m_running ? m_running->done : Done();
    const fleet::Packages packages = m_running ? m_running->packages : fleet::Packages();

    if (m_running)
    {
        endHolds(*m_running, r.outcome == "applied");
        settlePins(*m_running, r);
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

std::set<std::string> PackageRunner::readPins(const std::string& pinsJson)
{
    std::set<std::string> all;
    const auto saved = Json::parse(pinsJson);

    if (!saved)
    {
        return all;
    }

    for (const Json& name : saved->array())
    {
        if (fleet::Packages::validName(name.asString()))
        {
            all.insert(name.asString());
        }
    }

    return all;
}

void PackageRunner::savePins() const
{
    if (!m_host.savePins)
    {
        return;
    }

    Json all = Json::Array{};

    for (const std::string& name : m_pins)
    {
        all.push(name);
    }

    m_host.savePins(m_pins.empty() ? std::string() : all.dump());
}

// A hold doesn't say whose it is. So the agent writes down that it is its own before it sets it, and only where there
// is none yet.
void PackageRunner::claimPins(const Entry& e)
{
    const auto isNew = [this](const fleet::PackageRef& ref)
    {
        return !m_pins.contains(ref.name);
    };

    if (e.extras.pin != Extras::Pin::Hold || !m_kind || !std::ranges::any_of(e.packages.packages, isNew))
    {
        return;
    }

    const auto held = PackageHolds(*m_kind, m_opt.dirs).now();

    if (!held)
    {
        return;
    }

    for (const fleet::PackageRef& ref : e.packages.packages)
    {
        if (!held->contains(ref.name))
        {
            m_pins.insert(ref.name);
        }
    }

    savePins();
}

void PackageRunner::settlePins(const Entry& e, const PackageJob::Result& r)
{
    if (!r.held)
    {
        return;
    }

    std::size_t gone = 0;

    for (const fleet::PackageRef& ref : e.packages.packages)
    {
        gone += r.held->contains(ref.name) ? 0 : m_pins.erase(ref.name);
    }

    if (gone > 0)
    {
        savePins();
    }
}

void PackageRunner::letGo(const std::set<std::string>& names)
{
    static const std::string label = "package-pins";
    fleet::Packages packages;

    for (const std::string& name : names)
    {
        if (m_pins.contains(name))
        {
            packages.packages.push_back({ name, {} });
        }
    }

    if (packages.packages.empty() || !m_kind || holdsLabel(label))
    {
        return;
    }

    const auto done = [this](const PackageJob::Result& r)
    {
        if (m_host.log && r.outcome != "applied")
        {
            m_host.log("warn", "held packages: " + r.code + (r.detail.empty() ? "" : ": " + r.detail));
        }
    };

    Entry entry
    {
        label,
        packages,
        {},
        done
    };

    entry.extras.pin = Extras::Pin::LetGo;
    entry.extras.holdsOnly = true;
    m_waiting.push_back(std::move(entry));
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

    Entry entry
    {
        label,
        { fleet::Packages::Op::ReleaseUpdates, {}, {} },
        {},
        [this](const PackageJob::Result& r)
        {
            if (m_host.log && r.outcome != "applied")
            {
                m_host.log("warn",
                           "held Windows updates: " + r.code + (r.detail.empty() ? "" : ": " + r.detail));
            }
        }
    };

    entry.upkeep = true;
    m_waiting.push_back(std::move(entry));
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

    const auto matches = [](const Entry& e)
    {
        return !e.done;
    };

    const bool commands = (m_running && !m_running->done) || std::ranges::any_of(m_waiting, matches);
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

    Json json;

    json.set("waiting", waiting);

    if (m_running && !m_running->done)
    {
        json.set("running", m_running->id);
    }

    m_host.save(json.dump());
}

void PackageRunner::abandon(const std::string& stateJson, const std::function<void(const std::string& id)>& each)
{
    const auto parsed = Json::parse(stateJson);

    if (!parsed || !parsed->isObject())
    {
        return;
    }

    if (!(*parsed)["running"].asString().empty())
    {
        each((*parsed)["running"].asString());
    }

    if (!(*parsed)["waiting"].isArray())
    {
        return;
    }

    for (const Json& e : (*parsed)["waiting"].array())
    {
        if (!e["id"].asString().empty())
        {
            each(e["id"].asString());
        }
    }
}

void PackageRunner::resumeWaiting(const Json& saved)
{
    fleet::Packages packages;
    std::string why;
    const std::string id = saved["id"].asString();

    if (id.empty())
    {
        return;
    }

    if (fleet::Packages::read(saved["packages"], &packages, &why) && refusal(packages).empty())
    {
        m_waiting.push_back({ id, packages, {}, {} });
        return;
    }

    if (m_host.result)
    {
        m_host.result(id, { "refused", why.empty() ? refusal(packages) : "state", why, {}, 0 });
    }
}

void PackageRunner::resume(const std::string& stateJson)
{
    const auto parsed = Json::parse(stateJson);

    if (!parsed || !parsed->isObject())
    {
        return;
    }

    const std::string interrupted = (*parsed)["running"].asString();
    if (!interrupted.empty() && m_host.result)
    {
        m_host.result(
            interrupted,
            { "failed", "interrupted", "the agent stopped while it ran; what it changed is not known", {}, 0 });
    }

    for (const Json& saved : (*parsed)["waiting"].isArray() ? (*parsed)["waiting"].array() : Json::Array{})
    {
        resumeWaiting(saved);
    }

    save();
    runNext();
}

} // namespace updraft::agent
