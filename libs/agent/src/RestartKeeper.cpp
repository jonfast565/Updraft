#include "updraft/agent/RestartKeeper.h"

#include "updraft/base/LocalDateTime.h"
#include "updraft/base/LocalTime.h"
#include "updraft/fleet/CommandCodec.h"

#include <algorithm>
#include <cstdio>

namespace updraft::agent
{

using base::Json;
using base::Time;
using base::TimePoint;

RestartKeeper::RestartKeeper(io::Scheduler& scheduler, const AgentConfig::Restart& config, bool root, Host host)
    : m_config(config),
      m_root(root),
      m_host(std::move(host)),
      m_timer(scheduler)
{
    m_timer.setRepeating(true);

    const auto callback = [this]
    {
        tick();
    };

    m_timer.setCallback(callback);
}

std::string RestartKeeper::refusal() const
{
    if (!m_root)
    {
        return "needs-system";
    }

    return m_plan ? "already-planned" : "";
}

bool RestartKeeper::start(const std::string& id, const std::string& by)
{
    if (!refusal().empty())
    {
        return false;
    }

    const TimePoint now = m_host.now();
    Plan plan;
    plan.id = id;
    plan.by = by;
    plan.limit = now + std::chrono::hours(m_config.deferHours);
    plan.due = allowed(now + warning());
    plan.boot = m_host.boot();

    m_plan = plan;
    m_timer.start(std::chrono::seconds(5));
    say("restart planned for " + clock(plan.due));
    warn(now); // first, so that nobody is told "planned" and "now" in one breath
    store();
    return true;
}

std::string RestartKeeper::postpone(TimePoint until)
{
    if (!m_plan)
    {
        return "none";
    }

    if (m_plan->issued)
    {
        return "restarting";
    }

    const TimePoint now = m_host.now();

    if (m_plan->limit <= m_plan->due)
    {
        return "limit";
    }

    const TimePoint wanted = std::min(until, m_plan->limit);

    if (wanted <= m_plan->due)
    {
        return "earlier"; // than what is planned already
    }

    m_plan->due = allowed(std::max(wanted, now + warning()));
    m_plan->warned = false;
    say("put off at the machine until " + clock(m_plan->due));
    store();
    return {};
}

bool RestartKeeper::cancel(const std::string& id)
{
    if (!holds(id) || m_plan->issued)
    {
        return false;
    }

    finish("failed", "cancelled", "stopped before the machine restarted");
    return true;
}

void RestartKeeper::tick()
{
    if (!m_plan)
    {
        return m_timer.stop();
    }

    const TimePoint now = m_host.now();

    if (m_plan->issued)
    {
        if (now - *m_plan->issued > kGoesDownWithin)
        {
            finish("failed", "not-restarted", "the machine was told to restart and is still running");
        }

        return;
    }

    if (!m_plan->warned)
    {
        return warn(now);
    }

    if (now < m_plan->due)
    {
        return;
    }

    // the machine was asleep, or the agent was not running: whoever is here now has not been warned
    if (now - m_plan->due > kSlept)
    {
        return replan(now);
    }

    const std::string busy = m_host.busy();

    if (busy.empty())
    {
        return go(now);
    }

    if (!m_plan->waiting)
    {
        say("waiting for " + busy + " to end");
    }

    m_plan->waiting = true;
    replan(now);
}

// The warning always stands for its whole time; when that no longer fits, the restart moves, inside the owner's window.
void RestartKeeper::warn(TimePoint now)
{
    if (now + warning() < m_plan->due)
    {
        return;
    }

    const TimePoint due = allowed(std::max(m_plan->due, now + warning()));

    m_plan->warned = due <= now + warning() + std::chrono::minutes(1);

    if (due == m_plan->due && !m_plan->warned)
    {
        return;
    }

    m_plan->due = due;
    store();
}

void RestartKeeper::replan(TimePoint now)
{
    m_plan->warned = false;
    m_plan->due = allowed(now + warning());
    warn(now);
    store();
}

// Saved as asked for before it is asked: the tool may take the agent down before it returns.
void RestartKeeper::go(TimePoint now)
{
    m_plan->issued = now;
    m_plan->boot = m_host.boot();
    say("restarting now");
    store();

    const std::string why = m_host.restart();
    if (!why.empty())
    {
        finish("failed", "exit", why);
    }
}

void RestartKeeper::resume(const std::string& stateJson)
{
    m_plan = parse(stateJson);

    if (!m_plan)
    {
        return m_host.save({});
    }

    if (BootMark::another(m_plan->boot, m_host.boot()))
    {
        say(m_plan->issued ? "the machine has restarted" : "the machine was restarted before its time");
        return finish("applied", "restarted", {});
    }

    m_timer.start(std::chrono::seconds(5));
    tick();
}

void RestartKeeper::abandon(const std::string& stateJson, const std::function<void(const std::string& id)>& each)
{
    if (const auto parsed = parse(stateJson))
    {
        each(parsed->id);
    }
}

Json RestartKeeper::view() const
{
    if (!m_plan)
    {
        return {};
    }

    Json json;

    return json.set("command", m_plan->id)
        .set("by", m_plan->by)
        .set("at", Time::toIso(m_plan->due))
        .set("latest", Time::toIso(allowed(m_plan->limit)))
        .set("phase", m_plan->issued   ? "restarting"
                      : m_plan->warned ? "warning"
                                       : "planned")
        .set("postpone", !m_plan->issued && m_plan->limit > m_plan->due);
}

void RestartKeeper::store()
{
    Json json;

    json.set("command", m_plan->id)
        .set("by", m_plan->by)
        .set("limit", Time::toIso(m_plan->limit))
        .set("due", Time::toIso(m_plan->due))
        .set("warned", m_plan->warned)
        .set("boot", m_plan->boot.id)
        .set("uptime", double(m_plan->boot.uptimeMs))
        .set("seq", double(m_plan->seq));

    if (m_plan->issued)
    {
        json.set("issued", Time::toIso(*m_plan->issued));
    }

    m_host.save(json.dump());
    m_host.changed();
}

std::optional<RestartKeeper::Plan> RestartKeeper::parse(const std::string& stateJson)
{
    const auto parsed = Json::parse(stateJson);

    if (!parsed || !parsed->isObject())
    {
        return std::nullopt;
    }

    const auto limit = Time::parseIso((*parsed)["limit"].asString());
    const auto due = Time::parseIso((*parsed)["due"].asString());
    Plan plan;
    plan.id = (*parsed)["command"].asString();

    if (!limit || !due || !fleet::CommandCodec::validId(plan.id))
    {
        return std::nullopt;
    }

    plan.by = (*parsed)["by"].asString();
    plan.limit = *limit;
    plan.due = *due;
    plan.warned = (*parsed)["warned"].asBool(false);
    plan.boot = { (*parsed)["boot"].asString(), (*parsed)["uptime"].integer().value_or(0) };
    plan.seq = (*parsed)["seq"].integer().value_or(0);

    if (parsed->contains("issued"))
    {
        plan.issued = Time::parseIso((*parsed)["issued"].asString()).value_or(*due);
    }

    return plan;
}

void RestartKeeper::say(const std::string& text)
{
    m_host.line(m_plan->id, ++m_plan->seq, text + "\n");
}

void RestartKeeper::finish(const std::string& outcome, const std::string& code, const std::string& detail)
{
    const std::string id = m_plan->id;

    m_plan.reset();
    m_timer.stop();
    m_host.save({});
    m_host.result(id, outcome, code, detail);
    m_host.changed();
}

// The machine's own time, as the person there reads it.
std::string RestartKeeper::clock(TimePoint t)
{
    const base::LocalDateTime time = base::LocalTime::fromUtc(t);
    char b[32];

    std::snprintf(b, sizeof b, "%04d-%02d-%02d %02d:%02d", time.year, time.month, time.day, time.hour, time.minute);
    return b;
}

} // namespace updraft::agent
