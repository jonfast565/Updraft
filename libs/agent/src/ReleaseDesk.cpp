#include "updraft/agent/ReleaseDesk.h"

#include "Lookup.h"
#include "updraft/agent/PolicyDesk.h"
#include "updraft/agent/ReleaseHost.h"
#include "updraft/agent/TrustKeeper.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_install/HoldRule.h"
#include "updraft/agent_install/InstallDesk.h"
#include "updraft/agent_install/InstallSpec.h"
#include "updraft/agent_install/Removal.h"
#include "updraft/agent_run/OpenPrograms.h"
#include "updraft/base/LocalTime.h"
#include "updraft/base/Version.h"
#include "updraft/machine_care/StoredValues.h"
#include "updraft/state/StateDb.h"

#include <algorithm>
#include <utility>

namespace updraft::agent
{

namespace
{

using Version = base::Version;

}

ReleaseDesk::ReleaseDesk(const Around& around, ReleaseHost& host)
    : m_config(around.config),
      m_db(around.db),
      m_trust(around.trust),
      m_policy(around.policy),
      m_installs(around.installs),
      m_host(host),
      m_timer(around.scheduler)
{
    const auto onDue = [this]
    {
        m_host.reevaluate();
        arm();
    };

    m_timer.setCallback(onDue);
}

void ReleaseDesk::start()
{
    m_started = true;
    arm();
}

GoingBack ReleaseDesk::goingBack(const Policy& policy) const
{
    return { m_trust.trust(), policy, m_policy.newestBy(), m_host.machineHash(), m_host.now() };
}

std::string ReleaseDesk::kindNow(const Policy& policy, const ProductConfig& product, const std::string& version) const
{
    const Resolution resolution = resolved(policy, context(product));

    return resolution.target && resolution.target->toString() == version ? jobKind(resolution) : std::string();
}

const Resolution* ReleaseDesk::resolution(const std::string& product) const
{
    const auto it = m_resolutions.find(product);

    return it == m_resolutions.end() ? nullptr : &it->second;
}

PolicyTarget ReleaseDesk::target(const std::string& product) const
{
    return Lookup::value(m_targets, product);
}

bool ReleaseDesk::isTarget(const std::string& product, const std::string& version) const
{
    const Resolution* last = resolution(product);

    return last && last->target && last->target->toString() == version;
}

void ReleaseDesk::drop(const std::string& product)
{
    m_targets.erase(product);
    m_resolutions.erase(product);
}

PendingRelease ReleaseDesk::pending(const std::string& product) const
{
    return PendingRelease::load(m_db, product);
}

void ReleaseDesk::hold(const std::string& product, const PendingRelease& p)
{
    PendingRelease::save(m_db, product, p);
}

std::string ReleaseDesk::installMode(const std::string& product) const
{
    const ProductConfig* pc = m_host.productConfig(product);

    return pc && !pc->installMode.empty() ? pc->installMode : m_config.installMode;
}

base::TimePoint ReleaseDesk::publisherNext(const std::string& product, base::TimePoint now) const
{
    return Lookup::value(m_targets, product).nextAllowed(now);
}

InstallGate::Result ReleaseDesk::gate(const std::string& product, const PendingRelease& p) const
{
    const ProductConfig* pc = m_host.productConfig(product);
    const base::TimePoint now = m_host.now();
    const PolicyTarget ti = Lookup::value(m_targets, product);
    InstallGate::Inputs in;
    in.now = now;
    in.publisherNext = publisherNext(product, now);
    in.automatic = installMode(product) == "auto";
    in.approved = p.flag("approved");
    in.since = p.time("since");
    in.floor = ti.floor;
    in.forceAfterHours = ti.forceAfterHours;
    in.chosen = p.time("when");
    in.schedule = pc && !pc->installSchedule.empty() ? &pc->installSchedule : &m_config.installSchedule;
    in.window = &m_config.maintenanceWindow;

    return InstallGate::decide(in);
}

// The held release's reason or time changed (a schedule passed, the rollout reached this machine): remember it and tell
// the UI.
void ReleaseDesk::noteGate(const std::string& product, PendingRelease p, const InstallGate::Result& g)
{
    const std::string oldReason = p.reason();
    const std::string oldAt = p.text("installAt");
    const std::string at = g.until ? StoredValues::localTimeText(*g.until) : std::string();

    if (oldReason == g.reason && oldAt == at)
    {
        return;
    }

    p.set("reason", g.reason);

    if (at.empty())
    {
        p.erase("installAt");
    }
    else
    {
        p.set("installAt", at);
    }

    hold(product, p);

    ProductRecord rec = m_db.productOrNew(product);
    rec.state = g.reason == "approval" ? "awaiting-approval" : "ready";

    m_db.upsertProduct(rec);

    if (g.reason == "approval" && oldReason != "approval")
    {
        // a package fetched ahead of time just became this machine's target and now asks: this is the moment to tell
        // the user
        base::Json ev = p.json();

        ev.set("product", product).set("notify", installMode(product) == "ask");
        m_host.event("approvalNeeded", ev);
    }

    m_host.changed();
}

void ReleaseDesk::arm()
{
    m_timer.stop();

    if (!m_started)
    {
        return;
    }

    std::optional<base::TimePoint> next;

    for (const ProductConfig& pc : m_host.products())
    {
        const auto at = pending(pc.name).time("installAt");
        if (at && (!next || *at < *next))
        {
            next = at;
        }
    }

    if (!next)
    {
        return;
    }

    // a little late rather than a little early (a timer that fires just before the time would find nothing to do);
    // at most 6 hours ahead, so a clock change or a sleep never leaves it far off: it is recomputed on every wake
    const std::int64_t ms = std::clamp<std::int64_t>((*next - m_host.now()).count() + 1000, 1000, 6 * 3600 * 1000);

    m_timer.start(std::chrono::milliseconds(ms));
}

ResolveContext ReleaseDesk::context(const ProductConfig& pc) const
{
    const auto rec = m_db.product(pc.name);
    ResolveContext ctx;
    ctx.product = pc.name;
    ctx.channel = rec && !rec->channel.empty() ? rec->channel : pc.channel;
    ctx.platform = m_config.platform;
    ctx.machineId = m_config.machineId;

    ctx.hostGroups.insert(ctx.hostGroups.end(), m_config.hostGroups.begin(), m_config.hostGroups.end());

    if (!m_config.own.empty())
    {
        ctx.ownGroups = ResolveContext::groupsIn(m_config.own);
    }

    if (rec && !rec->installedVersion.empty())
    {
        ctx.installed = base::Version::parse(rec->installedVersion);
    }

    return ctx;
}

Resolution ReleaseDesk::resolved(const Policy& policy, const ResolveContext& ctx) const
{
    const auto had = ctx.installed ? ctx.installed : Version::parse(m_db.setting(Removal::hadKey(ctx.product)));

    return goingBack(policy).check(policy.resolve(ctx), ctx, had);
}

std::string ReleaseDesk::jobKind(const Resolution& res)
{
    if (!res.target)
    {
        return {};
    }

    switch (res.action)
    {
    case Resolution::Action::Install:
        return "install";
    case Resolution::Action::Upgrade:
        return "update";
    case Resolution::Action::Downgrade:
        return "rollback";
    default:
        return {};
    }
}

// The policy's target for this machine: queue it, or keep it waiting. Returns whether a job was queued.
bool ReleaseDesk::scheduleTarget(const ProductConfig& pc, const Resolution& res, const PolicyTarget& ti,
                                 const std::string& deferral, bool blocked, std::set<std::string>& wanted)
{
    const std::string& name = pc.name;
    const std::string kind = jobKind(res);
    const std::string target = res.target ? res.target->toString() : std::string();

    // refused for its signature alone: another trust file may vouch for it
    m_installs.retryWithNewTrust(name);

    if (kind.empty() || Lookup::value(m_installs.failures(), name) == target)
    {
        return false; // failed before: wait for a manual action or a new target
    }

    std::string err;

    if (pc.self ||
        kind == "rollback") // the agent's own package and moves off a recalled version are never held, only deferred
    {
        return deferral.empty() && m_host.enqueue(InstallSpec
        {
            name,
            target,
            kind,
            true
        }, &err);
    }

    wanted.insert(target);

    if (blocked || m_db.setting("skip." + name) == target)
    {
        return false;
    }

    InstallSpec spec
    {
        name,
        target,
        kind,
        true
    };

    spec.forceAfterHours = ti.forceAfterHours;

    if (!releaseHeld(name, target, ti, spec))
    {
        return false;
    }

    return m_host.enqueue(spec, &err);
}

// The target is already downloaded (fetched ahead of time, or waiting): false while something still holds it.
bool ReleaseDesk::releaseHeld(const std::string& product, const std::string& v, const PolicyTarget& ti,
                              InstallSpec& spec)
{
    PendingRelease release = pending(product);

    if (release.version() != v)
    {
        return true;
    }

    if (HoldRule::fetchedAhead(release.reason()))
    {
        release.setTime("since", m_host.now()); // the grace period starts when it can first be installed here
        release.set("reason", std::string());
    }

    if (release.reason() == "attended")
    {
        return false; // waits for the user; nothing to retry
    }

    if (release.reason() == "in-use")
    {
        if (OpenPrograms::under(release.text("app")))
        {
            return false;
        }

        if (release.text("when") == "now")
        {
            return spec.approved = true; // somebody asked for it: no window to wait for
        }
    }

    const InstallGate::Result held = gate(product, release);
    if (!held.reason.empty())
    {
        noteGate(product, release, held);
        return false;
    }

    if (!release.flag("approved") && installMode(product) != "auto")
    {
        m_host.record("info", product,
                      "installing " + v + " without approval: the publisher requires it after " +
                          std::to_string(ti.forceAfterHours) + " hours");
    }

    spec.approved = true; // released: nothing holds it any more
    return true;
}

// Fetch ahead of time: a version that is not (yet) this machine's target.
void ReleaseDesk::scheduleFetchAhead(const ProductConfig& pc, const std::optional<PolicyTarget::Ahead>& pre,
                                     bool blocked, bool enqueued, std::set<std::string>& wanted)
{
    const std::string& name = pc.name;

    if (!pre)
    {
        return;
    }

    const std::string pv = pre->version.toString();
    const std::string& why = pre->why;

    wanted.insert(pv);

    PendingRelease release = pending(name);
    const std::string pr = release.reason();

    if (release.version() == pv)
    {
        if (pr != why && HoldRule::fetchedAhead(pr))
        {
            release.set("reason", why);
            hold(name, release);
        }

        return;
    }

    if (blocked || enqueued || m_installs.has(name) || m_db.setting("skip." + name) == pv)
    {
        return;
    }

    if (!release.empty() && !HoldRule::fetchedAhead(pr))
    {
        return;
    }

    InstallSpec spec
    {
        name,
        pv,
        "update",
        true
    };

    spec.prestage = why;

    std::string err;

    m_host.enqueue(spec, &err);
}

// Something held for a version this machine no longer wants (recalled, retargeted, skipped): let it go.
void ReleaseDesk::releaseUnwanted(const std::string& product, const std::set<std::string>& wanted)
{
    const PendingRelease release = pending(product);
    if (release.empty() || wanted.contains(release.version()))
    {
        return;
    }

    hold(product, {});

    ProductRecord record = m_db.productOrNew(product);

    if (record.state == "awaiting-approval" || record.state == "ready")
    {
        record.state = "idle";
    }

    m_db.upsertProduct(record);
    m_installs.prune(product);
    m_host.changed();
}

bool ReleaseDesk::approve(const std::string& product, const std::string& version, const std::string& when,
                          std::string* err)
{
    const auto fail = [err](std::string m)
    {
        if (err)
        {
            *err = std::move(m);
        }

        return false;
    };

    PendingRelease release = pending(product);

    if (release.empty())
    {
        return fail("nothing of " + product + " is waiting for approval");
    }

    const std::string text = version.empty() ? release.version() : version;

    if (release.version() != text)
    {
        return fail(product + " " + text + " is not waiting for approval (" + release.version() + " is)");
    }

    if (HoldRule::fetchedAhead(release.reason()))
    {
        return fail(
            product + " " + text +
            " is downloaded ahead of time and is not this machine's update yet; to install it anyway use: agent install " +
            product + " " + text);
    }

    if (when == "now" || when.empty())
    {
        return approveNow(product, text, release, err);
    }

    if (when == "window")
    {
        return approveForWindow(product, text, release, err);
    }

    // a time the user picked: install then, but never before the publisher's own date
    if (const auto at = InstallSchedule::parseTime(when))
    {
        return approveAt(product, text, release, *at, err);
    }

    return fail("when must be \"now\", \"window\" or a date and time like 2026-12-20T02:00");
}

bool ReleaseDesk::approveNow(const std::string& product, const std::string& v, PendingRelease p, std::string* err)
{
    const base::TimePoint now = m_host.now();
    if (const base::TimePoint fl = publisherNext(product, now); fl > now)
    {
        m_host.record("info", product,
                      ("installing " + v + " now although the publisher scheduled it for " + base::LocalTime::text(fl) +
                       " (a manual install)"));
    }

    if (!m_host.install(product, v, err))
    {
        return false; // a manual job: runs at once, outside any maintenance window
    }

    p.set("approved", true).set("when", "now");
    hold(product, p);
    m_host.record("info", product, (v + " approved: installing now"));
    return true;
}

bool ReleaseDesk::approveForWindow(const std::string& product, const std::string& v, PendingRelease p, std::string* err)
{
    const ProductConfig* pc = m_host.productConfig(product);
    if (!m_config.maintenanceWindow.enabled && m_config.installSchedule.empty() &&
        !(pc && !pc->installSchedule.empty()))
    {
        if (err)
        {
            *err = "no maintenance window or install schedule is configured; install it now instead";
        }

        return false;
    }

    p.set("approved", true).set("when", "window");
    hold(product, p);
    m_host.record("info", product, (v + " approved: installing in the next maintenance window"));
    m_host.reevaluate();
    m_host.changed();
    return true;
}

bool ReleaseDesk::approveAt(const std::string& product, const std::string& v, PendingRelease p, base::TimePoint at,
                            std::string* err)
{
    const base::TimePoint now = m_host.now();

    if (at > StoredValues::addLocalYears(now, 1))
    {
        if (err)
        {
            *err = "that is more than a year away";
        }

        return false;
    }

    p.set("approved", true).setTime("when", at);
    hold(product, p);

    const base::TimePoint floor = publisherNext(product, now);

    m_host.record(
        "info", product,
        (v + " approved: installing at " + base::LocalTime::text(at) +
         (floor > at ? " (not before " + base::LocalTime::text(floor) + ", the publisher's date)" : std::string())));
    m_host.reevaluate();
    m_host.changed();
    return true;
}

bool ReleaseDesk::skip(const std::string& product, const std::string& version, std::string* err)
{
    if (!m_host.productConfig(product))
    {
        if (err)
        {
            *err = "unknown product '" + product + "'";
        }

        return false;
    }

    const PendingRelease release = pending(product);
    const std::string text = version.empty() ? release.version() : version;

    if (!Version::parse(text))
    {
        if (err)
        {
            *err = "which version? nothing is waiting for approval";
        }

        return false;
    }

    m_db.setSetting("skip." + product, text);

    if (release.version() == text)
    {
        hold(product, {});

        ProductRecord rec = m_db.productOrNew(product);

        if (rec.state == "awaiting-approval")
        {
            rec.state = "idle";
        }

        m_db.upsertProduct(rec);
    }

    m_host.record("info", product, ("version " + text + " skipped; a newer version will be offered again"));
    m_installs.prune(product);
    m_host.changed();
    return true;
}

void ReleaseDesk::apply(const Policy& policy, const std::string& deferral, bool blocked)
{
    for (const ProductConfig& pc : m_host.products())
    {
        if (m_installs.removing(pc.name))
        {
            continue;
        }

        if (!m_host.mayChange(pc.name))
        {
            // it stays as it is, and gets nothing new
            m_resolutions.erase(pc.name);
            m_targets.erase(pc.name);
            releaseUnwanted(pc.name, {});
            continue;
        }

        const ResolveContext ctx = context(pc);
        const Resolution res = resolved(policy, ctx);

        m_resolutions[pc.name] = res;

        if (res.action == Resolution::Action::Blocked)
        {
            m_host.log("warn", pc.name, "blocked: " + res.reason);
        }

        const PolicyTarget ti = PolicyTarget::of(policy, ctx, res); // when this product may install

        m_targets[pc.name] = ti;

        std::set<std::string> wanted; // versions that may keep waiting for this machine

        const bool enqueued = scheduleTarget(pc, res, ti, deferral, blocked, wanted);
        if (!pc.self)
        {
            scheduleFetchAhead(
                pc, PolicyTarget::fetchAhead(policy, ctx, res, Lookup::value(m_installs.failures(), pc.name)), blocked,
                enqueued, wanted);
        }

        releaseUnwanted(pc.name, wanted);
    }
}

} // namespace updraft::agent
